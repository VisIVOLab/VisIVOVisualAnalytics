#pragma once
// FieldOverlay.h
// The arithmetic of showing several fields of one simulation in one view
// (issue #525): how many fields at most, when a field is drawn on a log
// scale, where a 3-D field's opacity ramp starts, how the fields' colours
// combine on the 2-D slice, and how a split view takes its halves from two
// fields. Standard C++ only (no Qt, no VTK), so it is unit-tested; the window
// feeds it the colours its lookup tables produce.
//
// 2-D layouts, on the slice's own grid (the fields of one run share it):
//   Layered   each visible field drawn over the one below it, weighted by its
//             opacity: the usual alpha "over".
//   Additive  the colours summed per pixel and clipped at 1 (LayerBlend.h:
//             the image viewer's Additive blend, so one rule for both).
//   Split     left of a seam field A, right of it field B.
//   Mirrored  for an axisymmetric run whose grid holds one side of the axis:
//             field A reflected to the left of the axis, field B as it is to
//             the right.
//
// 3-D: the fields are separate volumes of ONE ray cast (vtkMultiVolume), each
// with its own colour and opacity functions; the cast SUMS their emission and
// absorption along the ray, as the headset's Overlay does in Sum mode.

#include "LayerBlend.h"
#include "LutScale.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace visivo::fields {

/// The fields in one view, the first included: the headset's Overlay takes
/// three variables at most (OVERLAY_MAX_FIELDS), and so does the desktop.
inline constexpr int kMaxFields = 3;

/// A positive field spanning three decades or more opens on a log scale: on a
/// linear one only its brightest voxels show. A radio cube, with noise around
/// zero, is not positive and stays linear.
inline bool prefersLog(double minValue, double maxValue)
{
    return minValue > 0.0 && std::isfinite(maxValue) && maxValue / minValue >= 1e3;
}

/// The scale a 3-D volume opens with: Log where prefersLog says so; Sqrt for a
/// cube drawn through its default line mask (#755), whose colour range starts
/// at the mask's threshold and whose emission is mostly faint (the median kept
/// voxel sits at 6 to 15 % of a linear range, in the darkest part of the map);
/// else Linear. A cube with no mask (continuum, a non-line cube) keeps the
/// linear scale: its colour range is the data's own and it did not look dark.
inline LutScale::Mode defaultScale(double minValue, double maxValue, bool throughMask)
{
    if (prefersLog(minValue, maxValue))
        return LutScale::Mode::Log;
    return throughMask ? LutScale::Mode::Sqrt : LutScale::Mode::Linear;
}

/// A field's stretch from the index of the scale combo, which lists the
/// LutScale modes in their enum order; an index outside them is Linear.
inline LutScale::Mode scaleFromIndex(int index)
{
    return index >= 0 && index <= static_cast<int>(LutScale::Mode::Power)
            ? static_cast<LutScale::Mode>(index)
            : LutScale::Mode::Linear;
}

/// Whether the stretch reads the field's exponent (only the Power one).
inline bool usesGamma(LutScale::Mode mode)
{
    return mode == LutScale::Mode::Power;
}

/// The value at quantile \a q (0..1) of \a sample, which is reordered; NaN and
/// infinite values are ignored. NaN for an empty sample.
inline double quantile(std::vector<float> &sample, double q)
{
    sample.erase(std::remove_if(sample.begin(), sample.end(),
                                [](float v) { return !std::isfinite(v); }),
                 sample.end());
    if (sample.empty())
        return std::nan("");
    const std::size_t k = static_cast<std::size_t>(
            std::clamp(q, 0.0, 1.0) * static_cast<double>(sample.size() - 1) + 0.5);
    std::nth_element(sample.begin(), sample.begin() + static_cast<std::ptrdiff_t>(k),
                     sample.end());
    return sample[k];
}

/// Where a 3-D field's opacity starts when nothing was typed: the quantile of
/// its voxels (the headset's default threshold is the 99th percentile; a
/// tracer filling a few per cent of the box wants a little lower).
inline constexpr double kDefaultThresholdQuantile = 0.95;

// ── 2-D layouts ─────────────────────────────────────────────────────────────

