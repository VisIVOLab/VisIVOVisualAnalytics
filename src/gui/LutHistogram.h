#ifndef LutHistogram_h
#define LutHistogram_h

// LutHistogram.h
// The value histogram the colour map editor plots when it has no voxels of its
// own to count: a 3-D view drawn only on the backend holds no preview here, so
// the backend's whole-cube statistics (/v1/analysis/cube-stats,
// ``histogram_counts``, read by HistogramCounts.h) say how the values are
// distributed.
//
// No widgets and no VTK, so the rules can be tested.

#include "LutScale.h"

#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace visivo {

struct LutHistogram
{
    double lo = 0.0;                 ///< value at the lower edge of the first bin
    double hi = 0.0;                 ///< value at the upper edge of the last bin
    std::vector<double> counts;      ///< equal bins over lo..hi; empty: not known
    /// The counts are on their way: the editor says so rather than draw an
    /// empty axis.
    bool pending = false;
    /// The 1st percentile of the positive values of the sample, which the
    /// backend measured on the values themselves: bins this coarse would put a
    /// floor too high on data spanning many decades. 0: none.
    double positiveP1 = 0.0;

    bool hasRange() const { return std::isfinite(lo) && std::isfinite(hi) && hi > lo; }
    bool hasCounts() const
    {
        if (!hasRange() || counts.empty())
            return false;
        for (double c : counts)
            if (c > 0.0)
                return true;
        return false;
    }

    /// The log floor of the values: the rule the voxel-based editor applies
    /// (LutScale::logFloor of that percentile and the maximum). 0 when no
    /// positive value is known.
    double positiveFloor() const
    {
        if (!(positiveP1 > 0.0) || !hasRange())
            return 0.0;
        return LutScale::logFloor(positiveP1, hi);
    }
};

/// What the editor of a volume drawn only on the backend plots. ``answered``:
/// the whole-cube statistics came back (``statsMin``..``statsMax`` and their
/// ``counts``, possibly none); ``failed``: they will not. ``positiveP1`` is the
/// answer's 1st percentile of the positive values (0: none). ``levels`` is the
/// data range the render session reported, known before the statistics are.
/// The statistics' own range is the histogram's whenever it has counts, so the
/// bins sit where they were counted; otherwise the axis takes the session's
/// range, and the editor says the counts are loading until the answer is in.
inline LutHistogram backendVolumeHistogram(bool answered, bool failed, double statsMin,
                                           double statsMax, const std::vector<double> &counts,
                                           double positiveP1,
                                           const std::optional<std::pair<double, double>> &levels)
{
    LutHistogram h;
    if (answered && statsMax > statsMin && !counts.empty()) {
        h.lo = statsMin;
        h.hi = statsMax;
        h.counts = counts;
        h.positiveP1 = positiveP1;
        return h;
    }
    if (levels && levels->second > levels->first) {
        h.lo = levels->first;
        h.hi = levels->second;
    } else if (answered && statsMax > statsMin) {
        h.lo = statsMin;
        h.hi = statsMax;
    }
    h.pending = !answered && !failed;
    return h;
}

} // namespace visivo

#endif // LutHistogram_h
