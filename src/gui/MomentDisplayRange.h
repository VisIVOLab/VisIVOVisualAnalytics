#pragma once

// MomentDisplayRange.h
// The default colour range of a moment map (issue #752). No widgets and no VTK, so it can be tested.

#include <algorithm>
#include <cmath>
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

/// Whether a range can be installed on a pane at all (what Pane2DView::setRange accepts):
/// a refused one is no choice of the user's, so it never marks the pane.
inline bool rangeAcceptable(double lo, double hi)
{
    return std::isfinite(lo) && std::isfinite(hi) && hi > lo;
}

/// Whether the user chose a pane's colour range, kept on a recompute of its product;
/// a pane still on the default its product seeded takes the new map's default (#752).
/// Set only by an explicit range action once its range is accepted, cleared by Reset or a
/// re-seed, and never inferred from comparing ranges (the stretch, the editor's floor and
/// its rounding all move a range without any choice).
struct PaneRangeState
{
    bool userSet{ false };

    /// The pane was seeded with its product's default (a mount, or Reset).
    void seeded() { userSet = false; }
    /// A percentile or preset button, the Min/Max fields, a drag, a linked pane's range:
    /// the user's, even when it equals the range already in force.
    void chosen() { userSet = true; }
};

/// A range action on pane @p src, shared by @p peers (the linked panes of the same
/// product). The panes it changes are marked, each, once the range is accepted: the
/// peers also when they already showed it, where no range change reaches them.
/// False, and nothing marked, when the range is refused.
template<typename States>
bool rangeActionApplied(States &states, int src, const std::vector<int> &peers, double lo,
                        double hi)
{
    if (!rangeAcceptable(lo, hi))
        return false;
    states[static_cast<size_t>(src)].chosen();
    for (int j : peers)
        states[static_cast<size_t>(j)].chosen();
    return true;
}

/// The LUT editor was applied: the table was rewritten, and only a Min or Max the user
/// typed, dragged or reset in it is a chosen range (a colour map or scale edit is not).
inline void editorApplied(PaneRangeState &state, bool rangeEdited)
{
    if (rangeEdited)
        state.chosen();
}

} // namespace visivo::momentrange
