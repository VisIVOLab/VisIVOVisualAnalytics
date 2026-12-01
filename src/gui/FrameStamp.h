#pragma once

// What a simulation movie's frame says about itself (issue #395): the redshift
// (or the time) of its snapshot, a title, and a scale bar in physical kpc. Pure
// text and geometry, with no widgets and no painter, so the rules can be tested;
// RaytraceOverlay draws the result onto the backend's pictures, stills and
// movie frames alike.

#include "SubfindTargetFraming.h"

#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <cmath>
#include <limits>

namespace visivo::stamp {

/// How the snapshot is dated on a frame: "z = 1.234" for a cosmological output,
/// else "t = 2.5" (the file's own time unit); empty when it says neither. A
/// redshift of exactly zero is a real answer (the last output), a negative one is
/// the header of an isolated run's time and no redshift at all.
inline QString dateText(double redshift, double time)
{
    if (std::isfinite(redshift) && redshift >= 0.0)
        return QStringLiteral("z = %1").arg(redshift, 0, 'f', redshift < 10.0 ? 3 : 2);
    if (std::isfinite(time))
        return QStringLiteral("t = %1").arg(time, 0, 'g', 5);
    return {};
}

/// The redshift a snapshot's metadata (the open's ``snapshot``) dates it by: NaN for
/// a run that says it is not comoving, whose header redshift is no redshift to
/// speak of (it is dated by its time); the header's otherwise. One rule for the
/// window's own output and for each output of a movie over the run.
inline double snapshotRedshift(const QJsonObject &snapshot)
{
    const QJsonObject units = snapshot.value(QStringLiteral("units")).toObject();
    if (units.contains(QStringLiteral("comoving"))
        && !units.value(QStringLiteral("comoving")).toBool(false))
        return std::numeric_limits<double>::quiet_NaN();
    return snapshot.value(QStringLiteral("redshift")).toDouble(
            std::numeric_limits<double>::quiet_NaN());
}

/// The height of the scene that the camera frames at its focal point, in data
/// units: what a scale bar there is measured against. A perspective view shows
/// 2 d tan(angle / 2) at distance d; a parallel one twice its scale.
inline double viewHeight(const framing::Camera &camera)
{
    if (camera.parallel)
        return 2.0 * camera.parallelScale;
    const double dx = camera.position[0] - camera.focal[0];
    const double dy = camera.position[1] - camera.focal[1];
    const double dz = camera.position[2] - camera.focal[2];
    const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    constexpr double kPi = 3.14159265358979323846;
    const double angle = camera.viewAngle > 0.0 && camera.viewAngle < 180.0 ? camera.viewAngle : 30.0;
    return 2.0 * distance * std::tan(angle * 0.5 * kPi / 180.0);
}

/// A round length (1, 2 or 5 times a power of ten) not above @p limit; 0 for a
/// limit that is not a positive number.
inline double roundLength(double limit)
{
    if (!(limit > 0.0) || !std::isfinite(limit))
        return 0.0;
    const double exponent = std::floor(std::log10(limit));
    const double base = std::pow(10.0, exponent);
    const double mantissa = limit / base;
    const double step = mantissa >= 5.0 ? 5.0 : mantissa >= 2.0 ? 2.0 : 1.0;
    return step * base;
}

/// "50 kpc", "1 Mpc": the unit that keeps the number short.
inline QString lengthLabel(double kpc)
{
    if (kpc >= 1000.0)
        return QStringLiteral("%1 Mpc").arg(kpc / 1000.0, 0, 'g', 4);
    if (kpc >= 1.0)
        return QStringLiteral("%1 kpc").arg(kpc, 0, 'g', 4);
    return QStringLiteral("%1 pc").arg(kpc * 1000.0, 0, 'g', 4);
}

struct ScaleBar
{
    bool valid = false;
    double kpc = 0.0;
    double pixels = 0.0;
    QString label;
};

/// The scale bar of a picture @p imageHeight pixels high, whose height shows
/// @p viewHeightData data units, of which one is @p kpcPerUnit physical kpc: the
/// longest round length that is not longer than @p maxFraction of the picture's
/// height (a fraction of the height, so the bar is as long in a wide frame as in
/// a square one). Not valid without a conversion (a table that does not declare
/// its length unit), without a scene height, or with no room.
inline ScaleBar scaleBar(double viewHeightData, double kpcPerUnit, int imageHeight,
                         double maxFraction = 0.25)
{
    ScaleBar bar;
    if (!(viewHeightData > 0.0) || !(kpcPerUnit > 0.0) || imageHeight < 1
        || !std::isfinite(viewHeightData) || !std::isfinite(kpcPerUnit))
        return bar;
    const double kpcPerPixel = viewHeightData * kpcPerUnit / imageHeight;
    const double kpc = roundLength(kpcPerPixel * imageHeight * maxFraction);
    if (!(kpc > 0.0))
        return bar;
    bar.valid = true;
    bar.kpc = kpc;
    bar.pixels = kpc / kpcPerPixel;
    bar.label = lengthLabel(kpc);
    return bar;
}

/// What a frame is stamped with: the title and the date of its output, and
/// whether a scale bar is drawn (needs @c kpcPerUnit, the physical kpc of one
/// data unit the snapshot declares).
struct FrameStamp
{
    QString title;
    /// Whether the frame carries the date of its output; @c date is that text,
    /// set for each frame from its snapshot (dateText).
    bool showDate = false;
    QString date;
    bool scaleBar = false;
    double kpcPerUnit = 0.0;
};

} // namespace visivo::stamp
