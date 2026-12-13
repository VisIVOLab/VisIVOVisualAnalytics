#include "vtkWindowImage.h"
#include "ui_vtkWindowImage.h"
#include "CubeViewportGeometry.h"

#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"
#include "app/ThemeManager.h"
#include "CatalogueTableModel.h"
#include "ColorMaps.h"
#include "CatalogueOverlayUtils.h"
#include "DiagnosticsWindow.h"
#include "ImageLayerController.h"
#include "ImageLayerImportService.h"
#include "ImageLayerLoadTask.h"
#include "LUTCustomizerDialog.h"
#include "LayerListModel.h"
#include "ProfileSkyAxis.h"
#include "ProfileWidget.h"
#include "ResultPlotRow.h"
#include "RemoteFileBrowserDialog.h"
#include "qcustomplot.h"
#include "SidebarPanel.h"
#include "theme/SegmentedToggle.h"
#include "app/ThumbnailCache.h"
#include "theme/VisivoTheme.h"
#include "ToolResultDialog.h"
#include "vtkInteractorStyleProfile.h"
#include "vtkLegendScaleActorWCS.h"
#include "wcs.h"

#include <vtkCamera.h>
#include <vtkAxisActor2D.h>
#include <vtkContourTriangulator.h>
#include <vtkCoordinate.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageSlice.h>
#include <vtkImageStack.h>
#include <vtkInteractorStyleImage.h>
#include <vtkInteractorStyleUser.h>
#include <vtkLineSource.h>
#include <vtkLookupTable.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkCellArray.h>
#include <vtkPolyData.h>
#include "vtkFITSReader.h"
#include <vtkContourFilter.h>
#include <vtkFlyingEdges2D.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRegularPolygonSource.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkScalarBarActor.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>

#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDebug>
#include <QScopeGuard>
#include <QKeySequence>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QDoubleValidator>
#include <QFormLayout>
#include <QSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QPushButton>
#include <QTableWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMetaObject>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QPlainTextEdit>
#include <QDialog>
#include <QSlider>
#include <QStringList>
#include <QToolBar>
#include <QToolButton>
#include <QTableView>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

using namespace Qt::StringLiterals;
using namespace CubeGeom;  // shared viewport-geometry helpers (deduplicated)

// ── Probe ──
// Extracted verbatim from vtkWindowImage.cpp. Cursor probe: value/coord readout + spectrum-at-pixel.

void vtkWindowImage::mouseCallback()
{
    if (this->m_vlkbSelectActive) return;   // VLKB rectangle select owns the pointer
    if (this->isBusy()) {
        return;
    }

    if (this->suspendHeavyOverlayUpdates) {
        return;
    }

    if (this->probeModeActive && this->probeFrozen) {
        return;
    }

    const int *position = ui->vtk->renderWindow()->GetInteractor()->GetEventPosition();
    if (!position) {
        return;
    }
    this->refreshCatalogueOverlayInteraction(position[0], position[1], false);
    this->updateProbeFromDisplayPosition(position[0], position[1]);
    this->sendLinkedCursor(position[0], position[1]);
    if (this->regionMode != RegionMode::None && this->regionDragging) {
        if (this->updateRegionFromDisplayPosition(position[0], position[1])) {
            ui->vtk->renderWindow()->Render();
        }
    }

    // The rubber band of a ruler or an angle, from its last point to the pointer.
    if (this->m_measMode != MeasurementMode::None && !this->m_measPoints.empty()) {
        auto *ren = this->rendererAt(position[0], position[1]);
        double wc[3];
        if (ren && displayToWorldIn(ren, position[0], position[1], wc))
            this->updateMeasurementPreview(wc[0], wc[1]);
    }

    // Live arrow preview while placing an annotation
    if (this->m_annotPlaceMode == AnnotPlaceMode::ArrowLabel) {
        auto *ren = this->rendererAt(position[0], position[1]);
        if (ren) {
            double wc[3];
            if (displayToWorldIn(ren, position[0], position[1], wc)) {
                this->updateAnnotationPreview(wc[0], wc[1]);
                ui->vtk->renderWindow()->Render();
            }
        }
    }
}

void vtkWindowImage::beginImageInteraction()
{
    if (this->m_vlkbSelectActive) return;
    if (!this->largeImageModeActive) {
        return;
    }
    if (this->probeModeActive || this->regionMode != RegionMode::None) {
        return;
    }
    this->suspendHeavyOverlayUpdates = true;
    qDebug().noquote() << QStringLiteral("[large-image] begin interactive drag; suspending hover/overlay updates");
}

