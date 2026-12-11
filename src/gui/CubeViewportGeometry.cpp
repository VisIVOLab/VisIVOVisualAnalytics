#include "CubeViewportGeometry.h"

#include "Bar3dPlacement.h"
#include "ColourBarLayout.h"
#include "CameraFraming.h"
#include "WcsAxisTicks.h"

#include <vtkCamera.h>
#include <vtkCoordinate.h>
#include <vtkImageData.h>
#include <vtkRenderWindow.h>
#include <vtkProp.h>
#include <vtkPropCollection.h>
#include <vtkRenderer.h>
#include <vtkTextProperty.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <utility>

namespace CubeGeom {

double distance2d(const std::array<int, 2> &a, const std::array<int, 2> &b)
{
    const double dx = static_cast<double>(a[0] - b[0]);
    const double dy = static_cast<double>(a[1] - b[1]);
    return std::sqrt(dx * dx + dy * dy);
}

bool validBounds(const double bounds[6])
{
    return std::isfinite(bounds[0]) && std::isfinite(bounds[1]) && std::isfinite(bounds[2])
            && std::isfinite(bounds[3]) && std::isfinite(bounds[4]) && std::isfinite(bounds[5])
            && bounds[0] <= bounds[1] && bounds[2] <= bounds[3] && bounds[4] <= bounds[5];
}

bool displayPointToWorld(vtkRenderer *renderer, double x, double y, double z, double world[3])
{
    if (!renderer) {
        return false;
    }

    renderer->SetDisplayPoint(x, y, z);
    renderer->DisplayToWorld();
    const double *worldPoint = renderer->GetWorldPoint();
    if (!worldPoint || std::fabs(worldPoint[3]) <= 1e-9) {
        return false;
    }

    world[0] = worldPoint[0] / worldPoint[3];
    world[1] = worldPoint[1] / worldPoint[3];
    world[2] = worldPoint[2] / worldPoint[3];
    return std::isfinite(world[0]) && std::isfinite(world[1]) && std::isfinite(world[2]);
}

bool intersectLineWithBounds(const double p0[3], const double p1[3], const double bounds[6],
                             double entry[3], double exit[3])
{
    double direction[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
    double tMin = 0.0;
    double tMax = 1.0;

    for (int axis = 0; axis < 3; ++axis) {
        const int i0 = axis * 2;
        const int i1 = i0 + 1;
        if (std::fabs(direction[axis]) <= 1e-12) {
            if (p0[axis] < bounds[i0] || p0[axis] > bounds[i1]) {
                return false;
            }
            continue;
        }

        const double invDir = 1.0 / direction[axis];
        double t0 = (bounds[i0] - p0[axis]) * invDir;
        double t1 = (bounds[i1] - p0[axis]) * invDir;
        if (t0 > t1) {
            std::swap(t0, t1);
        }
        tMin = std::max(tMin, t0);
        tMax = std::min(tMax, t1);
        if (tMin > tMax) {
            return false;
        }
    }

    for (int axis = 0; axis < 3; ++axis) {
        entry[axis] = p0[axis] + tMin * direction[axis];
        exit[axis] = p0[axis] + tMax * direction[axis];
    }
    return true;
}

bool computeViewportIntersectionBounds(vtkRenderer *renderer, vtkRenderWindow *window,
                                       const double cubeBounds[6], double bounds[6])
{
    if (!renderer || !window || !validBounds(cubeBounds)) {
        return false;
    }

    const int *size = window->GetSize();
    if (!size || size[0] <= 1 || size[1] <= 1) {
        return false;
    }

    bounds[0] = bounds[2] = bounds[4] = std::numeric_limits<double>::infinity();
    bounds[1] = bounds[3] = bounds[5] = -std::numeric_limits<double>::infinity();
    const std::array<std::pair<double, double>, 9> samples = {{
            { 0.0, 0.0 },
            { static_cast<double>(size[0] - 1), 0.0 },
            { 0.0, static_cast<double>(size[1] - 1) },
            { static_cast<double>(size[0] - 1), static_cast<double>(size[1] - 1) },
            { 0.5 * (size[0] - 1), 0.0 },
            { 0.5 * (size[0] - 1), static_cast<double>(size[1] - 1) },
            { 0.0, 0.5 * (size[1] - 1) },
            { static_cast<double>(size[0] - 1), 0.5 * (size[1] - 1) },
            { 0.5 * (size[0] - 1), 0.5 * (size[1] - 1) },
    }};

    bool hasIntersection = false;
    for (const auto &[x, y] : samples) {
        double nearWorld[3];
        double farWorld[3];
        if (!displayPointToWorld(renderer, x, y, 0.0, nearWorld)
            || !displayPointToWorld(renderer, x, y, 1.0, farWorld)) {
            continue;
        }

        double entry[3];
        double exit[3];
        if (!intersectLineWithBounds(nearWorld, farWorld, cubeBounds, entry, exit)) {
            continue;
        }

        hasIntersection = true;
        for (int axis = 0; axis < 3; ++axis) {
            const int i0 = axis * 2;
            const int i1 = i0 + 1;
            bounds[i0] = std::min(bounds[i0], std::min(entry[axis], exit[axis]));
            bounds[i1] = std::max(bounds[i1], std::max(entry[axis], exit[axis]));
        }
    }

    return hasIntersection && validBounds(bounds);
}

VisibleImageBounds2D computeVisibleImageBounds2D(vtkRenderer *renderer, vtkImageData *imageData,
                                                 bool clampToImage)
{
    VisibleImageBounds2D result;
    if (!renderer || !imageData || !renderer->GetActiveCamera()) {
        return result;
    }

    const int *size = renderer->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0) {
        return result;
    }

    double bounds[6];
    imageData->GetBounds(bounds);
    auto *camera = renderer->GetActiveCamera();
    const double *focalPoint = camera->GetFocalPoint();
    const double halfHeight = camera->GetParallelScale();
    const double halfWidth = halfHeight * static_cast<double>(size[0]) / static_cast<double>(size[1]);

    result.xmin = focalPoint[0] - halfWidth;
    result.xmax = focalPoint[0] + halfWidth;
    result.ymin = focalPoint[1] - halfHeight;
    result.ymax = focalPoint[1] + halfHeight;
    if (clampToImage) {
        result.xmin = std::max(bounds[0], result.xmin);
        result.xmax = std::min(bounds[1], result.xmax);
        result.ymin = std::max(bounds[2], result.ymin);
        result.ymax = std::min(bounds[3], result.ymax);
    }
    result.valid = result.xmin <= result.xmax && result.ymin <= result.ymax;
    return result;
}

bool pointInVisibleBounds(const std::array<double, 2> &point, const VisibleImageBounds2D &visible)
{
    return visible.valid && point[0] >= visible.xmin && point[0] <= visible.xmax && point[1] >= visible.ymin
            && point[1] <= visible.ymax;
}

ImageGutter imageGutter(bool wcsAxesVisible, double rightGutter, double dpr)
{
    ImageGutter g;
    // Every field is in DEVICE pixels; the authored numbers are logical, hence ×dpr.
    if (!wcsAxesVisible) {
        g.left = g.bottom = g.top = 12. * dpr;
    } else {
        g.left *= dpr;
        g.bottom *= dpr;
        g.top *= dpr;
    }
    // `right` is the measured colorbar column (already device px); clamp in device px.
    g.right = std::clamp(rightGutter, 96. * dpr, 600. * dpr);
    return g;   // `right` (the colorbar's) survives the axes being hidden
}

ImageGutter fitGutterToViewport(ImageGutter g, const int size[2])
{
    if (!size || size[0] <= 0 || size[1] <= 0)
        return g;
    const double maxH = 0.5 * size[0];
    if (g.left + g.right > maxH) {
        // The axis column gives way first (down to a fifth of the width): the
        // colour bar's labels were measured and clip if squeezed; tick labels can
        // sit closer. Only then do both shrink together.
        g.left = std::min(g.left, std::max(0.2 * size[0], maxH - g.right));
        if (g.left + g.right > maxH) {
            const double k = maxH / (g.left + g.right);
            g.left *= k;
            g.right *= k;
        }
    }
    const double maxV = 0.4 * size[1];
    if (g.bottom + g.top > maxV) {
        const double k = maxV / (g.bottom + g.top);
        g.bottom *= k;
        g.top *= k;
    }
    return g;
}

ImageGutter fitGutterWithBottomReserve(ImageGutter g, const int size[2], double reserve)
{
    if (!(reserve > 0.))
        return fitGutterToViewport(g, size);
    if (!size || size[0] <= 0 || size[1] <= 0) {
        g.bottom += reserve;
        return g;
    }
    const int rest[2] = { size[0], std::max(1, size[1] - static_cast<int>(std::lround(reserve))) };
    g = fitGutterToViewport(g, rest);
    g.bottom += reserve;
    return g;
}

ImageRect dataAreaFor(const int size[2], vtkImageData *image, const ImageGutter &g)
{
    ImageRect r;
    if (!size || size[0] <= 0 || size[1] <= 0 || !image) {
        return r;
    }
    double b[6];
    image->GetBounds(b);
    if (!validBounds(b)) {
        return r;
    }
    // One formula for the camera fit and every overlay (visivo::colourbar::fitInGutter).
    const visivo::colourbar::PlotRect p = visivo::colourbar::fitInGutter(
            size[0], size[1], { g.left, g.right, g.bottom, g.top }, b[1] - b[0], b[3] - b[2]);
    r.valid = p.valid;
    r.x = p.x;
    r.y = p.y;
    r.width = p.width;
    r.height = p.height;
    return r;
}

ImageGutter centredOnBlock(ImageGutter g, double barsPart, double labelsLeft, double labelsBottom,
                           double labelsTop, double bottomReserve)
{
    const visivo::colourbar::PlotGutter c = visivo::colourbar::centredPlotBlock(
            { g.left, g.right, g.bottom, g.top }, barsPart,
            { labelsLeft, labelsBottom, labelsTop }, bottomReserve);
    g.left = c.left;
    g.right = c.right;
    g.bottom = c.bottom;
    g.top = c.top;
    return g;
}

AxisFrame axisFrameFor(const int size[2], vtkCamera *camera, vtkImageData *image,
                       const ImageGutter &g, double minExtent, bool spanViewport)
{
    AxisFrame f;
    if (!size || size[0] <= 0 || size[1] <= 0 || !camera || !image) {
        return f;
    }
    double b[6];
    image->GetBounds(b);
    if (!validBounds(b)) {
        return f;
    }
    // Parallel projection: one scale for both axes, the focal point at the
    // viewport centre. Each axis is then laid along the image as it sits on
    // screen (visivo::fitAxisToImage), clipped to the gutter.
    const double pxPerUnit = static_cast<double>(size[1]) / (2. * camera->GetParallelScale());
    const double *focal = camera->GetFocalPoint();
    const visivo::AxisFit fx = visivo::fitAxisToImage(size[0], focal[0], pxPerUnit, b[0], b[1],
                                                      g.left, g.right, minExtent, spanViewport);
    const visivo::AxisFit fy = visivo::fitAxisToImage(size[1], focal[1], pxPerUnit, b[2], b[3],
                                                      g.bottom, g.top, minExtent, spanViewport);
    f.valid = fx.valid && fy.valid;
    f.left = fx.screenLo;
    f.right = fx.screenHi;
    f.bottom = fy.screenLo;
    f.top = fy.screenHi;
    f.xmin = fx.worldLo;
    f.xmax = fx.worldHi;
    f.ymin = fy.worldLo;
    f.ymax = fy.worldHi;
    return f;
}

bool fitImageInGutter(vtkRenderer *renderer, vtkImageData *image, const ImageGutter &g,
                      ImageRect *dataArea)
{
    if (!renderer || !image) {
        return false;
    }
    const int *size = renderer->GetSize();
    const ImageRect r = dataAreaFor(size, image, g);   // one formula, shared with the overlays
    if (!r.valid) {
        return false;   // pane too small / bad bounds — leave the camera
    }
    double b[6];
    image->GetBounds(b);
    const double w = std::max(b[1] - b[0], 1e-9);
    const double perPixel = w / r.width;   // recovered from the shared rect

    auto *cam = renderer->GetActiveCamera();
    cam->ParallelProjectionOn();
    cam->SetParallelScale(perPixel * static_cast<double>(size[1]) / 2.);

    // Offset the focal point so the image centre lands at the DATA AREA centre
    // rather than the viewport centre — this is what puts the letterbox bands
    // around the whole group instead of between the image and its own axis.
    const double dxPx = (r.x + r.width / 2.) - static_cast<double>(size[0]) / 2.;
    const double dyPx = (r.y + r.height / 2.) - static_cast<double>(size[1]) / 2.;
    const double cx = (b[0] + b[1]) / 2. - dxPx * perPixel;
    const double cy = (b[2] + b[3]) / 2. - dyPx * perPixel;
    const double cz = (b[4] + b[5]) / 2.;

    double distance = cam->GetDistance();
    if (!std::isfinite(distance) || distance <= 0.) {
        distance = 1.;
    }
    cam->SetFocalPoint(cx, cy, cz);
    cam->SetPosition(cx, cy, cz + distance);
    cam->SetViewUp(0., 1., 0.);
    renderer->ResetCameraClippingRange();

    if (dataArea) {
        *dataArea = r;
    }
    return true;
}

bool fitImageInGutterKeepingView(vtkRenderer *renderer, vtkImageData *image,
                                 const ImageGutter &g, const ImageGutter &previous,
                                 ImageRect *dataArea)
{
    if (!renderer || !image) {
        return false;
    }
    const int *size = renderer->GetSize();
    double centre[2] = { 0., 0. };
    double worldHeight = 0.;
    const bool had = size && size[0] > 0 && size[1] > 0
            && readNormalizedCamera(renderer, dataAreaFor(size, image, previous), centre, worldHeight);
    ImageRect now;
    if (!fitImageInGutter(renderer, image, g, &now)) {
        return false;
    }
    if (dataArea) {
        *dataArea = now;
    }
    double focal[2] = { 0., 0. };
    double scale = 0.;
    if (had && normalizedToFocalScale(size, now, centre, worldHeight, focal, scale)) {
        auto *cam = renderer->GetActiveCamera();
        double f[3] = { 0., 0., 0. };
        double p[3] = { 0., 0., 0. };
        cam->GetFocalPoint(f);
        cam->GetPosition(p);
        f[0] = p[0] = focal[0];
        f[1] = p[1] = focal[1];
        cam->SetFocalPoint(f);
        cam->SetPosition(p);
        cam->SetParallelScale(scale);
        renderer->ResetCameraClippingRange();
    }
    return true;
}

std::optional<std::pair<int, int>> colourbarSpan(const int size[2], const ImageRect &dataArea,
                                                 double dpr)
{
    if (!size || size[1] <= 0 || !dataArea.valid || dataArea.height <= 0. || !(dpr > 0.))
        return std::nullopt;
    // The renderer's y runs up from the bottom of the widget; the widget's runs down.
    const double top = (static_cast<double>(size[1]) - dataArea.y - dataArea.height) / dpr;
    return std::make_pair(static_cast<int>(std::lround(top)),
                          std::max(1, static_cast<int>(std::lround(dataArea.height / dpr))));
}

bool readNormalizedCamera(vtkRenderer *renderer, const ImageRect &dataArea,
                          double dataCenterXY[2], double &worldHeight)
{
    if (!renderer || !dataArea.valid || dataArea.height <= 0.) {
        return false;
    }
    const int *size = renderer->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0) {
        return false;
    }
    auto *cam = renderer->GetActiveCamera();
    if (!cam) {
        return false;
    }
    const double parScale = cam->GetParallelScale();
    if (!(parScale > 0.)) {
        return false;
    }
    double f[3] = { 0., 0., 0. };
    cam->GetFocalPoint(f);
    const double wpp = 2. * parScale / static_cast<double>(size[1]);   // world per device px
    worldHeight = dataArea.height * wpp;
    const double dataCx = dataArea.x + 0.5 * dataArea.width;
    const double dataCy = dataArea.y + 0.5 * dataArea.height;
    dataCenterXY[0] = f[0] + (dataCx - 0.5 * size[0]) * wpp;
    dataCenterXY[1] = f[1] + (dataCy - 0.5 * size[1]) * wpp;
    return true;
}

