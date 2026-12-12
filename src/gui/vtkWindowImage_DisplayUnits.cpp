// vtkWindowImage_DisplayUnits.cpp
// The brightness unit a radio image is shown in (issue #582): the same choice as
// the cube window's, BrightnessUnitControl, over the same display value scale
// (BackendClient::setDisplayValueScale). The image routes answer in the file's
// unit and BackendClient applies the scale to the pixels, their range, a region's
// statistics, a profile and a noise, so every number on screen arrives in the unit
// shown; what this window does with a new unit is here: what the user fixed keeps
// its physical value (colour range, contours) and the image is read again.

#include "vtkWindowImage.h"

#include "BrightnessUnitControl.h"
#include "LutColourBar.h"
#include "ContourSettingsPanel.h"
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
    // A layer that is not the base is not rescaled by a brightness-unit choice (only the base
    // image is reloaded in it): its values are in the unit of its own file, and a derived layer
    // that has no file in the base file's.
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

QString vtkWindowImage::layerValueUnit(int layerRow)
{
    // The base image is shown in the chosen brightness unit; any other layer in the unit its
    // values really have, so a bar or a plot never pairs another layer's numbers with the base
    // image's display unit.
    const bool base = !this->layers || layerRow < 0 || layerRow == this->layers->getMasterIndex();
    return visivo::stokes::roleValueTitle(m_stokesRoles.value(layerRow, StokesRole::None),
                                          base ? this->shownBunit() : this->layerFileUnit(layerRow));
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
    // An open profile is plotted in the unit shown: its value axis says so.
    if (this->profileWidget && !this->shownBunit().isEmpty())
        this->profileWidget->setValueAxisLabel(this->shownBunit());
    this->refreshUnitAndBeamRows();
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
