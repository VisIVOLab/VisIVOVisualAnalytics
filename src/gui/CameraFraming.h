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

#include <algorithm>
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

/// Whether a sphere of @p radius at @p distance lies inside the view (test helper too).
inline bool sphereInView(double radius, double distance, double viewAngleDeg, double aspect)
{
    return distance + 1e-9 >= fitDistance(radius, viewAngleDeg, aspect);
}

}   // namespace visivo::framing

#endif
