#pragma once

// Camera paths of a movie (issue #395): keyframes the camera passes through, a
// fly-to an object, and the orbit of the ray-traced card, all as the cameras of
// the frames a movie is made of. Pure geometry on framing::Camera (the plain
// value every particle view already exchanges, SubfindTargetFraming.h), with
// no widgets and no VTK, so it can be tested.
//
// A path is smooth: its focal point is interpolated through the keyframes by a
// Catmull-Rom spline (two keyframes: a smooth step between them), the camera's
// distance and its view angle in their logarithms so a fly-in feels the same at
// any scale, and its orientation (the direction it looks along and its view up,
// together) as a rotation, by the spherical analogue of that spline (squad).
// Blending the direction and the up separately would let two cameras that look
// the same way with opposite ups pass through a zero up, and the roll flip.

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

/// A rotation as a unit quaternion (w, x, y, z). q and -q are the same rotation:
/// the interpolation keeps neighbours on one side (hemisphere) of each other.
using Quat = std::array<double, 4>;

inline double dot(const Quat &a, const Quat &b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
}
inline Quat scaled(const Quat &a, double k) { return { a[0] * k, a[1] * k, a[2] * k, a[3] * k }; }
inline Quat plus(const Quat &a, const Quat &b)
{
    return { a[0] + b[0], a[1] + b[1], a[2] + b[2], a[3] + b[3] };
}
inline Quat normalised(const Quat &a)
{
    const double n = std::sqrt(dot(a, a));
    return n > 0.0 ? scaled(a, 1.0 / n) : Quat{ 1.0, 0.0, 0.0, 0.0 };
}
inline Quat conjugate(const Quat &a) { return { a[0], -a[1], -a[2], -a[3] }; }
inline Quat multiply(const Quat &a, const Quat &b)
{
    return { a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
             a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
             a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
             a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0] };
}

/// The logarithm of a unit quaternion: half the rotation angle times its axis, as
/// a quaternion with no real part.
inline Quat logOf(const Quat &q)
{
    const double v = std::sqrt(q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(v > 1e-12))
        return { 0.0, 0.0, 0.0, 0.0 };
    const double k = std::atan2(v, q[0]) / v;
    return { 0.0, q[1] * k, q[2] * k, q[3] * k };
}

