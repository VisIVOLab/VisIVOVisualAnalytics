#include "vtkWindowCube.h"
#include "ReadoutLabel.h"
#include "ui_vtkWindowCube.h"
#include "CubeViewportGeometry.h"
#include "CubeStatsUtil.h"

#include "qcustomplot.h"
#include "ColorMaps.h"
#include "ChannelOverlay.h"
#include "CubeUiAssembler.h"
#include "CubeVRController.h"
#include "DiagnosticsWindow.h"
#include "theme/SegmentedToggle.h"
#include "CatalogueOverlayUtils.h"
#include "CatalogueTableModel.h"
#include "LUTCustomizerDialog.h"
#include "MomentMapController.h"
#include "NoiseController.h"
#include "app/ThumbnailCache.h"
#include "theme/VisivoTheme.h"
#include "ToolResultDialog.h"
#include "ProfileWidget.h"
#include "PvController.h"
#include "PvPathGeometry.h"
#include "PvDiagramWidget.h"
#include "RemoteRenderWidget.h"
#include "SidebarPanel.h"
#include "Settings.h"
#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"
#include "app/ThemeManager.h"
#include "vtkInteractorStyleProfile.h"
#include "vtkLegendScaleActorWCS.h"
#include "wcs.h"

#include <QGuiApplication>
#include <QVTKInteractor.h>
#include <vtkActor.h>
#include <vtkAxisActor2D.h>
#include <vtkAxesActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkColorTransferFunction.h>
#include <vtkContourTriangulator.h>
#include <vtkCoordinate.h>
#include <vtkFloatArray.h>
#include <vtkFlyingEdges2D.h>
#include <vtkFlyingEdges3D.h>
#include <vtkGPUVolumeRayCastMapper.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageMapToColors.h>
#include <vtkImageProperty.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkInteractorStyleImage.h>
#include <vtkInteractorStyleUser.h>
#include <vtkCubeSource.h>
#include <vtkLineSource.h>
#include <vtkLookupTable.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkCallbackCommand.h>
#include <vtkCommand.h>
#include <vtkCubeAxesActor.h>
#include <vtkOutlineFilter.h>
#include <vtkPropPicker.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkPlaneSource.h>
#include <vtkPiecewiseFunction.h>
#include <vtkTexture.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRegularPolygonSource.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkRenderWindow.h>
#include <vtkScalarBarActor.h>
#include <vtkTextActor.h>
#include <vtkTransform.h>
#include <vtkTransformPolyDataFilter.h>
#include <vtkDataArray.h>
#include <vtkIdTypeArray.h>
#include <vtkPointData.h>
#include <vtkTextProperty.h>
#include <vtkTrivialProducer.h>
#include <vtkVolume.h>
#include <vtkVolumeProperty.h>

#include <QFileInfo>
#include <QActionGroup>
#include <QAction>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QLineEdit>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolBar>
#include <QToolButton>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleValidator>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include "ChannelMapsSettings.h"
#include "ChannelMapsWindow.h"

#include <QFileDialog>
#include <QStandardPaths>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QList>
#include <QMetaObject>
#include <QMenu>
#include <QMessageBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QTimer>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QGroupBox>
#include <QSlider>
#include <QSpinBox>
#include <QTableView>
#include <QThread>
#include <QtConcurrentRun>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>

using namespace Qt::StringLiterals;
using namespace CubeGeom;
using namespace CubeStats;

// ── Spectral probe / cursor profile ──────────────────────────────────────────
// Extracted verbatim from vtkWindowCube.cpp. Cursor-driven spectral probe:
// pick a voxel, read out value/coords, and plot the spectrum at that pixel.
// distance2d / polygonClosureTolerance come from CubeGeom (shared util).

void vtkWindowCube::mouseCallback()
{
    if (this->isBusyForPvInteraction()) {
        return;
    }
    if (this->m_lassoEditActive) {
        return;   // Kinematic-Lasso 2-D mask edit owns the channel-map pointer
    }

    if (this->probeModeActive && this->probeFrozen) {
        return;
    }

    const int *position = this->active2dWin()->GetInteractor()->GetEventPosition();
    if (!position) {
        return;
    }
    this->refreshCatalogueOverlayInteraction(position[0], position[1], false);
    this->updateProbeFromDisplayPosition(position[0], position[1]);
    this->sendLinkedCursor(position[0], position[1]);
    if (this->pvModeActive) {
        if (this->m_pvEdit != PvEdit::None) {
            this->updatePvEdit(position[0], position[1]);
            return;
        }
        if (this->updatePvFromDisplayPosition(position[0], position[1]) && this->pvDragging) {
            this->active2dWin()->Render();
        }
        return;
    }
    if (this->regionMode != RegionMode::None) {
        this->regionDraftMove(this->active2dWin(), position[0], position[1]);
    }
}