enum class Layout { Layered = 0, Additive = 1, Split = 2, Mirrored = 3 };

inline const char *layoutLabel(Layout l)
{
    switch (l) {
    case Layout::Layered:  return "Layered";
    case Layout::Additive: return "Additive";
    case Layout::Split:    return "Split";
    case Layout::Mirrored: return "Mirrored";
    }
    return "Layered";
}

/// Split and Mirrored take two fields (the first two shown); the others any.
inline bool usesHalves(Layout l) { return l == Layout::Split || l == Layout::Mirrored; }

/// The running "over" composite of one pixel: colour premultiplied by alpha.
struct OverAccum
{
    float r{ 0 }, g{ 0 }, b{ 0 }, a{ 0 };
};

/// Draws a layer's colour (8-bit RGBA from its table) over \a acc, weighted by
/// its \a opacity and by the colour's own alpha (a blank pixel is alpha 0).
inline void accumulateOver(OverAccum &acc, const std::uint8_t rgba[4], double opacity)
{
    const float a = static_cast<float>(std::clamp(opacity, 0.0, 1.0) * rgba[3] / 255.0);
    const float k = a / 255.f;
    acc.r = rgba[0] * k + acc.r * (1.f - a);
    acc.g = rgba[1] * k + acc.g * (1.f - a);
    acc.b = rgba[2] * k + acc.b * (1.f - a);
    acc.a = a + acc.a * (1.f - a);
}

/// The pixel \a acc stands for, straight (not premultiplied) RGBA.
inline blend::Rgba8 finishOver(const OverAccum &acc)
{
    if (!(acc.a > 0.f))
        return {};
    const auto to8 = [](float v) {
        return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255.f));
    };
    return { to8(acc.r / acc.a), to8(acc.g / acc.a), to8(acc.b / acc.a), to8(acc.a) };
}

/// One field's colours on the slice: \a rgba holds width x height pixels, 4
/// bytes each (the field's lookup table already applied; alpha 0 = no data).
struct ColourLayer
{
    const std::uint8_t *rgba{ nullptr };
    double opacity{ 1.0 };
};

/// Makes transparent the pixels of a layer drawn over another (Layered) where
/// its field has nothing to show: a value at or below the table's lower limit
/// (what a value below the range is clamped to, the background of a field that
/// is zero there), or below the field's threshold when one was typed (where the
/// 3-D opacity ramp starts). Without it a field's lowest colour, black in many
/// maps, covers the fields below. \a rgba is the layer's colours (4 bytes a
/// pixel), \a values its \a pixels values; a NaN is blank already.
inline void clearBelowLimit(std::uint8_t *rgba, const float *values, std::size_t pixels,
                            double lowerLimit, bool hasThreshold, double threshold)
{
    // In float, as the table's clamp is: a typed 0.1 must catch the pixels at 0.1f.
    const float lo = static_cast<float>(lowerLimit);
    const float th = static_cast<float>(threshold);
    for (std::size_t p = 0; p < pixels; ++p) {
        const float v = values[p];
        if (v <= lo || (hasThreshold && v < th))
            rgba[p * 4 + 3] = 0;
    }
}

// ── Opacity by value (issue #589) ───────────────────────────────────────────

/// A field's opacity as a function of its value: 0 at the colour map's Min, 1
/// at its Max, shaped by a stretch (any LutScale mode; Power takes \a gamma),
/// or the other way round when \a reversed. It is a choice apart from the
/// colour stretch. The 2-D slice (per-pixel alpha) and the 3-D opacity function
/// are both made from rampAt, so the two views agree; the field's overall
/// opacity multiplies it.
struct OpacityRamp
{
    bool on{ true };
    LutScale::Mode shape{ LutScale::Mode::Linear };
    double gamma{ 2.0 };
    bool reversed{ false };
};

