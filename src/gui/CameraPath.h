#pragma once

// Camera paths of a movie (issue #395): keyframes the camera passes through, a
// fly-to an object, and the orbit of the ray-traced card, all as the cameras of
// the frames a movie is made of. Pure geometry on framing::Camera (the plain
// value every particle view already exchanges, SubfindTargetFraming.h), with
// no widgets and no VTK, so it can be tested.
//
// A path is smooth: its position, focal point and view up are interpolated
// through the keyframes by a Catmull-Rom spline (two keyframes: a smooth step
// between them), the camera's distance and its view angle in their logarithms
// so a fly-in feels the same at any scale. Keyframes more than half a turn apart
// need one between them: the direction between two opposite ones is not defined.

#include "OrbitPath.h"
#include "SubfindTargetFraming.h"

#include <QList>

#include <algorithm>
#include <array>
#include <cmath>

namespace visivo::campath {

using Camera = framing::Camera;

namespace detail {

using Vec = std::array<double, 3>;

inline double dot(const Vec &a, const Vec &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline double norm(const Vec &a) { return std::sqrt(dot(a, a)); }

/// A camera as numbers that can be blended: its focal point, the unit direction
/// from the focal point to the camera, the unit view up, and the logarithms of
/// its distance, view angle and parallel scale.
struct Pose
{
    Vec focal{};
    Vec direction{ 0.0, 0.0, 1.0 };
    Vec up{ 0.0, 1.0, 0.0 };
    double logDistance = 0.0;
    double angle = 30.0;
    double logScale = 0.0;
};

inline Vec unitOr(const Vec &v, const Vec &fallback)
{
    const double n = norm(v);
    if (!(n > 1e-12) || !std::isfinite(n))
        return fallback;
    return { v[0] / n, v[1] / n, v[2] / n };
}

inline Pose poseOf(const Camera &c)
{
    Pose p;
    p.focal = c.focal;
    const Vec back{ c.position[0] - c.focal[0], c.position[1] - c.focal[1],
                    c.position[2] - c.focal[2] };
    const double distance = std::max(norm(back), 1e-300);
    p.direction = unitOr(back, { 0.0, 0.0, 1.0 });
    p.up = unitOr(c.viewUp, { 0.0, 1.0, 0.0 });
    p.logDistance = std::log(distance);
    p.angle = c.viewAngle;
    p.logScale = std::log(std::max(c.parallelScale, 1e-300));
    return p;
}

/// The camera of @p p; @p parallel says which projection it keeps. The view up
/// is made perpendicular to the direction the camera looks along.
inline Camera cameraOf(const Pose &p, bool parallel)
{
    Camera c;
    const double distance = std::exp(p.logDistance);
    const Vec dir = unitOr(p.direction, { 0.0, 0.0, 1.0 });
    for (std::size_t i = 0; i < 3; ++i) {
        c.focal[i] = p.focal[i];
        c.position[i] = p.focal[i] + dir[i] * distance;
    }
    // Gram-Schmidt: the up the interpolation gives, minus its part along the view.
    Vec up = p.up;
    const double along = dot(up, dir);
    for (std::size_t i = 0; i < 3; ++i)
        up[i] -= along * dir[i];
    c.viewUp = unitOr(up, std::abs(dir[1]) < 0.9 ? Vec{ 0.0, 1.0, 0.0 } : Vec{ 1.0, 0.0, 0.0 });
    c.viewAngle = std::clamp(p.angle, 1e-3, 179.0);
    c.parallel = parallel;
    c.parallelScale = std::exp(p.logScale);
    return c;
}

/// The Catmull-Rom spline through @p p1 (t = 0) and @p p2 (t = 1), shaped by
/// its neighbours @p p0 and @p p3.
inline double catmullRom(double p0, double p1, double p2, double p3, double t)
{
    const double t2 = t * t, t3 = t2 * t;
    return 0.5 * ((2.0 * p1) + (-p0 + p2) * t + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2
                  + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3);
}

inline Vec catmullRom(const Vec &p0, const Vec &p1, const Vec &p2, const Vec &p3, double t)
{
    return { catmullRom(p0[0], p1[0], p2[0], p3[0], t), catmullRom(p0[1], p1[1], p2[1], p3[1], t),
             catmullRom(p0[2], p1[2], p2[2], p3[2], t) };
}

/// The segment between the poses @p p1 and @p p2 at @p t, with @p p0 and @p p3
/// the poses around them (the same as the ends at the ends of a path).
inline Pose splinePose(const Pose &p0, const Pose &p1, const Pose &p2, const Pose &p3, double t)
{
    Pose out;
    out.focal = catmullRom(p0.focal, p1.focal, p2.focal, p3.focal, t);
    out.direction = catmullRom(p0.direction, p1.direction, p2.direction, p3.direction, t);
    out.up = catmullRom(p0.up, p1.up, p2.up, p3.up, t);
    out.logDistance = catmullRom(p0.logDistance, p1.logDistance, p2.logDistance, p3.logDistance, t);
    out.angle = catmullRom(p0.angle, p1.angle, p2.angle, p3.angle, t);
    out.logScale = catmullRom(p0.logScale, p1.logScale, p2.logScale, p3.logScale, t);
    return out;
}

} // namespace detail

/// Slow at both ends and steady between: the camera does not start or stop with
/// a jolt. @p u is clamped to [0, 1].
inline double easeInOut(double u)
{
    const double x = std::clamp(u, 0.0, 1.0);
    return x * x * x * (x * (x * 6.0 - 15.0) + 10.0);
}

/// The keyframes a camera passes through, in order. Each is a camera as the
/// views give it; the movie's time runs over them evenly.
class CameraPath
{
public:
    int size() const { return static_cast<int>(m_keys.size()); }
    bool isEmpty() const { return m_keys.isEmpty(); }
    const Camera &key(int index) const { return m_keys.at(index); }
    const QList<Camera> &keys() const { return m_keys; }

