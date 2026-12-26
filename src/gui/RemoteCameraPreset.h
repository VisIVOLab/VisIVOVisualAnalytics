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
