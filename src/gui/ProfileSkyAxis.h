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
// Header-only, no Qt Widgets, no VTK, so the rules are tested (TestProfileSkyAxis).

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

}   // namespace visivo::profileaxis
