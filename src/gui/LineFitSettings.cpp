// LineFitSettings.cpp
// See LineFitSettings.h.

#include "LineFitSettings.h"

#include "theme/VisivoTheme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
namespace lf = visivo::linefit;

namespace {

/// "Velocity (km/s)" -> "km/s".
QString unitOf(const QString &label)
{
    const qsizetype open = label.lastIndexOf(u'(');
    const qsizetype close = label.lastIndexOf(u')');
    return open >= 0 && close > open ? label.mid(open + 1, close - open - 1).trimmed() : QString();
}

QString withUnit(const QString &name, const QString &unit)
{
    return unit.isEmpty() ? name : u"%1 (%2)"_s.arg(name, unit);
}

}   // namespace

LineFitSettings::LineFitSettings(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    m_source = new QLabel(this);
    m_source->setWordWrap(true);
    m_source->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    layout->addWidget(m_source);

    auto *top = new QHBoxLayout;
    top->setSpacing(6);
    top->addWidget(new QLabel(u"Components"_s, this));
    m_count = new QSpinBox(this);
    m_count->setRange(1, lf::kMaxComponents);
    m_count->setValue(2);
    m_count->setToolTip(u"How many lines are fitted together, 1 to %1."_s.arg(lf::kMaxComponents));
    top->addWidget(m_count);
    top->addSpacing(8);
    top->addWidget(new QLabel(u"Baseline"_s, this));
    m_baseline = new QComboBox(this);
    m_baseline->addItem(u"None"_s, u"none"_s);
    m_baseline->addItem(u"Constant"_s, u"constant"_s);
    m_baseline->addItem(u"Linear"_s, u"linear"_s);
    m_baseline->setCurrentIndex(2);
    m_baseline->setToolTip(u"A flat or sloping continuum fitted with the lines."_s);
    top->addWidget(m_baseline, 1);
    layout->addLayout(top);

    for (int i = 0; i < lf::kMaxComponents; ++i) {
        Row &row = m_rows[i];
        row.frame = new QFrame(this);
        row.frame->setFrameShape(QFrame::StyledPanel);
        auto *col = new QVBoxLayout(row.frame);
        col->setContentsMargins(6, 4, 6, 4);
        col->setSpacing(3);

        auto *head = new QHBoxLayout;
        head->setSpacing(6);
        auto *title = new QLabel(u"<b>Line %1</b>"_s.arg(i + 1), row.frame);
        head->addWidget(title);
        row.type = new QComboBox(row.frame);
        row.type->addItem(u"Gaussian"_s, u"gaussian"_s);
        row.type->addItem(u"Lorentzian"_s, u"lorentzian"_s);
        head->addWidget(row.type, 1);
        row.pick = new QPushButton(u"Drag range"_s, row.frame);
        row.pick->setCheckable(true);
        row.pick->setToolTip(
                u"Drag a span across this line on the profile: the fit starts its centre, "
                u"width and height from the data inside it. Without one, or typed values, "
                u"the lines are found automatically."_s);
        head->addWidget(row.pick);
        col->addLayout(head);

        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(6);
        grid->setVerticalSpacing(2);
        const auto field = [&](int r, const QString &name, QPointer<QLineEdit> &edit,
                               QPointer<QCheckBox> &fix) {
            grid->addWidget(new QLabel(name, row.frame), r, 0);
            edit = new QLineEdit(row.frame);
            edit->setPlaceholderText(u"auto"_s);
            edit->setClearButtonEnabled(true);
            grid->addWidget(edit, r, 1);
            fix = new QCheckBox(u"fix"_s, row.frame);
            fix->setToolTip(u"Hold this value instead of fitting it."_s);
            grid->addWidget(fix, r, 2);
        };
        field(0, u"Centre"_s, row.center, row.fixCenter);
        field(1, u"FWHM"_s, row.fwhm, row.fixFwhm);
        field(2, u"Peak"_s, row.amplitude, row.fixAmplitude);
        grid->setColumnStretch(1, 1);
        col->addLayout(grid);

        row.range = new QLabel(row.frame);
        row.range->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
        row.range->setVisible(false);
        col->addWidget(row.range);
        layout->addWidget(row.frame);

        QObject::connect(row.pick, &QPushButton::toggled, this, [this, i](bool on) {
            // One drag at a time: asking for another lets go of the first.
            emit pickRequested(i, on);
        });
        const auto changed = [this]() { this->refreshButtons(); };
        QObject::connect(row.fixCenter, &QCheckBox::toggled, this, changed);
        QObject::connect(row.fixFwhm, &QCheckBox::toggled, this, changed);
        QObject::connect(row.fixAmplitude, &QCheckBox::toggled, this, changed);
    }

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    m_fit = new QPushButton(u"Fit lines"_s, this);
    m_clear = new QPushButton(u"Clear fit"_s, this);
    m_save = new QPushButton(u"Save table…"_s, this);
    m_save->setToolTip(u"The component table as CSV, with the dataset, region, channel "
                       u"range and rest frequency it came from."_s);
    buttons->addWidget(m_fit, 1);
    buttons->addWidget(m_clear);
    buttons->addWidget(m_save);
    layout->addLayout(buttons);

    m_summary = new QLabel(this);
    m_summary->setWordWrap(true);
    m_summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_summary);
    m_warning = new QLabel(this);
    m_warning->setWordWrap(true);
    m_warning->setStyleSheet(u"color:#e6a23c;"_s);
    m_warning->setVisible(false);
    layout->addWidget(m_warning);

    // The result: read-only, one row per component.
    m_table = new QTableWidget(0, 5, this);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setVisible(false);
    layout->addWidget(m_table);

    QObject::connect(m_count, qOverload<int>(&QSpinBox::valueChanged), this,
                     [this](int) { this->refreshRows(); });
    QObject::connect(m_fit, &QPushButton::clicked, this, &LineFitSettings::fitRequested);
    QObject::connect(m_clear, &QPushButton::clicked, this, &LineFitSettings::clearRequested);
    QObject::connect(m_save, &QPushButton::clicked, this, &LineFitSettings::saveRequested);
    refreshRows();
    refreshButtons();
}