/// The range the ramp runs over when Min and Max are not typed: the median to the
/// 99.9th percentile of the field's voxels (\a sample, which is reordered), not
/// the extremes. Starting at the median leaves the commonest half of the voxels
/// transparent, so an added field shows its structures over the other field
/// instead of a near-solid block (a field whose bulk sits high in its range, such
/// as a pressure, was nearly opaque everywhere from the 1st percentile). The colour map's own range is a plane's in the slice and the
/// box's in 3-D, so a ramp taken from either differs between the views (a Log
/// ramp over the box's ten decades is opaque nearly everywhere, over one
/// plane's few per cent it is not); this one is a property of the field, the
/// same for the slice and the box. \a dataRange when the sample says nothing.
inline std::array<double, 2> autoRampRange(std::vector<float> &sample,
                                           const std::array<double, 2> &dataRange)
{
    const double hi = quantile(sample, 0.999);
    // A plateau (most voxels at one value, so the median is the top too): the
    // 1st percentile, before the extremes, whose outliers would stretch the ramp.
    for (const double q : { 0.5, 0.01 }) {
        const double lo = quantile(sample, q);
        if (std::isfinite(lo) && std::isfinite(hi) && hi > lo)
            return { lo, hi };
    }
    return dataRange;
}

/// The lower end the ramp falls back to when a typed Max lies below the
/// automatic one: the 1st percentile of the voxels (\a sample is reordered),
/// \a fallback when the sample says nothing.
inline double autoRampFloor(std::vector<float> &sample, double fallback)
{
    const double lo = quantile(sample, 0.01);
    return std::isfinite(lo) ? lo : fallback;
}

/// The ramp's opacity (0..1) at \a value for a colour range lo..hi. NaN is 0
/// (no data); a value outside the range takes the nearest end's.
inline double rampAt(const OpacityRamp &ramp, double value, double lo, double hi)
{
    if (std::isnan(value))
        return 0.0;
    if (!(hi > lo))
        return value >= hi ? 1.0 : 0.0;
    const double p = LutScale::position(ramp.shape, value, lo, hi, ramp.gamma);
    return ramp.reversed ? 1.0 - p : p;
}

/// Multiplies the alpha of each pixel of a layer by the ramp at its value, and
/// makes it transparent below a typed threshold (the same cut the 3-D box
/// makes). \a rgba is the layer's colours (4 bytes a pixel), \a values its
/// \a pixels values. The Layered "over" and the Additive sum both weigh a
/// pixel by its alpha, so one call serves both.
inline void applyOpacityRamp(std::uint8_t *rgba, const float *values, std::size_t pixels,
                             const OpacityRamp &ramp, double lo, double hi, bool hasThreshold,
                             double threshold)
{
    const float th = static_cast<float>(threshold);   // in float, as clearBelowLimit
    for (std::size_t p = 0; p < pixels; ++p) {
        std::uint8_t &alpha = rgba[p * 4 + 3];
        if (alpha == 0)
            continue;
        const float v = values[p];
        if (hasThreshold && v < th) {
            alpha = 0;
            continue;
        }
        alpha = static_cast<std::uint8_t>(std::lround(alpha * rampAt(ramp, v, lo, hi)));
    }
}