    /// Appends @p camera; returns its index.
    int add(const Camera &camera)
    {
        m_keys.append(camera);
        return size() - 1;
    }
    /// Puts @p camera at @p index (0..size()); false for an index outside.
    bool insert(int index, const Camera &camera)
    {
        if (index < 0 || index > size())
            return false;
        m_keys.insert(index, camera);
        return true;
    }
    bool replace(int index, const Camera &camera)
    {
        if (index < 0 || index >= size())
            return false;
        m_keys[index] = camera;
        return true;
    }
    bool remove(int index)
    {
        if (index < 0 || index >= size())
            return false;
        m_keys.removeAt(index);
        return true;
    }
    /// Moves the keyframe at @p from so that it is at @p to afterwards.
    bool move(int from, int to)
    {
        if (from < 0 || from >= size() || to < 0 || to >= size())
            return false;
        m_keys.move(from, to);
        return true;
    }
    void clear() { m_keys.clear(); }

    /// The camera at @p u of the way along the path (0 the first keyframe, 1 the
    /// last), @p ease giving a slow start and end. An empty path has the default
    /// camera, a single keyframe is held.
    Camera at(double u, bool ease = true) const
    {
        if (m_keys.isEmpty())
            return Camera();
        if (m_keys.size() == 1)
            return m_keys.first();
        double x = std::clamp(u, 0.0, 1.0);
        if (ease)
            x = easeInOut(x);
        const int segments = size() - 1;
        const double along = x * segments;
        const int segment = std::min(static_cast<int>(std::floor(along)), segments - 1);
        const double t = along - segment;
        const auto pose = [this](int k) {
            return detail::poseOf(m_keys.at(std::clamp(k, 0, size() - 1)));
        };
        const Camera &from = m_keys.at(segment);
        return detail::cameraOf(detail::splinePose(pose(segment - 1), pose(segment),
                                                   pose(segment + 1), pose(segment + 2), t),
                                t < 0.5 ? from.parallel : m_keys.at(segment + 1).parallel);
    }

    /// @p frames cameras evenly over the path, the first on the first keyframe
    /// and the last on the last; one frame is the first keyframe.
    QList<Camera> cameras(int frames, bool ease = true) const
    {
        QList<Camera> out;
        for (int i = 0; i < frames; ++i)
            out.append(at(frames > 1 ? double(i) / (frames - 1) : 0.0, ease));
        return out;
    }

private:
    QList<Camera> m_keys;
};

/// The path from @p current to the view that frames the object at @p target (by
/// its @p radius when it has one, else by keeping the distance): two keyframes,
/// the camera arriving from the direction it looks along now.
inline CameraPath flyTo(const Camera &current, const std::array<double, 3> &target, double radius)
{
    CameraPath path;
    path.add(current);
    path.add(framing::frameTarget(current, target, radius, 1.0));
    return path;
}

/// How a movie moves the camera.
enum class MotionKind {
    Hold,       ///< the view stays as it is (a sequence of outputs follows its object)
    Orbit,      ///< turns about the focal point (the ray-traced card's orbit)
    Keyframes,  ///< through the keyframes of a path
    FlyTo,      ///< from the view to an object framed by its radius
};

struct Motion
{
    MotionKind kind = MotionKind::Orbit;
    double degrees = 360.0;                   ///< Orbit: the arc about the view up
    CameraPath keyframes;                     ///< Keyframes: the path
    std::array<double, 3> target{ 0, 0, 0 };  ///< FlyTo: the object
    double radius = 0.0;                      ///< FlyTo: its radius, 0 to keep the distance
};

/// The cameras of a movie of @p frames frames that starts at @p current and
/// moves as @p motion says. A Keyframes path without a keyframe holds the view.
/// An orbit is the card's own (orbitCameras): a whole number of turns stops one
/// step short of the start, so a looped movie does not repeat a frame.
inline QList<Camera> camerasOf(const Camera &current, const Motion &motion, int frames)
{
    frames = std::max(frames, 1);
    switch (motion.kind) {
    case MotionKind::Hold:
        break;
    case MotionKind::Orbit: {
        QList<Camera> out;
        for (const QJsonObject &json : orbitCameras(framing::cameraToJson(current), frames,
                                                    motion.degrees))
            if (const auto camera = framing::cameraFromJson(json))
                out.append(*camera);
        if (out.size() == frames)
            return out;
        break;
    }
    case MotionKind::Keyframes:
        if (!motion.keyframes.isEmpty())
            return motion.keyframes.cameras(frames);
        break;
    case MotionKind::FlyTo:
        return flyTo(current, motion.target, motion.radius).cameras(frames);
    }
    return QList<Camera>(frames, current);
}

} // namespace visivo::campath
