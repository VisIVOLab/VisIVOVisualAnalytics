#ifndef CameraFraming_h
#define CameraFraming_h

// How far a 3-D camera must move when its pane changes shape, so that the box it frames
// stays in view. Pure maths (no VTK, no Qt), shared by the cube and the particle windows.
//
// VTK's perspective camera keeps a fixed VERTICAL view angle. While the pane is wider than
// tall that is what limits the framing, so a change of width alone moves nothing. Once the
// pane is taller than wide the HORIZONTAL extent limits it: the same camera cuts the box at
// the sides and the user has to dolly out by hand. vtkRenderer::ResetCamera already
// accounts for that; these helpers give the same rule for a camera that is not reset.
//
// A pane can also have a strip at its bottom that hides the render (the channel slider
// floats over the 3-D view). ViewShape carries it as a fraction of the height: the box is
// then framed inside the visible part, and the camera's window centre moves the picture up
// by half the strip so the box sits in the middle of what can be seen. The Python twin of
// these rules is backend/app/render_session/_framing.py (the remote view's camera lives in
// the backend); the numbers in tests/test_camera_framing.cpp and backend/tests/
// test_render_framing.py are the same ones.

#include <algorithm>
#include <array>
#include <cmath>

namespace visivo::framing {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kMinAspect = 1.0 / 50.0;   // a sliver of a pane never drives the camera to infinity
inline constexpr double kMaxAspect = 50.0;

inline double clampAspect(double aspect)
{
    return std::clamp(aspect, kMinAspect, kMaxAspect);
}

/// The view angle (degrees) that limits the framing: the vertical one in a wide pane, the
/// horizontal one (derived from it) in a tall pane. @p aspect is width / height.
inline double limitingViewAngleDeg(double viewAngleDeg, double aspect)
{
    const double a = std::clamp(viewAngleDeg, 1e-3, 179.0) * kPi / 180.;
    const double asp = clampAspect(aspect);
    if (asp >= 1.0)
        return viewAngleDeg;
    return 2.0 * std::atan(std::tan(a * 0.5) * asp) * 180. / kPi;
}

/// Distance from the centre at which a sphere of @p radius just fits the limiting angle.
inline double fitDistance(double radius, double viewAngleDeg, double aspect)
{
    const double lim = limitingViewAngleDeg(viewAngleDeg, aspect) * kPi / 180.;
    return radius / std::sin(std::max(1e-6, lim * 0.5));
}

/// Factor for the camera distance (perspective) when the pane goes from @p oldAspect to
/// @p newAspect: the framing keeps its place relative to the fitted one, so a user's zoom
/// survives and the box is never cut by the change of shape alone. Wide to wide is 1.
inline double distanceFactor(double viewAngleDeg, double oldAspect, double newAspect)
{
    return fitDistance(1.0, viewAngleDeg, newAspect) / fitDistance(1.0, viewAngleDeg, oldAspect);
}

/// Same for a parallel projection, whose parallel scale is half the VERTICAL extent shown.
inline double parallelScaleFactor(double oldAspect, double newAspect)
{
    const auto need = [](double aspect) {
        const double asp = clampAspect(aspect);
        return asp >= 1.0 ? 1.0 : 1.0 / asp;
    };
    return need(newAspect) / need(oldAspect);
}

/// What a pane shows of the 3-D view: its shape and the share of its height covered at the
/// bottom by an overlay (0 for none).
struct ViewShape
{
    double aspect = 1.0;           ///< width / height of the whole pane
    double bottomFraction = 0.0;   ///< covered strip / height, in [0, kMaxBottomFraction]
};

inline constexpr double kMaxBottomFraction = 0.6;   // a strip never takes most of the view

/// The shape of a pane @p widthPx x @p heightPx with @p bottomInsetPx covered at its bottom.
inline ViewShape shapeOf(double widthPx, double heightPx, double bottomInsetPx)
{
    ViewShape s;
    if (!(widthPx > 0.) || !(heightPx > 0.))
        return s;
    s.aspect = clampAspect(widthPx / heightPx);
    s.bottomFraction = std::clamp(bottomInsetPx / heightPx, 0.0, kMaxBottomFraction);
    return s;
}

/// Distance from the centre at which a sphere of @p radius fits the VISIBLE part of a pane:
/// the vertical angle shrinks with the covered strip, the horizontal one is the pane's own.
inline double fitDistance(double radius, double viewAngleDeg, const ViewShape &shape)
{
    const double half = std::tan(std::clamp(viewAngleDeg, 1e-3, 179.0) * kPi / 360.);
    const double vertical = half * (1.0 - std::clamp(shape.bottomFraction, 0.0, kMaxBottomFraction));
    const double horizontal = half * clampAspect(shape.aspect);
    return radius / std::max(1e-6, std::sin(std::atan(std::min(vertical, horizontal))));
}

/// Factor for the camera distance when the pane goes from @p from to @p to: the box keeps its
/// place relative to the fitted one (a user's zoom survives). Generalises the aspect-only form.
inline double distanceFactor(double viewAngleDeg, const ViewShape &from, const ViewShape &to)
{
    return fitDistance(1.0, viewAngleDeg, to) / fitDistance(1.0, viewAngleDeg, from);
}

/// Same for a parallel projection (parallel scale = half the whole pane's vertical extent).
inline double parallelScaleFactor(const ViewShape &from, const ViewShape &to)
{
    const auto need = [](const ViewShape &s) {
        return std::max(1.0 / (1.0 - std::clamp(s.bottomFraction, 0.0, kMaxBottomFraction)),
                        1.0 / clampAspect(s.aspect));
    };
    return need(to) / need(from);
}

/// The camera's vertical window centre (normalised, +1 = the top edge) that puts the middle of
/// the visible part on the camera axis: VTK moves the picture DOWN for a positive value, so
/// the covered strip asks for a negative one.
inline double windowCenterY(const ViewShape &shape)
{
    return -std::clamp(shape.bottomFraction, 0.0, kMaxBottomFraction);
}

/// Where the camera axis crosses a pane of that shape, as a share of its height from the bottom
/// (0.5 with nothing covered): the same framing for a view that casts its own rays (the
/// ray-traced one), which has no window centre to set.
inline double axisFromBottom(const ViewShape &shape)
{
    return (1.0 - windowCenterY(shape)) / 2.0;
}

/// The vertical view angle of a centred frame made @p factor times taller at the same pixel
/// scale: a renderer that can only render centred is asked for such a frame, whose top rows are
/// then cut off, to have the off-axis picture of axisFromBottom().
inline double tallerViewAngleDeg(double viewAngleDeg, double factor)
{
    const double half = std::tan(std::clamp(viewAngleDeg, 1e-3, 179.0) * kPi / 360.);
    return 2.0 * std::atan(half * factor) * 180. / kPi;
}

/// Whether a sphere of @p radius at @p distance lies inside the view (test helper too).
inline bool sphereInView(double radius, double distance, double viewAngleDeg, double aspect)
{
    return distance + 1e-9 >= fitDistance(radius, viewAngleDeg, aspect);
}

inline bool sphereInView(double radius, double distance, double viewAngleDeg, const ViewShape &shape)
{
    return distance + 1e-9 >= fitDistance(radius, viewAngleDeg, shape);
}

/// A Camera menu preset: from the front (looking down -z, y up), turned by @p azimuthDeg about
/// y, then by @p elevationDeg. The view up turns with the elevation, so the top and bottom views
/// have one (vtkCamera::Elevation keeps the old view up, which lies along the line of sight
/// there, issue #1060). The twin of camera_preset in backend/app/render_session/_common.py.
struct PresetAxes
{
    double direction[3];   ///< from the focal point to the camera, unit
    double viewUp[3];      ///< unit, perpendicular to it
};

inline PresetAxes presetAxes(double azimuthDeg, double elevationDeg)
{
    const double a = azimuthDeg * kPi / 180.;
    const double e = elevationDeg * kPi / 180.;
    const double backX = std::sin(a), backZ = std::cos(a);
    return { { std::cos(e) * backX, std::sin(e), std::cos(e) * backZ },
             { -std::sin(e) * backX, std::cos(e), -std::sin(e) * backZ } };
}

/// Whether a typed key asks for the camera to be reset: VTK's own "r" / "R" binding, without
/// Ctrl or Alt (those belong to shortcuts). The cube window answers it with its own framing
/// (the strip and the pane shape), not with VTK's bare ResetCamera.
inline bool isCameraResetKey(char keyCode, bool ctrlOrAlt)
{
    return !ctrlOrAlt && (keyCode == 'r' || keyCode == 'R');
}

/// What one mouse-wheel notch (angle delta 120) zooms every 3-D view by: VTK's camera styles
/// dolly by 1.1^2 for it. Every view that handles the wheel itself uses it (issue #1066).
inline constexpr double kWheelZoomPerNotch = 1.21;

/// The dolly factor of a wheel event: proportional to its angle delta, so the many small
/// steps of a trackpad add up to what one notch of the same total gives.
inline double wheelZoomFactor(double angleDeltaY)
{
    return std::pow(kWheelZoomPerNotch, angleDeltaY / 120.0);
}

/// Where the orientation marker draws the point @p p of its unit triad (world X, Y, Z from
/// the origin) in its corner viewport: x right and y up from the viewport's centre, in the
/// units of @p width and @p height; @p towards is larger for a point nearer the viewer. As
/// VTK's marker does it (the raster views): a 30 degree camera that looks as the view does,
/// fitted to the axes actor's bounds (-1 to 1 on each axis).
struct MarkerPoint
{
    double x = 0.0, y = 0.0, towards = 0.0;
};

inline MarkerPoint markerPoint(const std::array<double, 3> &viewDirection,
                               const std::array<double, 3> &viewUp,
                               const std::array<double, 3> &p, double width, double height)
{
    const auto cross = [](const std::array<double, 3> &a, const std::array<double, 3> &b) {
        return std::array<double, 3>{ a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
                                      a[0] * b[1] - a[1] * b[0] };
    };
    const auto dot = [](const std::array<double, 3> &a, const std::array<double, 3> &b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    };
    const auto unit = [&dot](std::array<double, 3> v) {
        const double n = std::sqrt(dot(v, v));
        for (double &c : v)
            c /= n > 0.0 ? n : 1.0;
        return v;
    };
    const std::array<double, 3> forward = unit(viewDirection);
    const std::array<double, 3> right = unit(cross(forward, viewUp));
    const std::array<double, 3> up = cross(right, forward);
    constexpr double kViewAngle = 30.0;
    const double distance = fitDistance(std::sqrt(3.0), kViewAngle,
                                        height > 0.0 ? width / height : 1.0);
    MarkerPoint out;
    out.towards = -dot(p, forward);
    const double scale = 0.5 * height / std::tan(kViewAngle * kPi / 360.0)
            / (distance - out.towards);
    out.x = dot(p, right) * scale;
    out.y = dot(p, up) * scale;
    return out;
}

}   // namespace visivo::framing

#endif