double LineFitSettings::typed(const QLineEdit *edit, bool *ok)
{
    *ok = true;
    const QString text = edit ? edit->text().trimmed() : QString();
    if (text.isEmpty())
        return lf::kUnset;
    const double v = QLocale::c().toDouble(text, ok);
    if (!*ok || !std::isfinite(v)) {
        *ok = false;
        return lf::kUnset;
    }
    return v;
}

lf::MultiFitSpec LineFitSettings::spec() const
{
    lf::MultiFitSpec out;
    out.baseline = m_baseline->currentData().toString();
    for (int i = 0; i < m_count->value(); ++i) {
        const Row &row = m_rows[i];
        lf::ComponentSpec c;
        c.type = row.type->currentData().toString();
        bool ok = true;
        c.center = typed(row.center, &ok);
        c.fwhm = typed(row.fwhm, &ok);
        c.amplitude = typed(row.amplitude, &ok);
        c.fixCenter = row.fixCenter->isChecked();
        c.fixFwhm = row.fixFwhm->isChecked();
        c.fixAmplitude = row.fixAmplitude->isChecked();
        c.rangeLo = row.lo;
        c.rangeHi = row.hi;
        out.components.append(c);
    }
    return out;
}

QString LineFitSettings::inputProblem() const
{
    for (int i = 0; i < m_count->value(); ++i) {
        const Row &row = m_rows[i];
        bool ok = true;
        typed(row.center, &ok);
        bool ok2 = true;
        typed(row.fwhm, &ok2);
        bool ok3 = true;
        typed(row.amplitude, &ok3);
        if (!ok || !ok2 || !ok3)
            return u"Line %1: type plain numbers (a decimal point, no units), or leave "
                   u"the box empty."_s.arg(i + 1);
    }
    return lf::specProblem(spec());
}

void LineFitSettings::setSourceText(const QString &text)
{
    if (m_source)
        m_source->setText(text);
}

void LineFitSettings::setAxisLabels(const QString &xLabel, const QString &yLabel)
{
    // Centre, width and range are values ON an axis. After a switch between
    // velocity, frequency and channels they would be read in the wrong unit,
    // so they go; the peak is an intensity and stays.
    const bool axisChanged = !m_xLabel.isEmpty() && m_xLabel != xLabel;
    m_xLabel = xLabel;
    m_yLabel = yLabel;
    if (axisChanged) {
        for (int i = 0; i < lf::kMaxComponents; ++i) {
            Row &row = m_rows[i];
            row.lo = row.hi = lf::kUnset;
            showRange(i);
            row.center->clear();
            row.fwhm->clear();
            row.fixCenter->setChecked(false);
            row.fixFwhm->setChecked(false);
        }
    }
    // The boxes take values in the axis the profile shows.
    const QString xu = unitOf(xLabel);
    const QString yu = unitOf(yLabel);
    for (Row &row : m_rows) {
        row.center->setToolTip(withUnit(u"Line centre"_s, xu));
        row.fwhm->setToolTip(withUnit(u"Full width at half maximum"_s, xu));
        row.amplitude->setToolTip(withUnit(u"Height of the line above the baseline"_s, yu));
    }
}

void LineFitSettings::setAvailable(bool available, const QString &reason)
{
    m_available = available;
    m_fit->setToolTip(available ? QString() : reason);
    refreshButtons();
}

void LineFitSettings::setBusy(bool busy)
{
    m_busy = busy;
    m_fit->setText(busy ? u"Fitting…"_s : u"Fit lines"_s);
    refreshButtons();
}