void vtkWindowCube::regionDraftMove(vtkRenderWindow *win, int displayX, int displayY)
{
    // Only the view the draft is drawn on moves it: hovering another one
    // while a polygon is open must not pull its vertex there.
    if (this->regionMode == RegionMode::None || !this->regionDragging || !win
        || this->regionDraftWin() != win || this->isBusyForPvInteraction()
        || this->m_lassoEditActive) {
        return;
    }
    if (this->updateRegionFromDisplayPosition(displayX, displayY)) {
        win->Render();
    }
}

void vtkWindowCube::toggleProbeFreeze()
{
    if (this->isBusyForPvInteraction()) {
        return;
    }
    if (this->m_lassoEditActive) {
        return;   // lasso 2-D edit consumes the left-click
    }

    const int *position = this->active2dWin()->GetInteractor()->GetEventPosition();
    if (!position) {
        return;
    }

    // Cmd-click picks several sources (#974) only with no pointer tool armed: with one armed the
    // modified click is the tool's, as the plain one is.
    const bool addKey = this->catalogueAddKeyHeld();
    const bool cmdWithTool = addKey && this->m_pointerGroup && this->m_pointerGroup->checkedAction();
    if (this->catalogueOverlayLoaded && !this->pvModeActive && this->regionMode == RegionMode::None
        && !cmdWithTool) {
        this->refreshCatalogueOverlayInteraction(position[0], position[1], true);
        // A Cmd-click is only ever a pick (a miss included): never the probe's pin (#974).
        if (this->selectedCatalogueSourceIndex >= 0 || addKey) {
            this->sliceWin->Render();
            this->momentWin->Render();
            return;
        }
    }

    if (this->pvModeActive) {
        if (this->pvEditing()) {
            // A finished path: a press on a handle / on the path starts a drag;
            // anywhere else does nothing (New path… in the diagram starts over).
            if (!this->beginPvEdit(position[0], position[1]))
                this->statusBar()->showMessage(
                        u"Drag a vertex or the path to edit it (Shift: rotate); "
                        u"New path… in the diagram starts a new one."_s, 3000);
            return;
        }
        if (this->updatePvFromDisplayPosition(position[0], position[1])) {
            const auto &last = this->pvPolylineVertices;
            const bool samePoint = !last.empty()
                    && std::hypot(last.back()[0] - this->pvCurrentVoxel[0],
                                  last.back()[1] - this->pvCurrentVoxel[1]) < 0.25;
            if (!this->pvDragging) {
                this->pvPolylineVertices.clear();
                this->pvPolylineVertices.push_back(this->pvCurrentVoxel);
                this->pvDragging = true;
            } else if (!samePoint) {
                this->pvPolylineVertices.push_back(this->pvCurrentVoxel);
            } else {
                this->statusBar()->showMessage(u"PV vertex unchanged; move and click to add a new point."_s,
                                               1500);
            }
            this->pvValid = this->pvPolylineVertices.size() >= 1;
            // No timeout: it stays until the path is finished (finalizePvInteraction).
            this->statusBar()->showMessage(pvpath::drawingHint(this->pvPolylineVertices.size()));
            this->refreshPvOverlay();
            this->active2dWin()->Render();
        }
        return;
    }

    if (this->regionMode != RegionMode::None) {
        this->regionDraftPress(this->active2dWin(), position[0], position[1]);
        return;
    }

    if (!this->probeModeActive) {
        return;
    }

    // First click pins at the clicked pixel, second click unpins and resumes
    // live updates.
    bool probed = false;
    if (!this->probeFrozen) {
        probed = this->updateProbeFromDisplayPosition(position[0], position[1]);
        if (probed) {
            this->probeFrozen = true;
        }
    } else {
        this->probeFrozen = false;
        probed = this->updateProbeFromDisplayPosition(position[0], position[1]);
    }
    // A click on the data is a new probe: the row shut with its ✕ opens again (#1033). Hovering
    // does not, or ✕ would be undone by the next mouse move.
    if (probed) {
        this->startLiveSpectrum();
    }
    // The spectrum draw inside updateProbeFromDisplayPosition() ran with the
    // OLD probeFrozen value (we hadn't toggled it yet), so the header badge
    // would show the stale "Live"/"Pinned" until the next hover/click. Push
    // the now-current state so the badge flips on this very click instead.
    if (this->probePlotWidget) {
        this->probePlotWidget->setSpectrumFrozen(this->probeFrozen);
    }
    // Same for the live spectrum PANE, which is where the pixel probe actually
    // draws (probePlotWidget belongs to the region path and is usually null
    // here) — and say out loud what pinning means and how the tool ends, since
    // "it keeps changing and I can't finish it" is the whole failure mode.
    this->updateLiveSpectrumHeader();
    if (this->probeFrozen) {
        this->statusBar()->showMessage(
                u"Spectrum held at pixel (%1, %2) - click the slice to resume tracking. Ending the "
                u"tool keeps this spectrum in Session Data; Keep (+) in the Spectra row keeps it "
                u"now."_s
                        .arg(this->probeVoxel[0])
                        .arg(this->probeVoxel[1]),
                10000);
    } else {
        this->statusBar()->showMessage(
                u"Live spectrum tracking resumed. Click a pixel to hold it again."_s, 4000);
    }
}

