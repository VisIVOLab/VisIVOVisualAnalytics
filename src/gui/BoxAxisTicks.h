#ifndef BOX_AXIS_TICKS_H
#define BOX_AXIS_TICKS_H
// BoxAxisTicks.h
// The tick values and labels of the cube window's 3-D WCS axes (Layers > 3D WCS
// axes), read the way the 2-D axes read theirs (WcsAxisTicks.h): five ticks
// evenly spaced along the box edge, each naming the coordinate at its voxel
// through the file's projection.
//
// vtkCubeAxesActor placed its own ticks from a (min, max) range, and could not
// do it here: a sky axis runs the wrong way (RA grows to the left, CDELT1 < 0),
// and it then drew ONE label at the corner; the linear range it was given also
// ignored the projection and cos(dec), so an RA span read 1.1 degrees where the
// field is 2. The box now gives the actor the labels (SetAxisLabels), which it
// spaces end to end, and this header decides what they say.
//
// Header-only and free of VTK, so the rule is tested without a window
// (TestBoxAxisTicks).

#include "WcsAxisTicks.h"

#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace visivo {

/// Ticks per axis: the 2-D axes' five.
constexpr int boxTickCount = 5;

/// The coordinate at each tick of one axis of the box, in the units the labels
/// print. A tick that is nowhere (off the projection) is NaN and is left blank.
struct BoxAxisValues
{
    std::array<double, boxTickCount> value{};
    /// How far the ticks reach (max - min of the ones that exist), which sets the
    /// digits the labels need.
    double span{ 0.0 };
    /// At least two ticks exist: a single one cannot label an axis.
    bool ok{ false };
};

/// A longitude brought into [0, 360), for a label: the values run on past 360 or
/// below 0 so that a field across RA 0 keeps its direction.
inline double wrapLongitude(double longitude)
{
    const double wrapped = std::fmod(longitude, 360.0);
    return wrapped < 0.0 ? wrapped + 360.0 : wrapped;
}

namespace detail {
inline BoxAxisValues finish(BoxAxisValues values)
{
    double lo = std::numeric_limits<double>::infinity();
    double hi = -lo;
    int found = 0;
    for (const double v : values.value) {
        if (!std::isfinite(v))
            continue;
        lo = std::min(lo, v);
        hi = std::max(hi, v);
        ++found;
    }
    values.ok = found >= 2;
    values.span = values.ok ? hi - lo : 0.0;
    return values;
}
}   // namespace detail

/// The ticks of a sky axis of the box. @p axis 0 is the longitude, read along the
/// edge at y = @p yMin (at @p yMax when @p farEdge), 1 the latitude, along the edge
/// at x = @p xMin (@p xMax when @p farEdge): the meridians of a SIN, TAN or NCP
/// field converge, so the same axis reads a little differently on its two sides and
/// the labels follow the edge that is drawn. The voxels are the cube's own. @p skyAt(x, y, lon, lat) gives the sky in the
/// frame shown and says whether the pixel is on the projection. The longitude is
/// unwrapped tick by tick, so across RA 0 the far end reads 360.2 against 359.8
/// and an axis wider than 180 degrees keeps its direction.
template<class SkyAt>
BoxAxisValues boxSkyAxisValues(int axis, double xMin, double xMax, double yMin, double yMax,
                               SkyAt &&skyAt, bool farEdge = false)
{
    BoxAxisValues out;
    double previous = 0.0;
    double running = 0.0;
    bool started = false;
    for (int i = 0; i < boxTickCount; ++i) {
        const double t = double(i) / double(boxTickCount - 1);
        const AxisVoxel at = axis == 0 ? xAxisTickVoxel(t, xMin, xMax, farEdge ? yMax : yMin)
                                       : yAxisTickVoxel(t, yMin, yMax, farEdge ? xMax : xMin);
        double lon = 0.0;
        double lat = 0.0;
        if (!skyAt(at.x, at.y, lon, lat) || !skyCoordinateDefined(lon, lat)) {
            out.value[std::size_t(i)] = std::numeric_limits<double>::quiet_NaN();
            continue;
        }
        if (axis != 0) {
            out.value[std::size_t(i)] = lat;
            continue;
        }
        running = started ? running + std::remainder(lon - previous, 360.0) : lon;
        previous = lon;
        started = true;
        out.value[std::size_t(i)] = running;
    }
    return detail::finish(out);
}