/// The ramp as (value, opacity) nodes of a 3-D opacity function over the field's
/// lo..hi, ascending in value, each opacity taken from rampAt. A typed
/// \a threshold cuts below it as the slice does. The function starts at
/// \a dataMin, the lowest value the data has (NaN: at lo).
inline std::vector<std::pair<double, double>>
rampNodes(const OpacityRamp &ramp, double lo, double hi, std::optional<double> threshold,
          double dataMin)
{
    std::vector<std::pair<double, double>> nodes;
    if (!(hi > lo)) {
        nodes.emplace_back(lo, rampAt(ramp, lo, lo, hi));
        return nodes;
    }
    const auto add = [&](double x) {
        if (nodes.empty() || x > nodes.back().first)
            nodes.emplace_back(x, rampAt(ramp, x, lo, hi));
    };
    if (std::isfinite(dataMin) && dataMin < lo)
        add(dataMin);
    // A linear ramp is exact in two nodes (the cast interpolates linearly in
    // value); a curved one is sampled along its own axis.
    constexpr int kSteps = 32;
    const int steps = ramp.shape == LutScale::Mode::Linear ? 1 : kSteps;
    for (int k = 0; k <= steps; ++k) {
        const double x = k == 0 ? lo
                : k == steps ? hi
                             : LutScale::valueAt(ramp.shape, static_cast<double>(k) / steps, lo,
                                                 hi, ramp.gamma);
        add(x);
    }
    if (threshold && *threshold > nodes.front().first) {
        // A threshold above Max still lets the values past it through, at the
        // ramp's end opacity, as the slice does.
        const double th = *threshold;
        std::vector<std::pair<double, double>> cut;
        const double gap = (hi - lo) / 8192.0;   // as steep as a linear texture resolves
        for (const auto &n : nodes) {
            if (n.first < th - gap)
                cut.emplace_back(n.first, 0.0);
        }
        if (cut.empty() || th - gap > cut.back().first)
            cut.emplace_back(std::max(nodes.front().first, th - gap), 0.0);
        cut.emplace_back(th, rampAt(ramp, th, lo, hi));
        for (const auto &n : nodes) {
            if (n.first > th)
                cut.push_back(n);
        }
        nodes = std::move(cut);
    }
    // Start at the first value the data has: the nodes below it are not needed,
    // and the opacity there is the function's own (an interpolation, or the end
    // node's when the data lies wholly past the range). Without it a field
    // whose data sits above Max, next to the blank sentinel, would draw nothing.
    if (std::isfinite(dataMin)) {
        double at = nodes.back().second;
        if (dataMin <= nodes.front().first) {
            at = nodes.front().second;
        } else {
            for (std::size_t i = 1; i < nodes.size(); ++i) {
                if (dataMin <= nodes[i].first) {
                    const double t = (dataMin - nodes[i - 1].first)
                            / (nodes[i].first - nodes[i - 1].first);
                    at = nodes[i - 1].second + t * (nodes[i].second - nodes[i - 1].second);
                    break;
                }
            }
        }
        nodes.erase(std::remove_if(nodes.begin(), nodes.end(),
                                   [dataMin](const auto &n) { return n.first <= dataMin; }),
                    nodes.end());
        nodes.insert(nodes.begin(), { dataMin, at });
    }
    return nodes;
}

/// Layered or Additive composite of \a layers (first = bottom) over \a pixels
/// pixels into \a out. A layer of null colours is skipped.
inline void compose(Layout layout, const std::vector<ColourLayer> &layers, std::size_t pixels,
                    blend::Rgba8 *out)
{
    for (std::size_t p = 0; p < pixels; ++p) {
        if (layout == Layout::Additive) {
            blend::Accum acc;
            for (const ColourLayer &l : layers) {
                // No data (alpha 0) must not make the pixel opaque: a field
                // that is blank here adds nothing and claims nothing.
                if (l.rgba && l.rgba[p * 4 + 3] != 0)
                    blend::accumulate(acc, &l.rgba[p * 4], l.opacity);
            }
            out[p] = blend::finish(acc);
        } else {
            OverAccum acc;
            for (const ColourLayer &l : layers) {
                if (l.rgba)
                    accumulateOver(acc, &l.rgba[p * 4], l.opacity);
            }
            out[p] = finishOver(acc);
        }
    }
}

// ── Split and mirrored views ────────────────────────────────────────────────

/// How a split view lays its two halves out on the slice's grid. Output column
/// k stands for slice column k + \a indexOffset (negative columns lie on the
/// far side of the axis when mirrored), so the right half keeps its place and
/// everything drawn in plane pixels still lands.
struct SplitLayout
{
    int outWidth{ 0 };       ///< columns of the composite
    int indexOffset{ 0 };    ///< slice column of output column 0
    int seam{ 0 };           ///< first output column of the right half
    bool mirrored{ false };
    int sourceWidth{ 0 };    ///< columns of one field's slice
    int axisColumn{ 0 };     ///< mirrored: the slice column on the axis
};

/// The layout for a \a width-column slice. Split: field A fills the columns
/// before \a seamColumn, field B the others (the seam clamped to the slice).
/// Mirrored: the axis is at \a seamColumn; the columns from it on show field B
/// as they are and field A reflected, so the composite is twice as wide as the
/// part of the slice on the axis' right.
inline SplitLayout splitLayout(int width, int seamColumn, bool mirrored)
{
    SplitLayout s;
    s.sourceWidth = std::max(0, width);
    s.mirrored = mirrored;
    const int seam = std::clamp(seamColumn, 0, s.sourceWidth);
    s.axisColumn = seam;
    if (!mirrored) {
        s.outWidth = s.sourceWidth;
        s.indexOffset = 0;
        s.seam = seam;
    } else {
        const int half = s.sourceWidth - seam;
        s.outWidth = 2 * half;
        s.indexOffset = seam - half;
        s.seam = half;
    }
    return s;
}