bool normalizedToFocalScale(const int size[2], const ImageRect &dataArea,
                            const double dataCenterXY[2], double worldHeight,
                            double focalXY[2], double &parallelScale)
{
    if (!size || size[0] <= 0 || size[1] <= 0 || !dataArea.valid || dataArea.height <= 0.) {
        return false;
    }
    if (!std::isfinite(dataCenterXY[0]) || !std::isfinite(dataCenterXY[1]) || !(worldHeight > 0.)) {
        return false;
    }
    const double wpp = worldHeight / dataArea.height;                  // world per device px
    parallelScale = wpp * static_cast<double>(size[1]) / 2.;
    const double dataCx = dataArea.x + 0.5 * dataArea.width;
    const double dataCy = dataArea.y + 0.5 * dataArea.height;
    focalXY[0] = dataCenterXY[0] - (dataCx - 0.5 * size[0]) * wpp;
    focalXY[1] = dataCenterXY[1] - (dataCy - 0.5 * size[1]) * wpp;
    return true;
}

bool reframeForPaneShape(vtkRenderer *renderer, visivo::framing::ViewShape &framed, int widthPx,
                         int heightPx, int bottomInsetPx)
{
    // A pane that is not on screen (parked, collapsed) reports a sliver: not a shape to frame for.
    if (!renderer || widthPx < 16 || heightPx < 16)
        return false;
    vtkCamera *camera = renderer->GetActiveCamera();
    if (!camera)
        return false;
    const visivo::framing::ViewShape now = visivo::framing::shapeOf(widthPx, heightPx, bottomInsetPx);
    visivo::framing::ViewShape before = framed;
    if (before.aspect <= 0.) {
        // Unknown: the render window still holds the size of the last fit, with no strip.
        const int *size = renderer->GetRenderWindow() ? renderer->GetRenderWindow()->GetSize() : nullptr;
        before = { (size && size[0] > 0 && size[1] > 0) ? static_cast<double>(size[0]) / size[1]
                                                        : now.aspect,
                   0.0 };
    }
    framed = now;
    // The strip's share of the height moves the picture up by half of it, so the box sits in
    // the middle of what can be seen. Cheap, and never a move of the user's.
    const double centerY = visivo::framing::windowCenterY(now);
    double center[2];
    camera->GetWindowCenter(center);
    const bool centerMoved = std::abs(center[1] - centerY) > 1e-12;
    if (centerMoved)
        camera->SetWindowCenter(center[0], centerY);
    bool moved = centerMoved;
    if (camera->GetParallelProjection()) {
        const double factor = visivo::framing::parallelScaleFactor(before, now);
        if (std::abs(factor - 1.0) > 1e-12) {
            camera->SetParallelScale(camera->GetParallelScale() * factor);
            moved = true;
        }
    } else {
        const double factor = visivo::framing::distanceFactor(camera->GetViewAngle(), before, now);
        if (std::abs(factor - 1.0) > 1e-12) {
            double position[3], focal[3];
            camera->GetPosition(position);
            camera->GetFocalPoint(focal);
            for (int i = 0; i < 3; ++i)
                position[i] = focal[i] + (position[i] - focal[i]) * factor;
            camera->SetPosition(position);
            moved = true;
        }
    }
    if (moved)
        renderer->ResetCameraClippingRange();
    return moved;
}

