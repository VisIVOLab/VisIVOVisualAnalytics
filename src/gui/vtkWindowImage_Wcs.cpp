#include "vtkWindowImage.h"

#include "CameraFraming.h"
#include "ui_vtkWindowImage.h"
#include "CubeWcsUtil.h"
#include "CubeViewportGeometry.h"
#include "AstroUtils.h"
#include "ColourBarLayout.h"
#include "WcsAxisTicks.h"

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
#include "ProfileWidget.h"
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

#include <vtkRenderWindowInteractor.h>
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
using namespace CubeWcs;
using namespace CubeGeom;  // shared viewport-geometry helpers (deduplicated)

// ── WCS / celestial-axis overlay + coordinate formatting ─────────────────────
// Extracted verbatim from vtkWindowImage.cpp. Geometry helpers come from
// CubeGeom; shared axis/coordinate-format helpers from CubeWcs (CubeWcsUtil).
// hideCustomWcsOverlay / isImageExtentUsable stay duplicated here (also used by
// the layer code in main; not yet identical enough to share).

namespace {
constexpr int overlayTickCount = 5;
constexpr double kWcsRightGutterMin = 34.0;   ///< the right margin of the plain view, in pixels

bool isImageExtentUsable(vtkImageData *imageData);
void hideCustomWcsOverlay(vtkAxisActor2D *xAxis, vtkAxisActor2D *yAxis, vtkTextActor *xTitle,
                          vtkTextActor *yTitle,
                          const std::vector<vtkSmartPointer<vtkTextActor>> &xTicks,
                          const std::vector<vtkSmartPointer<vtkTextActor>> &yTicks);

bool isImageExtentUsable(vtkImageData *imageData)
{
    if (!imageData) {
        return false;
    }
    int extent[6];
    imageData->GetExtent(extent);
    return extent[1] > extent[0] && extent[3] > extent[2];
}

void hideCustomWcsOverlay(vtkAxisActor2D *xAxis, vtkAxisActor2D *yAxis, vtkTextActor *xTitle,
                          vtkTextActor *yTitle,
                          const std::vector<vtkSmartPointer<vtkTextActor>> &xTicks,
                          const std::vector<vtkSmartPointer<vtkTextActor>> &yTicks)
{
    if (xAxis) {
        xAxis->VisibilityOff();
    }
    if (yAxis) {
        yAxis->VisibilityOff();
    }
    if (xTitle) {
        xTitle->VisibilityOff();
    }
    if (yTitle) {
        yTitle->VisibilityOff();
    }
    for (const auto &actor : xTicks) {
        if (actor) {
            actor->VisibilityOff();
        }
    }
    for (const auto &actor : yTicks) {
        if (actor) {
            actor->VisibilityOff();
        }
    }
}





}  // namespace

CubeGeom::ImageGutter vtkWindowImage::wcsGutter(const int size[2]) const
{
    CubeGeom::ImageGutter gutter;
    gutter.left = visivo::yAxisGutterUsed(this->wcsLeftGutter, size[0]);
    // The plain view ends its last x label at the tick (#516). A panel's renderer clips what
    // is past its viewport, so there the margin is measured: half the widest x label (#776).
    gutter.right = this->panelsActive()
            ? visivo::yAxisGutterUsed(this->wcsRightGutter, size[0], kWcsRightGutterMin)
            : kWcsRightGutterMin;
    gutter.bottom = 58.;
    gutter.top = 28.;
    // A panel's picture and its bottom axis labels stand at the middle of the panel: the box
    // between the gutters moves down so that what is drawn above and below the picture (half
    // the top label, the x labels and title) leaves equal margins, as in the cube's panes (#846).
    // Until the overlay has measured them, the gutter's own room stands for it.
    if (this->panelsActive()) {
        const bool measured = m_wcsDrawn.bottom > 0.0;
        const double down = visivo::colourbar::blockDownShift(
                { gutter.left, gutter.right, gutter.bottom, gutter.top },
                measured ? m_wcsDrawn.bottom : gutter.bottom, measured ? m_wcsDrawn.top : 0.0, 0.0);
        gutter.bottom += down;
        gutter.top -= down;
    }
    return gutter;
}

void vtkWindowImage::fitImageView()
{
    auto *renderWindow = ui && ui->vtk ? ui->vtk->renderWindow() : nullptr;
    auto *renderer = renderWindow ? renderWindow->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!renderer)
        return;
    const int *size = renderer->GetSize();
    double bounds[6] = { 1.0, -1.0, 1.0, -1.0, 1.0, -1.0 };
    if (this->stack) {
        this->stack->GetBounds(bounds);
        this->coverWholeImage(bounds);
    }
    // Panels fit their own frames; with the axes off the picture may have the whole view.
    const bool fitted = this->showWcsAxes && !this->panelsActive() && this->stack
            && CubeGeom::fitBoundsInGutter(renderer, bounds, this->wcsGutter(size));
    if (!fitted) {
        if (this->m_viewportLodEnabled && this->stack)
            renderer->ResetCamera(bounds);   // the visible props hold only the loaded tiles
        else
            renderer->ResetCamera();
    }
    renderer->ResetCameraClippingRange();
    this->m_fittedPose = this->imageCameraPose();
}

bool vtkWindowImage::refitImageViewIfUntouched()
{
    const LinkedCameraSync::Pose pose = this->imageCameraPose();
    const double scale = this->m_fittedPose.parallelScale;
    // Near, not equal: leaving the panels puts the plain camera back by arithmetic.
    const auto near = [scale](double a, double b) { return std::abs(a - b) <= 1e-6 * scale; };
    if (this->panelsActive() || !(scale > 0.0) || !near(pose.parallelScale, scale)
        || !near(pose.focalPoint[0], this->m_fittedPose.focalPoint[0])
        || !near(pose.focalPoint[1], this->m_fittedPose.focalPoint[1]))
        return false;
    this->fitImageView();
    if (this->imageCameraPose() == pose)
        return false;
    // The window's own move: not one to send to the linked cubes or to stream tiles for.
    this->m_lodCameraWatch.adopt(this->imageCameraPose());
    // Not adopt(): a send already waiting (the user's "r") still goes, with this pose.
    this->m_linkCameraTracker.refit(this->imageCameraPose());
    return true;
}

