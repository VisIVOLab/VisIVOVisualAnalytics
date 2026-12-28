#ifndef DefaultMask_h
#define DefaultMask_h

// DefaultMask.h
// The default 3-D view of a spectral-line cube drawn through a mask (#755).
//
// The backend smooths, clips and links the cube (SoFiA-like) and answers with
// the voxels that survive: a uint8 mask on the preview's grid (POST
// /v1/cube/preview) or, for a remote session, the numbers of both views. This
// header reads that answer, chooses what the view takes when the "Default mask"
// switch changes, and does the arithmetic of drawing the volume through the
// mask (a copy for the volume only, voxels outside the mask given the invisible
// value the NaN blanks already have), with no widgets and no VTK so it can be
// tested.

#include "CubeLodGeometry.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <utility>
#include <vector>

namespace visivo::defmask {

using Range = std::pair<double, double>;

/// ``default_mask`` of a preview or of a session's levels. ``enabled`` is the
/// session's: the backend draws through the mask now.
struct Info
{
    int voxels = 0;
    double threshold = 0.;
    std::optional<Range> range;
    std::optional<double> plainThreshold;
    std::optional<Range> plainRange;
    bool enabled = false;
};

/// The same numbers in another brightness unit: ``factor`` times each one.
inline Info rescaled(Info info, double factor)
{
    const auto scale = [factor](Range r) { return Range{ r.first * factor, r.second * factor }; };
    info.threshold *= factor;
    if (info.range)
        info.range = scale(*info.range);
    if (info.plainThreshold)
        info.plainThreshold = *info.plainThreshold * factor;
    if (info.plainRange)
        info.plainRange = scale(*info.plainRange);
    return info;
}

inline std::optional<Range> readRange(const QJsonValue &v)
{
    const QJsonArray a = v.toArray();
    if (a.size() == 2 && a.at(0).isDouble() && a.at(1).isDouble()
        && a.at(1).toDouble() > a.at(0).toDouble())
        return Range{ a.at(0).toDouble(), a.at(1).toDouble() };
    return std::nullopt;
}

/// The mask's numbers. Nothing for a null or missing mask (a cube with none, an
/// older backend) and for one without a threshold or with no voxels.
inline std::optional<Info> parseInfo(const QJsonValue &value)
{
    if (!value.isObject())
        return std::nullopt;
    const QJsonObject o = value.toObject();
    const QJsonValue threshold = o.value(QLatin1String("threshold"));
    Info info;
    info.voxels = o.value(QLatin1String("voxels")).toInt();
    if (!threshold.isDouble() || info.voxels <= 0)
        return std::nullopt;
    info.threshold = threshold.toDouble();
    info.range = readRange(o.value(QLatin1String("range")));
    const QJsonValue plain = o.value(QLatin1String("plain_threshold"));
    if (plain.isDouble())
        info.plainThreshold = plain.toDouble();
    info.plainRange = readRange(o.value(QLatin1String("plain_range")));
    info.enabled = o.value(QLatin1String("enabled")).toBool();
    return info;
}

/// Whether the client owes the backend a ``set_default_mask`` after a levels
/// answer. A session draws plain until told, and its mask may only be there some
/// time after the view opened (a chunked cube's search runs in the background):
/// the switch shows the client's wish, so the wish is sent once the mask is
/// known and the session does not draw as wished. Once per wish: a backend that
/// does not take it is not asked at every poll.
struct MaskPush
{
    std::optional<bool> sent;