bool vtkWindowCube::updateProbeFromDisplayPosition(int displayX, int displayY)
{
    // The probe is a spectrum along z at a cube (x, y): an x or y slice (issue
    // #524) has no such pixel under the cursor.
    if (this->viewingSlice() && !this->sliceAlongZ()) {
        this->clearProbe();
        return false;
    }
    auto *renderer = this->active2dWin() ? this->active2dWin()->GetRenderers()->GetFirstRenderer()
                                                  : nullptr;
    auto *imageData = this->viewingSlice()
            ? vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0))
            : vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
    if (!renderer || !imageData) {
        this->clearProbe();
        return false;
    }

    this->coordinate->SetValue(displayX, displayY);
    const double *worldCoord = this->coordinate->GetComputedWorldValue(renderer);
    if (!worldCoord) {
        this->clearProbe();
        return false;
    }

    int extent[6];
    imageData->GetExtent(extent);
    double origin[3];
    double spacing[3];
    imageData->GetOrigin(origin);
    imageData->GetSpacing(spacing);
    const int sampleX = std::lround(extent[0] + (worldCoord[0] - origin[0]) / spacing[0]);
    const int sampleY = std::lround(extent[2] + (worldCoord[1] - origin[1]) / spacing[1]);
    const int voxelZ = this->clampRemoteSliceIndex(ui->spinSlice->value() - 1);
    int voxelX = sampleX, voxelY = sampleY;
    bool onImage = sampleX >= extent[0] && sampleX <= extent[1] && sampleY >= extent[2]
            && sampleY <= extent[3];
    if (imageData == this->remoteSliceDisplaySource->GetOutputDataObject(0)) {
        // The plane's own pixel (issue #381): a strided channel's plane reaches up to
        // stride - 1 pixels past its last sample.
        voxelX = int(std::lround(worldCoord[0]));
        voxelY = int(std::lround(worldCoord[1]));
        const int w = std::max(this->m_displayedSliceGrid[0], extent[1] - extent[0] + 1);
        const int h = std::max(this->m_displayedSliceGrid[1], extent[3] - extent[2] + 1);
        onImage = voxelX >= 0 && voxelX < w && voxelY >= 0 && voxelY < h;
    }
    if (!onImage) {
        if (!this->probeFrozen) {
            this->clearProbe();
        }
        return false;
    }

    if (this->probeValid && this->probeVoxel[0] == voxelX && this->probeVoxel[1] == voxelY
        && this->probeVoxel[2] == voxelZ) {
        return true;
    }

    this->probeValid = true;
    this->probeVoxel = { voxelX, voxelY, voxelZ };
    this->updateProbeReadout(imageData);
    if (this->probeModeActive) {
        this->refreshProbeOverlay();
        this->updateProbePlot();
        this->active2dWin()->Render();
    }
    return true;
}