void vtkWindowImage::endImageInteraction()
{
    if (this->m_vlkbSelectActive) return;
    if (!this->suspendHeavyOverlayUpdates) {
        return;
    }
    this->suspendHeavyOverlayUpdates = false;
    qDebug().noquote() << QStringLiteral("[large-image] end interactive drag; refreshing overlays");
    this->invalidateWcsOverlayCache();
    this->requestWcsOverlayRender();
}

void vtkWindowImage::toggleProbeFreeze()
{
    if (this->m_vlkbSelectActive) return;
    if (this->isBusy()) {
        return;
    }

    const int *position = ui->vtk->renderWindow()->GetInteractor()->GetEventPosition();
    if (!position) {
        return;
    }

    // ── Annotation placement click ────────────────────────────────────────
    if (this->m_annotPlaceMode != AnnotPlaceMode::None) {
        auto *annotRen = this->rendererAt(position[0], position[1]);
        if (annotRen) {
            double wc[3];
            if (displayToWorldIn(annotRen, position[0], position[1], wc)) {
                const bool tipPress = this->m_annotPlaceMode == AnnotPlaceMode::ArrowTip;
                this->placeAnnotationAt(wc[0], wc[1]);
                // The button is down on the tip: its release tells a drag from a click (#891).
                if (tipPress && this->m_annotPlaceMode == AnnotPlaceMode::ArrowLabel) {
                    this->m_arrowGesture.tipPressed(position[0], position[1]);
                    this->updateViewHint();
                }
                ui->vtk->renderWindow()->Render();
            }
        }
        return;
    }

    // ── Measurement mode click ──────────────────────────────────────────
    if (this->m_measMode != MeasurementMode::None) {
        auto *measRenderer = this->rendererAt(position[0], position[1]);
        auto *measImage = this->layers
                ? this->layers->getImageData(this->layers->getMasterIndex()) : nullptr;
        if (measRenderer && measImage) {
            double wc[3];
            if (displayToWorldIn(measRenderer, position[0], position[1], wc)) {
                int ext[6]; double ori[3]; double sp[3];
                measImage->GetExtent(ext);
                measImage->GetOrigin(ori);
                measImage->GetSpacing(sp);
                const int vx = std::lround(ext[0] + (wc[0] - ori[0]) / sp[0]);
                const int vy = std::lround(ext[2] + (wc[1] - ori[1]) / sp[1]);
                if (vx >= ext[0] && vx <= ext[1] && vy >= ext[2] && vy <= ext[3])
                    this->addMeasurementPoint(vx, vy);
            }
        }
        return;
    }

    if (this->catalogueOverlayLoaded && this->regionMode == RegionMode::None) {
        this->refreshCatalogueOverlayInteraction(position[0], position[1], true);
        if (this->selectedCatalogueSourceIndex >= 0) {
            ui->vtk->renderWindow()->Render();
            return;
        }
    }

    if (this->regionMode != RegionMode::None) {
        if (this->updateRegionFromDisplayPosition(position[0], position[1])) {
            if (this->regionMode == RegionMode::Polygon || this->regionMode == RegionMode::Polyline) {
                if (!this->regionDragging) {
                    this->regionPolygonVertices.clear();
                    this->regionPolygonVertices.push_back(this->regionCurrentVoxel);
                    this->regionDragging = true;
                    this->ignoreNextPolygonRelease = true;
                } else if (this->regionMode == RegionMode::Polygon
                           && this->regionPolygonVertices.size() >= 3
                           && distance2d(this->regionCurrentVoxel, this->regionPolygonVertices.front())
                                   <= polygonClosureTolerance) {
                    this->regionCurrentVoxel = this->regionPolygonVertices.front();
                    this->ignoreNextPolygonRelease = false;
                    if (this->finalizePolygonRegion()) {
                        ui->vtk->renderWindow()->Render();
                    }
                    return;
                } else if (this->regionPolygonVertices.empty()
                           || this->regionPolygonVertices.back() != this->regionCurrentVoxel) {
                    this->regionPolygonVertices.push_back(this->regionCurrentVoxel);
                    this->ignoreNextPolygonRelease = true;
                }
                this->regionValid = !this->regionPolygonVertices.empty();
            } else if (this->regionMode == RegionMode::Point) {
                // A click, not a drag: the point joins the list and is read at once.
                this->regionAnchorVoxel = this->regionCurrentVoxel;
                this->regionAnchorWorld = this->regionCurrentWorld;
                this->regionDragging = false;
                this->regionValid = true;
                const int id = this->commitDraftRegion();
                if (id > 0)
                    this->analyzeRegion(id);
                ui->vtk->renderWindow()->Render();
                return;
            } else {
                this->regionAnchorVoxel = this->regionCurrentVoxel;
                this->regionAnchorWorld = this->regionCurrentWorld;
                this->regionDragging = true;
                this->regionValid = true;
            }
            this->refreshRegionOverlay();
            ui->vtk->renderWindow()->Render();
        }
        return;
    }

    if (!this->probeModeActive) {
        return;
    }

    if (!this->probeFrozen) {
        if (this->updateProbeFromDisplayPosition(position[0], position[1])) {
            this->probeFrozen = true;
        }
    } else {
        this->probeFrozen = false;
        this->updateProbeFromDisplayPosition(position[0], position[1]);
    }
}