    bool due(const std::optional<Info> &remote, bool wanted, bool canSend)
    {
        if (!remote || remote->enabled == wanted) {
            sent.reset();   // no mask yet (or gone: a new session), or in step
            return false;
        }
        if (!canSend || sent == wanted)
            return false;
        sent = wanted;
        return true;
    }
};

/// True when ``threshold`` is the mask's own start value (to a float step: the
/// field keeps it as a float), with the view drawn through the mask.
inline bool atMaskStart(double threshold, const Info &info, bool throughMask)
{
    return throughMask
            && std::abs(threshold - info.threshold) <= 2.4e-7 * std::abs(info.threshold) + 1e-30;
}

/// True when the view is through the mask and its threshold is not the mask's
/// start although the user did not type it: another default got in (the
/// session's, in the file's unit, while the view shows the preview's; the plain
/// view's, kept across a blend switch or a reload). With the mask on and the
/// threshold not the user's, the threshold is the mask's start value.
inline bool startIsStale(double threshold, const Info &info, bool throughMask, bool thresholdTyped)
{
    return throughMask && !thresholdTyped && !atMaskStart(threshold, info, true);
}

/// Whether a default colour range is taken now. One already applied stays unless
/// the caller says ``reapply`` (a new mask's range over the last one's: after a
/// switch from Remote to Local the view has taken the old preview's numbers when
/// the deferred preview, in the unit now shown, brings its own); one the user
/// typed is never replaced.
inline bool takesDefaultRange(bool alreadyApplied, bool reapply, bool userRange, double low, double high)
{
    return (!alreadyApplied || reapply) && !userRange && high > low;
}

/// Where the 3-D colour range comes from when a preview arrives.
enum class PreviewRange
{
    OnScreen,       ///< not touched: the same cube read again in another unit (#1039)
    Own,            ///< the view's own range, put back over the rebuilt colour map
    Start,          ///< the one the preview, or its mask, starts the view with
    EarlierDefault, ///< the default taken before
    Data            ///< the data's min..max
};

/// ``newUnit``: the preview replaces the one on screen only to say the same values
/// in another unit, and the range was rescaled with them, so nothing is derived
/// again. ``ownRange``: the view holds a range (typed, or a default), which a new
/// mask's range (``newMaskRange``) replaces when it was only a default.
inline PreviewRange previewRange(bool newUnit, bool ownRange, bool rangeIsDefault, bool newMaskRange,
                                 bool hasStart, bool defaultApplied)
{
    if (newUnit)
        return PreviewRange::OnScreen;
    if (ownRange && !(newMaskRange && rangeIsDefault))
        return PreviewRange::Own;
    if (hasStart)
        return PreviewRange::Start;
    return defaultApplied ? PreviewRange::EarlierDefault : PreviewRange::Data;
}

/// The range a change of stretch or of colour map is built over: the one the view
/// holds (``ownRange``: typed, or a default, ``range``), else none and the data's
/// min..max is taken. The stretch and the range then give the same view in either
/// order (the default scale does not drop the default range, #1041), and a map pick
/// changes the colours only (#1119).
inline std::optional<Range> keptRange(bool ownRange, const Range &range)
{
    if (ownRange && range.second > range.first)
        return range;
    return std::nullopt;
}

/// What the 3-D view knows of its colour range: whether it holds one of its own (else
/// the data's min..max), whether that one is only a default, whether a default may
/// still be taken, and the Min..Max behind it.
struct HeldRange
{
    bool own{ false };
    bool isDefault{ false };
    bool defaultApplied{ false };
    Range typed{ 0.0, 0.0 };
};

/// Apply in the 3-D colour editor (#1134). Only a Min or Max typed, dragged or reset
/// there (``rangeEdited``) makes the range, ``edited``, the user's own; a colour map
/// or a scale chosen there leaves the view's range as it was: the data's, a default,
/// or the one typed before.
inline HeldRange editorApplied(const HeldRange &before, bool rangeEdited, const Range &edited)
{
    if (!rangeEdited)
        return before;
    return { true, false, true, edited };
}

/// Whether such an Apply builds the view's range again instead of keeping the editor's
/// table: always without an edit of Min or Max, whatever the scale before and after.
/// The editor writes its table over what its fields show, and in Log it raises them to a
/// floor of its own (the 1st percentile of the positive samples), above the Min the view
/// holds (#1140); left there by an earlier Apply, that floor is not the view's Min either.
inline bool editorRebuildsRange(bool rangeEdited)
{
    return !rangeEdited;
}

/// Whether a view's default range, taken earlier, gives way to ``incoming``: the
/// range on the view is only a default (not typed: applying one marks the view
/// as having a range of its own, ``rangeIsDefault`` says it was only that) and a
/// different one. A session's range, in the file's unit, replaces the Local
/// view's, in the unit shown; the same range again (every poll) changes nothing.
inline bool defaultRangeGivesWay(bool hasRange, bool rangeIsDefault, const Range &current,
                                 const Range &incoming)
{
    return hasRange && rangeIsDefault && (current.first != incoming.first || current.second != incoming.second);
}

/// What the 3-D view takes when the mask arrives or the switch changes. An empty
/// threshold or range is left as it is: the user typed it (it survives the
/// switch), or the other view has none of its own to offer.
struct Adopt
{
    std::optional<double> threshold;
    std::optional<Range> range;
    /// The plain view has no range of its own: back to the data's min..max.
    bool rangeToData = false;
};

inline Adopt adopt(const Info &info, bool throughMask, bool thresholdTyped, bool rangeTyped)
{
    Adopt a;
    const std::optional<double> threshold =
            throughMask ? std::optional<double>(info.threshold) : info.plainThreshold;
    const std::optional<Range> range = throughMask ? info.range : info.plainRange;
    if (!thresholdTyped)
        a.threshold = threshold;
    if (!rangeTyped) {
        a.range = range;
        a.rangeToData = !range.has_value();
    }
    return a;
}

/// The opacity the ramp gives a voxel at the threshold, plain or through the
/// mask. Through the default mask (#769) the voxels at and above the threshold
/// are signal, the noise is gone, and the ramp starts from the floor: a faint
/// masked voxel, where the bulk of a line sits, is then drawn clearly instead of
/// dim next to the bright core. 0.4 is the plain ramp's first two steps (0.25,
/// then 0.6 at 5 % of the span) taken at their middle: a feature three voxels
/// deep reaches 78 % opacity, as against 58 %. It stays under the next knee
/// (0.6). The backend's ``MASKED_OPACITY_FLOOR`` (render_session/_common.py) is
/// the same number, so Local and Remote draw alike; a test on each side holds
/// them together.
constexpr double kThresholdOpacity = 0.25;
constexpr double kMaskedOpacityFloor = 0.4;

/// With the floor, the floor's point is kept at least this fraction of the span
/// above the range's lower end, where the excluded voxels sit (Composite, MIP):
/// a threshold at the minimum must not give them the floor's opacity. Only a
/// threshold at the minimum is moved (``RampStart::lowest``); one above it is
/// never, whatever the span. The
/// backend's ``MASKED_FILL_GUARD``.
constexpr double kMaskedFillGuard = 1e-6;

/// What the ramp does at the threshold: its opacity there, and where a
/// threshold at the minimum is taken instead (the minimum itself through the
/// plain ramp).
struct RampStart
{
    double opacity = kThresholdOpacity;
    double lowest = 0.;
};

inline RampStart rampStart(bool throughMask, double lower, double upper)
{
    RampStart r;
    r.lowest = lower;
    if (throughMask) {
        r.opacity = kMaskedOpacityFloor;
        r.lowest = std::min(lower + kMaskedFillGuard * (upper - lower), upper);
    }
    return r;
}

/// The 3-D view's blend mode that projects the minimum along the ray (the
/// combo's third entry; 0 is Composite, 1 MIP).
constexpr int kMinIntensityBlend = 2;

/// What a voxel outside the mask holds, and what the opacity must do about it.
/// Composite and MIP never pick the invisible value below the data (it has no
/// opacity and the maximum ignores it), so it serves. MinIP picks the smallest
/// value on the ray *before* the opacity: a value below the data would win on
/// every ray that crosses an excluded voxel and the emission behind it would
/// vanish. There an excluded voxel takes a value above the data, which a
/// minimum never prefers over a real one, and the opacity is closed there:
/// ``plateau`` is where the opacity keeps the top of its ramp up to, ``value``
/// the excluded value, which has none.
struct Excluded
{
    float value = 0.f;
    bool aboveData = false;
    double plateau = 0.;