std::array<int, 2> vtkWindowCube::probePixelOfSample(vtkImageData *image, int i, int j) const
{
    if (!image || image != this->remoteSliceDisplaySource->GetOutputDataObject(0))
        return { i, j };
    int extent[6];
    double origin[3], spacing[3];
    image->GetExtent(extent);
    image->GetOrigin(origin);
    image->GetSpacing(spacing);
    return { int(std::lround(origin[0] + (i - extent[0]) * spacing[0])),
             int(std::lround(origin[1] + (j - extent[2]) * spacing[1])) };
}

bool vtkWindowCube::probeSampleOfPixel(vtkImageData *image, int x, int y, int &i, int &j) const
{
    if (!image)
        return false;
    int extent[6];
    image->GetExtent(extent);
    i = x;
    j = y;
    if (image == this->remoteSliceDisplaySource->GetOutputDataObject(0)) {
        double origin[3], spacing[3];
        image->GetOrigin(origin);
        image->GetSpacing(spacing);
        if (spacing[0] == 0.0 || spacing[1] == 0.0)
            return false;
        i = std::clamp(int(std::lround(extent[0] + (x - origin[0]) / spacing[0])), extent[0],
                       extent[1]);
        j = std::clamp(int(std::lround(extent[2] + (y - origin[1]) / spacing[1])), extent[2],
                       extent[3]);
        const int w = std::max(this->m_displayedSliceGrid[0], extent[1] - extent[0] + 1);
        const int h = std::max(this->m_displayedSliceGrid[1], extent[3] - extent[2] + 1);
        return x >= 0 && x < w && y >= 0 && y < h;
    }
    return i >= extent[0] && i <= extent[1] && j >= extent[2] && j <= extent[3];
}

void vtkWindowCube::refreshProbeOverlay()
{
    const auto updateActors = [this](vtkImageData *imageData, vtkLineSource *horizontal,
                                     vtkLineSource *vertical, vtkActor *horizontalActor,
                                     vtkActor *verticalActor) {
        if (!imageData || !this->probeValid || !this->probeModeActive) {
            horizontalActor->VisibilityOff();
            verticalActor->VisibilityOff();
            return;
        }
        double bounds[6];
        imageData->GetBounds(bounds);
        horizontal->SetPoint1(bounds[0], static_cast<double>(this->probeVoxel[1]), 0.0);
        horizontal->SetPoint2(bounds[1], static_cast<double>(this->probeVoxel[1]), 0.0);
        vertical->SetPoint1(static_cast<double>(this->probeVoxel[0]), bounds[2], 0.0);
        vertical->SetPoint2(static_cast<double>(this->probeVoxel[0]), bounds[3], 0.0);
        horizontalActor->VisibilityOn();
        verticalActor->VisibilityOn();
    };

    updateActors(vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0)),
                 this->sliceProbeHorizontalLine, this->sliceProbeVerticalLine,
                 this->sliceProbeHorizontalActor, this->sliceProbeVerticalActor);
    updateActors(vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0)),
                 this->momentProbeHorizontalLine, this->momentProbeVerticalLine,
                 this->momentProbeHorizontalActor, this->momentProbeVerticalActor);
}

void vtkWindowCube::clearProbe()
{
    this->probeValid = false;
    this->m_probeFetch.reset();   // a spectrum still on its way is for no pixel now
    if (this->hoverReadoutLabel) {
        this->hoverReadoutLabel->clearFields();
    }
    this->sliceProbeHorizontalActor->VisibilityOff();
    this->sliceProbeVerticalActor->VisibilityOff();
    this->momentProbeHorizontalActor->VisibilityOff();
    this->momentProbeVerticalActor->VisibilityOff();
}