void vtkWindowImage::coverWholeImage(double bounds[6]) const
{
    // A zoomed tiled image keeps only the tiles on screen (viewport LOD): the whole picture
    // is the full grid, whose world is its 0-based pixels.
    if (!this->m_viewportLodEnabled || this->m_lodFullWidth <= 1 || this->m_lodFullHeight <= 1)
        return;
    bounds[0] = std::min(bounds[0], 0.0);
    bounds[1] = std::max(bounds[1], this->m_lodFullWidth - 1.0);
    bounds[2] = std::min(bounds[2], 0.0);
    bounds[3] = std::max(bounds[3], this->m_lodFullHeight - 1.0);
}

void vtkWindowImage::resetImageView()
{
    if (this->panelsActive())
        this->refitPanelsToPictures();
    else
        this->fitImageView();
    // The frame tells the camera moved: linked views and the tile stream follow.
    this->vtkRender();
}

bool vtkWindowImage::onImageChar(vtkObject *caller, unsigned long, void *)
{
    auto *iren = vtkRenderWindowInteractor::SafeDownCast(caller);
    if (!iren
        || !visivo::framing::isCameraResetKey(iren->GetKeyCode(),
                                              iren->GetControlKey() || iren->GetAltKey()))
        return false;
    this->resetImageView();
    return true;   // the style's own "r" never sees it
}

void vtkWindowImage::noteWcsDrawn(double left, double bottom, double top)
{
    // Two pixels either way (the label positions are truncated to whole pixels) are not worth
    // moving the plots for, and a tighter limit lets a relayout and a re-measure chase each other
    // by a pixel. The block's margins differ by as much as the figure kept: a slack of 4 left a
    // panel 4 px off centre, 2 leaves at most 2.
    constexpr double kSlack = 2.0;
    if (std::abs(left - m_wcsDrawn.left) <= kSlack && std::abs(bottom - m_wcsDrawn.bottom) <= kSlack
        && std::abs(top - m_wcsDrawn.top) <= kSlack)
        return;
    m_wcsDrawn = { left, bottom, top };
    if (this->panelsActive())
        QTimer::singleShot(0, this, [this]() { this->layoutPanels(); });
}

