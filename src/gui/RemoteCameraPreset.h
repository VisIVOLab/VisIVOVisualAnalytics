#pragma once

// RemoteCameraPreset.h
// The Camera menu's presets (Front, Back, Left, Right, Top, Bottom) in a
// Remote 3-D view (issue #390). This window's camera is in its preview's
// coordinates and fits its own widget, so the view is named rather than sent:
// the backend fits its own camera from the front and turns it by the same
// azimuth and elevation (render_session/_common.py, camera_preset).
//
// A switch between the Local and the Remote view is another matter: there the
// camera itself is carried (issue #1051), converted between the two sets of
// coordinates (resampledCamera).
//
// A camera is framed for the shape of the pane it is in, and each side re-frames
// its own when that pane changes. A carried camera therefore goes with the shape
// it was framed for (reframedCamera, sessionShape; issue #1059).
//
// Header-only, no widgets, so it can be tested.

#include "CameraFraming.h"
#include "CubeLodGeometry.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <cmath>

namespace visivo::remote {

/// The ``camera_preset`` command: the cube from the front (looking down -z,
/// y up), turned by @p azimuth about y, then by @p elevation, in degrees.
inline QVariantMap cameraPresetCommand(double azimuth, double elevation)
{
    return QVariantMap{ { QStringLiteral("type"), QStringLiteral("camera_preset") },
                        { QStringLiteral("azimuth"), azimuth },
                        { QStringLiteral("elevation"), elevation } };
}

/// The ``camera_reset`` command (the "r" key, issue #1055): the backend fits its camera to
/// the cube again along the direction on show.
inline QVariantMap cameraResetCommand()
{
    return QVariantMap{ { QStringLiteral("type"), QStringLiteral("camera_reset") } };
}

/// The ``resize`` command: the session renders at @p width x @p height physical pixels. A view
/// whose bottom @p bottomInset pixels are covered by an overlay (the channel slider) says so, and
/// the backend frames the box in the rest and refits when the pane changes shape (render_session/
/// _framing.py); 0 (and no key) for a view with nothing over it.
inline QVariantMap resizeCommand(int width, int height, int bottomInset = 0)
{
    QVariantMap command{ { QStringLiteral("type"), QStringLiteral("resize") },
                         { QStringLiteral("width"), width },
                         { QStringLiteral("height"), height } };
    if (bottomInset > 0)
        command.insert(QStringLiteral("bottom_inset"), bottomInset);
    return command;
}

/// The pane shape a session frames its camera for after the ``resize`` command @p resize: the
/// size as the backend takes it (render_session/_pipeline.py clamps it).
inline framing::ViewShape sessionShape(const QVariantMap &resize)
{
    const int w = std::clamp(resize.value(QStringLiteral("width")).toInt(), 64, 4096);
    const int h = std::clamp(resize.value(QStringLiteral("height")).toInt(), 64, 4096);
    const int inset = std::clamp(resize.value(QStringLiteral("bottom_inset")).toInt(), 0, h);
    return framing::shapeOf(w, h, inset);
}

/// @p camera, framed for a pane of shape @p from, as framed for one of shape @p to: what a view
/// does with its own camera when its pane changes shape, so the box keeps its place relative to
/// the fitted one. An unknown shape (aspect 0) leaves the camera as it is, as does a camera
/// without its two points.
inline QJsonObject reframedCamera(QJsonObject camera, const framing::ViewShape &from,
                                  const framing::ViewShape &to)
{
    if (!(from.aspect > 0.) || !(to.aspect > 0.))
        return camera;
    if (camera.value(QStringLiteral("parallel")).toBool()) {
        const QJsonValue scale = camera.value(QStringLiteral("parallel_scale"));
        if (scale.isDouble())
            camera.insert(QStringLiteral("parallel_scale"),
                          scale.toDouble() * framing::parallelScaleFactor(from, to));
        return camera;
    }
    QJsonArray position = camera.value(QStringLiteral("position")).toArray();
    const QJsonArray focal = camera.value(QStringLiteral("focal_point")).toArray();
    if (position.size() != 3 || focal.size() != 3)
        return camera;
    const double factor = framing::distanceFactor(
            camera.value(QStringLiteral("view_angle")).toDouble(30.0), from, to);
    for (int i = 0; i < 3; ++i) {
        const double f = focal.at(i).toDouble();
        position[i] = f + (position.at(i).toDouble() - f) * factor;
    }
    camera.insert(QStringLiteral("position"), position);
    return camera;
}

/// Where an "r" typed in a viewer window goes (issue #1076; ViewResetKey).
enum class ResetKeyRoute {
    Leave,         ///< to the widget with the focus, as any key
    PointedView,   ///< to the view under the pointer
    MainView,      ///< to the window's main view
};

inline ResetKeyRoute resetKeyRoute(bool typingText, bool viewPointed, bool focusIsPointedView,
                                   bool focusIsView, bool focusSearchesByKey)
{
    if (typingText)
        return ResetKeyRoute::Leave;
    if (viewPointed)
        return focusIsPointedView ? ResetKeyRoute::Leave : ResetKeyRoute::PointedView;
    // A list, a tree or a drop-down jumps to the entry starting with the letter.
    return focusIsView || focusSearchesByKey ? ResetKeyRoute::Leave : ResetKeyRoute::MainView;
}

/// Whether a key press would reach one of VTK's own bindings that the app does not offer
/// (issue #1091): stereo (3), wireframe / surface (w, s), pick (p), exit (e, q), the style
/// switches (j, t, c, a, m), fly-to (f), the user callback (u) and the image style's axis
/// views (x, y, z). "r" is the app's own. Both the typed text and the key are read, as VTK
/// reads the character or the key symbol, whatever the modifiers. VTK binds nothing to + and -.
inline bool isVtkDefaultKey(const QString &text, int key)
{
    static const QString kBound = QStringLiteral("3wspeqjtcamfuxyz");
    const auto bound = [](int c) {
        return c > 0 && c < 128 && kBound.contains(QChar(c).toLower());
    };
    return bound(key) || (text.size() == 1 && bound(text.at(0).unicode()));
}

/// Whether a key press in a view that has no VTK interactor asks for the camera to be
/// reset (framing::isCameraResetKey, from the text and modifiers of a QKeyEvent).
inline bool isCameraResetKeyPress(const QString &text, Qt::KeyboardModifiers modifiers)
{
    return text.size() == 1
            && framing::isCameraResetKey(
                    text.at(0).toLatin1(),
                    modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
}

/// @p camera turned to a Camera menu preset about its focal point, at the same distance
/// (framing::presetAxes), for a view that has a camera but no renderer; fittedCamera then
/// frames the box, as ResetCamera does in the raster views. Returned as it is without its
/// two points.
inline QJsonObject presetTurnedCamera(QJsonObject camera, double azimuth, double elevation)
{
    const QJsonArray position = camera.value(QStringLiteral("position")).toArray();
    const QJsonArray focal = camera.value(QStringLiteral("focal_point")).toArray();
    if (position.size() != 3 || focal.size() != 3)
        return camera;
    double length2 = 0.0;
    for (int i = 0; i < 3; ++i) {
        const double d = position.at(i).toDouble() - focal.at(i).toDouble();
        length2 += d * d;
    }
    const double distance = length2 > 0. ? std::sqrt(length2) : 1.0;
    const framing::PresetAxes axes = framing::presetAxes(azimuth, elevation);
    QJsonArray newPosition, up;
    for (int i = 0; i < 3; ++i) {
        newPosition << focal.at(i).toDouble() + distance * axes.direction[i];
        up << axes.viewUp[i];
    }
    camera.insert(QStringLiteral("position"), newPosition);
    camera.insert(QStringLiteral("view_up"), up);
    return camera;
}

/// @p camera fitted again to the box @p bounds (xmin, xmax, ... zmax), seen from the same
/// direction: what "r" does in the raster views (vtkRenderer::ResetCamera, which also
/// restores VTK's 30 degree view angle, then the pane shape @p shape), for a view that has
/// a camera but no renderer (issue #1073). Returned as it is without a box or without its
/// two points.
inline QJsonObject fittedCamera(QJsonObject camera, const std::array<double, 6> &bounds,
                                const framing::ViewShape &shape)
{
    const QJsonArray position = camera.value(QStringLiteral("position")).toArray();
    const QJsonArray focal = camera.value(QStringLiteral("focal_point")).toArray();
    if (position.size() != 3 || focal.size() != 3 || !(shape.aspect > 0.))
        return camera;
    double centre[3], back[3];
    double diagonal2 = 0.0, length2 = 0.0;
    for (int i = 0; i < 3; ++i) {
        const double lo = bounds[std::size_t(2 * i)], hi = bounds[std::size_t(2 * i + 1)];
        if (!std::isfinite(lo) || !std::isfinite(hi) || lo > hi)
            return camera;
        centre[i] = 0.5 * (lo + hi);
        diagonal2 += (hi - lo) * (hi - lo);
        back[i] = position.at(i).toDouble() - focal.at(i).toDouble();
        length2 += back[i] * back[i];
    }
    if (!(length2 > 0.))
        return camera;
    // The sphere around the box, as ResetCamera takes it (a single point gets 0.5).
    const double radius = 0.5 * std::sqrt(diagonal2 > 0. ? diagonal2 : 1.0);
    constexpr double viewAngle = 30.0;   // a perspective zoom is undone, as by ResetCamera
    const double distance = framing::fitDistance(radius, viewAngle, shape);
    QJsonArray newPosition, newFocal;
    for (int i = 0; i < 3; ++i) {
        newFocal << centre[i];
        newPosition << centre[i] + back[i] / std::sqrt(length2) * distance;
    }
    camera.insert(QStringLiteral("position"), newPosition);
    camera.insert(QStringLiteral("focal_point"), newFocal);
    camera.insert(QStringLiteral("view_angle"), viewAngle);
    camera.insert(QStringLiteral("parallel_scale"),
                  radius * framing::parallelScaleFactor({ 1.0, 0.0 }, shape));
    return camera;
}

/// How far from the fitted camera, as a share of the half height it shows, a camera still
/// counts as the window's own framing (entryCamera).
inline constexpr double kFramedTolerance = 0.05;

/// The camera a ray-traced view starts from, given the one @p carried in from the view on
/// screen (issue #1081). A view the user has not zoomed or panned there is that window's own
/// framing, made from bounds that can differ a little from the box here (sizes set after the
/// first framing, the backend's whole table, a decimated cube): it is framed again, as "r" and
/// the presets do (fittedCamera). Any other keeps the user's zoom and pan.
inline QJsonObject entryCamera(const QJsonObject &carried, const std::array<double, 6> &bounds,
                               const framing::ViewShape &shape)
{
    const QJsonObject fit = fittedCamera(carried, bounds, shape);
    if (fit == carried)
        return carried;
    // Half the height shown at the focal point: a zoom by distance or by view angle alike.
    const auto halfHeight = [](const QJsonObject &c) {
        if (c.value(QStringLiteral("parallel")).toBool())
            return c.value(QStringLiteral("parallel_scale")).toDouble();
        const QJsonArray p = c.value(QStringLiteral("position")).toArray();
        const QJsonArray f = c.value(QStringLiteral("focal_point")).toArray();
        const double d = std::hypot(p.at(0).toDouble() - f.at(0).toDouble(),
                                    p.at(1).toDouble() - f.at(1).toDouble(),
                                    p.at(2).toDouble() - f.at(2).toDouble());
        const double angle = c.value(QStringLiteral("view_angle")).toDouble(30.0);
        return d * std::tan(angle * framing::kPi / 360.0);
    };
    const double fitted = halfHeight(fit);
    const QJsonArray from = carried.value(QStringLiteral("focal_point")).toArray();
    const QJsonArray to = fit.value(QStringLiteral("focal_point")).toArray();
    const double pan = std::hypot(from.at(0).toDouble() - to.at(0).toDouble(),
                                  from.at(1).toDouble() - to.at(1).toDouble(),
                                  from.at(2).toDouble() - to.at(2).toDouble());
    const bool framed = fitted > 0.0 && std::abs(halfHeight(carried) - fitted) <= kFramedTolerance * fitted
            && pan <= kFramedTolerance * fitted;
    return framed ? fit : carried;
}

/// @p camera (the keys of GET /v1/render/{id}/camera) moved from the cube as
/// sampled by @p from to the cube as sampled by @p to: the same view of the
/// same voxels. A window's 3-D view is in its preview's coordinates, the
/// backend's in the cube's own voxels (a default Sampling). Directions and
/// angles are kept; a camera without its two points is returned as it is.
inline QJsonObject resampledCamera(QJsonObject camera, const CubeLodGeometry::Sampling &from,
                                   const CubeLodGeometry::Sampling &to)
{
    for (const QString &key : { QStringLiteral("position"), QStringLiteral("focal_point") }) {
        QJsonArray v = camera.value(key).toArray();
        if (v.size() != 3)
            continue;
        for (int i = 0; i < 3; ++i)
            v[i] = CubeLodGeometry::toWorld(CubeLodGeometry::toCube(v.at(i).toDouble(), from), to);
        camera.insert(key, v);
    }
    // A length, so only the ratio of the two scales applies.
    const QJsonValue scale = camera.value(QStringLiteral("parallel_scale"));
    if (scale.isDouble())
        camera.insert(QStringLiteral("parallel_scale"), scale.toDouble() * from.scale / to.scale);
    return camera;
}

/// The ``set_camera`` command that puts a session's camera where @p camera
/// (an answer of GET /v1/render/{id}/camera) says: a session that replaces a
/// lost one starts from the view the user had (issue #411). Empty when
/// @p camera lacks a position, a focal point or a view up of three numbers.
inline QVariantMap setCameraCommand(const QJsonObject &camera)
{
    static const char *const vectors[] = { "position", "focal_point", "view_up" };
    QVariantMap command{ { QStringLiteral("type"), QStringLiteral("set_camera") } };
    for (const char *key : vectors) {
        const QJsonArray v = camera.value(QLatin1String(key)).toArray();
        if (v.size() != 3)
            return {};
        for (const QJsonValue &x : v)
            if (!x.isDouble())
                return {};
        command.insert(QLatin1String(key), v.toVariantList());
    }
    // Optional, and passed on only as the backend takes them.
    const QJsonValue angle = camera.value(QLatin1String("view_angle"));
    if (angle.isDouble())
        command.insert(QStringLiteral("view_angle"), angle.toDouble());
    const QJsonValue parallel = camera.value(QLatin1String("parallel"));
    if (parallel.isBool())
        command.insert(QStringLiteral("parallel"), parallel.toBool());
    const QJsonValue scale = camera.value(QLatin1String("parallel_scale"));
    if (scale.isDouble())
        command.insert(QStringLiteral("parallel_scale"), scale.toDouble());
    return command;
}

} // namespace visivo::remote
