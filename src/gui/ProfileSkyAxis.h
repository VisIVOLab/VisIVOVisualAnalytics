#pragma once
// ProfileSkyAxis.h
// The horizontal axis of the row / column profile of an image window (#862): in sky
// coordinates (longitude along the row, latitude along the column) when the image has a
// celestial WCS, in pixels otherwise. The sky is looked up at a few pixels of the row and the
// rest is interpolated (a profile may be thousands of pixels long and is redrawn at every
// move of the pointer); longitudes are unwrapped so a row across l = 0 runs 358, 359, 360, 361
// and not 358, 359, 0, 1; and an axis whose coordinate falls with the pixel (galactic l
// does, on the usual orientation) is drawn running backwards, so the plot reads like the image.
//
// The axis is longitude or latitude only when the row really runs along one of them. An image
// shown in another frame than its own, or with a rotation in its header, has rows that cut
// across both (and a row over a pole runs through every longitude): the axis is then the
// angular offset from the pointer along the row, and where even that is meaningless, pixels.
//
// Header-only, no Qt Widgets, no VTK, so the rules are tested (TestResultPlots).

#include <QString>
#include <QVector>

#include <algorithm>
#include <cmath>

namespace visivo::profileaxis {

/// At most @p maxSamples pixel indices of a row of @p count pixels, evenly spread and always
/// including the first and the last: where the sky is looked up.
inline QVector<int> sampleIndices(int count, int maxSamples = 65)
{
    QVector<int> out;
    if (count <= 0)
        return out;
    if (count <= maxSamples || maxSamples < 2) {
        for (int i = 0; i < count; ++i)
            out.push_back(i);
        return out;
    }
    for (int s = 0; s < maxSamples; ++s) {
        const int i = static_cast<int>(std::lround(double(s) * (count - 1) / (maxSamples - 1)));
        if (out.isEmpty() || out.back() != i)
            out.push_back(i);
    }
    return out;
}

/// Add or take away whole turns so no two neighbours are more than half a turn apart
/// (359.9 then 0.1 becomes 359.9 then 360.1).
inline void unwrapDegrees(QVector<double> &values)
{
    for (int i = 1; i < values.size(); ++i) {
        double step = values[i] - values[i - 1];
        while (step > 180.0) {
            values[i] -= 360.0;
            step = values[i] - values[i - 1];
        }
        while (step < -180.0) {
            values[i] += 360.0;
            step = values[i] - values[i - 1];
        }
    }
}

/// The value at each of @p count pixels, linear between the sampled ones (@p at ascending
/// pixel indices, @p values their values). Empty when there is nothing to interpolate from.
inline QVector<double> interpolate(int count, const QVector<int> &at, const QVector<double> &values)
{
    QVector<double> out;
    if (count <= 0 || at.isEmpty() || at.size() != values.size())
        return out;
    out.resize(count);
    int seg = 0;
    for (int i = 0; i < count; ++i) {
        while (seg + 1 < at.size() && at[seg + 1] < i)
            ++seg;
        if (at.size() == 1 || i <= at.first()) {
            out[i] = values.first();
        } else if (i >= at.last()) {
            out[i] = values.last();
        } else {
            const int a = at[seg], b = at[seg + 1];
            const double t = b > a ? double(i - a) / double(b - a) : 0.0;
            out[i] = values[seg] + t * (values[seg + 1] - values[seg]);
        }
    }
    return out;
}

/// Whether the coordinate falls from the first pixel to the last: the axis is drawn reversed.
inline bool runsBackwards(const QVector<double> &keys)
{
    return keys.size() >= 2 && keys.last() < keys.first();
}

/// Turn a run of longitudes (already unwrapped) by whole turns so its middle lies in
/// [0, 360): a row across l = 0 reads -2 .. 2, a row at l = 120 stays where it is. Returns the
/// shift added, so the probe's own longitude can be put on the same turn.
inline double centreOnFirstTurn(QVector<double> &keys)
{
    if (keys.isEmpty())
        return 0.0;
    const double mid = 0.5 * (keys.first() + keys.last());
    const double shift = -360.0 * std::floor(mid / 360.0);
    if (shift != 0.0)
        for (double &k : keys)
            k += shift;
    return shift;
}

/// A longitude put on the turn of @p keys (the one it lies nearest to): the probe marker of a
/// row that was unwrapped.
inline double onTurnOf(double lon, const QVector<double> &keys)
{
    if (keys.isEmpty())
        return lon;
    const double mid = 0.5 * (keys.first() + keys.last());
    return lon + 360.0 * std::round((mid - lon) / 360.0);
}

/// Great-circle distance between two sky positions, degrees (haversine).
inline double separationDeg(double lon1, double lat1, double lon2, double lat2)
{
    constexpr double kRad = 3.14159265358979323846 / 180.0;
    const double dLat = (lat2 - lat1) * kRad;
    const double dLon = (lon2 - lon1) * kRad;
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2)
            + std::cos(lat1 * kRad) * std::cos(lat2 * kRad) * std::sin(dLon / 2) * std::sin(dLon / 2);
    return 2.0 * std::asin(std::sqrt(std::clamp(a, 0.0, 1.0))) / kRad;
}