void vtkWindowImage::updateWcsOverlay()
{
    if (this->suspendHeavyOverlayUpdates) {
        return;
    }
    if (!this->wcsOverlayInitialized) {
        qDebug().noquote() << QStringLiteral("[wcs-overlay] vtkWindowImage not initialized yet");
        return;
    }

    if (!ui || !ui->vtk) {
        qDebug().noquote() << QStringLiteral("[wcs-overlay] vtkWindowImage missing ui/ui->vtk ui=%1 vtk=%2")
                                      .arg(reinterpret_cast<quintptr>(ui), 0, 16)
                                      .arg(reinterpret_cast<quintptr>(ui ? ui->vtk : nullptr), 0, 16);
        return;
    }

    auto *renderWindow = ui->vtk->renderWindow();
    auto *rendererCollection = renderWindow ? renderWindow->GetRenderers() : nullptr;
    auto *renderer = rendererCollection ? rendererCollection->GetFirstRenderer() : nullptr;
    auto *imageData = this->layers ? this->layers->getImageData(this->layers->getMasterIndex()) : nullptr;
    if (!renderWindow || !renderer || !this->overlayXAxis.GetPointer() || !this->overlayYAxis.GetPointer()
        || !this->overlayXTitleActor.GetPointer() || !this->overlayYTitleActor.GetPointer()) {
        qDebug().noquote()
                << QStringLiteral("[wcs-overlay] vtkWindowImage missing objects renderer=%1 renderWindow=%2 xAxis=%3 yAxis=%4 xTitle=%5 yTitle=%6 image=%7")
                           .arg(reinterpret_cast<quintptr>(renderer), 0, 16)
                           .arg(reinterpret_cast<quintptr>(renderWindow), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->overlayXAxis.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->overlayYAxis.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->overlayXTitleActor.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->overlayYTitleActor.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(imageData), 0, 16);
        return;
    }
    if (!isImageExtentUsable(imageData)) {
        qDebug().noquote()
                << QStringLiteral("[wcs-overlay] remote image extent not ready x=%1..%2 y=%3..%4")
                           .arg(imageData ? imageData->GetExtent()[0] : -1)
                           .arg(imageData ? imageData->GetExtent()[1] : -1)
                           .arg(imageData ? imageData->GetExtent()[2] : -1)
                           .arg(imageData ? imageData->GetExtent()[3] : -1);
        this->invalidateWcsOverlayCache();
        this->clipCatalogueOverlays(nullptr);
        hideCustomWcsOverlay(this->overlayXAxis, this->overlayYAxis, this->overlayXTitleActor,
                             this->overlayYTitleActor, this->overlayXTickActors,
                             this->overlayYTickActors);
        return;
    }
    this->setWcsOverlayVisible(this->showWcsAxes);
    if (!this->showWcsAxes || !renderer || !imageData) {
        this->clipCatalogueOverlays(nullptr);
        return;
    }
    this->ensureOverlayTickActors(renderer);
    if (this->overlayXTickActors.size() < overlayTickCount
        || this->overlayYTickActors.size() < overlayTickCount) {
        qDebug().noquote()
                << QStringLiteral("[wcs-overlay] vtkWindowImage tick actors incomplete x=%1 y=%2")
                           .arg(this->overlayXTickActors.size())
                           .arg(this->overlayYTickActors.size());
        return;
    }

    // The axes run along the frame of the view, not the image: the camera
    // rectangle, so zoomed out or panned past the image (or over a larger layer
    // the master's pixel grid reaches) the ticks go on (issue #575).
    // The axes run past the image only once the file's projection is known: the
    // linear plane they would read until then is right inside the image and
    // wrong far from it. The header is asked for here (off the GUI thread) and
    // the axes redraw when it arrives.
    this->requestSkyHeader();
    const bool projected = !this->remoteHasCelestialAxes() || this->m_linkSky.ready() != nullptr;
    const auto visible = computeVisibleImageBounds2D(renderer, imageData, /*clampToImage=*/!projected);
    if (!visible.valid || std::abs(visible.xmax - visible.xmin) < 1.0
        || std::abs(visible.ymax - visible.ymin) < 1.0) {
        qDebug().noquote()
                << QStringLiteral("[wcs-overlay] visible bounds not ready x=%1..%2 y=%3..%4")
                           .arg(visible.xmin, 0, 'g', 12)
                           .arg(visible.xmax, 0, 'g', 12)
                           .arg(visible.ymin, 0, 'g', 12)
                           .arg(visible.ymax, 0, 'g', 12);
        this->invalidateWcsOverlayCache();
        this->clipCatalogueOverlays(nullptr);
        hideCustomWcsOverlay(this->overlayXAxis, this->overlayYAxis, this->overlayXTitleActor,
                             this->overlayYTitleActor, this->overlayXTickActors,
                             this->overlayYTickActors);
        return;
    }

    const int *size = renderer->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0) {
        return;
    }

    const std::array<double, 4> visibleBounds = { visible.xmin, visible.xmax, visible.ymin, visible.ymax };
    const std::array<int, 2> viewportSize = { size[0], size[1] };
    const int currentFrame = this->selectedWcsFrame();
    const int currentFormat = this->useSexagesimalWcsFormat ? 1 : 0;
    // The camera's time stamp is part of the key: the axes follow the image on
    // screen, so a pan that leaves the whole image visible still moves them.
    const unsigned long camMTime = renderer->GetActiveCamera()->GetMTime();
    // Every layer is placed on the master's pixel grid, so its WCS is the one the
    // axes read; a master image that is replaced or reloaded redraws them.
    const unsigned long imageMTime = imageData->GetMTime();
    if (visibleBounds == this->lastOverlayVisibleBounds && viewportSize == this->lastOverlayViewportSize
        && camMTime == this->lastOverlayCameraMTime && imageData == this->lastOverlayImage
        && imageMTime == this->lastOverlayImageMTime
        && currentFrame == this->lastRenderedWcsFrame && currentFormat == this->lastRenderedWcsFormat) {
        // setWcsOverlayVisible above showed every label again: thin them as
        // they were, or an unchanged view drew them all, overlapping (#544).
        CubeWcs::thinXTickLabels(renderer, this->overlayXTickActors, this->lastOverlayXAxisPx,
                                 1.0, /*skipFirst=*/false);
        this->applyYTickStride();
        return;
    }
    this->lastOverlayVisibleBounds = visibleBounds;
    this->lastOverlayViewportSize = viewportSize;
    this->lastOverlayCameraMTime = camMTime;
    this->lastOverlayImage = imageData;
    this->lastOverlayImageMTime = imageMTime;
    this->lastRenderedWcsFrame = currentFrame;
    this->lastRenderedWcsFormat = currentFormat;

    constexpr double leftMargin = 168.;
    // The axes run along the frame of the view once the projection is known:
    // every tick reads the coordinate under it (the camera's world position,
    // through the WCS), whether the image is there or not. Until then they follow
    // the image, as they always did. The same frame the cube's slice overlay uses
    // (CubeGeom::axisFrameFor, but that one stops at the image's border); this
    // viewer has no colour-bar column, so its gutter is the room the labels need.
    const CubeGeom::ImageGutter gutter = this->wcsGutter(size);
    const CubeGeom::AxisFrame frame =
            CubeGeom::axisFrameFor(size, renderer->GetActiveCamera(), imageData, gutter,
                                    16., /*spanViewport=*/projected);
    if (!frame.valid) {
        // The pane is too small for the gutter and any room to label.
        this->invalidateWcsOverlayCache();
        this->clipCatalogueOverlays(nullptr);
        hideCustomWcsOverlay(this->overlayXAxis, this->overlayYAxis, this->overlayXTitleActor,
                             this->overlayYTitleActor, this->overlayXTickActors,
                             this->overlayYTickActors);
        return;
    }
    const double axisX = frame.left;
    const double xRight = frame.right;
    const double bottomMargin = frame.bottom;
    const double yTop = frame.top;
    // The voxel range the two ends of each axis stand for.
    const double axXmin = frame.xmin;
    const double axXmax = frame.xmax;
    const double axYmin = frame.ymin;
    const double axYmax = frame.ymax;
    // The outlines over the image stop at this frame, as the axes do. A panel's viewport
    // clips its own, and its frame is the first panel's only (#916).
    const std::array<double, 4> worldFrame = { axXmin, axXmax, axYmin, axYmax };
    this->clipCatalogueOverlays(this->panelsActive() ? nullptr : &worldFrame);
    configureAxisActor(this->overlayXAxis, axisX, bottomMargin, xRight, bottomMargin, true);
    configureAxisActor(this->overlayYAxis, axisX, yTop, axisX, bottomMargin, true);
    this->overlayXAxis->SetTitle("");
    this->overlayXTitleActor->SetInput(this->remoteOverlayAxisTitle(0).toStdString().c_str());
    placeInViewport(this->overlayXTitleActor, (axisX + xRight) / 2,
                    static_cast<int>(bottomMargin / 2.0) - 2);
    this->overlayYAxis->SetTitle("");
    this->overlayYTitleActor->SetInput(this->remoteOverlayAxisTitle(1).toStdString().c_str());
    placeInViewport(this->overlayYTitleActor, static_cast<int>(leftMargin / 3.0),
                    (bottomMargin + yTop) / 2);

    bool xOk = false;
    const double xMin = this->remoteVoxelToWcs(0, axXmin, &xOk);
    const double xMax = this->remoteVoxelToWcs(0, axXmax, &xOk);
    bool yOk = false;
    const double yMin = this->remoteVoxelToWcs(1, axYmin, &yOk);
    const double yMax = this->remoteVoxelToWcs(1, axYmax, &yOk);
    this->overlayXAxis->SetRange(xOk ? xMin : axXmin, xOk ? xMax : axXmax);
    this->overlayYAxis->SetRange(yOk ? yMax : axYmax, yOk ? yMin : axYmin);
    this->overlayXAxis->LabelVisibilityOff();
    this->overlayYAxis->LabelVisibilityOff();
    this->overlayXAxis->VisibilityOn();
    this->overlayYAxis->VisibilityOn();
    this->overlayXTitleActor->VisibilityOn();
    this->overlayYTitleActor->VisibilityOn();
    // Each axis is read along its own edge, not on the diagonal: in another
    // frame than the native one both pixel axes move both coordinates
    // (WcsAxisTicks.h).
    //
    // A sky position goes through the file's own projection (remoteNativeSkyAt),
    // so a tick far from the reference pixel reads the true coordinate, and one
    // off the projection (outside a SIN disc, beyond a pole) is left blank
    // rather than printed as a coordinate that is nowhere.
    struct TickRead
    {
        bool ok{ false };
        double x{ 0.0 };   ///< the displayed frame's first coordinate
        double y{ 0.0 };   ///< and its second
    };
    const bool sky = this->remoteHasCelestialAxes();
    const auto readAt = [this, sky](const visivo::AxisVoxel &at) {
        TickRead read;
        if (!sky) {
            bool okX = false;
            bool okY = false;
            read.x = this->remoteVoxelToWcs(0, at.x, &okX);
            read.y = this->remoteVoxelToWcs(1, at.y, &okY);
            read.ok = true;
            return read;
        }
        double lon = 0.0;
        double lat = 0.0;
        if (!this->remoteNativeSkyAt(at.x, at.y, lon, lat))
            return read;
        read.x = lon;
        read.y = lat;
        this->convertRemoteCelestialCoordinates(lon, lat, read.x, read.y);
        read.ok = std::isfinite(read.x) && std::isfinite(read.y);
        return read;
    };
    std::array<TickRead, overlayTickCount> xRead;
    std::array<TickRead, overlayTickCount> yRead;
    const auto fractionOf = [](int i) {
        return overlayTickCount == 1 ? 0.0
                                     : static_cast<double>(i)
                        / static_cast<double>(overlayTickCount - 1);
    };
    for (int i = 0; i < overlayTickCount; ++i) {
        xRead[static_cast<std::size_t>(i)] =
                readAt(visivo::xAxisTickVoxel(fractionOf(i), axXmin, axXmax, axYmin));
        yRead[static_cast<std::size_t>(i)] =
                readAt(visivo::yAxisTickVoxel(fractionOf(i), axYmin, axYmax, axXmin));
    }
    // How far each axis runs in the displayed frame (between its outermost
    // labelled ticks), so the labels carry enough decimals for neighbouring
    // ticks to differ. Only a longitude wraps at 360; a length of 300 AU is not 60.
    const auto spanOf = [](const std::array<TickRead, overlayTickCount> &reads, bool lon) {
        const TickRead *first = nullptr;
        const TickRead *last = nullptr;
        for (const TickRead &read : reads) {
            if (!read.ok)
                continue;
            if (!first)
                first = &read;
            last = &read;
        }
        if (!first)
            return -1.0;
        const double a = lon ? first->x : first->y;
        const double b = lon ? last->x : last->y;
        return lon ? visivo::angularAxisSpan(a, b) : std::fabs(a - b);
    };
    const double spanX = sky ? spanOf(xRead, true) : std::fabs(xRead.front().x - xRead.back().x);
    const double spanY = spanOf(yRead, false);
    int yLabelChars = 0;
    for (int i = 0; i < overlayTickCount; ++i) {
        const double t = fractionOf(i);
        const TickRead &xr = xRead[static_cast<std::size_t>(i)];
        const TickRead &yr = yRead[static_cast<std::size_t>(i)];

        this->overlayXTickActors[static_cast<std::size_t>(i)]->SetInput(
                (xr.ok ? this->formatRemoteOverlayCoordinate(0, xr.x, spanX) : QString())
                        .toStdString().c_str());
        // The last x label ends at its tick: centred there, 34 px from the
        // window's edge, it was cut off (#516).
        auto *xProp = this->overlayXTickActors[static_cast<std::size_t>(i)]->GetTextProperty();
        if (i == overlayTickCount - 1)
            xProp->SetJustificationToRight();
        else
            xProp->SetJustificationToCentered();
        placeInViewport(this->overlayXTickActors[static_cast<std::size_t>(i)],
                        static_cast<int>(axisX + t * (xRight - axisX)),
                        static_cast<int>(bottomMargin - 18));

        const QString yLabel =
                yr.ok ? this->formatRemoteOverlayCoordinate(1, yr.y, spanY) : QString();
        yLabelChars = std::max(yLabelChars, int(yLabel.size()));
        this->overlayYTickActors[static_cast<std::size_t>(i)]->SetInput(
                yLabel.toStdString().c_str());
        // The lowest y label sits on the x axis, not across it: centred there,
        // its lower half met the first x label in the corner (issue #516).
        auto *yProp = this->overlayYTickActors[static_cast<std::size_t>(i)]->GetTextProperty();
        if (i == 0)
            yProp->SetVerticalJustificationToBottom();
        else
            yProp->SetVerticalJustificationToCentered();
        placeInViewport(this->overlayYTickActors[static_cast<std::size_t>(i)],
                        static_cast<int>(axisX - 10),
                        static_cast<int>(bottomMargin + t * (yTop - bottomMargin))
                                + (i == 0 ? 2 : 0));
        this->overlayYTickActors[static_cast<std::size_t>(i)]->VisibilityOn();
    }
    // Only as many x labels as fit side by side; this viewer keeps the leftmost
    // one, which sits above the corner (#516) (#544).
    this->lastOverlayXAxisPx = xRight - axisX;
    CubeWcs::thinXTickLabels(renderer, this->overlayXTickActors, this->lastOverlayXAxisPx, 1.0,
                             /*skipFirst=*/false);
    // The y title clears the tick labels, whatever their precision: their
    // width measured as drawn (font 16, and in device pixels on a HiDPI
    // screen), not estimated from a character count, which left it over them.
    double labelWidth = 0.0;
    double labelHeight = 0.0;
    for (auto &tick : this->overlayYTickActors) {
        if (!tick || !tick->GetVisibility())
            continue;
        double bbox[4] = { 0.0, 0.0, 0.0, 0.0 };
        tick->GetBoundingBox(renderer, bbox);
        labelWidth = std::max(labelWidth, bbox[1] - bbox[0]);
        labelHeight = std::max(labelHeight, bbox[3] - bbox[2]);
    }
    // In a short view the y labels would stand on one another: every n-th, or none (#916).
    this->lastOverlayYStride = visivo::yTickLabelStride(yTop - bottomMargin, labelHeight, 4.0,
                                                        overlayTickCount - 1);
    this->applyYTickStride();
    double titleBox[4] = { 0.0, 0.0, 0.0, 0.0 };
    this->overlayYTitleActor->GetBoundingBox(renderer, titleBox);
    const double titleHalf = std::max(9.0, 0.5 * (titleBox[1] - titleBox[0]));
    // Labels wider than the gutter leave no room for the title, which would then
    // sit over them: widen the gutter to the labels and draw the axes again. The same
    // goes for the right margin of a panel, which must hold half the last x label.
    // The two are measured apart: past a projection's edge the y labels can all be blank
    // while the x labels are not.
    if (this->wcsGutterPasses < 2) {
        double xLabelWidth = 0.0;
        for (auto &tick : this->overlayXTickActors) {
            if (!tick || !tick->GetVisibility())
                continue;
            double bbox[4] = { 0.0, 0.0, 0.0, 0.0 };
            tick->GetBoundingBox(renderer, bbox);
            xLabelWidth = std::max(xLabelWidth, bbox[1] - bbox[0]);
        }
        const double used = visivo::yAxisGutterUsed(this->wcsLeftGutter, size[0]);
        const double usedRight = visivo::yAxisGutterUsed(this->wcsRightGutter, size[0],
                                                         kWcsRightGutterMin);
        const visivo::WcsGutterStep step =
                visivo::wcsGutterStep(used, labelWidth, 2.0 * titleHalf, usedRight, xLabelWidth,
                                      size[0], this->panelsActive(), kWcsRightGutterMin);
        if (step.changed) {
            this->wcsLeftGutter = step.left;
            this->wcsRightGutter = step.right;
            this->invalidateWcsOverlayCache();
            // This pass runs at the end of a frame, so what it changes is shown by the next
            // one. A panel's picture is fitted inside the axes' room: fitted again here, with
            // the room the labels asked for, not at the next frame's start, which drew that
            // frame's axes for the old camera and left the first frame with the label cut
            // (#776). The nested redraw reads the refitted camera; one more frame shows it.
            // The plain view's picture too, unless the user has zoomed it (#1068).
            if (this->panelsActive()) {
                this->applyPanelFit(false);
                this->requestWcsOverlayRender();
            } else if (this->refitImageViewIfUntouched()) {
                this->requestWcsOverlayRender();
            }
            this->placeViewHint();   // the plot's left edge moved with the labels
            ++this->wcsGutterPasses;
            this->updateWcsOverlay();
            --this->wcsGutterPasses;
            return;
        }
    }
    const double clearX = labelWidth > 0.0
            ? axisX - 10.0 - labelWidth - 6.0 - titleHalf
            : visivo::yAxisTitleX(axisX, axisX - 74.0, 8.0, yLabelChars, 7.5, 10.0);
    // Just left of the labels, which follow the image: a title kept at the
    // window's edge floated far from an axis that now starts at the image.
    placeInViewport(this->overlayYTitleActor, static_cast<int>(std::max(8.0, clearX)),
                    (bottomMargin + yTop) / 2);

    // The x title goes below the tick labels as they are drawn (issue #516):
    // at a fixed height it sat over them once the labels grew (font 16, and in
    // device pixels on a HiDPI screen).
    // A text actor's bounding box is relative to its own position, so the
    // labels' lowest edge is where they are drawn (18 px under the axis) plus
    // the box's own offset.
    double labelsBottom = bottomMargin - 18.0;
    for (auto &tick : this->overlayXTickActors) {
        if (!tick || !tick->GetVisibility())
            continue;
        double bbox[4] = { 0.0, 0.0, 0.0, 0.0 };
        tick->GetBoundingBox(renderer, bbox);
        if (bbox[3] > bbox[2])
            labelsBottom = std::min(labelsBottom, bottomMargin - 18.0 + bbox[2]);
    }
    double xTitleBox[4] = { 0.0, 0.0, 0.0, 0.0 };
    this->overlayXTitleActor->GetBoundingBox(renderer, xTitleBox);
    const double xTitleHalf = std::max(6.0, 0.5 * (xTitleBox[3] - xTitleBox[2]));
    // Right under the labels, wherever the axis sits: the axis now follows the
    // image, so a fixed fraction of its height left the title far below it.
    // Never lower than the view: the box's own lower edge (its offset from the position is not
    // always half its height, text has a descent) stays a pixel inside it (#916).
    const double xTitleFloor = std::max(xTitleHalf + 1.0, 1.0 - xTitleBox[2]);
    const double xTitleY = std::max(xTitleFloor, labelsBottom - 8.0 - xTitleHalf);
    placeInViewport(this->overlayXTitleActor, (axisX + xRight) / 2, static_cast<int>(xTitleY));
    // What is drawn beyond the picture, as placed above: the y title's far edge, the x title's
    // lower edge, half a label above. The panels centre their block on it.
    this->noteWcsDrawn(axisX - (std::max(8.0, clearX) - titleHalf),
                       bottomMargin - (xTitleY - xTitleHalf), 0.5 * labelHeight);

    qDebug().noquote()
            << QStringLiteral("[wcs-overlay] updated ticks x=%1..%2 y=%3..%4 size=%5x%6 renderer=%7 renderWindow=%8 xAxis=%9 yAxis=%10 xTitle=%11 yTitle=%12 endpoints=(%13,%14)->(%15,%16) outer=%17")
                       .arg(visible.xmin, 0, 'g', 12)
                       .arg(visible.xmax, 0, 'g', 12)
                       .arg(visible.ymin, 0, 'g', 12)
                       .arg(visible.ymax, 0, 'g', 12)
                       .arg(size[0])
                       .arg(size[1])
                       .arg(reinterpret_cast<quintptr>(renderer), 0, 16)
                       .arg(reinterpret_cast<quintptr>(renderWindow), 0, 16)
                       .arg(reinterpret_cast<quintptr>(this->overlayXAxis.GetPointer()), 0, 16)
                       .arg(reinterpret_cast<quintptr>(this->overlayYAxis.GetPointer()), 0, 16)
                       .arg(reinterpret_cast<quintptr>(this->overlayXTitleActor.GetPointer()), 0, 16)
                       .arg(reinterpret_cast<quintptr>(this->overlayYTitleActor.GetPointer()), 0, 16)
                       .arg(axisX, 0, 'g', 12)
                       .arg(yTop, 0, 'g', 12)
                       .arg(axisX, 0, 'g', 12)
                       .arg(bottomMargin, 0, 'g', 12)
                       .arg(leftMargin, 0, 'g', 12);
}