void LineFitSettings::setHasFit(bool hasFit)
{
    m_hasFit = hasFit;
    refreshButtons();
}

void LineFitSettings::refreshButtons()
{
    m_fit->setEnabled(m_available && !m_busy);
    m_clear->setEnabled(m_hasFit);
    m_save->setEnabled(m_hasFit && m_table->rowCount() > 0);
    for (int i = 0; i < lf::kMaxComponents; ++i) {
        Row &row = m_rows[i];
        // A fixed value is only a value when something is typed in it.
        const auto mark = [](QLineEdit *e, QCheckBox *f) {
            const bool bad = f->isChecked() && e->text().trimmed().isEmpty();
            e->setStyleSheet(bad ? u"border:1px solid #d9534f;"_s : QString());
        };
        mark(row.center, row.fixCenter);
        mark(row.fwhm, row.fixFwhm);
        mark(row.amplitude, row.fixAmplitude);
    }
}

void LineFitSettings::refreshRows()
{
    for (int i = 0; i < lf::kMaxComponents; ++i)
        m_rows[i].frame->setVisible(i < m_count->value());
    // A line that is no longer shown cannot keep the drag.
    if (m_picking >= m_count->value())
        emit pickRequested(m_picking, false);
}

void LineFitSettings::setRange(int index, double lo, double hi)
{
    if (index < 0 || index >= lf::kMaxComponents)
        return;
    m_rows[index].lo = std::min(lo, hi);
    m_rows[index].hi = std::max(lo, hi);
    showRange(index);
}

void LineFitSettings::showRange(int index)
{
    Row &row = m_rows[index];
    const bool has = std::isfinite(row.lo) && std::isfinite(row.hi);
    row.range->setVisible(has);
    if (has)
        row.range->setText(u"Range %1 to %2 %3"_s.arg(row.lo, 0, 'g', 8)
                                   .arg(row.hi, 0, 'g', 8)
                                   .arg(unitOf(m_xLabel)));
}

void LineFitSettings::setPicking(int index)
{
    m_picking = index;
    for (int i = 0; i < lf::kMaxComponents; ++i) {
        const QSignalBlocker blocker(m_rows[i].pick);
        m_rows[i].pick->setChecked(i == index);
        m_rows[i].pick->setText(i == index ? u"Drag on the profile…"_s : u"Drag range"_s);
    }
}

bool LineFitSettings::hasResult() const
{
    return m_table && m_table->rowCount() > 0;
}

void LineFitSettings::clearResult()
{
    m_table->setRowCount(0);
    m_table->setVisible(false);
    m_summary->clear();
    m_warning->setVisible(false);
    refreshButtons();
}

void LineFitSettings::setResult(const lf::MultiFitResult &r)
{
    if (!r.valid) {
        clearResult();
        m_summary->setText(r.error);
        return;
    }
    const QString xu = unitOf(m_xLabel);
    const QString yu = unitOf(m_yLabel);
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels({ u"#"_s, u"Shape"_s, withUnit(u"Centre"_s, xu),
                                         withUnit(u"FWHM"_s, xu), withUnit(u"Peak"_s, yu),
                                         withUnit(u"Flux"_s, yu.isEmpty() || xu.isEmpty()
                                                                     ? QString()
                                                                     : u"%1 %2"_s.arg(yu, xu)) });
    m_table->setRowCount(r.components.size());
    const auto cell = [&](int row, int col, const QString &text) {
        auto *item = new QTableWidgetItem(text);
        item->setFlags(Qt::ItemIsEnabled);
        m_table->setItem(row, col, item);
    };
    for (int i = 0; i < r.components.size(); ++i) {
        const lf::ComponentResult &c = r.components.at(i);
        cell(i, 0, QString::number(i + 1));
        cell(i, 1, c.type == u"lorentzian"_s ? u"Lorentz."_s : u"Gauss."_s);
        cell(i, 2, lf::valueWithError(c.center, c.centerErr, c.fixedCenter));
        cell(i, 3, lf::valueWithError(c.fwhm, c.fwhmErr, c.fixedFwhm));
        cell(i, 4, lf::valueWithError(c.peak, c.peakErr, c.fixedAmplitude));
        cell(i, 5, lf::valueWithError(c.integratedFlux, c.integratedFluxErr, false));
    }
    m_table->setVisible(true);
    m_table->resizeColumnsToContents();
    m_table->setMinimumHeight(m_table->horizontalHeader()->height()
                              + r.components.size() * m_table->verticalHeader()->defaultSectionSize()
                              + 4);
    m_summary->setText(lf::fitSummary(r));
    m_warning->setText(r.warning);
    m_warning->setVisible(!r.warning.trimmed().isEmpty());
    refreshButtons();
}
