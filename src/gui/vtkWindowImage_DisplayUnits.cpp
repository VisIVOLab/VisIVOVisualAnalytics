// vtkWindowImage_DisplayUnits.cpp
// The brightness unit a radio image is shown in (issue #582): the same choice as
// the cube window's, BrightnessUnitControl, over the same display value scale
// (BackendClient::setDisplayValueScale). The image routes answer in the file's
// unit and BackendClient applies the scale to the pixels, their range, a region's
// statistics, a profile and a noise, so every number on screen arrives in the unit
// shown; what this window does with a new unit is here: what the user fixed keeps
// its physical value (colour range, contours) and the image is read again.
//
// Every layer has its own choice (issue #882). The control follows the selected layer
// (syncBrightnessRow). The base image is read again in its unit, as above; another layer
// is already in the window, so its pixels, colour range and contours are multiplied in
// place (onLayerUnitChosen) and the layer remembers the unit (ImageLayer::valueUnit),
// so the choice follows the layer when it moves.

#include "vtkWindowImage.h"

#include "BrightnessUnitControl.h"
#include "LutColourBar.h"
#include "ContourSettingsPanel.h"
#include "ImageFitController.h"
#include "ImageFitWidgets.h"
#include "ImageLayerContext.h"
#include "ImageLayerController.h"
#include "LayerListModel.h"
#include "ProfileWidget.h"
#include "StokesUnits.h"
#include "app/BackendClient.h"
#include "ui_vtkWindowImage.h"

#include <QFuture>
#include <QMenu>
#include <QStatusBar>

#include <vtkLookupTable.h>

#include <cmath>

using namespace Qt::StringLiterals;

namespace vc = visivo::contours;

BrightnessUnitControl *vtkWindowImage::brightnessControl()
{
    if (!m_brightness) {
        m_brightness = new BrightnessUnitControl(this);
        m_brightness->setDataset(this->remoteBackendUrl, this->remoteBackendToken,
                                 this->remoteSessionId, this->remoteDatasetId, this->filepath);
        QObject::connect(m_brightness, &BrightnessUnitControl::unitChanged, this,
                         [this](double factor, const QString &unit) {
                             this->refreshShownUnit();
                             this->reloadForBrightnessUnit(factor);
                             this->statusBar()->showMessage(
                                     u"Brightness shown in %1. Only the display is scaled; the "
                                     u"file is unchanged."_s.arg(unit),
                                     6000);
                         });
        QObject::connect(m_brightness, &BrightnessUnitControl::layerUnitChosen, this,
                         &vtkWindowImage::onLayerUnitChosen);
    }
    return m_brightness;
}

void vtkWindowImage::addBrightnessDisplaySection(QVBoxLayout *rootLay)
{
    if (!rootLay)
        return;
    this->brightnessControl()->addSection(rootLay);
    // The same choice in View > Units.
    if (!m_menuUnits) {
        m_menuUnits = new QMenu(u"Units"_s, this);
        m_menuUnits->setToolTipsVisible(true);
        ui->menuView->addMenu(m_menuUnits);
    }
    m_brightness->setMenu(m_menuUnits);
    // The unit may have been given before the dock was built.
    m_brightness->setFileUnit(this->remoteDatasetBunit);
}

QString vtkWindowImage::shownBunit() const
{
    return m_brightness ? m_brightness->shownUnit(this->remoteDatasetBunit)
                        : this->remoteDatasetBunit;
}

QString vtkWindowImage::layerFileUnit(int layerRow)
{
    // The unit of a layer's own file, whatever it is shown in. A derived layer that has no file
    // is in the base file's.
    const QString path = this->layers && layerRow >= 0 && layerRow != this->layers->getMasterIndex()
            ? this->layers->layerFilepath(layerRow) : QString();
    if (path.isEmpty() || path == this->filepath)
        return this->remoteDatasetBunit;
    const auto cached = this->m_layerBunit.constFind(path);
    if (cached != this->m_layerBunit.constEnd())
        return cached.value();
    const QString bunit = visivo::layerctx::headerKeyword(this->layerCardsForPath(path), u"BUNIT"_s);
    this->m_layerBunit.insert(path, bunit);
    return bunit;
}

