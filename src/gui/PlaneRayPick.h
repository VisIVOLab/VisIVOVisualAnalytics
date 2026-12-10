#pragma once

// PlaneRayPick.h
// A click on a picture of the 3-D view, taken to the cube voxel of the cutting
// plane under it. The Remote 3-D view shows frames the backend drew, so there is
// no local scene to pick in: the ray is built from the camera the backend reports
// (GET /v1/render/{id}/camera, in the cube's own voxel coordinates, voxel i
// centred on i) and cut with the plane z = channel. Pure geometry, so the
// same click gives the same voxel as the local picker, which hits the same plane
// through the same camera.
//
// The picture is the frame the camera drew, at its own aspect: u runs 0 to 1
// from its left edge to its right, v from its bottom edge to its top (the
// projection counts y up, a widget counts it down), exactly VTK's display
// coordinates divided by the window size.
//
// Header-only, no widgets and no VTK, so it can be tested.

#include "SubfindTargetFraming.h"   // the camera value (position, focal point, view up, ...)

#include <array>
#include <cmath>
#include <optional>

namespace visivo::planepick {

using Vec3 = std::array<double, 3>;

struct Ray
{
    Vec3 origin{};
    Vec3 dir{};   ///< unit
};

namespace detail {
inline Vec3 sub(const Vec3 &a, const Vec3 &b) { return { a[0] - b[0], a[1] - b[1], a[2] - b[2] }; }
inline Vec3 cross(const Vec3 &a, const Vec3 &b)
{
    return { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
}
inline double dot(const Vec3 &a, const Vec3 &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline std::optional<Vec3> unit(const Vec3 &a)
{
    const double n = std::sqrt(dot(a, a));
    if (!(n > 1e-12) || !std::isfinite(n))
        return std::nullopt;
    return Vec3{ a[0] / n, a[1] / n, a[2] / n };
}
} // namespace detail

/// The ray through the point (@p u, @p v) of a picture of aspect @p aspect
/// (width / height) drawn by @p camera. A perspective camera's ray starts at the
/// eye; a parallel one's starts on the plane of the eye, where the point is, and
/// runs along the view direction. None for a camera with no direction (focal
/// point on the eye, view up along the direction) or an aspect not above zero.
inline std::optional<Ray> rayThrough(const framing::Camera &camera, double aspect, double u,
                                     double v)
{
    using namespace detail;
    if (!(aspect > 0.0) || !std::isfinite(aspect))
        return std::nullopt;
    const std::optional<Vec3> d = unit(sub(camera.focal, camera.position));
    if (!d)
        return std::nullopt;
    const std::optional<Vec3> right = unit(cross(*d, camera.viewUp));
    if (!right)
        return std::nullopt;
    const Vec3 up = cross(*right, *d);   // the view up made square with the direction
    const double nx = 2.0 * u - 1.0;
    // The window centre moves the picture on the frame: the point at height v looks at the
    // image-plane height that many half-heights from the camera axis.
    const double ny = 2.0 * v - 1.0 + camera.windowCenterY;
    Ray ray;
    if (camera.parallel) {
        // The scale is half the picture's height.
        const double sx = nx * camera.parallelScale * aspect;
        const double sy = ny * camera.parallelScale;
        for (std::size_t i = 0; i < 3; ++i)
            ray.origin[i] = camera.position[i] + sx * (*right)[i] + sy * up[i];
        ray.dir = *d;
        return ray;
    }
    // The view angle is the vertical one.
    const double halfHeight = std::tan(camera.viewAngle * 0.5 * 3.14159265358979323846 / 180.0);
    const double halfWidth = halfHeight * aspect;
    Vec3 dir;
    for (std::size_t i = 0; i < 3; ++i)
        dir[i] = (*d)[i] + nx * halfWidth * (*right)[i] + ny * halfHeight * up[i];
    const std::optional<Vec3> unitDir = unit(dir);
    if (!unitDir)
        return std::nullopt;
    ray.origin = camera.position;
    ray.dir = *unitDir;
    return ray;
}

/// Where the ray meets the plane z = @p z, or none when it runs parallel to it or
/// the plane is behind a perspective eye (nothing there is drawn).
inline std::optional<Vec3> hitPlaneZ(const Ray &ray, double z, bool parallel)
{
    if (!(std::fabs(ray.dir[2]) > 1e-12))
        return std::nullopt;
    const double t = (z - ray.origin[2]) / ray.dir[2];
    if (!std::isfinite(t) || (!parallel && !(t > 0.0)))
        return std::nullopt;
    return Vec3{ ray.origin[0] + t * ray.dir[0], ray.origin[1] + t * ray.dir[1], z };
}

/// What a click on the plane z = channel of an @p nx by @p ny cube reaches.
struct PlaneHit
{
    double x = 0.0;   ///< the cube pixel under the click, fractional (pixel i centred on i)
    double y = 0.0;
    int ix = 0;       ///< the nearest pixel
    int iy = 0;
    bool inside = false;   ///< the pixel is one of the cube's (the plane reaches half a pixel past)
};

/// The cutting plane's pixel under the point (@p u, @p v) of the picture, or none
/// when the click's ray never meets the plane.
inline std::optional<PlaneHit> pickPlane(const framing::Camera &camera, double aspect, double u,
                                         double v, int channel, int nx, int ny)
{
    const std::optional<Ray> ray = rayThrough(camera, aspect, u, v);
    if (!ray)
        return std::nullopt;
    const std::optional<Vec3> p = hitPlaneZ(*ray, double(channel), camera.parallel);
    if (!p)
        return std::nullopt;
    PlaneHit hit;
    hit.x = (*p)[0];
    hit.y = (*p)[1];
    hit.ix = static_cast<int>(std::lround(hit.x));
    hit.iy = static_cast<int>(std::lround(hit.y));
    hit.inside = hit.ix >= 0 && hit.ix <= nx - 1 && hit.iy >= 0 && hit.iy <= ny - 1;
    return hit;
}

} // namespace visivo::planepick
