#pragma once

// VolumeOpacityRamp.h
// The 3-D volume's opacity ramp in a minimum-intensity projection (issue #1002).
//
// Composite and MIP draw the voxels above the threshold: transparent below it,
// rising towards high values (vtkWindowCube::fillRampOn). A MinIP ray carries the
// smallest value along it, which in a noise cube sits near the data's minimum, so
// the same ramp makes the cube vanish at both ends of the slider. In MinIP the
// threshold is inverted: opaque at low values, ramping down to transparent at the
// threshold, transparent above it. The scale (Linear / Log / Sqrt ...) bends the
// ramp as it does the other blend modes.
//
// The backend's ``_build_opacity_tf`` (render_session/_common.py) draws the same
// shape on the linear scale, so Local and Remote match; a test on each side holds
// the numbers together.
//
// No widgets and no VTK, so it can be tested.

#include "DefaultMask.h"
#include "LutScale.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace visivo::volramp {

/// The blend mode that projects the minimum along the ray (the combo's third entry).
constexpr int kMinIntensityBlend = visivo::defmask::kMinIntensityBlend;

/// (value, opacity) nodes, ascending in value.
using Knots = std::vector<std::pair<double, double>>;

/// The nodes of the MinIP ramp over [lower, upper] for ``threshold``, on a scale.
/// A threshold at or under ``lower`` keeps nothing (all transparent); one above
/// ``upper`` keeps everything, and so does one at ``upper`` (a flat ramp: the top of the
/// slider shows the whole cube, not a cube whose last fraction fades). The shape, mirrored from
/// the other modes' ramp (0.25 at 1 % of the span, 0.6 at 5 %, 0.9 at 20 %, 1 at the
/// end), reads from the threshold downwards:
///
///   opacity
///   1.0 |___
///   0.9 |   \___
///   0.6 |       \___
///   0.25|           \___
///   0.0 |               \_______________
///        lower   t-20%  t-5% t-1%  t        upper
///
/// The voxels the default mask excludes sit above the data in MinIP and are closed
/// by the caller, and the mask's opacity floor (rampStart) belongs to the other
/// modes' ramp, whose threshold is where the opacity begins: none of it applies here.
inline Knots minIntensityKnots(LutScale::Mode mode, double gamma, double threshold, double lower,
                               double upper)
{
    Knots out;
    const double span = upper - lower;
    if (!(span > 0.0)) {
        // No range to draw on: a gentle flat ramp, as the other modes have.
        out.push_back({ lower, 0.0 });
        out.push_back({ upper, 0.4 });
        return out;
    }
    if (!(threshold > lower)) {
        // Nothing lies below the data's minimum: nothing is drawn.
        out.push_back({ lower, 0.0 });
        out.push_back({ upper, 0.0 });
        return out;
    }
    if (threshold >= upper) {
        // The top of the slider keeps the whole cube, its last fraction included.
        out.push_back({ lower, 1.0 });
        out.push_back({ upper, 1.0 });
        return out;
    }

    out.push_back({ lower, 1.0 });
    const double ut = LutScale::position(mode, threshold, lower, upper, gamma);
    // The knots lie at fixed distances below the threshold on the scale; each is
    // sampled densely on a non-linear scale so VTK's interpolation, linear in
    // value, follows the curve (as fillRampOn does).
    const std::array<std::pair<double, double>, 3> below{ {
            { std::max(0.0, ut - 0.20), 0.9 },
            { std::max(0.0, ut - 0.05), 0.6 },
            { std::max(0.0, ut - 0.01), 0.25 } } };
    const int steps = mode == LutScale::Mode::Linear ? 1 : 16;
    const double minGap = span / 8192.0;   // no two nodes closer than a texture resolves
    double lastX = lower;
    double prevU = 0.0, prevA = 1.0;
    const auto add = [&](double x, double a, bool knot) {
        // Only what lies strictly between the minimum and the threshold: the
        // minimum is the first node, the threshold the one set last.
        if (!(x > lower) || !(x < threshold))
            return;
        if (!knot && x - lastX < minGap)
            return;
        out.push_back({ x, a });
        lastX = x;
    };
    for (const auto &[u, a] : below) {
        if (!(u > prevU))
            continue;   // a knot the clamp at the minimum folded onto the previous one
        for (int k = 1; k <= steps; ++k) {
            const double w = static_cast<double>(k) / steps;
            add(LutScale::valueAt(mode, prevU + w * (u - prevU), lower, upper, gamma),
                prevA + w * (a - prevA), k == steps);
        }
        prevU = u;
        prevA = a;
    }
    // From the last knot down to zero at the threshold itself.
    if (prevU < ut) {
        for (int k = 1; k < steps; ++k) {
            const double w = static_cast<double>(k) / steps;
            add(LutScale::valueAt(mode, prevU + w * (ut - prevU), lower, upper, gamma),
                prevA * (1.0 - w), false);
        }
    }
    out.push_back({ threshold, 0.0 });
    out.push_back({ upper, 0.0 });
    return out;
}

/// The threshold across a blend-mode switch (issue #1002). In MinIP the threshold keeps what
/// lies below it, so the first view there is the whole cube (the threshold at the top of the
/// range) unless the user has set one in MinIP this session; going back, the threshold the
/// view had in Composite / MIP returns. One remembered value per direction.
struct MinIpThreshold
{
    std::optional<double> own;       ///< the user's threshold in MinIP
    std::optional<double> outside;   ///< the one left behind in Composite / MIP

    /// Entering MinIP from ``current``: the threshold to show there.
    double enter(double current, double top)
    {
        outside = current;
        return own.value_or(top);
    }
    /// Leaving MinIP: the threshold to bring back (none when nothing was left behind).
    std::optional<double> leave()
    {
        const std::optional<double> back = outside;
        outside.reset();
        return back;
    }
    /// The user moved the threshold while in MinIP.
    void userSet(double value) { own = value; }
    /// A unit change: both remembered values are numbers in the unit shown.
    void scale(double factor)
    {
        if (own)
            own = *own * factor;
        if (outside)
            outside = *outside * factor;
    }
    /// A new cube: nothing of the last one's applies.
    void reset()
    {
        own.reset();
        outside.reset();
    }
};

/// Whether the client's threshold is what the backend session must hold: one the user
/// chose, one a blend switch put on the view (MinIP's start, or the one it restored), or
/// the MinIP view itself, whose start is the client's. Otherwise the session keeps its own
/// default (issue #82).
inline bool clientOwnsThreshold(bool userSet, bool movedByBlend, int blendMode)
{
    return userSet || movedByBlend || blendMode == kMinIntensityBlend;
}

/// A blend switch across MinIP's boundary (either way) moves the threshold, so the
/// session is told it on every such switch.
inline bool crossesMinIp(int before, int now)
{
    return (before == kMinIntensityBlend) != (now == kMinIntensityBlend);
}

} // namespace visivo::volramp