QString vtkWindowImage::layerShownUnit(int layerRow)
{
    // The base image follows the choice of the dataset; another layer has its own.
    if (!this->layers || layerRow < 0 || layerRow == this->layers->getMasterIndex())
        return this->shownBunit();
    return visivo::units::layerShownUnit(
            QString::fromStdString(this->layers->valueUnit(layerRow).unit),
            this->layerFileUnit(layerRow));
}

QString vtkWindowImage::layerValueUnit(int layerRow)
{
    // Each layer is named in the unit its values are held in, so a bar or a plot never pairs
    // one layer's numbers with another's unit.
    return visivo::stokes::roleValueTitle(m_stokesRoles.value(layerRow, StokesRole::None),
                                          this->layerShownUnit(layerRow));
}

void vtkWindowImage::syncBrightnessRow()
{
    if (!m_brightness || !this->layers)
        return;
    // The row acts on the selected layer: the base image through the dataset, any other layer
    // through its own unit.
    const int row = this->currentLayerIndex();
    if (row < 0 || row == this->layers->getMasterIndex()) {
        m_brightness->showBase();
        return;
    }
    const QString fileUnit = this->layerFileUnit(row);
    if (!visivo::units::layerConvertible(false, this->layers->layerFilepath(row), fileUnit)) {
        m_brightness->showLayer(QString(), QString());   // a map computed here: nothing to offer
        return;
    }
    m_brightness->showLayer(fileUnit, QString::fromStdString(this->layers->valueUnit(row).unit));
}

void vtkWindowImage::onLayerUnitChosen(const QString &unit, const QString &fits, double scale)
{
    const int row = this->currentLayerIndex();
    if (!this->layers || row < 0 || row == this->layers->getMasterIndex())
        return;
    const double factor = visivo::units::rescaleFactor(this->layers->valueUnit(row).scale, scale);
    // The pixels, the range of the data and the colour range, from the file's values; the
    // layer keeps the unit, so a reorder cannot separate them.
    if (!this->layers->rescaleValues(row, { unit.toStdString(), fits.toStdString(), scale })) {
        // Refused (a value would overflow, or the layer is not float): nothing changed, and the
        // row goes back to what the layer is in.
        this->syncBrightnessRow();
        this->statusBar()->showMessage(
                u"This layer cannot be shown in %1: its values do not fit."_s.arg(
                        unit.isEmpty() ? this->layerFileUnit(row) : unit),
                7000);
        return;
    }
    // What the user fixed is in the unit it was typed in: it keeps its physical value.
    if (row < static_cast<int>(this->savedLinearDisplayRanges.size())) {
        for (double &v : this->savedLinearDisplayRanges[static_cast<std::size_t>(row)])
            v *= factor;
    }
    // ...and so do the contours drawn from the layer.
    vtkImageSlice *actor = this->layers->getLayerActor(row);
    for (auto &set : m_externalContourLayers) {
        if (!set.fromLayer || set.source.GetPointer() != actor || !set.layer)
            continue;
        const vc::Settings s = vc::rescaled(set.layer->settings(), factor);
        const QString problem = set.layer->setSettings(s);
        if (m_contourPanel && this->editedContourLayer() == set.layer.get()) {
            m_contourPanel->setSettings(s);
            m_contourPanel->setProblem(problem);
        }
    }
    this->dropBlendCache();   // a blend holds the old values
    if (m_polVecsVisible)
        this->rebuildPolarizationVectors();   // drawn from Q and U in their units
    this->refreshShownUnit();
    this->updateLUTCustomizer();
    this->syncHistogramPanel(/*resample=*/true);
    this->statusBar()->showMessage(
            u"%1 shown in %2. Only the display is scaled; the file is unchanged."_s.arg(
                    this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString(),
                    this->layerShownUnit(row)),
            6000);
    this->vtkRender();
}

void vtkWindowImage::refreshColourBarTitle()
{
    if (!this->colourBar)
        return;
    // The bar shows the active layer's table: its title is that layer's unit, not the
    // base's (P/I has none), whichever layer is on it.
    const int row = this->layerController ? this->layerController->activeLayer()
                                          : this->layers ? this->layers->getMasterIndex() : -1;
    this->colourBar->setTitle(this->layerValueUnit(row));
}

