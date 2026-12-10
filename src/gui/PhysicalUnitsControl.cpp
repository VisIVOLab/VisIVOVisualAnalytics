// PhysicalUnitsControl.cpp — see PhysicalUnitsControl.h.

#include "PhysicalUnitsControl.h"

#include "app/BackendClient.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QResizeEvent>
#include <QToolButton>
#include <QtConcurrent/QtConcurrent>

#include <cmath>
#include <limits>

using namespace Qt::Literals::StringLiterals;
using visivo::units::PhysicalUnits;
using visivo::units::UnitsRequest;
using visivo::units::ColumnScale;
using visivo::units::axisColumn;
using visivo::units::valueColumn;

namespace {

/// A positive number typed in a field, NaN when it is empty, -1 when it is not
/// a positive number (so the dialog can say which field is wrong).
double typedPositive(const QLineEdit *edit)
{
    const QString text = edit->text().trimmed();
    if (text.isEmpty())
        return std::numeric_limits<double>::quiet_NaN();
    bool ok = false;
    const double v = text.toDouble(&ok);
    return (ok && std::isfinite(v) && v > 0.0) ? v : -1.0;
}

QString shown(double v)
{
    return std::isfinite(v) ? QString::number(v, 'g', 8) : QString();
}

}   // namespace

PhysicalUnitsControl::PhysicalUnitsControl(QWidget *parent)
    : QWidget(parent)
{
    // Two lines: the switch and the button, then what the values are shown in.
    // The summary ("values in g cm^-3, lengths in cm (definitions.h)") is longer
    // than the dock's value column, and beside the switch it was cut to
    // "values i...tions.h)"; on a line of its own it wraps and is read in full.
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    auto *top = new QHBoxLayout();
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(4);
    layout->addLayout(top);
    setProperty("inspectorFillRow", true);
    m_physicalBox = new QCheckBox(u"Physical"_s, this);
    connect(m_physicalBox, &QCheckBox::toggled, this, [this](bool on) { setPhysical(on); });
    top->addWidget(m_physicalBox);
    top->addStretch(1);
    m_editButton = new QToolButton(this);
    m_editButton->setText(u"Units…"_s);
    m_editButton->setToolTip(u"Type the run's UNIT_DENSITY, UNIT_LENGTH and UNIT_VELOCITY, or a "
                             u"factor and unit for this variable. They are kept with the run, "
                             u"and read from definitions.h when it is next to the data."_s);
    top->addWidget(m_editButton);
    m_label = new QLabel(u"-"_s, this);
    m_label->setWordWrap(true);
    m_label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_label);
    connect(m_editButton, &QToolButton::clicked, this, &PhysicalUnitsControl::askForUnits);
    refresh();
}

void PhysicalUnitsControl::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    fitSummaryHeight();
}

void PhysicalUnitsControl::fitSummaryHeight()
{
    if (!m_label || m_label->width() <= 0)
        return;
    const int wanted = m_label->heightForWidth(m_label->width());
    if (wanted > 0 && m_label->minimumHeight() != wanted)
        m_label->setMinimumHeight(wanted);
}

void PhysicalUnitsControl::setDataset(const QString &backendUrl, const QString &token,
                                      const QString &sessionId, const QString &datasetId)
{
    m_backendUrl = backendUrl;
    m_token = token;
    m_sessionId = sessionId;
    m_datasetId = datasetId;
    refresh();
}

void PhysicalUnitsControl::setUnits(const PhysicalUnits &units, bool physical)
{
    m_units = units;
    m_physical = physical;
    refresh();
}

bool PhysicalUnitsControl::known() const
{
    return m_units.hasValue() || m_units.hasLength();
}

void PhysicalUnitsControl::setPhysical(bool on)
{
    if (!known() || on == m_physical)
        return;
    m_physical = on;
    refresh();
    emit displayChanged(on);
}