void vtkWindowCube::updateProbeReadout(vtkImageData *imageData)
{
    if (!imageData || !this->probeValid) {
        return;
    }

    int sampleX = 0, sampleY = 0;
    float value = this->probeSampleOfPixel(imageData, this->probeVoxel[0],
                                           this->probeVoxel[1], sampleX, sampleY)
            ? imageData->GetScalarComponentAsFloat(sampleX, sampleY, 0, 0)
            : std::numeric_limits<float>::quiet_NaN();
    const ExactProbe exact = this->exactSliceProbeValue(imageData);
    const bool loading = exact.state == ExactProbe::Loading;
    if (exact.state == ExactProbe::Ready)
        value = exact.value;
    // Value in scientific notation (spec §1.1) — the exact figure is in Inspector ›
    // Properties › STATISTICS; this readout is for a quick glance, not to quote.
    QString valueText = loading ? u"…"_s
            : exact.state == ExactProbe::Failed ? u"n/a"_s
            : std::isfinite(value)              ? QString::number(value, 'e', 2)
                                                : u"NaN"_s;
    // Append the brightness unit from the header when known — an unqualified value
    // in a brightness readout is ambiguous, but a wrong unit is worse than none.
    // On a backdrop map (setSliceBackdrop) the value is the MAP's, in its unit.
    const QString unit = this->m_sliceBackdropProductId.isEmpty()
            ? this->m_brightnessUnit
            : this->m_products2d.value(this->m_sliceBackdropProductId).unit;
    if (!loading && exact.state != ExactProbe::Failed && std::isfinite(value) && !unit.isEmpty()) {
        valueText += u" %1"_s.arg(unit);
    }
    // On a map worn by the slice there is no channel under the cursor: name the map.
    const QString channelText = this->m_sliceBackdropProductId.isEmpty()
            ? u"ch %1"_s.arg(this->probeVoxel[2] + 1)
            : this->m_products2d.value(this->m_sliceBackdropProductId).label;

    // Short axis symbols — the full names live on the axes, so no KEY= labels here.
    const auto shortAxis = [](const QString &title) -> QString {
        const QString t = title.toLower();
        if (t.contains(u"longitude"_s))   return u"l"_s;
        if (t.contains(u"latitude"_s))    return u"b"_s;
        if (t.contains(u"ascension"_s))   return u"α"_s;
        if (t.contains(u"declination"_s)) return u"δ"_s;
        return title;
    };

    QString coords;
    bool haveWcs = false;
    {
        QString axis0 = this->remoteFormatAxisCoordinate(0, this->probeVoxel[0]);
        QString axis1 = this->remoteFormatAxisCoordinate(1, this->probeVoxel[1]);
        if (this->remoteHasCelestialAxes()) {
            // Through the file's projection (issue #741), as the axes read.
            double frameX = 0.0;
            double frameY = 0.0;
            if (this->remoteFrameSkyAt(this->probeVoxel[0], this->probeVoxel[1], frameX, frameY)) {
                axis0 = this->formatRemoteOverlayCoordinate(0, frameX);
                axis1 = this->formatRemoteOverlayCoordinate(1, frameY);
                haveWcs = true;
            }
        }
        if (haveWcs) {
            // e.g.  "l 104.89  b +68.53"
            coords = u"%1 %2  %3 %4"_s.arg(shortAxis(this->selectedFrameAxisTitle(0)), axis0,
                                           shortAxis(this->selectedFrameAxisTitle(1)), axis1);
        } else {
            // No WCS solution → fall back to voxel indices (spec: indices only then).
            coords = u"x %1  y %2"_s.arg(this->probeVoxel[0]).arg(this->probeVoxel[1]);
        }
    }

    // "l 104.89  b +68.53  ·  1.37e-02  ·  ch 1"; narrow, the channel goes first (the bar
    // under the slice shows it), the value and its unit last.
    QList<ReadoutLabel::Field> fields{ { coords, 1 }, { valueText, 0 }, { channelText, 3 } };
    if (this->probeFrozen) {
        fields.append({ u"[frozen]"_s, 2 });
    }
    if (this->hoverReadoutLabel) {
        this->hoverReadoutLabel->setFields(fields, u"  ·  "_s);
    }
}

void vtkWindowCube::updateProbePlot()
{
    if (!this->probeValid || !this->probeModeActive) {
        return;
    }

    auto *cubeImage = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    int extent[6] = { 0, -1, 0, -1, 0, -1 };
    double origin[3] = { 0., 0., 0. };
    double spacing[3] = { 1., 1., 1. };
    if (cubeImage) {
        cubeImage->GetExtent(extent);
        cubeImage->GetOrigin(origin);
        cubeImage->GetSpacing(spacing);
    }
    // probeVoxel is a FULL-resolution pixel (the slice is fetched at full
    // resolution). The window's cube holds that line of sight only when it is
    // the cube's own voxels: the whole cube, or a cropped region containing the
    // pixel. A preview samples the cube with a stride (m_displaySampling): its
    // voxel at the same index is another line of sight, and most pixels lie
    // outside its smaller extent, where the pane stayed empty. The backend
    // reads the line of sight instead (ProbeSpectrumFetch.h).
    const bool fullResolution = cubeImage && this->m_displaySampling.scale == 1.0;
    const int localX = std::lround(extent[0] + (this->probeVoxel[0] - origin[0]) / spacing[0]);
    const int localY = std::lround(extent[2] + (this->probeVoxel[1] - origin[1]) / spacing[1]);
    if (!fullResolution || localX < extent[0] || localX > extent[1] || localY < extent[2]
        || localY > extent[3]) {
        this->requestProbeSpectrumFromBackend();
        return;
    }

    const int zCount = extent[5] - extent[4] + 1;
    QVector<double> spectral(zCount);
    QVector<double> values(zCount);
    for (int localZ = extent[4]; localZ <= extent[5]; ++localZ) {
        const int idx = localZ - extent[4];
        const double datasetZ = origin[2] + (localZ - extent[4]) * spacing[2];
        bool ok = false;
        spectral[idx] = this->spectralAxisValue(datasetZ, &ok);
        if (!ok) {
            spectral[idx] = datasetZ;
        }
        values[idx] = cubeImage->GetScalarComponentAsFloat(localX, localY, localZ, 0);
    }
    // A local curve is current: a backend reply still on its way is not.
    this->m_probeFetch.reset();
    this->applyProbeSpectrum(spectral, values, this->probeVoxel);
}