QString vtkWindowImage::brightnessDisplayUnit() const
{
    return m_brightness ? m_brightness->fitsUnit() : QString();
}

void vtkWindowImage::refreshShownUnit()
{
    this->refreshColourBarTitle();
    this->refreshHiMassGate();   // an HI mass needs the unit shown to be an HI flux (#863)
    if (this->panelsActive())
        this->updatePanelBars();   // each panel's bar carries the unit too
    // The blend's channel bars carry each layer's unit as their note; they rebuild only when
    // the blend set changes, so a unit change has to ask for them (#948).
    if (this->m_blendOn)
        this->syncRgbBars();
    // An open profile is plotted in the unit shown: its value axis says so.
    if (this->profileWidget && !this->shownBunit().isEmpty())
        this->profileWidget->setValueAxisLabel(this->shownBunit());
    this->refreshUnitAndBeamRows();
    this->refreshValueUnits();
}

void vtkWindowImage::reloadForBrightnessUnit(double factor)
{
    if (!(factor > 0.0) || !std::isfinite(factor) || !this->layers)
        return;
    // What the user fixed is in the unit it was typed in: it keeps its physical
    // value. The colour range of the image (before the first data there is none)...
    const int master = this->layers->getMasterIndex();
    if (auto *lut = this->layers->getLookupTable(master);
        lut && this->displayStateInitialized) {
        const double *r = lut->GetTableRange();
        if (r[1] > r[0]) {
            LutScale::setRange(lut, this->layers->scaleMode(master), r[0] * factor, r[1] * factor);
            lut->Build();
        }
    }
    if (master >= 0 && master < static_cast<int>(this->savedLinearDisplayRanges.size())) {
        for (double &v : this->savedLinearDisplayRanges[static_cast<std::size_t>(master)])
            v *= factor;
    }
    // ...and the contours of the image (another file's contours are in that file's unit).
    if (m_contourLayer) {
        const vc::Settings s = vc::rescaled(m_contourLayer->settings(), factor);
        const QString problem = m_contourLayer->setSettings(s);
        if (m_contourPanel && this->editedContourLayer() == m_contourLayer.get()) {
            m_contourPanel->setSettings(s);
            m_contourPanel->setProblem(problem);
        }
    }
    // ...and the peaks and background typed into the Gaussian fit.
    if (m_imageFit && m_imageFit->settings())
        m_imageFit->settings()->rescaleBrightness(factor);
    // The markers take the scaled colour range; the pixels are counted again when the
    // reloaded image arrives (applyRemoteMasterLayer).
    this->syncHistogramPanel(/*resample=*/false);
    this->reloadBaseImage();
}

void vtkWindowImage::reloadBaseImage()
{
    // What was on its way was read in the old unit: stale replies are dropped by
    // their generation, and the full-resolution load that may be running is let go
    // so the new preview can start its own.
    ++this->m_lodGeneration;
    this->m_lodApplied = { -1, -1, -1, -1, -1 };
    this->m_viewportLodEnabled = false;   // back on with the full-resolution image
    this->remoteFullImageWatcher.setFuture(QFuture<ImageLayerLoadResult>());
    m_remoteFullInFlight = false;   // let go: no result is coming for it
    this->transitioningToFull = false;
    this->suspendLutEditorUpdates = false;
    // A region measurement on its way asked the source and the background one after the
    // other, each in the unit in force when it was asked: after a switch they could differ
    // and the flux would subtract mixed units. Its reply is dropped (the user measures again).
    ++this->m_regionDialogGeneration;
    if (this->m_regionStatsPending) {
        this->m_regionStatsPending = false;
        this->updateRegionReadout();
    }
    // The view stays where it is: only the values change. Before the first image was
    // drawn there is no view to keep, and the camera is set for the one that arrives.
    m_reloadKeepsView = this->displayStateInitialized;
    this->showPersistentStatusMessage(u"Reading the image in the new unit..."_s);
    this->startRemotePreviewLoad();
}