/// Which field an output column takes (0: A, 1: B) and the slice column it
/// reads; -1 when the column reads nothing.
struct SplitSource
{
    int field{ 0 };
    int column{ -1 };
};

inline SplitSource splitSource(const SplitLayout &s, int outColumn)
{
    if (outColumn < 0 || outColumn >= s.outWidth)
        return {};
    if (!s.mirrored)
        return { outColumn < s.seam ? 0 : 1, outColumn };
    // The left half runs away from the axis: output column 0 is the farthest.
    if (outColumn < s.seam)
        return { 0, s.axisColumn + (s.seam - 1 - outColumn) };
    return { 1, s.axisColumn + (outColumn - s.seam) };
}

/// The seam as a column of a slice drawn with pixel \a stride and origin
/// \a origin (the slice's own frame: column i sits at origin + i * stride),
/// from a position given as a pixel index of the full plane (pixel centres at
/// integers; a fraction when the coordinate lies between pixels). The column
/// where the right half starts: a position exactly between two columns puts
/// the seam between them.
inline int seamColumnFromIndex(double fullPlaneIndex, double origin, double stride)
{
    if (!(stride > 0.0) || !std::isfinite(fullPlaneIndex))
        return 0;
    return static_cast<int>(std::lround((fullPlaneIndex - origin) / stride));
}

/// The split composite: \a a and \a b are the two fields' colours (width x
/// height each, 4 bytes a pixel), \a out receives layout.outWidth x height
/// pixels. A field's own opacity weights its half.
inline void composeSplit(const SplitLayout &layout, const std::uint8_t *a, const std::uint8_t *b,
                         double opacityA, double opacityB, int height, blend::Rgba8 *out)
{
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < layout.outWidth; ++x) {
            const SplitSource src = splitSource(layout, x);
            blend::Rgba8 &px = out[static_cast<std::size_t>(y) * layout.outWidth + x];
            px = {};
            const std::uint8_t *field = src.field == 0 ? a : b;
            if (!field || src.column < 0 || src.column >= layout.sourceWidth)
                continue;
            OverAccum acc;
            accumulateOver(acc,
                           &field[(static_cast<std::size_t>(y) * layout.sourceWidth + src.column) * 4],
                           src.field == 0 ? opacityA : opacityB);
            px = finishOver(acc);
        }
    }
}

// ── 3-D opacity ─────────────────────────────────────────────────────────────

/// A field's overall opacity (0..1) scales the ramp of its opacity function;
/// a ramp is a list of (value, opacity) nodes.
inline void scaleOpacityNodes(std::vector<std::pair<double, double>> &nodes, double opacity)
{
    const double k = std::clamp(opacity, 0.0, 1.0);
    for (auto &n : nodes)
        n.second = std::clamp(n.second * k, 0.0, 1.0);
}

/// How opaque a field's most opaque voxels are, as extinction across the box:
/// at ramp 1 a ray crossing the whole box in such material is absorbed to
/// 1 - exp(-6) = 99.75 %. A ray adds up the ramp along its path, so the box
/// fades where the field is faint and is opaque only through its bright parts.
/// Without it (the ramp read as an opacity per sample, a hundred of them along
/// a ray) every voxel above the ramp's start saturated the ray.
inline constexpr double kBoxExtinction = 6.0;

/// The opacity function's value for a ramp value \a r (0..1), per
/// boxOpacityUnitDistance: 1 - exp(-kBoxExtinction r).
inline double boxOpacity(double r)
{
    return 1.0 - std::exp(-kBoxExtinction * std::clamp(r, 0.0, 1.0));
}

/// The unit distance the opacity function of an added field is defined on: the
/// box's longest edge (in the units the volume is drawn in), so a field's
/// opacity is the opacity of a ray across the whole box. 1 (VTK's default)
/// when the edge is unknown.
inline double boxOpacityUnitDistance(double longestEdge)
{
    return longestEdge > 0.0 && std::isfinite(longestEdge) ? longestEdge : 1.0;
}