void vtkWindowCube::remapLiveProbeSpectrum()
{
    if (m_spectrumLiveId.isEmpty() || m_lastProbeValues.isEmpty())
        return;
    // Which channels the values are: the window's own cube (a cut of the dataset starts at its
    // origin and steps by its spacing, as updateProbePlot() places them) or else the dataset's, from
    // its first (a reply of the backend, startProbeSpectrumFetch()).
    const int n = int(m_lastProbeValues.size());
    double origin = 0.0, spacing = 1.0;
    if (auto *cube = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0))) {
        int ext[6];
        double o[3], s[3];
        cube->GetExtent(ext);
        cube->GetOrigin(o);
        cube->GetSpacing(s);
        if (ext[5] - ext[4] + 1 == n) {
            origin = o[2];
            spacing = s[2];
        }
    }
    QVector<double> key(n);
    const QVector<double> at = visivo::spectrumrow::channelPositions(n, origin, spacing);
    for (int i = 0; i < n; ++i) {
        bool ok = false;
        key[i] = this->spectralAxisValue(at[i], &ok);
        if (!ok)
            key[i] = at[i];
    }
    // The values, the pixel and what was saved of it are untouched: only the axis moved. It is
    // shown even when the probe is frozen.
    m_lastProbeKey = key;
    m_lastProbeXLabel = this->spectralAxisTitle().isEmpty() ? u"Spectral axis"_s
                                                            : this->spectralAxisTitle();
    this->updateLiveSpectrumPane(key, m_lastProbeValues, QString(), /*evenIfFrozen=*/true);
}

void vtkWindowCube::requestProbeSpectrumFromBackend()
{
    if (this->remoteDatasetId.isEmpty() || this->remoteBackendUrl.isEmpty())
        return;   // nothing to ask: the window's own cube is all there is
    // The curve kept by Keep (+) (and for the promotion when the tool
    // ends on a frozen probe) is another pixel's until the reply lands: it is
    // dropped, so neither can save pixel A's spectrum for a click on B.
    if (!this->m_lastProbeValues.isEmpty()
        && (this->m_lastProbeVoxel[0] != this->probeVoxel[0]
            || this->m_lastProbeVoxel[1] != this->probeVoxel[1])) {
        this->m_lastProbeKey.clear();
        this->m_lastProbeValues.clear();
        this->syncRowChrome();   // Keep (+) waits for the reply
    }
    if (const auto start = this->m_probeFetch.request({ this->probeVoxel[0], this->probeVoxel[1] }))
        this->startProbeSpectrumFetch(*start);
}

