// vtkWindowCube_DisplayUnits.cpp
// The brightness unit a radio cube is shown in (issue #582): Jy, mJy or uJy
// for a Jy-family BUNIT (per beam kept), K or mK for kelvin. One factor over
// the data on disk, which is never touched: it rides on the dataset's display
// value scale (BackendClient::setDisplayValueScale), the one a simulation's
// physical units use, so the slices, the 3-D cube, the statistics, the spectra,
// the cursor readout and the region sums all arrive in the unit shown. The
// moments and the PV diagram are asked for it (BackendSpectralChoice), and an
// exported FITS carries the BUNIT it is in. What a unit can be shown in is the
// backend's to say (astropy, POST /v1/units/brightness). The choice itself, its
// controls and its memory are BrightnessUnitControl, shared with the image
// window; what a cube does with a new unit is here. The spectral unit is in
// vtkWindowCube_Wcs.cpp, with the rest of Spectral Axis.

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "BrightnessUnitControl.h"
#include "ColorMaps.h"
#include "ContourSettingsPanel.h"
#include "InspectorPanel.h"
#include "MomentMapController.h"
#include "ProfileWidget.h"
#include "PvDiagramWidget.h"
#include "RemoteLevels.h"
#include "SpectralUnitConvert.h"
#include "app/BackendClient.h"

#include <QMenu>
#include <QSignalBlocker>
#include <QStatusBar>

#include <vtkLookupTable.h>

#include <cmath>

using namespace Qt::StringLiterals;

namespace vc = visivo::contours;

BrightnessUnitControl *vtkWindowCube::brightnessControl()
{
    if (!m_brightness) {
        m_brightness = new BrightnessUnitControl(this);
        m_brightness->setDataset(this->remoteBackendUrl, this->remoteBackendToken,
                                 this->remoteSessionId, this->remoteDatasetId, this->filepath);
        QObject::connect(m_brightness, &BrightnessUnitControl::unitChanged, this,
                         [this](double factor, const QString &unit) {
                             this->setIntensityUnit(m_codeBunit, m_intensityUnitNote);
                             this->reloadForBrightnessUnit(factor);
                             this->statusBar()->showMessage(
                                     u"Brightness shown in %1. Only the display is scaled; the "
                                     u"file is unchanged."_s.arg(unit),
                                     6000);
                         });
    }
    return m_brightness;
}

void vtkWindowCube::addBrightnessDisplaySection(QVBoxLayout *rootLay)
{
    // A simulation volume has its own UNITS section (Physical, Units, Time).
    if (!rootLay || m_simulationVolume)
        return;
    this->brightnessControl()->addSection(rootLay);
    // The same choice in View > Units (regroupViewMenu() puts the submenu in place).
    if (!m_menuUnits) {
        m_menuUnits = new QMenu(u"Units"_s, this);
        m_menuUnits->setToolTipsVisible(true);
    }
    m_brightness->setMenu(m_menuUnits);
    // The unit may have been given before the dock was built.
    m_brightness->setFileUnit(m_codeBunit);
}

QString vtkWindowCube::brightnessChoice() const
{
    return m_brightness ? m_brightness->choice() : QString();
}

QString vtkWindowCube::brightnessDisplayUnit() const
{
    return m_brightness ? m_brightness->fitsUnit() : QString();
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
            m_paneSpectra[i]->updateSpectrumPlot(s.key, s.values, u"Spectrum at the probe (live)"_s,
                                                 /*live=*/true);
    this->refreshSpectrumRowCurve(m_spectrumLiveId);
}

void vtkWindowCube::rescaleRecordedSpectra(double factor)
{
    // The live probe spectrum was done by rescaleProbeSpectrum (its title already carries the new
    // unit, so it is not "recorded in the old one" here). The full-resolution curves the live
    // region spectrum caches are in the unit they were asked in.
    m_regionFullResCache.clear();
    const QString toUnit = visivo::spectrumrow::writtenUnitOfAxisTitle(this->intensityAxisLabel());
    QStringList changed;
    for (auto it = m_products1d.begin(); it != m_products1d.end(); ++it) {
        Spectrum1D &s = it.value();
        if (visivo::spectrumrow::rescaleRecorded(s.values, s.yLabel, s.unit, factor,
                                                 m_spectrumUnitFrom, toUnit))
            changed << it.key();
    }
    if (changed.isEmpty())
        return;
    // A pane that shows one of them, and the row, are loaded again from the product: curve, axis
    // titles and statistics in step.
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Product && changed.contains(m_slots[i].view.productId)
            && m_paneSpectra[i])
            this->loadSpectrumView(m_paneSpectra[i], m_slots[i].view.productId);
    for (const QString &id : std::as_const(changed))
        if (m_rowSpectra.contains(id)) {
            this->rebuildSpectrumRow();   // the units now agree: curves may share a plot again
            break;
        }
}