/// The (value, ramp) nodes of rampNodes as the box's (value, opacity) nodes:
/// each opacity through boxOpacity, a segment cut into pieces so the curve
/// stays smooth under the cast's linear interpolation in value.
inline std::vector<std::pair<double, double>>
boxOpacityNodes(const std::vector<std::pair<double, double>> &rampNodes)
{
    constexpr int kPieces = 8;
    std::vector<std::pair<double, double>> out;
    for (std::size_t i = 0; i < rampNodes.size(); ++i) {
        if (i > 0) {
            const auto &a = rampNodes[i - 1];
            const auto &b = rampNodes[i];
            for (int k = 1; k < kPieces; ++k) {
                const double w = static_cast<double>(k) / kPieces;
                out.emplace_back(a.first + w * (b.first - a.first),
                                 boxOpacity(a.second + w * (b.second - a.second)));
            }
        }
        out.emplace_back(rampNodes[i].first, boxOpacity(rampNodes[i].second));
    }
    return out;
}

/// VTK corrects an opacity-table entry for the sample step only above this
/// (vtkOpenGLVolumeOpacityTable); a smaller one acts as an opacity per sample,
/// so over hundreds of samples a haze that depends on their number. Set to 0
/// the nodes at or below it: a ray across the box loses under 1e-4 of opacity.
inline constexpr double kVtkCorrectedOpacityFloor = 1e-4;

/// Zeroes the nodes whose opacity is at or below kVtkCorrectedOpacityFloor.
inline void zeroUncorrectedOpacity(std::vector<std::pair<double, double>> &nodes)
{
    for (auto &n : nodes) {
        if (n.second <= kVtkCorrectedOpacityFloor)
            n.second = 0.0;
    }
}

// ── Units, reads in flight, and what the 3-D cast can draw ─────────────────

/// A typed limit (Min, Max, Threshold) in the units shown, carried across a
/// switch of the display units: the same physical value, in the new units. An
/// untyped limit stays untyped. \a oldScale and \a newScale are the factors
/// from the file's units to the shown ones (BackendClient::displayValueScale);
/// a limit that cannot be converted (a zero or non-finite factor) is dropped.
inline std::optional<double> rescaleLimit(std::optional<double> limit, double oldScale,
                                          double newScale)
{
    if (!limit)
        return std::nullopt;
    if (!(oldScale != 0.0) || !std::isfinite(oldScale) || !std::isfinite(newScale))
        return std::nullopt;
    const double v = *limit * (newScale / oldScale);
    if (!std::isfinite(v))
        return std::nullopt;
    return v;
}

/// The Min..Max of the 3-D view (and the span it is drawn over) carried across
/// a switch of the display units, as rescaleLimit does one limit: the bar then
/// reads the same values in the new unit. Unset when either end cannot be
/// converted, so the caller leaves the range alone.
inline std::optional<std::pair<double, double>> rescaleRange(double lo, double hi, double oldScale,
                                                             double newScale)
{
    const auto a = rescaleLimit(lo, oldScale, newScale);
    const auto b = rescaleLimit(hi, oldScale, newScale);
    if (!a || !b)
        return std::nullopt;
    return std::make_pair(*a, *b);
}

/// Whether a read that comes back is still the one wanted: asked for the same
/// read (\a asked: the field's read id when it was sent, \a current: its id
/// now, changed by a removal, a re-add or a switch of units) and in the units
/// shown now (\a askedScale, \a shownScale).
inline bool readIsCurrent(std::uint64_t asked, std::uint64_t current, double askedScale,
                          double shownScale)
{
    return asked == current && askedScale == shownScale;
}

/// The one ray cast of several volumes composites only (VTK's multi-input
/// cast has no MIP or MinIP) and has no cropping, so the window's own blend
/// mode (0 Composite, 1 MIP, 2 MinIP) and the headset's clip box are drawn by
/// the window's own volume alone.
inline bool castCanDraw(int blendMode, bool headsetCropping)
{
    return blendMode == 0 && !headsetCropping;
}

}   // namespace visivo::fields