void vtkWindowCube::startProbeSpectrumFetch(const visivo::ProbeFetchGate::Start &start)
{
    const QString url = this->remoteBackendUrl;
    const QString token = this->remoteBackendToken;
    const QString sessionId = this->remoteSessionId;
    const QString datasetId = this->remoteDatasetId;
    // Owned by the window: deleted with it if it closes first, and then the
    // reply is never read.
    auto *watcher = new QFutureWatcher<BackendSpectrumResult>(this);
    QObject::connect(watcher, &QFutureWatcher<BackendSpectrumResult>::finished, this,
                     [this, watcher, start]() {
        const BackendSpectrumResult r = watcher->result();
        watcher->deleteLater();
        std::optional<visivo::ProbePixel> wanted;
        if (this->probeValid && this->probeModeActive)
            wanted = visivo::ProbePixel{ this->probeVoxel[0], this->probeVoxel[1] };
        const visivo::ProbeFetchGate::Done done = this->m_probeFetch.finished(start, wanted);
        if (done.next)
            this->startProbeSpectrumFetch(*done.next);
        if (!done.apply)
            return;   // the cursor has moved on: the next reply is the one to show
        if (!r.valid || r.values.isEmpty()) {
            this->statusBar()->showMessage(
                    u"No spectrum at pixel (%1, %2): %3"_s.arg(start.pixel[0]).arg(start.pixel[1])
                            .arg(r.error.isEmpty() ? u"the backend sent none."_s : r.error),
                    4000);
            return;
        }
        // The same spectral axis as a spectrum read from the window's own
        // cube, so a curve does not change units when the full cube arrives.
        QVector<double> spectral(r.values.size());
        for (int z = 0; z < spectral.size(); ++z) {
            bool ok = false;
            spectral[z] = this->spectralAxisValue(z, &ok);
            if (!ok)
                spectral[z] = z;
        }
        this->applyProbeSpectrum(spectral, r.values,
                                 { start.pixel[0], start.pixel[1], this->probeVoxel[2] },
                                 /*fetched=*/true);
    });
    watcher->setFuture(QtConcurrent::run([url, token, sessionId, datasetId, start]() {
        BackendClient client(url, token);
        client.setSessionId(sessionId);
        return client.spectralProbe(datasetId, start.pixel[0], start.pixel[1]);
    }));
}

void vtkWindowCube::applyProbeSpectrum(const QVector<double> &spectral,
                                       const QVector<double> &values,
                                       const std::array<int, 3> &voxel, bool fetched)
{
    // #5b: the live preview is rendered IN A PANE (the "Spectrum at the probe (live)" product), never a
    // floating window that would cover the very slice being hovered. Build the WCS pixel
    // label for the pane header + provenance, then push the data into the live pane.
    QString wcsLabel;
    {
        QString axis0 = this->remoteFormatAxisCoordinate(0, voxel[0]);
        QString axis1 = this->remoteFormatAxisCoordinate(1, voxel[1]);
        if (this->remoteHasCelestialAxes()) {
            // A pixel off the projection has no sky position: none is written.
            double frameX = std::numeric_limits<double>::quiet_NaN(), frameY = frameX;
            this->remoteFrameSkyAt(voxel[0], voxel[1], frameX, frameY);
            // Five decimals in degrees (0.04″): a line of sight's provenance must
            // name its pixel; the readout's two (36″) span several.
            constexpr double kPixelPrecisionSpan = 4e-4;
            axis0 = this->formatRemoteOverlayCoordinate(0, frameX, kPixelPrecisionSpan);
            axis1 = this->formatRemoteOverlayCoordinate(1, frameY, kPixelPrecisionSpan);
        }
        wcsLabel = u"%1=%2  %3=%4"_s.arg(this->selectedFrameAxisTitle(0), axis0,
                                         this->selectedFrameAxisTitle(1), axis1);
    }

    // Remember this spectrum so Keep (+) can promote it to a stable product.
    // Whether it is kept is read from the products (same pixel, same numbers), so a repeat reply
    // for the frozen pixel and a return to a pixel kept earlier are both "kept".
    const bool hadProbeSpectrum = !this->m_lastProbeValues.isEmpty();
    const bool wasKept = this->probeCurveKept();
    this->m_lastProbeKey = spectral;
    this->m_lastProbeValues = values;
    this->m_lastProbeXLabel = this->spectralAxisTitle().isEmpty() ? u"Spectral axis"_s
                                                                  : this->spectralAxisTitle();
    this->m_lastProbeYLabel = this->intensityAxisLabel();
    this->m_lastProbeContext = wcsLabel;
    this->m_lastProbeVoxel = voxel;

    // Keep (+) follows the probed curve and whether it is kept; this runs on every probe update
    // (2-D moves and 3-D picks), so the row chrome is refreshed only when that changed.
    if (wasKept != this->probeCurveKept() || !hadProbeSpectrum)
        this->syncRowChrome();

    const QString pixelLabel = u"px (%1, %2)"_s.arg(voxel[0]).arg(voxel[1]);
    this->updateLiveSpectrumPane(spectral, values, pixelLabel, /*evenIfFrozen=*/fetched);
    if (fetched && this->probeFrozen)
        this->updateLiveSpectrumHeader();   // the header named the pixel before its curve came
}

