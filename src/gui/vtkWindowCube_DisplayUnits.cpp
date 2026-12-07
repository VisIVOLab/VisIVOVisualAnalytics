// vtkWindowCube_DisplayUnits.cpp
// The brightness unit a radio cube is shown in (issue #582): Jy, mJy or uJy
// for a Jy-family BUNIT (per beam kept), K or mK for kelvin. One factor over
// the data on disk, which is never touched: it rides on the dataset's display
// value scale (BackendClient::setDisplayValueScale), the one a simulation's
// physical units use, so the slices, the 3-D cube, the statistics, the spectra,
// the cursor readout and the region sums all arrive in the unit shown. The
// moments and the PV diagram are asked for it (BackendSpectralChoice), and an
// exported FITS carries the BUNIT it is in. What a unit can be shown in is the
// backend's to say (astropy, POST /v1/units/brightness). The spectral unit is
// in vtkWindowCube_Wcs.cpp, with the rest of Spectral Axis.

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "ContourSettingsPanel.h"
#include "InspectorPanel.h"
#include "MomentMapController.h"
#include "ProfileWidget.h"
#include "PvDiagramWidget.h"
#include "RemoteLevels.h"
#include "SpectralUnitConvert.h"
#include "app/BackendClient.h"

#include <QActionGroup>
#include <QComboBox>
#include <QFutureWatcher>
#include <QMenu>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QtConcurrent>

#include <vtkLookupTable.h>

#include <cmath>

using namespace Qt::StringLiterals;

namespace vc = visivo::contours;

void vtkWindowCube::addBrightnessDisplaySection(QVBoxLayout *rootLay)
{
    // A simulation volume has its own UNITS section (Physical, Units, Time).
    if (!rootLay || m_simulationVolume)
        return;
    // The unit a cube is shown in is display, so it sits in the left dock with
    // the other display controls, one row like Physical/Units/Time are.
    QWidget *dockRoot = rootLay->parentWidget();
    m_brightnessSection = new visivo::dock::CollapsibleSection(u"UNITS"_s, true, false, dockRoot);
    rootLay->addWidget(m_brightnessSection);
    m_brightnessCombo = new QComboBox();
    m_brightnessCombo->setToolTip(
            u"Show the brightness in another unit. Only a scaling of what is displayed: "
            u"the file is never changed, and an exported FITS carries the unit shown."_s);
    m_brightnessSection->contentLayout()->addWidget(
            visivo::dock::makeKeyValueRow(u"Show as"_s, m_brightnessCombo.data(), dockRoot));
    // Nothing to choose until the backend has said what the unit can be shown in.
    m_brightnessSection->setVisible(false);
    QObject::connect(m_brightnessCombo, &QComboBox::activated, this, [this](int index) {
        if (m_brightnessCombo)
            this->setBrightnessDisplayUnit(m_brightnessCombo->itemData(index).toString());
    });
    // The same choice in View > Units (regroupViewMenu() puts the submenu in place).
    if (!m_menuUnits) {
        m_menuUnits = new QMenu(u"Units"_s, this);
        m_menuUnits->setToolTipsVisible(true);
        m_menuUnits->menuAction()->setVisible(false);
    }
}

QString vtkWindowCube::brightnessDisplayUnit() const
{
    // The BUNIT spelling, for the backend and for what it exports: ASCII, the
    // micro sign written u. Empty for the file's own unit.
    if (m_brightnessScale == 1.0)
        return QString();
    const auto *option = m_brightnessOffers.find(m_brightnessChoice);
    return option ? option->fits : QString();
}

void vtkWindowCube::requestBrightnessOffers()
{
    if (m_simulationVolume || this->remoteDatasetId.isEmpty())
        return;
    if (m_codeBunit.trimmed().isEmpty()) {
        // A typed unit was cleared: nothing to convert from. The "Show as" combo
        // and the Units menu go back to none instead of keeping the old offers.
        m_brightnessOffers = visivo::units::BrightnessOffers();
        m_brightnessChoice.clear();
        this->rebuildBrightnessControls();
        return;
    }
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString session = this->remoteSessionId;
    const QString bunit = m_codeBunit;
    auto *watcher = new QFutureWatcher<visivo::units::BrightnessOffers>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, bunit]() {
        watcher->deleteLater();
        // The unit may have changed while the answer was on its way.
        if (bunit != m_codeBunit)
            return;
        m_brightnessOffers = watcher->result();
        this->rebuildBrightnessControls();
    });
    watcher->setFuture(QtConcurrent::run([=]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        return client.brightnessUnits(bunit);
    }));
}

