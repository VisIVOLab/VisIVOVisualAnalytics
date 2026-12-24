#include "vtkWindowImage.h"

#include "ui_vtkWindowImage.h"
#include "ImageLayerController.h"
#include "LUTCustomizerDialog.h"
#include "LUTCustomizerWidget.h"
#include "LayerListModel.h"
#include "LutPanelDock.h"

#include <QAction>
#include <QMenu>
#include <QToolButton>

using namespace Qt::StringLiterals;

// ── The colour map editor as a panel under the image ─────────────────────────
// The editor is LUTCustomizerWidget, the same one the floating dialog hosts
// (showLUTCustomizer in vtkWindowImage_Setup.cpp). LutPanelDock is the dock
// around it; here it is bound to the selected layer, and rebound when the
// selection changes (updateLUTCustomizer calls bindLutPanel).

void vtkWindowImage::setupLutPanel()
{
    if (this->m_lutPanel)
        return;
    this->m_lutPanel = new LutPanelDock(this);
    this->addDockWidget(Qt::BottomDockWidgetArea, this->m_lutPanel);

    QObject::connect(this->m_lutPanel->editor(), &LUTCustomizerWidget::lutUpdated, this,
                     [this]() {
                         if (this->m_lutPanel)
                             this->applyLutEditorEdit(this->m_lutPanel->editor());
                     });
    QObject::connect(this->m_lutPanel, &LutPanelDock::shownChanged, this, [this](bool shown) {
        if (!shown)
            return;
        // One editor at a time: the panel takes over from an open window.
        if (this->lutCustomizer)
            this->lutCustomizer->close();
        this->bindLutPanel();
    });
    QObject::connect(this->m_lutPanel, &LutPanelDock::popOutRequested, this,
                     [this]() { this->showLUTCustomizer(); });

    // View menu, right after the Inspector toggle it sits beside; and the
    // toolbar button.
    if (ui->menuView) {
        const QList<QAction *> actions = ui->menuView->actions();
        const int at = actions.indexOf(this->actionShowControlsSidebar);
        QAction *before = (at >= 0 && at + 1 < actions.size()) ? actions.at(at + 1) : nullptr;
        ui->menuView->insertAction(before, this->m_lutPanel->toggleAction());
    }
    this->m_lutPanel->attachToolButton(this->findChild<QToolButton *>(u"colourMapToggle"_s));
    // The panel starts hidden whatever it was at the last close; Edit opens it.
}

void vtkWindowImage::bindLutPanel()
{
    if (!this->m_lutPanel || !this->m_lutPanel->panelShown() || !this->layers
        || this->suspendLutEditorUpdates) {
        return;
    }
    const int index = this->currentLayerIndex();
    if (index < 0 || index >= this->layers->rowCount())
        return;
    this->refreshLutPanelTitle();
    this->m_lutPanel->editor()->init(this->layers->getImageData(index),
                                     this->layers->getLookupTable(index),
                                     this->layers->scaleMode(index),
                                     this->layers->scaleGamma(index));
    this->refreshValueUnits();
}

void vtkWindowImage::refreshValueUnits()
{
    const int index = this->currentLayerIndex();
    if (!this->layers || index < 0 || index >= this->layers->rowCount())
        return;
    const QString unit = this->layerValueUnit(index);
    if (this->m_lutPanel)
        this->m_lutPanel->editor()->setValueUnit(unit);
    if (this->lutCustomizer)
        this->lutCustomizer->editor()->setValueUnit(unit);
}

void vtkWindowImage::refreshLutPanelTitle()
{
    if (!this->m_lutPanel || !this->layers)
        return;
    const int index = this->currentLayerIndex();
    if (index < 0 || index >= this->layers->rowCount())
        return;
    // Which layer the panel edits is the thing to read at a glance.
    const QString name = this->layers->data(this->layers->index(index, 0), Qt::DisplayRole).toString();
    this->m_lutPanel->setWindowTitle(name.isEmpty() ? u"Colour map"_s
                                                    : u"Colour map: %1"_s.arg(name));
}

void vtkWindowImage::applyLutEditorEdit(LUTCustomizerWidget *editor)
{
    // Persist the chosen stretch on the active layer so it survives reloads /
    // colormap swaps.
    const int idx = this->currentLayerIndex();
    if (this->layers && idx >= 0 && editor) {
        this->layers->setScaleMode(idx, editor->scaleMode(), editor->scaleGamma());
    }
    this->markDisplayStateAdjusted("lut editor");
    this->showCurrentLayerSettings();
    this->syncHistogramPanel(/*resample=*/false);   // an open histogram's markers follow
}