void PhysicalUnitsControl::refresh()
{
    if (m_label) {
        const QString text = visivo::units::unitsSummary(m_units, m_physical);
        m_label->setText(text);
        fitSummaryHeight();
        m_label->setToolTip(known() ? text
                                    : text + u"\nThe run gives no physical units (no "
                                             u"definitions.h was found next to the data). Type "
                                             u"them with Units…."_s);
    }
    if (m_physicalBox) {
        // Always there, so the control can be found; it only does something
        // once units are known.
        const QSignalBlocker block(m_physicalBox);
        m_physicalBox->setChecked(known() && m_physical);
        m_physicalBox->setEnabled(known());
        m_physicalBox->setToolTip(
                known() ? u"Show values, coordinates and time in physical units; off shows the "
                          u"file's code units. The data are not changed."_s
                        : u"No physical units are known for this run (no definitions.h found next "
                          u"to the data). Type them with Units… and this switch comes alive."_s);
    }
    if (m_editButton)
        m_editButton->setEnabled(!m_backendUrl.isEmpty() && !m_datasetId.isEmpty() && !m_busy);
}

void PhysicalUnitsControl::askForUnits()
{
    // As the button: nothing to send to (yet), or an answer still out. The
    // View menu reaches here too and must not take typed units to nowhere.
    if (m_busy || m_backendUrl.isEmpty() || m_datasetId.isEmpty())
        return;
    // On the heap and watched, as the beam dialog: the window can close while
    // the dialog's own event loop runs.
    QPointer<PhysicalUnitsControl> self(this);
    QPointer<QDialog> dialog = new QDialog(this);
    dialog->setWindowTitle(u"Physical units"_s);
    auto *form = new QFormLayout(dialog);
    auto *hint = new QLabel(
            u"PLUTO writes code units. Give the run's units (cgs) and the pressure, time and "
            u"magnetic field follow as PLUTO derives them, or say what one code unit of this "
            u"variable or of the coordinates is (a factor and its unit). Leave a field empty "
            u"to keep what the file gives."_s,
            dialog);
    hint->setWordWrap(true);
    form->addRow(hint);

    const PhysicalUnits &u = m_units;
    auto *density = new QLineEdit(shown(u.unitDensity), dialog);
    auto *length = new QLineEdit(shown(u.unitLength), dialog);
    auto *velocity = new QLineEdit(shown(u.unitVelocity), dialog);
    density->setPlaceholderText(u"UNIT_DENSITY, g/cm^3"_s);
    length->setPlaceholderText(u"UNIT_LENGTH, cm"_s);
    velocity->setPlaceholderText(u"UNIT_VELOCITY, cm/s"_s);
    form->addRow(u"Density unit (g/cm^3)"_s, density);
    form->addRow(u"Length unit (cm)"_s, length);
    form->addRow(u"Velocity unit (cm/s)"_s, velocity);
    if (!u.origin.isEmpty())
        form->addRow(new QLabel(u"Read from %1."_s.arg(u.origin), dialog));

    auto *valueFactor = new QLineEdit(dialog);
    auto *valueUnit = new QLineEdit(dialog);
    const ColumnScale shownValue = u.columns.value(valueColumn());
    const ColumnScale shownLength = u.columns.value(axisColumn(0));
    valueFactor->setPlaceholderText(u.hasValue() ? shown(shownValue.factor) : u"factor"_s);
    valueUnit->setPlaceholderText(u.hasValue() ? shownValue.unit : u"unit, e.g. Msun/pc^3"_s);
    auto *valueRow = new QHBoxLayout();
    valueRow->addWidget(valueFactor);
    valueRow->addWidget(valueUnit);
    valueFactor->setToolTip(u"The factor: 1 code unit of this variable equals this many of the unit."_s);
    form->addRow(u"This variable: 1 code unit ="_s, valueRow);

    auto *lengthFactor = new QLineEdit(dialog);
    auto *lengthUnit = new QLineEdit(dialog);
    lengthFactor->setPlaceholderText(u.hasLength() ? shown(shownLength.factor) : u"factor"_s);
    lengthUnit->setPlaceholderText(u.hasLength() ? shownLength.unit : u"unit, e.g. pc"_s);
    auto *lengthRow = new QHBoxLayout();
    lengthRow->addWidget(lengthFactor);
    lengthRow->addWidget(lengthUnit);
    lengthFactor->setToolTip(u"The factor: 1 code unit of length equals this many of the unit."_s);
    form->addRow(u"Coordinates: 1 code unit ="_s, lengthRow);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel
                                                 | QDialogButtonBox::Reset,
                                         dialog);
    buttons->button(QDialogButtonBox::Reset)->setText(u"Forget typed"_s);
    form->addRow(buttons);
    bool forget = false;
    connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Reset), &QPushButton::clicked, dialog,
            [&forget, dialog]() {
                forget = true;
                dialog->accept();
            });
    const int answer = dialog->exec();
    if (!self || !dialog)
        return;

    UnitsRequest request;
    request.clear = forget;
    bool bad = false;
    const auto take = [&bad](const QLineEdit *edit, double &into) {
        const double v = typedPositive(edit);
        if (v < 0.0)
            bad = true;
        else if (std::isfinite(v))
            into = v;
    };
    if (answer == QDialog::Accepted && !forget) {
        take(density, request.unitDensity);
        take(length, request.unitLength);
        take(velocity, request.unitVelocity);
        double typedValue = std::numeric_limits<double>::quiet_NaN();
        double typedLength = std::numeric_limits<double>::quiet_NaN();
        take(valueFactor, typedValue);
        take(lengthFactor, typedLength);
        if (std::isfinite(typedValue))
            request.columns.insert(valueColumn(),
                                   { typedValue, valueUnit->text().trimmed(), QString() });
        if (std::isfinite(typedLength))
            for (int axis = 0; axis < 3; ++axis)   // one length unit for the grid's three axes
                request.columns.insert(axisColumn(axis),
                                       { typedLength, lengthUnit->text().trimmed(), QString() });
    }
    delete dialog;
    if (answer != QDialog::Accepted)
        return;
    if (bad) {
        QMessageBox::information(this, u"Physical units"_s,
                                 u"Every factor must be a positive number."_s);
        return;
    }
    // The run's own numbers, left as the dialog showed them, are not a change.
    const auto same = [](double typed, double current) {
        return std::isfinite(typed) && std::isfinite(current)
                && std::abs(typed - current) <= 1e-9 * std::abs(current);
    };
    if (same(request.unitDensity, u.unitDensity))
        request.unitDensity = std::numeric_limits<double>::quiet_NaN();
    if (same(request.unitLength, u.unitLength))
        request.unitLength = std::numeric_limits<double>::quiet_NaN();
    if (same(request.unitVelocity, u.unitVelocity))
        request.unitVelocity = std::numeric_limits<double>::quiet_NaN();
    send(request);
}

void PhysicalUnitsControl::send(const UnitsRequest &request)
{
    if (m_busy || m_backendUrl.isEmpty() || m_datasetId.isEmpty())
        return;
    m_busy = true;
    refresh();
    const QString url = m_backendUrl;
    const QString token = m_token;
    const QString session = m_sessionId;
    const QString dataset = m_datasetId;
    auto *watcher = new QFutureWatcher<visivo::units::UnitsResult>(this);
    QPointer<PhysicalUnitsControl> self(this);
    connect(watcher, &QFutureWatcher<visivo::units::UnitsResult>::finished, this,
            [self, watcher]() {
                const visivo::units::UnitsResult result = watcher->result();
                watcher->deleteLater();
                if (!self)
                    return;
                self->m_busy = false;
                if (!result.valid) {
                    self->refresh();
                    QMessageBox::warning(self, u"Physical units"_s, result.error);
                    return;
                }
                self->setUnits(result.units, self->m_physical);
                emit self->unitsChanged(result.units);
            });
    watcher->setFuture(QtConcurrent::run([url, token, session, dataset, request]() {
        BackendClient client(url, token);
        if (!session.isEmpty())
            client.setSessionId(session);
        return client.setDatasetUnits(dataset, request);
    }));
}