void vtkWindowCube::rebuildBrightnessControls()
{
    const bool offered = m_brightnessOffers.offered();
    if (m_brightnessCombo) {
        const QSignalBlocker block(m_brightnessCombo);
        m_brightnessCombo->clear();
        for (const auto &option : m_brightnessOffers.options)
            m_brightnessCombo->addItem(option.unit, option.unit);
        const int at = m_brightnessCombo->findData(m_brightnessChoice);
        m_brightnessCombo->setCurrentIndex(at >= 0 ? at : 0);
        m_brightnessCombo->setVisible(offered);
        if (m_brightnessSection)
            m_brightnessSection->setVisible(offered);
    }
    if (!m_menuUnits || m_simulationVolume)
        return;
    m_menuUnits->clear();
    m_menuUnits->menuAction()->setVisible(offered);
    auto *group = new QActionGroup(m_menuUnits);
    for (const auto &option : m_brightnessOffers.options) {
        QAction *a = m_menuUnits->addAction(option.unit);
        a->setCheckable(true);
        a->setChecked(option.unit == (m_brightnessChoice.isEmpty() ? m_brightnessOffers.fileUnit
                                                                    : m_brightnessChoice));
        a->setData(option.unit);
        group->addAction(a);
    }
    QObject::connect(group, &QActionGroup::triggered, this,
                     [this](QAction *a) { this->setBrightnessDisplayUnit(a->data().toString()); });
}

void vtkWindowCube::setBrightnessDisplayUnit(const QString &unit)
{
    const auto *option = m_brightnessOffers.find(unit);
    if (!option || this->remoteDatasetId.isEmpty())
        return;
    const double oldScale = m_brightnessScale;
    m_brightnessChoice = (option->scale == 1.0) ? QString() : option->unit;
    m_brightnessScale = option->scale;
    // Every data route now answers in the unit asked for (the factor is the
    // file's value times this, whatever was shown before).
    BackendClient::setDisplayValueScale(this->remoteDatasetId, m_brightnessScale);
    this->setIntensityUnit(m_codeBunit, m_intensityUnitNote);
    this->rebuildBrightnessControls();
    this->reloadForBrightnessUnit(m_brightnessScale / oldScale);
    this->statusBar()->showMessage(
            u"Brightness shown in %1. Only the display is scaled; the file is unchanged."_s.arg(
                    option->unit),
            6000);
}

void vtkWindowCube::rescaleProbeSpectrum(double factor)
{
    // A reply still on its way was read in the old unit: it is for no pixel now.
    m_probeFetch.reset();
    for (double &v : m_lastProbeValues)
        v *= factor;
    if (m_spectrumLiveId.isEmpty() || !m_products1d.contains(m_spectrumLiveId))
        return;
    Spectrum1D &s = m_products1d[m_spectrumLiveId];
    for (double &v : s.values)
        v *= factor;
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Product && m_slots[i].view.productId == m_spectrumLiveId
            && m_paneSpectra[i])
            m_paneSpectra[i]->updateSpectrumPlot(s.key, s.values, u"Spectrum (live)"_s,
                                                 /*live=*/true);
}