void vtkWindowCube::extractSpectrumAtCurrentProbe()
{
    if (this->isBusy()) {
        return;
    }

    if (!this->probeValid) {
        this->statusBar()->showMessage(u"Probe a point in the 2D view first."_s, 2000);
        return;
    }

    this->updateProbePlot();
}

void vtkWindowCube::setProbeModeActive(bool active)
{
    this->probeModeActive = active;
    if (active) {
        this->ensureSliceForTools();   // a moment pane becomes the slice to probe
        // Give the 2-D Slice pane the focus first, exactly as the 3-D picker does
        // for its own view: otherwise the pane container swallows the activating
        // press and the user has to click the slice once just to wake it, which
        // reads as "the tool did nothing".
        for (int i = 0; i < 4; ++i)
            if (m_slots[i].view.kind == ViewId::Slice2D && m_slots[i].frame
                && m_slots[i].frame->isVisible()) {
                this->setActivePane(i);
                break;
            }
        // The tool armed before is off already: the pointer group turned it off first (#968).
    }
    if (auto *w2d = this->active2dWidget()) w2d->setCursor(active ? Qt::CrossCursor : Qt::ArrowCursor);
    // NOT cleared before the teardown below: stopLiveSpectrum() reads probeFrozen
    // to decide whether the spectrum was a deliberate pick worth keeping.
    if (active)
        this->probeFrozen = false;

    if (!active) {
        this->m_probeFetch.reset();
        this->sliceProbeHorizontalActor->VisibilityOff();
        this->sliceProbeVerticalActor->VisibilityOff();
        this->momentProbeHorizontalActor->VisibilityOff();
        this->momentProbeVerticalActor->VisibilityOff();
        this->stopLiveSpectrum();   // #5b: drop the transitory live pane + tree entry
        this->probeFrozen = false;
        if (this->active2dWin()) {
            this->active2dWin()->Render();
        }
        return;
    }

    this->startLiveSpectrum();   // #5b: place the live spectrum in a pane (not a window)

    if (!this->probeValid) {
        auto *imageData = this->viewingSlice()
                ? vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0))
                : vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
        if (imageData) {
            int extent[6];
            imageData->GetExtent(extent);
            this->probeValid = true;
            const auto [cx, cy] = this->probePixelOfSample(imageData, (extent[0] + extent[1]) / 2,
                                                           (extent[2] + extent[3]) / 2);
            this->probeVoxel = { cx, cy, this->clampRemoteSliceIndex(ui->spinSlice->value() - 1) };
        }
    }

    this->refreshProbeOverlay();
    auto *currentImage = this->viewingSlice()
            ? vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0))
            : vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
    this->updateProbeReadout(currentImage);
    this->updateProbePlot();
}

void vtkWindowCube::regionDraftPress(vtkRenderWindow *win, int displayX, int displayY)
{
    if (!win || this->regionMode == RegionMode::None || this->isBusyForPvInteraction()
        || this->m_lassoEditActive) {
        return;
    }
    // A draft whose pane went away is dropped; a polygon open on another
    // view keeps its clicks there; a new draft belongs to the view it starts
    // on (the slice, or a Product pane, #355).
    if (this->regionDraftOrphaned()) {
        this->clearRegion();
    }
    if (this->regionDragging && this->regionDraftWin() != win) {
        return;
    }
    if (!this->regionDragging) {
        this->m_regionDraftWin = win;
    }
    this->m_regionFocusWin = win;
    this->m_regionOutsidePress.reset();
    if (this->updateRegionFromDisplayPosition(displayX, displayY)) {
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
                    win->Render();
                }
                return;
            } else if (this->regionPolygonVertices.empty()
                       || this->regionPolygonVertices.back() != this->regionCurrentVoxel) {
                this->regionPolygonVertices.push_back(this->regionCurrentVoxel);
                this->ignoreNextPolygonRelease = true;
            }
            this->regionValid = !this->regionPolygonVertices.empty();
        } else {
            this->regionAnchorVoxel = this->regionCurrentVoxel;
            this->regionPressDisplay = { displayX, displayY };
            this->regionDragging = true;
            this->regionValid = true;
        }
        this->refreshRegionOverlay();
        win->Render();
    } else {
        this->noteRegionPressOutsideData(displayX, displayY);
    }
}