void vtkWindowImage::applyYTickStride()
{
    // Only labels already shown: the view may have everything off.
    const int stride = this->lastOverlayYStride;
    for (std::size_t i = 0; i < this->overlayYTickActors.size(); ++i) {
        auto &tick = this->overlayYTickActors[i];
        if (tick && tick->GetVisibility())
            tick->SetVisibility(stride > 0 && static_cast<int>(i) % stride == 0);
    }
}

void vtkWindowImage::setWcsOverlayVisible(bool visible)
{
    if (!this->wcsOverlayInitialized) {
        return;
    }
    if (this->legendWCS) {
        this->legendWCS->SetVisibility(false);
    }
    this->overlayXAxis->SetVisibility(visible);
    this->overlayYAxis->SetVisibility(visible);
    this->overlayXTitleActor->SetVisibility(visible);
    this->overlayYTitleActor->SetVisibility(visible);
    for (const auto &actor : this->overlayXTickActors) {
        if (actor) {
            actor->SetVisibility(visible);
        }
    }
    for (const auto &actor : this->overlayYTickActors) {
        if (actor) {
            actor->SetVisibility(visible);
        }
    }
}

void vtkWindowImage::ensureOverlayTickActors(vtkRenderer *renderer)
{
    if (!renderer) {
        return;
    }
    if (this->overlayXTickActors.empty()) {
        for (int i = 0; i < overlayTickCount; ++i) {
            auto actor = vtkSmartPointer<vtkTextActor>::New();
            configureTickLabelActor(actor, false);
            backAxisText(actor, renderer);
            renderer->AddViewProp(actor);
            this->overlayXTickActors.push_back(actor);
        }
    }
    if (this->overlayYTickActors.empty()) {
        for (int i = 0; i < overlayTickCount; ++i) {
            auto actor = vtkSmartPointer<vtkTextActor>::New();
            configureTickLabelActor(actor, true);
            backAxisText(actor, renderer);
            renderer->AddViewProp(actor);
            this->overlayYTickActors.push_back(actor);
        }
    }
}