void vtkWindowCube::reloadForBrightnessUnit(double factor)
{
    if (!(factor > 0.0) || !std::isfinite(factor))
        return;
    // What the user fixed is in the unit it was typed in: it keeps its physical
    // value. The slice's colour range (when locked to one scale for every
    // channel), the contours and the 3-D cube's bounds and threshold.
    if (this->lutSlice && m_sliceRangeLocked && m_sliceBackdropProductId.isEmpty()) {
        const double *r = this->lutSlice->GetTableRange();
        LutScale::setRange(this->lutSlice, m_sliceScaleMode, r[0] * factor, r[1] * factor);
    }
    if (m_contourLayer && m_contourPanel) {
        const vc::Settings s = vc::rescaled(m_contourPanel->settings(), factor);
        m_contourPanel->setSettings(s);
        this->applyContourPixelScale();
        m_contourPanel->setProblem(m_contourLayer->setSettings(s));
    }
    // The noise estimate, the mask thresholds the moments were made with (their
    // export recomputes them in the unit now shown) and the isosurface levels.
    m_noiseSigma *= factor;
    m_lassoLevels = {};   // σ scales the lasso's cost
    if (this->momentController)
        this->momentController->rescaleThreshold(factor);
    for (auto it = m_products2d.begin(); it != m_products2d.end(); ++it)
        if (it->maskEnabled && !it->thresholdAuto)
            it->thresholdValue *= factor;
    for (auto &level : m_isoLevels)
        level.value *= factor;
    this->currentCubeVisibleRange = { this->currentCubeVisibleRange[0] * factor,
                                      this->currentCubeVisibleRange[1] * factor };
    this->lowerBound = static_cast<float>(this->lowerBound * factor);
    this->upperBound = static_cast<float>(this->upperBound * factor);
    // A view drawn on the backend works in the file's own units: it is not rescaled.
    const bool onBackend = this->m_effectiveRenderMode == RenderMode::Remote
            || this->m_remoteSwitchInProgress;
    if (!onBackend && this->lutVolume) {
        const double *table = this->lutVolume->GetTableRange();
        if (table[1] > table[0])
            LutScale::setRange(this->lutVolume, m_volumeScaleMode, table[0] * factor,
                               table[1] * factor);
        const bool hasThreshold = !ui->lineThreshold->text().isEmpty();
        if (hasThreshold) {
            const QSignalBlocker blockLine(ui->lineThreshold);
            ui->lineThreshold->setText(visivo::thresholdText(
                    static_cast<float>(ui->lineThreshold->text().toDouble() * factor)));
        }
    }
    this->refreshVolumeColorbar();

    // The last probed curve and the live spectrum hold values in the old unit while
    // setIntensityUnit() has already relabelled them: they follow the factor, or
    // "Pin Spectrum" would save the old numbers under the new unit.
    this->rescaleProbeSpectrum(factor);

    // Then the data again, in the new unit: the planes seen so far were read in
    // the old one, and so were the exact probe value, the cube's statistics and
    // the 3-D cube's preview.
    this->remoteSliceCache.clear();
    this->hideSliceDetail();
    m_probeExact.reset();
    m_probeExactPending.reset();
    this->requestRemoteSlice(this->clampRemoteSliceIndex(ui->spinSlice->value() - 1));
    ++this->currentRemoteHighResRequestId;
    this->usingHighResCube = false;
    this->m_deferredPreview.reset();
    this->setCubeOpenActionsEnabled(false);
    this->startRemotePreviewLoad();
    this->m_cubeStatsRequested = false;
    this->m_fullCubeStats = BackendCubeStatsResult{};
    this->fetchCubeStatsAsync();
    // The live region spectrum is not a record: drawn again in the new unit.
    if (!m_regionLiveId.isEmpty())
        this->runLiveRegionSpectrum(/*allowFullRes=*/true, /*force=*/true);
}

void vtkWindowCube::convertPvRangeForUnit(const QString &oldUnit, const QString &newUnit)
{
    if (oldUnit == newUnit)
        return;
    // Typed limits are values of the axis (channel numbers are not): 5-20 km/s is
    // 5000-20000 m/s, and a velocity limit is no frequency limit, so across
    // quantities the limits are dropped rather than read in the wrong unit.
    const bool hadFrom = m_pvRangeByValue && std::isfinite(m_pvRangeFrom);
    const bool hadTo = m_pvRangeByValue && std::isfinite(m_pvRangeTo);
    if (hadFrom || hadTo) {
        double from = m_pvRangeFrom;
        double to = m_pvRangeTo;
        const bool ok = !oldUnit.isEmpty()
                && (!hadFrom || spectral::convertSpectralValue(m_pvRangeFrom, oldUnit, newUnit, from))
                && (!hadTo || spectral::convertSpectralValue(m_pvRangeTo, oldUnit, newUnit, to));
        const double none = std::numeric_limits<double>::quiet_NaN();
        m_pvRangeFrom = ok ? from : none;
        m_pvRangeTo = ok ? to : none;
    }
    if (this->pvDiagramWidget)
        this->pvDiagramWidget->setRangeControls({ m_pvRangeByValue, m_pvRangeFrom, m_pvRangeTo },
                                                newUnit);
    // Whatever the limits were, the diagram's axis is in the unit now shown: it is
    // cut again over the same part of the band.
    this->schedulePvLiveUpdate(0);
}