/// The index of the entry of ascending, evenly spaced @p keys nearest to @p value, clamped.
inline int nearestIndex(const QVector<double> &keys, double value)
{
    if (keys.size() < 2)
        return 0;
    const double step = (keys.last() - keys.first()) / (keys.size() - 1);
    if (!(step > 0.0))
        return 0;
    return std::clamp(static_cast<int>(std::lround((value - keys.first()) / step)), 0,
                      static_cast<int>(keys.size()) - 1);
}

/// What a profile's horizontal axis is.
enum class Kind
{
    Pixels,      ///< no sky, or not usable: the pixel coordinate
    Longitude,   ///< the row runs along the longitude
    Latitude,    ///< the row runs along the latitude
    Offset       ///< the angular offset from the pointer along the row
};

/// The axis chosen for one row or column, in the values of its sampled pixels.
struct Choice
{
    Kind kind{ Kind::Pixels };
    QVector<double> sampled;   ///< the axis value at each sampled pixel (degrees)
    double probe{ 0.0 };       ///< the pointer's own value on that axis
};

/// A cross coordinate that moves by more than this share of the main one means the row is not
/// along a coordinate line (rotation, another frame).
constexpr double kCrossShare = 0.05;

inline bool monotone(const QVector<double> &v)
{
    bool up = true, down = true;
    for (int i = 1; i < v.size(); ++i) {
        up = up && v[i] >= v[i - 1];
        down = down && v[i] <= v[i - 1];
    }
    return up || down;
}

/// The axis of a row from the sky at its sampled pixels. @p at: the sampled pixel indices
/// (ascending), @p lon, @p lat: the sky there (degrees); @p probeAt: the pointer's pixel index
/// on the row; @p probeLon, @p probeLat: the sky at the pointer. Pixels when the sky is not
/// usable: too few samples, a non-finite value, no extent, an offset that does not grow along
/// the row.
inline Choice chooseAxis(const QVector<int> &at, const QVector<double> &lon,
                         const QVector<double> &lat, int probeAt, double probeLon, double probeLat)
{
    constexpr double kRad = 3.14159265358979323846 / 180.0;
    Choice out;
    const int n = at.size();
    if (n < 2 || lon.size() != n || lat.size() != n)
        return out;
    for (int i = 0; i < n; ++i)
        if (!std::isfinite(lon[i]) || !std::isfinite(lat[i]))
            return out;
    if (!std::isfinite(probeLon) || !std::isfinite(probeLat))
        return out;
    QVector<double> unwrapped = lon;
    unwrapDegrees(unwrapped);
    const auto [lonLo, lonHi] = std::minmax_element(unwrapped.begin(), unwrapped.end());
    const auto [latLo, latHi] = std::minmax_element(lat.begin(), lat.end());
    const double meanLat = 0.5 * (*latLo + *latHi);
    // A longitude span means nothing at a pole: the circles of longitude shrink to a point.
    const double lonSpan = std::fabs(meanLat) > 89.0 ? 0.0
                                                     : (*lonHi - *lonLo) * std::cos(meanLat * kRad);
    const double latSpan = *latHi - *latLo;
    const double main = std::max(lonSpan, latSpan);
    if (!(main > 1e-9))
        return out;
    const double cross = std::min(lonSpan, latSpan);
    if (cross <= kCrossShare * main) {
        if (lonSpan >= latSpan) {
            out.sampled = unwrapped;
            centreOnFirstTurn(out.sampled);
            out.probe = onTurnOf(probeLon, out.sampled);
            out.kind = Kind::Longitude;
        } else {
            out.sampled = lat;
            out.probe = probeLat;
            out.kind = Kind::Latitude;
        }
        if (monotone(out.sampled))
            return out;
        out = Choice{};
    }
    // Along the row, not along a coordinate: how far from the pointer, signed by the side.
    QVector<double> offset(n);
    for (int i = 0; i < n; ++i) {
        const double d = separationDeg(lon[i], lat[i], probeLon, probeLat);
        offset[i] = at[i] < probeAt ? -d : d;
    }
    if (!monotone(offset))
        return Choice{};
    out.kind = Kind::Offset;
    out.sampled = offset;
    out.probe = 0.0;
    return out;
}

/// The unit an offset axis spanning @p spanDeg degrees is read in: the factor from degrees
/// and its name.
struct OffsetUnit
{
    double perDegree{ 1.0 };
    QString name{ QStringLiteral("deg") };
};

inline OffsetUnit offsetUnitFor(double spanDeg)
{
    if (spanDeg >= 1.0)
        return {};
    if (spanDeg >= 1.0 / 60.0)
        return { 60.0, QStringLiteral("arcmin") };
    return { 3600.0, QStringLiteral("arcsec") };
}

}   // namespace visivo::profileaxis