void vtkWindowImage::invalidateWcsOverlayCache()
{
    this->lastOverlayVisibleBounds = { std::numeric_limits<double>::quiet_NaN(),
                                       std::numeric_limits<double>::quiet_NaN(),
                                       std::numeric_limits<double>::quiet_NaN(),
                                       std::numeric_limits<double>::quiet_NaN() };
    this->lastOverlayViewportSize = { -1, -1 };
    this->lastRenderedWcsFrame = std::numeric_limits<int>::min();
    this->lastRenderedWcsFormat = -1;
}

void vtkWindowImage::applyDefaultWcsFormatForSelectedFrame()
{
    if (this->wcsFormatExplicitlyChosen) {
        return;
    }

    this->useSexagesimalWcsFormat = this->selectedWcsFrame() == WCS_J2000;
    if (this->actionWcsSexagesimal) {
        this->actionWcsSexagesimal->setChecked(this->useSexagesimalWcsFormat);
    }
    if (this->actionWcsDecimal) {
        this->actionWcsDecimal->setChecked(!this->useSexagesimalWcsFormat);
    }
}

void vtkWindowImage::requestWcsOverlayRender()
{
    QMetaObject::invokeMethod(
            this,
            [this]() {
                if (!ui || !ui->vtk || !ui->vtk->renderWindow()) {
                    return;
                }
                this->updateWcsOverlay();
                if (this->probeValid) {
                    this->refreshProbeOverlay();
                }
                ui->vtk->renderWindow()->Render();
                ui->vtk->update();
            },
            Qt::QueuedConnection);
}

