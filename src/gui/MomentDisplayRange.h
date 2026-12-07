#pragma once

// MomentDisplayRange.h
// The default colour range of a moment map (issue #752). No widgets and no VTK, so it can be tested.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace visivo::momentrange {

/// Half-width of the default velocity range, in robust sigmas about the median.
inline constexpr double kVelocityHalfWidthSigmas = 4.0;

/// A symmetric range about the median of the finite @p values for a signed
/// field (a velocity moment): half-width 4 robust sigmas (1.4826 MAD), so the
/// sparse noise-spike pixels never set the scale the way min/max does, but
/// no wider than the farthest value from the median: a map whose values are
/// bounded (6.4 to 24.2 km/s) is not shown on a bar twice as wide as that, and
/// no pixel falls outside (out-of-range pixels are hidden). False on
/// degenerate data (fewer than 8 values, no spread); the caller then keeps the
/// true min/max.
inline bool robustSymmetricRange(std::vector<double> values, double &lo, double &hi)
{
    values.erase(std::remove_if(values.begin(), values.end(),
                                [](double x) { return !std::isfinite(x); }),
                 values.end());
    if (values.size() < 8)
        return false;
    auto medianOf = [](std::vector<double> &a) {
        std::sort(a.begin(), a.end());
        const size_t m = a.size();
        return (m % 2) ? a[m / 2] : 0.5 * (a[m / 2 - 1] + a[m / 2]);
    };
    const double vmin = *std::min_element(values.begin(), values.end());
    const double vmax = *std::max_element(values.begin(), values.end());
    const double med = medianOf(values);
    std::vector<double> dev;
    dev.reserve(values.size());
    for (double x : values)
        dev.push_back(std::fabs(x - med));
    const double sigma = 1.4826 * medianOf(dev);
    if (!(sigma > 0.0))
        return false;
    // The farthest value on either side of the median bounds the half-width.
    const double half = std::min(kVelocityHalfWidthSigmas * sigma,
                                 std::max(med - vmin, vmax - med));
    lo = med - half;
    hi = med + half;
    return hi > lo;
}

/// Two values as the LUT editor shows them (six significant digits): the editor writes
/// what it displays back into the table, so a colour-map edit alone moves a range by
/// that rounding and must not read as a typed clip.
inline bool sameAtDisplayedPrecision(double a, double b)
{
    char x[40], y[40];
    std::snprintf(x, sizeof x, "%.6g", a);
    std::snprintf(y, sizeof y, "%.6g", b);
    return std::strtod(x, nullptr) == std::strtod(y, nullptr);
}

/// Whether the user chose a pane's colour range, kept on a recompute of its product;
/// a pane still on the default its product seeded takes the new map's default (#752).
/// Set and cleared by each user action, never inferred from the range itself, except
/// for the LUT editor, which changes the table in place with no word of what it did.
struct PaneRangeState
{
    bool userSet{ false };
    double seedLo{ 0.0 }, seedHi{ 0.0 };   ///< what the pane held right after it was seeded

    /// The pane was seeded with its product's default (a mount, or Reset).
    void seeded(double lo, double hi)
    {
        userSet = false;
        seedLo = lo;
        seedHi = hi;
    }
    /// A percentile or preset button, the Min/Max fields, a drag, a linked pane's range:
    /// the user's, even when it equals the range already in force.
    void chosen() { userSet = true; }
    /// A stretch change on a pane still on its default (a log stretch floors the low
    /// end): the default now is what the pane holds.
    void followedStretch(double lo, double hi)
    {
        if (!userSet) {
            seedLo = lo;
            seedHi = hi;
        }
    }
    /// The LUT editor was applied: the table now holds lo..hi. A range other than the
    /// seeded one, at the precision the editor shows, was typed there.
    /// expectLo/expectHi: the seed as the editor's own stretch would hold it (a switch to
    /// log floors the low end in the table, which is not a typed clip).
    void editorApplied(double lo, double hi, double expectLo, double expectHi)
    {
        if (!sameAtDisplayedPrecision(lo, expectLo) || !sameAtDisplayedPrecision(hi, expectHi))
            userSet = true;
    }
    void editorApplied(double lo, double hi) { editorApplied(lo, hi, seedLo, seedHi); }
};

} // namespace visivo::momentrange
