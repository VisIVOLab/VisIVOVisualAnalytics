// DatasetUnitControl.cpp — see DatasetUnitControl.h.

#include "DatasetUnitControl.h"

#include "app/BackendClient.h"
#include "ElideOnResize.h"
#include "app/DatasetBeam.h"

#include <QFutureWatcher>
#include <algorithm>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

using namespace Qt::Literals::StringLiterals;

DatasetUnitControl::DatasetUnitControl(QWidget *parent)
    : QWidget(parent)
{
    // The unit on a line of its own, Set unit… / Edit… and Clear under it: beside
    // the buttons a narrow Inspector cut the unit ("Jy/bea…") and the buttons.
    auto *column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(2);
    m_label = new QLabel(u"-"_s, this);
    m_label->setMinimumWidth(1);
    m_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    column->addWidget(m_label);
    setProperty("inspectorFillRow", true);
    m_buttons = new QWidget(this);
    auto *layout = new QHBoxLayout(m_buttons);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    layout->addStretch(1);
    column->addWidget(m_buttons);
    m_setButton = new QToolButton(m_buttons);
    m_setButton->setText(u"Set unit…"_s);
    m_setButton->setToolTip(
            u"The header has no BUNIT. State the unit of the values (K, Jy/beam…): moments, "
            u"spectra, exports and colour bars use it. Nothing is converted; it is kept with "
            u"the file, not written into it."_s);
    connect(m_setButton, &QToolButton::clicked, this, &DatasetUnitControl::askForUnit);
    layout->addWidget(m_setButton);
    m_clearButton = new QToolButton(m_buttons);
    m_clearButton->setText(u"Clear"_s);
    m_clearButton->setToolTip(u"Forget the typed unit."_s);
    connect(m_clearButton, &QToolButton::clicked, this, [this]() { send(QString(), true); });
    layout->addWidget(m_clearButton);
    refresh();
}

void DatasetUnitControl::setDataset(const QString &backendUrl, const QString &token,
                                    const QString &datasetId)
{
    m_backendUrl = backendUrl;
    m_token = token;
    m_datasetId = datasetId;
    refresh();
}

void DatasetUnitControl::setUnit(const QString &unit, const QString &note, const QString &source)
{
    m_unit = unit;
    m_note = note;
    m_source = source;
    refresh();
}

void DatasetUnitControl::refresh()
{
    const bool connected = !m_backendUrl.isEmpty() && !m_datasetId.isEmpty();
    if (m_setButton) {
        m_setButton->setVisible(visivo::beam::canSetUnit(m_source));
        m_setButton->setEnabled(connected && !m_busy);
        m_setButton->setText(m_source == u"user"_s ? u"Edit…"_s : u"Set unit…"_s);
    }
    if (m_clearButton) {
        m_clearButton->setVisible(m_source == u"user"_s);
        m_clearButton->setEnabled(connected && !m_busy);
    }
    // No button to show: no empty line under the unit.
    if (m_buttons && m_setButton && m_clearButton)
        m_buttons->setVisible(m_source == u"user"_s || visivo::beam::canSetUnit(m_source));
}

void DatasetUnitControl::askForUnit()
{
    // Watched: the window can close while the dialog's own event loop runs.
    QPointer<DatasetUnitControl> self(this);
    QStringList common{ u"K"_s, u"mK"_s, u"Jy/beam"_s, u"mJy/beam"_s, u"Jy/pixel"_s, u"Jy"_s };
    // A typed unit outside the presets ("K (Tmb)") is what Edit… opens with.
    const QString current = m_source == u"user"_s ? m_unit.trimmed() : QString();
    if (!current.isEmpty() && !common.contains(current))
        common.prepend(current);
    bool accepted = false;
    const QString unit = QInputDialog::getItem(
            this, u"Set unit"_s,
            u"Unit of the values (the header has no BUNIT). Nothing is converted:"_s, common,
            current.isEmpty() ? 0 : std::max(0, int(common.indexOf(current))), true, &accepted);
    if (!self || !accepted || unit.trimmed().isEmpty())
        return;
    send(unit, false);
}

void DatasetUnitControl::send(const QString &unit, bool clear)
{
    if (m_busy || m_backendUrl.isEmpty() || m_datasetId.isEmpty())
        return;
    visivo::beam::UnitRequest request;
    request.datasetId = m_datasetId;
    request.unit = unit;
    request.clear = clear;
    m_busy = true;
    refresh();
    const QString url = m_backendUrl;
    const QString token = m_token;
    auto *watcher = new QFutureWatcher<visivo::beam::UnitResult>(this);
    QPointer<DatasetUnitControl> self(this);
    connect(watcher, &QFutureWatcher<visivo::beam::UnitResult>::finished, this,
            [self, watcher]() {
                const visivo::beam::UnitResult result = watcher->result();
                watcher->deleteLater();
                if (!self)
                    return;
                self->m_busy = false;
                if (!result.valid) {
                    self->refresh();
                    QMessageBox::warning(self, u"Unit"_s, result.error);
                    return;
                }
                self->setUnit(result.unit, result.unitNote, result.source);
                if (!result.note.isEmpty() && self->m_label)
                    self->m_label->setToolTip(result.note);
                emit self->unitChanged(result.unit, result.unitNote, result.source);
            });
    watcher->setFuture(QtConcurrent::run([url, token, request]() {
        BackendClient client(url, token);
        return client.setDatasetIntensityUnit(request);
    }));
}