void vtkWindowImage::refreshWcsOverlayImmediately()
{
    if (!ui || !ui->vtk || !ui->vtk->renderWindow()) {
        return;
    }
    this->updateWcsOverlay();
    if (this->probeValid) {
        auto *interactor = ui->vtk->renderWindow()->GetInteractor();
        const int *position = interactor ? interactor->GetEventPosition() : nullptr;
        if (position) {
            this->updateProbeFromDisplayPosition(position[0], position[1]);
        } else {
            this->refreshProbeOverlay();
        }
    }
    ui->vtk->renderWindow()->Render();
    ui->vtk->update();
    this->requestWcsOverlayRender();
}

QString vtkWindowImage::currentWcsFrameLabel() const
{
    // X, Y, Z of a simulation are not on the sky: say so instead of naming
    // the frame the menu happens to have selected.
    if (!this->remoteHasCelestialAxes())
        return visivo::linearFrameLabel(this->remoteDatasetCtype[0], this->remoteDatasetCtype[1]);
    const int frame = this->selectedWcsFrame();
    return visivo::displayedFrameLabel(
            this->remoteNativeSkyFrame(),
            frame == WCS_GALACTIC ? visivo::SkyFrame::Galactic
                                  : (frame == WCS_ECLIPTIC ? visivo::SkyFrame::Ecliptic
                                                           : visivo::SkyFrame::Fk5));
}