bool reframeForPaneShape(vtkRenderer *renderer, double &lastAspect, int widthPx, int heightPx)
{
    visivo::framing::ViewShape framed{ lastAspect, 0.0 };
    const bool moved = reframeForPaneShape(renderer, framed, widthPx, heightPx, 0);
    if (renderer && widthPx >= 16 && heightPx >= 16)
        lastAspect = framed.aspect;
    return moved;
}

std::optional<double> projectedDataRightPx(vtkRenderer *renderer, double widthPx, double heightPx,
                                           const std::optional<Bounds6> &dataBounds)
{
    auto *camera = renderer ? renderer->GetActiveCamera() : nullptr;
    if (!camera)
        return std::nullopt;
    double b[6];
    renderer->ComputeVisiblePropBounds(b);
    const bool propsValid = validBounds(b);
    if (dataBounds && validBounds(dataBounds->data())) {
        for (int axis = 0; axis < 3; ++axis) {
            b[2 * axis] = propsValid ? std::min(b[2 * axis], (*dataBounds)[2 * axis]) : (*dataBounds)[2 * axis];
            b[2 * axis + 1] = propsValid ? std::max(b[2 * axis + 1], (*dataBounds)[2 * axis + 1])
                                         : (*dataBounds)[2 * axis + 1];
        }
    } else if (!propsValid) {
        return std::nullopt;   // nothing visible yet (VTK's empty box is inverted)
    }
    visivo::framing::Camera pose;
    camera->GetPosition(pose.position.data());
    camera->GetFocalPoint(pose.focal.data());
    camera->GetViewUp(pose.viewUp.data());
    pose.viewAngle = camera->GetViewAngle();
    pose.parallel = camera->GetParallelProjection() != 0;
    pose.parallelScale = camera->GetParallelScale();
    return visivo::colourbar::projectedRightPx(pose, { b[0], b[1], b[2], b[3], b[4], b[5] }, widthPx,
                                               heightPx);
}