bool vtkWindowImage::updateProbeFromDisplayPosition(int displayX, int displayY)
{
    auto *renderer = this->rendererAt(displayX, displayY);
    auto *imageData = this->layers ? this->layers->getImageData(this->layers->getMasterIndex()) : nullptr;
    if (!renderer || !imageData) {
        this->clearProbe();
        return false;
    }

    double worldCoord[3];
    if (!displayToWorldIn(renderer, displayX, displayY, worldCoord)) {
        this->clearProbe();
        return false;
    }

    int extent[6];
    imageData->GetExtent(extent);
    double origin[3];
    double spacing[3];
    imageData->GetOrigin(origin);
    imageData->GetSpacing(spacing);

    const int voxelX = std::lround(extent[0] + (worldCoord[0] - origin[0]) / spacing[0]);
    const int voxelY = std::lround(extent[2] + (worldCoord[1] - origin[1]) / spacing[1]);
    if (voxelX < extent[0] || voxelX > extent[1] || voxelY < extent[2] || voxelY > extent[3]) {
        if (!this->probeFrozen) {
            this->clearProbe();
        }
        return false;
    }

    // Full-resolution pixel coordinate from the CONTINUOUS world position (world
    // coords == full-res pixel coords via the image spacing). On a decimated
    // display (spacing>1) the displayed voxel grid is coarser than full-res, so
    // track the readout + change-detection at full-res granularity — otherwise
    // the coordinates stall within one decimated pixel when zoomed in.
    // remoteVoxelToWcs expects a full-res pixel index, and the world position IS
    // that index: the image's origin/spacing map its grid onto full-res source
    // pixels. Subtracting the origin again shifted the readout, the crosshair
    // and the profile marker by the origin - harmless only while it was zero,
    // which stopped being true once previews and tile assemblies started
    // carrying their real offset.
    const double fullResX = worldCoord[0];
    const double fullResY = worldCoord[1];
    const int fullXi = std::lround(fullResX);
    const int fullYi = std::lround(fullResY);
    if (this->probeValid && this->m_probeFullPixel[0] == fullXi
        && this->m_probeFullPixel[1] == fullYi) {
        return true;
    }

    this->probeValid = true;
    this->m_probeFullPixel = { fullXi, fullYi };
    this->probeVoxel = { voxelX, voxelY };  // display voxel — value lookup + crosshair/profile

    const float value = this->layers->getPixelValue(this->layers->getMasterIndex(), voxelX, voxelY);
    QString valueText = std::isfinite(value) ? QString::number(value, 'g', 8) : u"NaN"_s;
    // Below full resolution the value is not pixel (X, Y)'s: say whose it is
    // (issue #85).
    if (spacing[0] > 1.001) {
        const int block = static_cast<int>(std::lround(spacing[0]));
        valueText += this->m_displayAveraged
                ? u" (mean of %1\u00d7%1 px)"_s.arg(block)
                : u" (pixel %1,%2: sampled 1 in %3\u00d7%3)"_s
                          .arg(std::lround(origin[0] + (voxelX - extent[0]) * spacing[0]))
                          .arg(std::lround(origin[1] + (voxelY - extent[2]) * spacing[1]))
                          .arg(block);
    }
    QString message = u"X=%1  Y=%2  Value=%3"_s.arg(fullXi).arg(fullYi).arg(valueText);
    {
        QString axis0 = this->remoteFormatAxisCoordinate(0, fullResX);
        QString axis1 = this->remoteFormatAxisCoordinate(1, fullResY);
        // Off the projection there is no sky position: the readout leaves the
        // coordinates out, as the ticks and the region labels do, rather than
        // print the linear plane's numbers under sky titles.
        bool offSky = false;
        if (this->remoteHasCelestialAxes()) {
            // The same projection as the axes (remoteNativeSkyAt): the readout and
            // the ticks agree, far from the reference pixel too.
            double nativeX = 0.0;
            double nativeY = 0.0;
            double frameX = 0.0;
            double frameY = 0.0;
            if (this->remoteNativeSkyAt(fullResX, fullResY, nativeX, nativeY)
                && this->convertRemoteCelestialCoordinates(nativeX, nativeY, frameX, frameY)) {
                axis0 = this->formatRemoteOverlayCoordinate(0, frameX);
                axis1 = this->formatRemoteOverlayCoordinate(1, frameY);
            } else {
                offSky = true;
            }
        }
        if (!offSky)
            message += u"  %1=%2  %3=%4"_s.arg(this->selectedFrameAxisTitle(0),
                                               axis0,
                                               this->selectedFrameAxisTitle(1),
                                               axis1);
    }
    if (this->probeFrozen) {
        message += u"  [Frozen]"_s;
    }
    if (this->hoverReadoutLabel) {
        this->hoverReadoutLabel->setText(message);
        this->hoverReadoutLabel->setToolTip(message);
        // The status bar hides this label while a message shows (StatusMessageRoom)
        // and brings it back only if it has text at the message's end: one emptied
        // meanwhile (the pointer left the image) or empty when the message came
        // (the window just opened) stayed hidden for good, and a readout written
        // to it was never seen. Show it again once no message is up.
        if (this->hoverReadoutLabel->isHidden() && this->statusBar()->currentMessage().isEmpty())
            this->hoverReadoutLabel->show();
    }
    if (this->probeModeActive) {
        this->refreshProbeOverlay();
        this->updateProbeProfile();
        ui->vtk->renderWindow()->Render();
    }
    return true;
}