bool vtkWindowImage::remoteHasWcsAxis(int axis) const
{
    return axis >= 0 && axis < 3 && std::isfinite(this->remoteDatasetCrval[axis])
            && std::isfinite(this->remoteDatasetCrpix[axis])
            && std::isfinite(this->remoteDatasetCdelt[axis])
            && std::abs(this->remoteDatasetCdelt[axis]) > 1e-12;
}

double vtkWindowImage::remoteVoxelToWcs(int axis, double voxelIndex, bool *ok) const
{
    const bool valid = this->remoteHasWcsAxis(axis);
    if (ok) {
        *ok = valid;
    }
    if (!valid) {
        return voxelIndex;
    }

    return this->remoteDatasetCrval[axis]
            + ((voxelIndex + 1.0) - this->remoteDatasetCrpix[axis]) * this->remoteDatasetCdelt[axis];
}

QString vtkWindowImage::remoteFormatAxisCoordinate(int axis, double voxelIndex) const
{
    bool ok = false;
    const double world = this->remoteVoxelToWcs(axis, voxelIndex, &ok);
    if (!ok) {
        return QString::number(voxelIndex, 'g', 12);
    }

    const QString unit = (axis >= 0 && axis < 3) ? this->remoteDatasetCunit[axis].trimmed() : QString();
    if (unit.isEmpty()) {
        return QString::number(world, 'g', 12);
    }
    return u"%1 %2"_s.arg(QString::number(world, 'g', 12), unit);
}

QString vtkWindowImage::remoteAxisTitle(int axis) const
{
    const QString ctype = (axis >= 0 && axis < 3) ? this->remoteDatasetCtype[axis].trimmed() : QString();
    const QString cunit = (axis >= 0 && axis < 3) ? this->remoteDatasetCunit[axis].trimmed() : QString();
    const QString label = visivo::axisTitleFromCtype(ctype, axis);
    return cunit.isEmpty() ? label : u"%1 (%2)"_s.arg(label, cunit);
}

int vtkWindowImage::selectedWcsFrame() const
{
    // None checked (a file in FK4-NO-E, see setSkyFrame) reads as the equatorial
    // slot, as the file is shown unconverted.
    return ui->actionGalactic->isChecked() ? WCS_GALACTIC
            : (ui->actionEcliptic->isChecked() ? WCS_ECLIPTIC : WCS_J2000);
}

visivo::SkyFrame vtkWindowImage::remoteNativeSkyFrame() const
{
    return visivo::skyFrameFromHeader(this->remoteDatasetCtype[0], this->remoteDatasetCtype[1],
                                      this->remoteDatasetRadesys, this->remoteDatasetEquinox);
}

int vtkWindowImage::remoteNativeCelestialFrame() const
{
    return CubeWcs::wcsSystemOf(this->remoteNativeSkyFrame());
}

bool vtkWindowImage::remoteNativeSkyAt(double voxelX, double voxelY, double &lon, double &lat) const
{
    if (!this->remoteHasCelestialAxes())
        return false;
    // The file's own projection and rotation, read from its header as the linked
    // views do; the linear plane about CRPIX is only the fallback (the header has
    // not arrived, or could not be read), and is wrong tens of degrees from the
    // reference pixel.
    // Only what has arrived (requestSkyHeader): a paint or a readout never waits
    // on the backend.
    return visivo::skyproj::pixelToNative(this->m_linkSky.ready(), this->remoteLinearSkyPlane(),
                                          voxelX, voxelY, lon, lat);
}

visivo::skyproj::LinearPlane vtkWindowImage::remoteLinearSkyPlane() const
{
    return { { this->remoteDatasetCrval[0], this->remoteDatasetCrval[1] },
             { this->remoteDatasetCrpix[0], this->remoteDatasetCrpix[1] },
             { this->remoteDatasetCdelt[0], this->remoteDatasetCdelt[1] } };
}

void vtkWindowImage::requestSkyHeader()
{
    if (!this->remoteHasCelestialAxes())
        return;
    // Off the GUI thread, once (and again ten seconds after a failure); cheap
    // when there is nothing to start, so the overlay may call it on every pass.
    this->m_linkSky.request(this->remoteBackendUrl, this->remoteBackendToken,
                            this->remoteSessionId, this->filepath, this, [this]() {
                                // The projected labels replace the linear ones.
                                this->invalidateWcsOverlayCache();
                                this->requestWcsOverlayRender();
                            });
}