    bool operator==(const Excluded &o) const
    {
        return value == o.value && aboveData == o.aboveData && plateau == o.plateau;
    }
};

inline Excluded excludedValue(int blendMode, double dataMax, double span, float lowSentinel)
{
    Excluded e;
    e.value = lowSentinel;
    if (blendMode != kMinIntensityBlend)
        return e;
    // A gap of a hundredth of the range, and never less than a few dozen float
    // steps at the top of the data (a narrow range far from zero would round the
    // excluded value back onto a real one): too small to show where the opacity
    // is closed.
    const double steps = 64. * std::numeric_limits<float>::epsilon() * std::max(1., std::abs(dataMax));
    const double gap = std::max(0.01 * (span > 0. ? span : 0.), steps);
    e.aboveData = true;
    e.value = static_cast<float>(dataMax + gap);
    e.plateau = dataMax + 0.5 * gap;
    return e;
}

/// How the volume reads between voxels in a blend mode: nearest (the voxels as they
/// are) or linear (blended between neighbours). MinIP reads nearest: it takes the smallest sample on the
/// ray, and a linear sample between a real voxel and an excluded or blank one is
/// a value that exists nowhere in the data. Between a voxel and the excluded value
/// above the data it climbs through the opacity's plateau and is drawn opaque in
/// the top colour, a bright rim along the edge of the footprint and of the cut;
/// between a voxel and the blank value below it, it is the smallest sample on
/// every ray that grazes the edge. Nearest has only the voxels' own values.
/// Composite and MIP are not changed.
enum class Interpolation { Linear, Nearest };

inline Interpolation interpolationFor(int blendMode)
{
    return blendMode == kMinIntensityBlend ? Interpolation::Nearest : Interpolation::Linear;
}

/// The largest finite value of ``count`` voxels (nothing if none is finite).
inline std::optional<double> finiteMax(const float *values, std::size_t count)
{
    std::optional<double> best;
    for (std::size_t i = 0; i < count; ++i) {
        const float v = values[i];
        if (std::isfinite(v) && (!best || v > *best))
            best = v;
    }
    return best;
}

/// Where the view's voxels stand on the mask's grid, per axis: voxel ``i`` of
/// the displayed data sits at world ``origin + i`` (spacing 1), which is cube
/// voxel ``display.centre(world)``, and the nearest mask sample to that is
/// ``mask.index(cube)`` rounded. A displayed grid that is the mask's own maps
/// to itself; a full-resolution cube repeats each mask voxel over the cube
/// voxels it stands for; a region of the cube maps from its own origin. Clamped
/// to the mask's grid, whose last sample may stand for a partial cell.
inline std::vector<int> axisIndex(int count, double origin, const CubeLodGeometry::Sampling &display,
                                  const CubeLodGeometry::Sampling &mask, int maskCount)
{
    std::vector<int> map(static_cast<std::size_t>(std::max(0, count)));
    for (int i = 0; i < count; ++i) {
        const double cube = display.centre(origin + i);
        const int k = static_cast<int>(std::floor(mask.index(cube) + 0.5));
        map[static_cast<std::size_t>(i)] = std::clamp(k, 0, std::max(0, maskCount - 1));
    }
    return map;
}

/// The mask a view is drawn through, with the grid it lives on: what a surface of
/// that view is computed from. Empty ``voxels``: no mask.
struct GridMask
{
    QByteArray voxels; ///< one byte a sample, x fastest, non-zero = kept
    std::array<int, 3> dims{ 0, 0, 0 };
    CubeLodGeometry::Sampling grid;
};

/// ``mask`` as the isosurface request carries it (``IsosurfaceMask`` of the
/// backend): shape slowest axis first, the bytes in qCompress framing.
inline QJsonObject requestJson(const GridMask &mask)
{
    return { { QStringLiteral("data_base64"),
               QString::fromLatin1(qCompress(mask.voxels, 1).toBase64()) },
             { QStringLiteral("shape"), QJsonArray{ mask.dims[2], mask.dims[1], mask.dims[0] } },
             { QStringLiteral("stride"), mask.grid.scale },
             { QStringLiteral("offset"), mask.grid.offset } };
}

/// ``dst`` = ``src`` with every voxel outside the mask set to ``invisible``. Both
/// arrays are x fastest, then y, then z; ``mask`` is ``maskDims`` the same way,
/// non-zero where the voxel is kept. ``xs``, ``ys`` and ``zs`` are axisIndex of
/// each axis. Returns the number of voxels kept.
inline std::size_t applyMask(const float *src, float *dst, const std::array<int, 3> &dims,
                             const std::uint8_t *mask, const std::array<int, 3> &maskDims,
                             const std::vector<int> &xs, const std::vector<int> &ys,
                             const std::vector<int> &zs, float invisible)
{
    std::size_t kept = 0;
    std::size_t at = 0;
    for (int z = 0; z < dims[2]; ++z) {
        const std::size_t planeBase = static_cast<std::size_t>(zs[static_cast<std::size_t>(z)])
                * static_cast<std::size_t>(maskDims[0]) * static_cast<std::size_t>(maskDims[1]);
        for (int y = 0; y < dims[1]; ++y) {
            const std::uint8_t *row = mask + planeBase
                    + static_cast<std::size_t>(ys[static_cast<std::size_t>(y)])
                            * static_cast<std::size_t>(maskDims[0]);
            for (int x = 0; x < dims[0]; ++x, ++at) {
                if (row[xs[static_cast<std::size_t>(x)]] != 0) {
                    dst[at] = src[at];
                    ++kept;
                } else {
                    dst[at] = invisible;
                }
            }
        }
    }
    return kept;
}

/// The same for a view's cube: ``src`` has ``dims`` samples from world position
/// ``first`` on, shown with ``display``, and ``mask`` lives on its own grid.
inline std::size_t applyMask(const float *src, float *dst, const std::array<int, 3> &dims,
                             const std::array<double, 3> &first,
                             const CubeLodGeometry::Sampling &display, const GridMask &mask,
                             float invisible)
{
    const auto xs = axisIndex(dims[0], first[0], display, mask.grid, mask.dims[0]);
    const auto ys = axisIndex(dims[1], first[1], display, mask.grid, mask.dims[1]);
    const auto zs = axisIndex(dims[2], first[2], display, mask.grid, mask.dims[2]);
    return applyMask(src, dst, dims, reinterpret_cast<const std::uint8_t *>(mask.voxels.constData()),
                     mask.dims, xs, ys, zs, invisible);
}

/// The share (0..1) of ALL the voxels of ``src`` (finite and above ``sentinel``)
/// that are drawn above ``threshold`` through the mask: inside it and above the
/// threshold. The same index maps as applyMask; a large cube is read with a
/// stride (about ``maxSamples`` voxels), one that shares no factor with the row
/// or the plane (else it reads a few columns only). None when no voxel counts.
/// ``anyAbove`` (when given) says whether a drawn voxel above the threshold
/// exists at all: when the sample finds none, the whole cube is scanned for one.
/// ``below``: the voxels drawn below the threshold instead (a minimum-intensity
/// projection draws those, #1002), as a share of the voxels inside the mask.
/// The "share of voxels above" under the threshold slider of a cube drawn
/// through its mask: the unmasked share counts the noise the mask leaves out.
inline std::optional<double> shareAboveMasked(const float *src, const std::array<int, 3> &dims,
                                              const std::uint8_t *mask,
                                              const std::array<int, 3> &maskDims,
                                              const std::vector<int> &xs, const std::vector<int> &ys,
                                              const std::vector<int> &zs, double threshold,
                                              double sentinel, std::size_t maxSamples = 1u << 21,
                                              bool *anyAbove = nullptr, bool below = false)
{
    if (anyAbove)
        *anyAbove = false;
    const std::size_t nx = static_cast<std::size_t>(std::max(0, dims[0]));
    const std::size_t ny = static_cast<std::size_t>(std::max(0, dims[1]));
    const std::size_t nz = static_cast<std::size_t>(std::max(0, dims[2]));
    const std::size_t n = nx * ny * nz;
    if (!src || !mask || n == 0)
        return std::nullopt;
    std::size_t step = maxSamples > 0 && n > maxSamples ? n / maxSamples : 1;
    // Coprime with the row and the plane: every column and row is visited.
    while (step > 1 && (std::gcd(step, nx) != 1 || std::gcd(step, nx * ny) != 1))
        ++step;
    const std::size_t mx = static_cast<std::size_t>(maskDims[0]);
    const std::size_t my = static_cast<std::size_t>(maskDims[1]);
    const auto insideMask = [&](std::size_t i) {
        const std::size_t x = i % nx;
        const std::size_t y = (i / nx) % ny;
        const std::size_t z = i / (nx * ny);
        return mask[static_cast<std::size_t>(zs[z]) * mx * my + static_cast<std::size_t>(ys[y]) * mx
                    + static_cast<std::size_t>(xs[x])]
                != 0;
    };
    const auto drawnAbove = [&](std::size_t i, float v) {
        if (below ? !(v < threshold) : !(v > threshold))
            return false;
        return insideMask(i);
    };
    std::size_t counted = 0, above = 0;
    for (std::size_t i = 0; i < n; i += step) {
        const float v = src[i];
        if (!std::isfinite(v) || !(v > sentinel))
            continue;
        // A minimum-intensity projection draws only the voxels inside the mask, so its
        // share is of those: the voxels the mask leaves out are not part of the base
        // (against all voxels the threshold at the top would read the mask's own
        // fraction, not "nearly all").
        if (below && !insideMask(i))
            continue;
        ++counted;
        if (drawnAbove(i, v))
            ++above;
    }
    if (counted == 0)
        return std::nullopt;
    if (anyAbove) {
        *anyAbove = above > 0;
        // None in the sample: a few drawn voxels may still lie between its steps.
        for (std::size_t i = 0; step > 1 && above == 0 && i < n && !*anyAbove; ++i) {
            const float v = src[i];
            *anyAbove = std::isfinite(v) && v > sentinel && drawnAbove(i, v);
        }
    }
    return static_cast<double>(above) / static_cast<double>(counted);
}

/// A block of a refined level (the level-of-detail view, #769) through the same
/// mask: ``src`` holds the block's samples (x fastest, ``dims`` of them) whose
/// first sample is index ``first`` of a grid that samples the cube as ``block``.
/// Each sample takes the mask voxel its cube position falls in, as the
/// preview's own voxels do (axisIndex), so a refined view and the preview it
/// refines keep and drop the same voxels. Returns the number of samples kept.
inline std::size_t applyMaskToBlock(const float *src, float *dst, const std::array<int, 3> &dims,
                                    const std::array<int, 3> &first,
                                    const CubeLodGeometry::Sampling &block,
                                    const CubeLodGeometry::Sampling &maskGrid, const std::uint8_t *mask,
                                    const std::array<int, 3> &maskDims, float invisible)
{
    const auto xs = axisIndex(dims[0], first[0], block, maskGrid, maskDims[0]);
    const auto ys = axisIndex(dims[1], first[1], block, maskGrid, maskDims[1]);
    const auto zs = axisIndex(dims[2], first[2], block, maskGrid, maskDims[2]);
    return applyMask(src, dst, dims, mask, maskDims, xs, ys, zs, invisible);
}

/// Which request a mask switch makes again when a refined set is on screen: the
/// one still being read if there is one (it replaces the shown set when it lands,
/// and may be a box the user chose), else the shown set itself.
template <class Set>
Set setToReplay(const Set &shown, const Set *pending)
{
    return pending ? *pending : shown;
}

} // namespace visivo::defmask

#endif // DefaultMask_h