void vtkWindowImage::refreshProbeOverlay()
{
    auto *imageData = this->layers ? this->layers->getImageData(this->layers->getMasterIndex()) : nullptr;
    if (!imageData || !this->probeValid || !this->probeModeActive) {
        this->probeHorizontalActor->VisibilityOff();
        this->probeVerticalActor->VisibilityOff();
        return;
    }

    double bounds[6];
    imageData->GetBounds(bounds);
    // Crosshair position is in WORLD coordinates (== full-res pixel via spacing),
    // so use the full-res probe coordinate, not the decimated display voxel.
    // No-op for a full-res image (m_probeFullPixel == probeVoxel).
    const double cx = static_cast<double>(this->m_probeFullPixel[0]);
    const double cy = static_cast<double>(this->m_probeFullPixel[1]);
    this->probeHorizontalLine->SetPoint1(bounds[0], cy, 0.0);
    this->probeHorizontalLine->SetPoint2(bounds[1], cy, 0.0);
    this->probeVerticalLine->SetPoint1(cx, bounds[2], 0.0);
    this->probeVerticalLine->SetPoint2(cx, bounds[3], 0.0);
    this->probeHorizontalActor->VisibilityOn();
    this->probeVerticalActor->VisibilityOn();
}

void vtkWindowImage::clearProbe()
{
    this->probeValid = false;
    if (this->hoverReadoutLabel) {
        this->hoverReadoutLabel->clear();
    }
    this->probeHorizontalActor->VisibilityOff();
    this->probeVerticalActor->VisibilityOff();
}