void vtkWindowImage::setSkyFrame(const QString &radesys, double equinox)
{
    this->remoteDatasetRadesys = radesys;
    this->remoteDatasetEquinox = equinox;
    QAction *start = nullptr;
    switch (visivo::initialDisplayFrame(this->remoteNativeSkyFrame())) {
    case visivo::SkyFrame::Galactic:
        start = ui->actionGalactic;
        break;
    case visivo::SkyFrame::Ecliptic:
        start = ui->actionEcliptic;
        break;
    case visivo::SkyFrame::Fk5:
        start = ui->actionFK5;
        break;
    default:
        break;   // not on the sky: the frame menu does not apply
    }
    // FK4 without E-terms is shown as written: no other frame to choose, and none
    // of the three is the file's own, so none is checked.
    const bool convertible = visivo::skyFrameConvertible(this->remoteNativeSkyFrame());
    // The actions share an exclusive group: checking one clears the others, and
    // the sidebar's toggle follows.
    if (start && convertible && !start->isChecked()) {
        start->setChecked(true);
    } else if (start && !convertible) {
        // An exclusive group lets go of its checked action only when it is not
        // exclusive for a moment.
        QActionGroup *group = start->actionGroup();
        if (group)
            group->setExclusive(false);
        for (QAction *a : { ui->actionGalactic, ui->actionFK5, ui->actionEcliptic })
            a->setChecked(false);
        if (group)
            group->setExclusive(true);
    }
    const QString why = convertible ? QString()
                                    : u"This file is in FK4 without E-terms (RADESYS = FK4-NO-E): "
                                      u"its coordinates are shown as they are, not converted."_s;
    for (QAction *other : { ui->actionGalactic, ui->actionEcliptic }) {
        other->setEnabled(convertible);
        other->setToolTip(why);
    }
    this->applyDefaultWcsFormatForSelectedFrame();
    this->invalidateWcsOverlayCache();
    this->updateDataStatePanel();
    this->updateSanityPanel();
    this->requestSkyHeader();
    this->requestWcsOverlayRender();
}

bool vtkWindowImage::catalogueBlockedByFrame(const QString &title)
{
    // The axes show an FK4-NO-E file as written and never convert it; a catalogue
    // in J2000 or Galactic cannot be placed on it without a conversion libwcs has
    // no system for, so it is refused rather than placed on the B1950 stand-in.
    if (!this->remoteHasCelestialAxes() || visivo::skyFrameConvertible(this->remoteNativeSkyFrame()))
        return false;
    QMessageBox::warning(this, title,
                         u"This image is in FK4 without E-terms (RADESYS = FK4-NO-E), whose "
                         u"coordinates are not converted: the catalogue overlay cannot be placed "
                         u"on it."_s);
    return true;
}

bool vtkWindowImage::remoteHasCelestialAxes() const
{
    return this->remoteNativeCelestialFrame() >= 0 && this->remoteHasWcsAxis(0)
            && this->remoteHasWcsAxis(1);
}

bool vtkWindowImage::convertRemoteCelestialCoordinates(double nativeX, double nativeY, double &frameX,
                                                       double &frameY) const
{
    frameX = nativeX;
    frameY = nativeY;
    const int nativeFrame = this->remoteNativeCelestialFrame();
    const int targetFrame = this->selectedWcsFrame();
    if (nativeFrame < 0) {
        return false;
    }
    // FK4 without E-terms is not converted (libwcs has no such system).
    if (!visivo::skyFrameConvertible(this->remoteNativeSkyFrame()))
        return true;
    // A B1950 (FK4) image is read at its own equinox; an FK5 one at another
    // equinox than J2000 is precessed to it, even when shown as FK5.
    const double nativeEquinox =
            visivo::skyFrameEquinox(this->remoteNativeSkyFrame(), this->remoteDatasetEquinox);
    if (nativeFrame != targetFrame || nativeEquinox != 2000.0) {
        wcscon(nativeFrame, targetFrame, nativeEquinox, 2000.0, &frameX, &frameY, 2000.0);
    }
    return true;
}

QString vtkWindowImage::formatRemoteOverlayCoordinate(int axis, double value, double axisSpan) const
{
    if (!this->remoteHasCelestialAxes()) {
        return visivo::formatLinearTick(value, axisSpan);
    }
    if (!this->useSexagesimalWcsFormat) {
        return this->formatDegreeCoordinate(value, axisSpan);
    }
    return formatCelestialCoordinate(this->selectedWcsFrame(), axis, value);
}

QString vtkWindowImage::remoteOverlayAxisTitle(int axis) const
{
    if (m_dynamicSpectrumMode) {
        // Beamformed convention: NAXIS1 = TIME, NAXIS2 = FREQUENCY (see
        // hdf5_dynspec.convert_hdf5_to_sidecar_fits and the FITS CTYPE check
        // in ScientificFitsDataset.is_dynamic_spectrum). Inherit the unit
        // from the FITS CUNIT so users with non-default units (e.g.
        // CUNIT2='MHz') see the right label.
        const QString cunit = (axis >= 0 && axis < 3)
                ? this->remoteDatasetCunit[axis].trimmed() : QString();
        const QString base = axis == 0 ? u"Time"_s : u"Frequency"_s;
        return cunit.isEmpty() ? base : u"%1 (%2)"_s.arg(base, cunit);
    }
    if (!this->remoteHasCelestialAxes()) {
        return this->remoteAxisTitle(axis);
    }
    const int frame = this->selectedWcsFrame();
    if (frame == WCS_J2000 || !visivo::skyFrameConvertible(this->remoteNativeSkyFrame())) {
        return visivo::equatorialAxisTitle(axis, this->remoteNativeSkyFrame());
    }
    if (frame == WCS_GALACTIC) {
        return axis == 0 ? u"Galactic Longitude"_s : u"Galactic Latitude"_s;
    }
    return axis == 0 ? u"Ecliptic Longitude"_s : u"Ecliptic Latitude"_s;
}

QString vtkWindowImage::formatDegreeCoordinate(double value, double axisSpan) const
{
    return visivo::formatDegreeTick(value, axisSpan);
}

QString vtkWindowImage::selectedFrameAxisTitle(int axis) const
{
    return this->remoteOverlayAxisTitle(axis);
}