void vtkWindowCube::rescaleVolumeColourState(double factor)
{
    // Every number of the 3-D colour state is in the unit shown, whichever view
    // draws it: the Remote view too, whose session keeps the file's unit and is
    // spoken to through sessionValueScale(). A threshold, a range or a mask the
    // switch leaves behind would sit beside a bar in another unit; the session
    // needs nothing sent, the value it holds does not change.
    if (!(factor > 0.0) || !std::isfinite(factor) || factor == 1.0)
        return;
    this->currentCubeVisibleRange = { this->currentCubeVisibleRange[0] * factor,
                                      this->currentCubeVisibleRange[1] * factor };
    this->lowerBound = static_cast<float>(this->lowerBound * factor);
    this->upperBound = static_cast<float>(this->upperBound * factor);
    // The data's range as the session reported it (a view drawn only on the
    // backend has no other) and the default colour range (a cube with no mask
    // has one too, re-applied after the reload).
    this->m_remoteDataMin *= factor;
    this->m_remoteDataMax *= factor;
    // The thresholds MinIP and the other blend modes keep for each other.
    this->m_minipThreshold.scale(factor);
    this->m_defaultVolumeRange = { this->m_defaultVolumeRange.first * factor,
                                   this->m_defaultVolumeRange.second * factor };
    // The mask numbers of both views: the threshold and the range a blend switch
    // or the mask switch put back are not the old unit's.
    if (this->m_defaultMaskLocal)
        this->m_defaultMaskLocal = visivo::defmask::rescaled(*this->m_defaultMaskLocal, factor);
    if (this->m_defaultMaskRemote)
        this->m_defaultMaskRemote = visivo::defmask::rescaled(*this->m_defaultMaskRemote, factor);
    if (this->lutVolume) {
        const double *table = this->lutVolume->GetTableRange();
        if (table[1] > table[0]) {
            LutScale::setRange(this->lutVolume, m_volumeScaleMode, table[0] * factor,
                               table[1] * factor);
            // The colour function a Remote view sends to the session (on a
            // non-linear scale) is built from the table: its positions follow it.
            if (this->volumeColorTransferFunction)
                ColorMaps::SetColorTransferFunction(this->lutVolume,
                                                    this->volumeColorTransferFunction);
        }
    }
    if (!ui->lineThreshold->text().isEmpty()) {
        const QSignalBlocker blockLine(ui->lineThreshold);
        ui->lineThreshold->setText(visivo::thresholdText(
                static_cast<float>(ui->lineThreshold->text().toDouble() * factor)));
    }
    this->refreshVolumeColorbar();
    this->applyCube3dMode();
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
    this->rescaleVolumeColourState(factor);

    // The last probed curve and the live spectrum hold values in the old unit while
    // setIntensityUnit() has already relabelled them: they follow the factor, or
    // Keep (+) would save the old numbers under the new unit.
    this->rescaleProbeSpectrum(factor);
    this->rescaleRecordedSpectra(factor);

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
    // The live region spectrum was rescaled with the other spectra above: drawing it again here
    // would read the 3-D preview, which is still in the old unit until the new one arrives.
    // The reload above swaps the data in later; until then the mode stays as it is.
    this->applyCube3dMode();
}

void vtkWindowCube::convertPvRangeForUnit(const QString &oldUnit, const QString &newUnit)
{
    if (oldUnit == newUnit)
        return;
    // Typed limits are values of the axis (channel numbers are not): 5-20 km/s is
    // 5000-20000 m/s, and a velocity limit is no frequency limit, so across
    // quantities the limits are dropped rather than read in the wrong unit.
    const auto convert = [&](bool byValue, double &lo, double &hi) {
        const bool hadFrom = byValue && std::isfinite(lo);
        const bool hadTo = byValue && std::isfinite(hi);
        if (!hadFrom && !hadTo)
            return;
        double from = lo;
        double to = hi;
        const bool ok = !oldUnit.isEmpty()
                && (!hadFrom || spectral::convertSpectralValue(lo, oldUnit, newUnit, from))
                && (!hadTo || spectral::convertSpectralValue(hi, oldUnit, newUnit, to));
        const double none = std::numeric_limits<double>::quiet_NaN();
        lo = ok ? from : none;
        hi = ok ? to : none;
    };
    convert(m_pvRangeByValue, m_pvRangeFrom, m_pvRangeTo);
    if (this->pvDiagramWidget)
        this->pvDiagramWidget->setRangeControls({ m_pvRangeByValue, m_pvRangeFrom, m_pvRangeTo },
                                                newUnit);
    // The other PVs' limits follow the unit too, so that the next change to one of them is read
    // in the unit the axis is shown in (#1028).
    for (auto it = m_pvEntries.begin(); it != m_pvEntries.end(); ++it) {
        if (it.key() == m_pvProductId)
            continue;
        convert(it->rangeByValue, it->rangeFrom, it->rangeTo);
        it->dirty = true;   // its axis is in the old unit: cut again when it is current
        if (it->widget)
            it->widget->setRangeControls({ it->rangeByValue, it->rangeFrom, it->rangeTo }, newUnit);
    }
    // Whatever the limits were, the diagram's axis is in the unit now shown: it is
    // cut again over the same part of the band.
    this->schedulePvLiveUpdate(0);
}