/// The exponential of a quaternion with no real part (the inverse of logOf).
inline Quat expOf(const Quat &r)
{
    const double a = std::sqrt(r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
    if (!(a > 1e-12))
        return { 1.0, 0.0, 0.0, 0.0 };
    const double k = std::sin(a) / a;
    return { std::cos(a), r[1] * k, r[2] * k, r[3] * k };
}

/// The turn from @p a (t = 0) to @p b (t = 1) at constant speed: the shortest
/// one, or with @p shortest false the one along the arc as the two are given (the
/// control rotations of the spline can lie more than a quarter turn apart).
inline Quat slerp(const Quat &a, Quat b, double t, bool shortest = true)
{
    double c = dot(a, b);
    if (shortest && c < 0.0) {
        b = scaled(b, -1.0);
        c = -c;
    }
    if (c > 0.9995)
        return normalised(plus(scaled(a, 1.0 - t), scaled(b, t)));
    const double angle = std::acos(std::clamp(c, -1.0, 1.0));
    const double s = std::sin(angle);
    return normalised(plus(scaled(a, std::sin((1.0 - t) * angle) / s),
                           scaled(b, std::sin(t * angle) / s)));
}

/// The inner control rotation of @p q between its neighbours (squad).
inline Quat squadControl(const Quat &before, const Quat &q, const Quat &after)
{
    const Quat inverse = conjugate(q);
    const Quat toBefore = logOf(multiply(inverse, before));
    const Quat toAfter = logOf(multiply(inverse, after));
    return multiply(q, expOf(scaled(plus(toBefore, toAfter), -0.25)));
}

/// A camera as numbers that can be blended: its focal point, its orientation
/// (the rotation taking the camera's own frame, x right, y up, z back from the
/// focal point, to the world), and the logarithms of its distance, view angle and
/// parallel scale.
struct Pose
{
    Vec focal{};
    Quat rotation{ 1.0, 0.0, 0.0, 0.0 };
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

/// The rotation whose frame has @p back as z and @p up (made perpendicular to it)
/// as y.
inline Quat rotationOf(const Vec &back, const Vec &up)
{
    Vec y = up;
    const double along = dot(y, back);
    for (std::size_t i = 0; i < 3; ++i)
        y[i] -= along * back[i];
    y = unitOr(y, std::abs(back[1]) < 0.9 ? Vec{ 0.0, 1.0, 0.0 } : Vec{ 1.0, 0.0, 0.0 });
    // Right-handed: x = y cross z.
    const Vec x{ y[1] * back[2] - y[2] * back[1], y[2] * back[0] - y[0] * back[2],
                 y[0] * back[1] - y[1] * back[0] };
    // The matrix with columns x, y, z, as a quaternion (the largest of the four
    // terms first, so that no division is by a small number).
    const double m00 = x[0], m10 = x[1], m20 = x[2];
    const double m01 = y[0], m11 = y[1], m21 = y[2];
    const double m02 = back[0], m12 = back[1], m22 = back[2];
    const double trace = m00 + m11 + m22;
    Quat q;
    if (trace > 0.0) {
        const double s = 2.0 * std::sqrt(trace + 1.0);
        q = { 0.25 * s, (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s };
    } else if (m00 > m11 && m00 > m22) {
        const double s = 2.0 * std::sqrt(1.0 + m00 - m11 - m22);
        q = { (m21 - m12) / s, 0.25 * s, (m01 + m10) / s, (m02 + m20) / s };
    } else if (m11 > m22) {
        const double s = 2.0 * std::sqrt(1.0 + m11 - m00 - m22);
        q = { (m02 - m20) / s, (m01 + m10) / s, 0.25 * s, (m12 + m21) / s };
    } else {
        const double s = 2.0 * std::sqrt(1.0 + m22 - m00 - m11);
        q = { (m10 - m01) / s, (m02 + m20) / s, (m12 + m21) / s, 0.25 * s };
    }
    return normalised(q);
}

/// The image of the unit vector along axis @p axis under @p q.
inline Vec rotated(const Quat &q, int axis)
{
    const double w = q[0], x = q[1], y = q[2], z = q[3];
    switch (axis) {
    case 0: return { 1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y) };
    case 1: return { 2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x) };
    default: return { 2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y) };
    }
}

inline Pose poseOf(const Camera &c)
{
    Pose p;
    p.focal = c.focal;
    const Vec back{ c.position[0] - c.focal[0], c.position[1] - c.focal[1],
                    c.position[2] - c.focal[2] };
    const double distance = std::max(norm(back), 1e-300);
    p.rotation = rotationOf(unitOr(back, { 0.0, 0.0, 1.0 }), unitOr(c.viewUp, { 0.0, 1.0, 0.0 }));
    p.logDistance = std::log(distance);
    p.angle = c.viewAngle;
    p.logScale = std::log(std::max(c.parallelScale, 1e-300));
    return p;
}

/// The camera of @p p; @p parallel says which projection it keeps.
inline Camera cameraOf(const Pose &p, bool parallel)
{
    Camera c;
    const double distance = std::exp(p.logDistance);
    const Quat q = normalised(p.rotation);
    const Vec dir = rotated(q, 2);
    const Vec up = rotated(q, 1);
    for (std::size_t i = 0; i < 3; ++i) {
        c.focal[i] = p.focal[i];
        c.position[i] = p.focal[i] + dir[i] * distance;
        c.viewUp[i] = up[i];
    }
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
    // The orientations as one chain on one side of each other (q and -q are the
    // same rotation), then the spherical spline between the middle two.
    const Quat q1 = p1.rotation;
    const Quat q0 = dot(p0.rotation, q1) < 0.0 ? scaled(p0.rotation, -1.0) : p0.rotation;
    const Quat q2 = dot(p2.rotation, q1) < 0.0 ? scaled(p2.rotation, -1.0) : p2.rotation;
    const Quat q3 = dot(p3.rotation, q2) < 0.0 ? scaled(p3.rotation, -1.0) : p3.rotation;
    out.rotation = slerp(slerp(q1, q2, t),
                         slerp(squadControl(q0, q1, q2), squadControl(q1, q2, q3), t, false),
                         2.0 * t * (1.0 - t));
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