void vtkWindowImage::setProbeModeActive(bool active)
{
    // However this function returns, the strip ends up showing the state it
    // left behind — including the early returns.
    const QScopeGuard syncStrip([this]() { this->syncModeStrip(); });
    this->probeModeActive = active;
    if (active) {
        if (this->actionBoxRegion && this->actionBoxRegion->isChecked()) {
            this->actionBoxRegion->setChecked(false);
        }
        if (this->actionCircleRegion && this->actionCircleRegion->isChecked()) {
            this->actionCircleRegion->setChecked(false);
        }
        if (this->actionPolygonRegion && this->actionPolygonRegion->isChecked()) {
            this->actionPolygonRegion->setChecked(false);
        }
        if (this->actionAnnulusRegion && this->actionAnnulusRegion->isChecked()) {
            this->actionAnnulusRegion->setChecked(false);
        }
        if (this->actionPointRegion && this->actionPointRegion->isChecked()) {
            this->actionPointRegion->setChecked(false);
        }
        if (this->actionLineRegion && this->actionLineRegion->isChecked()) {
            this->actionLineRegion->setChecked(false);
        }
        if (this->actionPolylineRegion && this->actionPolylineRegion->isChecked()) {
            this->actionPolylineRegion->setChecked(false);
        }
    }
    ui->vtk->setCursor(active ? Qt::CrossCursor : Qt::ArrowCursor);
    this->probeFrozen = false;
    if (!active) {
        this->probeHorizontalActor->VisibilityOff();
        this->probeVerticalActor->VisibilityOff();
        if (this->profileWidget) {
            this->profileWidget->close();
        }
        this->vtkRender();
        return;
    }

    if (!this->profileWidget) {
        this->profileWidget = new ProfileWidget(this);
        this->profileWidget->setUsageMode(ProfileWidget::UsageMode::ProbeLive,
                                          u"Row / column profile"_s);
        // Label the profile value axis with the physical unit (BUNIT) when known.
        this->profileWidget->setupImagePlots(
                u"Pixel"_s,
                this->shownBunit().isEmpty() ? u"Value"_s : this->shownBunit());
        QObject::connect(this->profileWidget, &ProfileWidget::destroyed, this, [this]() {
            this->profileWidget = nullptr;
            if (ui->actionProfile->isChecked()) {
                ui->actionProfile->setChecked(false);
            }
        });
        // A tab of the row under the image (#862); closing the tab ends the probe profile.
        this->addResultPlot(this->profileWidget, u"Row / column profile"_s, u"probe-profile"_s);
    } else {
        this->profileWidget->setUsageMode(ProfileWidget::UsageMode::ProbeLive,
                                          u"Row / column profile"_s);
    }

    if (!this->probeValid) {
        auto *imageData = this->layers ? this->layers->getImageData(this->layers->getMasterIndex()) : nullptr;
        if (imageData) {
            int extent[6];
            imageData->GetExtent(extent);
            this->probeValid = true;
            this->probeVoxel = { (extent[0] + extent[1]) / 2, (extent[2] + extent[3]) / 2 };
        }
    }
    this->refreshProbeOverlay();
    this->updateProbeProfile();
    if (this->m_plotRow && this->m_plotRow->contains(this->profileWidget)) {
        this->m_plotRow->raisePlot(this->profileWidget);
    } else {
        this->profileWidget->show();
        this->profileWidget->raise();
    }
    this->vtkRender();
}