std::optional<double> DataRightCache::get(vtkRenderer *renderer, double widthPx, double heightPx,
                                          const std::optional<Bounds6> &dataBounds)
{
    auto *camera = renderer ? renderer->GetActiveCamera() : nullptr;
    if (!camera)
        return std::nullopt;
    // What can change the answer without a new frame being asked for: the props and their marks.
    unsigned long long stamp = 0;
    vtkPropCollection *props = renderer->GetViewProps();
    props->InitTraversal();
    while (vtkProp *prop = props->GetNextProp())
        stamp = stamp * 31u + prop->GetMTime() + (prop->GetVisibility() ? 1u : 0u);
    const long long nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now().time_since_epoch())
                                    .count();
    const bool same = renderer == m_renderer && camera->GetMTime() == m_cameraMTime
            && renderer->GetMTime() == m_rendererMTime && stamp == m_propsStamp
            && widthPx == m_width && heightPx == m_height && dataBounds == m_dataBounds
            && m_madeAtMs >= 0
            && nowMs - m_madeAtMs < 1000;
    if (same)
        return m_result;
    m_renderer = renderer;
    m_cameraMTime = camera->GetMTime();
    m_rendererMTime = renderer->GetMTime();
    m_propsStamp = stamp;
    m_width = widthPx;
    m_height = heightPx;
    m_madeAtMs = nowMs;
    m_dataBounds = dataBounds;
    m_result = projectedDataRightPx(renderer, widthPx, heightPx, dataBounds);
    return m_result;
}

}  // namespace CubeGeom