/// The ticks of an axis with no sky: @p valueAt(voxel) is its coordinate (header
/// units, or the spectral axis' own), read from voxel @p from to voxel @p to.
template<class ValueAt>
BoxAxisValues boxLinearAxisValues(double from, double to, ValueAt &&valueAt)
{
    BoxAxisValues out;
    for (int i = 0; i < boxTickCount; ++i) {
        const double t = double(i) / double(boxTickCount - 1);
        out.value[std::size_t(i)] = valueAt(from + t * (to - from));
    }
    return detail::finish(out);
}

/// The labels of an axis whose ticks all read the same (a cube of one channel has no
/// spectral extent: the span of @p values is 0): the one value is printed once, at the
/// middle of the axis, not five times.
inline QStringList collapseRepeatedTickLabels(QStringList labels, const BoxAxisValues &values)
{
    if (!values.ok || values.span > 0.0 || labels.size() < 2)
        return labels;
    const qsizetype middle = labels.size() / 2;
    const QString only = labels.at(middle);
    for (QString &label : labels)
        label.clear();
    labels[middle] = only;
    return labels;
}

/// The labels without the first one, for an axis that starts where another does (the sky
/// box's triad shares its corner between RA, Dec and the spectral axis): two labels at
/// one point read as one smudge, and the 2-D axes drop the leftmost x label for the same
/// reason. The tick stays.
inline QStringList withoutCornerLabel(QStringList labels)
{
    if (!labels.isEmpty())
        labels[0].clear();
    return labels;
}

/// The top of the ascending range given to the actor with the labels (0..4 makes exactly
/// five ticks). The actor rebuilds its labels only when its range differs from the one it
/// last drew, so each refresh (@p refreshCount counts them) asks for a range of its own:
/// two refreshes before one render still differ from the range drawn. All make five ticks.
inline double boxAxisRangeTop(unsigned refreshCount)
{
    return double(boxTickCount - 1) + 1e-5 * double(refreshCount % 100u);
}

/// Decimals a linear label needs so that neighbouring ticks (@p step apart) read
/// differently, and no more: an axis spanning 1218 channels prints whole numbers,
/// one spanning 0.04 GHz prints three decimals.
inline int boxTickDecimals(double step)
{
    if (!(step > 0.0) || !std::isfinite(step))
        return 3;
    return std::clamp(static_cast<int>(std::ceil(-std::log10(step))) + 1, 0, 8);
}

/// A tick of a linear or spectral axis of the box; a value that is only rounding
/// noise around zero reads "0".
inline QString formatBoxLinearTick(double value, double span)
{
    if (!std::isfinite(value))
        return QString();
    const double step = span / double(boxTickCount - 1);
    if (std::isfinite(span) && span > 0.0 && std::fabs(value) < 1e-9 * span)
        value = 0.0;
    return QString::number(value, 'f', boxTickDecimals(step));
}

/// The unit a spectral axis is printed in, and what to multiply its values by: a
/// frequency in Hz reads in kHz, MHz or GHz and a velocity in m/s in km/s once its
/// numbers run to four digits or more (a header's 1292487793 Hz is no tick label).
/// Any other unit, including the one the user chose in WCS > Spectral Axis, is kept
/// as it is.
struct BoxTickUnit
{
    QString unit;
    double factor{ 1.0 };
};

inline BoxTickUnit boxSpectralTickUnit(const QString &unit, double largestValue)
{
    const QString name = unit.trimmed();
    const double size = std::fabs(largestValue);
    if (!std::isfinite(size))
        return { name, 1.0 };
    if (name == QLatin1String("Hz")) {
        if (size >= 1e9)
            return { QStringLiteral("GHz"), 1e-9 };
        if (size >= 1e6)
            return { QStringLiteral("MHz"), 1e-6 };
        if (size >= 1e3)
            return { QStringLiteral("kHz"), 1e-3 };
    } else if (name == QLatin1String("m/s") && size >= 1e3) {
        return { QStringLiteral("km/s"), 1e-3 };
    }
    return { name, 1.0 };
}

/// "Frequency (GHz)": the axis' name, and its unit when it has one.
inline QString boxAxisTitle(const QString &label, const QString &unit)
{
    return unit.trimmed().isEmpty() ? label : QStringLiteral("%1 (%2)").arg(label, unit.trimmed());
}

}   // namespace visivo

#endif   // BOX_AXIS_TICKS_H