void vtkWindowImage::updateProbeProfile()
{
    if (!this->probeModeActive || !this->probeValid || !this->profileWidget || !this->layers) {
        return;
    }

    auto *imageData = this->layers->getImageData(this->layers->getMasterIndex());
    if (!imageData) {
        return;
    }
    int extent[6];
    double origin[3];
    double spacing[3];
    imageData->GetExtent(extent);
    imageData->GetOrigin(origin);
    imageData->GetSpacing(spacing);
    if (this->probeVoxel[0] < extent[0] || this->probeVoxel[0] > extent[1] || this->probeVoxel[1] < extent[2]
        || this->probeVoxel[1] > extent[3]) {
        return;
    }

    // Profile is sampled over the DISPLAYED (possibly decimated) image, but the
    // X/Y axes and marker are labelled in full-resolution pixels (world coords)
    // so they match the readout. No-op for a full-res image (spacing 1).
    const int width = extent[1] - extent[0] + 1;
    const int height = extent[3] - extent[2] + 1;
    QVector<double> keyX(width), valuesX(width), keyY(height), valuesY(height);
    for (int x = extent[0]; x <= extent[1]; ++x) {
        const int idx = x - extent[0];
        keyX[idx] = origin[0] + (x - extent[0]) * spacing[0];
        valuesX[idx] = this->layers->getPixelValue(this->layers->getMasterIndex(), x, this->probeVoxel[1]);
    }
    for (int y = extent[2]; y <= extent[3]; ++y) {
        const int idx = y - extent[2];
        keyY[idx] = origin[1] + (y - extent[2]) * spacing[1];
        valuesY[idx] = this->layers->getPixelValue(this->layers->getMasterIndex(), this->probeVoxel[0], y);
    }
    // The horizontal axes: the sky along the row and the column when the image has a
    // celestial WCS, pixels otherwise (#862).
    const double probeX = this->m_probeFullPixel[0];
    const double probeY = this->m_probeFullPixel[1];
    ProfileWidget::ImageAxes axes;
    axes.xTitle = u"Row profile  ·  Y=%1"_s.arg(this->m_probeFullPixel[1]);
    axes.yTitle = u"Column profile  ·  X=%1"_s.arg(this->m_probeFullPixel[0]);
    axes.xLabel = u"X pixel"_s;
    axes.yLabel = u"Y pixel"_s;
    double markX = probeX, markY = probeY;
    if (this->remoteHasCelestialAxes()) {
        namespace pa = visivo::profileaxis;
        // The frame and projection of the readout (remoteNativeSkyAt + the chosen frame).
        const auto skyAt = [this](double px, double py, double &lon, double &lat) {
            double nativeX = 0.0, nativeY = 0.0;
            return this->remoteNativeSkyAt(px, py, nativeX, nativeY)
                    && this->convertRemoteCelestialCoordinates(nativeX, nativeY, lon, lat);
        };
        double probeLon = 0.0, probeLat = 0.0;
        const bool probeOnSky = skyAt(probeX, probeY, probeLon, probeLat);
        // The sky at a few pixels of a row (alongX) or a column, and the axis they make.
        struct Axis
        {
            pa::Choice choice;
            QVector<int> at;
        };
        const auto axisOf = [&](const QVector<double> &pixels, bool alongX) {
            Axis ax;
            if (!probeOnSky)
                return ax;
            ax.at = pa::sampleIndices(pixels.size());
            QVector<double> lon, lat;
            for (const int i : std::as_const(ax.at)) {
                double lo = 0.0, la = 0.0;
                if (!(alongX ? skyAt(pixels[i], probeY, lo, la) : skyAt(probeX, pixels[i], lo, la)))
                    return Axis{};
                lon.push_back(lo);
                lat.push_back(la);
            }
            const int probeAt = pa::nearestIndex(pixels, alongX ? probeX : probeY);
            ax.choice = pa::chooseAxis(ax.at, lon, lat, probeAt, probeLon, probeLat);
            return ax;
        };
        const Axis row = axisOf(keyX, true);
        const Axis column = axisOf(keyY, false);
        const QString nameLon = this->selectedFrameAxisTitle(0);
        const QString nameLat = this->selectedFrameAxisTitle(1);
        const QString posText = u"%1 = %2, %3 = %4"_s.arg(
                nameLon, this->formatRemoteOverlayCoordinate(0, probeLon), nameLat,
                this->formatRemoteOverlayCoordinate(1, probeLat));
        // One axis: its keys, label, title, direction and the pointer's value on it. The title
        // names only what is true of it: the row passes through the pointer.
        const auto apply = [&](const Axis &ax, const QVector<double> &pixels, bool isRow,
                               QVector<double> &keys, double &mark, QString &label,
                               QString &title, bool &reversed) {
            const QString what = isRow ? u"Row profile"_s : u"Column profile"_s;
            if (ax.choice.kind == pa::Kind::Pixels)
                return;
            QVector<double> values = ax.choice.sampled;
            double probe = ax.choice.probe;
            switch (ax.choice.kind) {
            case pa::Kind::Longitude:
                label = u"%1 (deg)"_s.arg(nameLon);
                title = u"%1  ·  through %2"_s.arg(what, posText);
                break;
            case pa::Kind::Latitude:
                label = u"%1 (deg)"_s.arg(nameLat);
                title = u"%1  ·  through %2"_s.arg(what, posText);
                break;
            default: {
                const auto [lo, hi] = std::minmax_element(values.begin(), values.end());
                const pa::OffsetUnit unit = pa::offsetUnitFor(std::max(std::fabs(*lo), std::fabs(*hi)));
                for (double &v : values)
                    v *= unit.perDegree;
                probe = 0.0;
                label = u"Offset from the pointer along the %1 (%2)"_s.arg(
                        isRow ? u"row"_s : u"column"_s, unit.name);
                title = u"%1  ·  through %2"_s.arg(what, posText);
                break;
            }
            }
            keys = pa::interpolate(pixels.size(), ax.at, values);
            if (keys.isEmpty())
                return;
            mark = probe;
            reversed = pa::runsBackwards(keys);
        };
        QVector<double> skyX = keyX, skyY = keyY;
        apply(row, keyX, true, skyX, markX, axes.xLabel, axes.xTitle, axes.xReversed);
        apply(column, keyY, false, skyY, markY, axes.yLabel, axes.yTitle, axes.yReversed);
        keyX = skyX;
        keyY = skyY;
    }
    this->profileWidget->setImageAxes(axes);
    this->profileWidget->updateImageProfiles(keyX, valuesX, keyY, valuesY, markX, markY,
                                             !this->probeFrozen);
}
