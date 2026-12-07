#pragma once
// LayerSwipe.h
// The geometry of the image viewer's Swipe mode (issue #48): a divider across the
// image with one layer on each side. Where a layer's pixels end up on screen
// is the base image's plane (the same Affine2D the Additive blend resamples
// with, LayerBlend.h); this decides which of a layer's pixels lie on its side of
// the divider, so the window can crop the layer's mapper to them. The crop is in
// the plane the window draws in, so it follows every pan and zoom by itself.
// Standard C++ only (no Qt, no VTK), so it is unit-tested.

#include "LayerBlend.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace visivo::swipe {

enum class Orientation {
    Vertical,     ///< the divider is a vertical line: the first layer is on its left
    Horizontal    ///< the divider is a horizontal line: the first layer is above it
};

/// Whether the first (or second) layer is the one at the LOW end of the divider's
/// axis: left of a vertical divider, below a horizontal one (world y points up).
inline bool keepsLowSide(Orientation orientation, bool first)
{
    return orientation == Orientation::Vertical ? first : !first;
}

/// A run of pixel indices lo..hi, inclusive; empty when hi < lo.
struct PixelRange
{
    int lo{ 0 };
    int hi{ -1 };
    bool empty() const { return hi < lo; }
    bool operator==(const PixelRange &o) const { return lo == o.lo && hi == o.hi; }
};

/// The pixels 0..n-1 of one axis, whose centres lie at e + s * i, that are on the
/// low side (centre below @p divider) or the high side (at or above it). Taking
/// the pixel centre as the test makes the two sides of one grid a partition: no
/// pixel is in both and none is in neither. A spacing @p s of either sign works
/// (an RA axis often runs backwards).
inline PixelRange keptPixels(double e, double s, int n, double divider, bool keepLow)
{
    if (n <= 0 || !std::isfinite(e) || !std::isfinite(s) || !std::isfinite(divider) || s == 0.0)
        return {};
    // The divider as a fractional index, held to a range the int casts can take.
    const double t = std::clamp((divider - e) / s, -1.0, static_cast<double>(n) + 1.0);
    PixelRange r;
    if (s > 0.0) {
        // centre < divider  <=>  i < t
        if (keepLow) {
            r.lo = 0;
            r.hi = static_cast<int>(std::ceil(t)) - 1;
        } else {
            r.lo = static_cast<int>(std::ceil(t));
            r.hi = n - 1;
        }
    } else {
        // centre < divider  <=>  i > t (dividing by a negative spacing)
        if (keepLow) {
            r.lo = static_cast<int>(std::floor(t)) + 1;
            r.hi = n - 1;
        } else {
            r.lo = 0;
            r.hi = static_cast<int>(std::floor(t));
        }
    }
    r.lo = std::max(r.lo, 0);
    r.hi = std::min(r.hi, n - 1);
    return r;
}

/// The edges of a layer's pixels along one axis (centres at e + s i, n pixels):
/// half a pixel beyond the first and last centre. The footprint the divider can
/// sweep over.
inline void axisEdges(double e, double s, int n, double *lo, double *hi)
{
    const double a = e - 0.5 * s;
    const double b = e + (n - 0.5) * s;
    *lo = std::min(a, b);
    *hi = std::max(a, b);
}

/// The part of a layer that stays on screen: pixel ranges on both axes.
struct Crop
{
    PixelRange x;
    PixelRange y;
    bool empty() const { return x.empty() || y.empty(); }
    bool operator==(const Crop &o) const { return x == o.x && y == o.y; }
};

/// A layer drawn without rotation: its pixel rows and columns stay along the
/// plane's axes, so a vertical or horizontal divider cuts whole rows or columns.
/// A rotated layer (a header that is turned against the base) is cut along a
/// slanted line, which a rectangle of pixels cannot follow.
///
/// A layer placed on the base's sky by a fitted transform (another pixel scale,
/// another reference point) carries tiny off-diagonal terms: it counts as drawn
/// without rotation when the slant over its whole @p width x @p height stays under
/// half of one of its own pixels. Cutting whole columns or rows already rounds by
/// up to half a pixel, so the cut then lies within one pixel of the divider along
/// the whole layer. Without a size, only an exact zero passes.
inline bool axisAligned(const blend::Affine2D &m, int width = 0, int height = 0)
{
    if (width <= 0 || height <= 0) {
        const double scale = std::fabs(m.a) + std::fabs(m.d);
        const double tol = 1e-9 * (scale > 0.0 ? scale : 1.0);
        return std::fabs(m.b) <= tol && std::fabs(m.c) <= tol;
    }
    // x drifts by b per row (over height rows), y by c per column (over width).
    return std::fabs(m.b) * height <= 0.5 * std::fabs(m.a)
            && std::fabs(m.c) * width <= 0.5 * std::fabs(m.d);
}

/// The pixels of a @p width x @p height layer (placed in the plane by
/// @p dataToWorld, its pixel indices counted from the first one of its extent)
/// that stay when the divider is at @p divider along the axis of @p orientation
/// and the layer is the one on the low or high side. The other axis is kept whole.
inline Crop cropFor(const blend::Affine2D &dataToWorld, int width, int height,
                    Orientation orientation, double divider, bool keepLow)
{
    Crop c;
    if (orientation == Orientation::Vertical) {
        c.x = keptPixels(dataToWorld.e, dataToWorld.a, width, divider, keepLow);
        c.y = { 0, height - 1 };
    } else {
        c.x = { 0, width - 1 };
        c.y = keptPixels(dataToWorld.f, dataToWorld.d, height, divider, keepLow);
    }
    return c;
}

/// The two layers a swipe compares, by row; -1 when there are fewer than two.
struct Pair
{
    int first{ -1 };
    int second{ -1 };
    bool valid() const { return first >= 0 && second >= 0 && first != second; }
};

/// The pair a swipe starts with: the base layer (row @p base, which a card drag
/// can move off row 0) against the active one, or, when the base is the active
/// one, against the first visible other layer (the first other layer when none is
/// visible). @p visible has one entry per layer.
inline Pair defaultPair(const std::vector<bool> &visible, int current, int base)
{
    const int count = static_cast<int>(visible.size());
    if (count < 2)
        return {};
    if (base < 0 || base >= count)
        base = 0;
    if (current >= 0 && current < count && current != base)
        return { base, current };
    for (int r = 0; r < count; ++r)
        if (r != base && visible[static_cast<std::size_t>(r)])
            return { base, r };
    return { base, base == 0 ? 1 : 0 };
}

/// @p pair with its first layer set to @p row. Choosing the layer the other
/// side already shows swaps the two, so a pair is never one layer twice.
inline Pair withFirst(Pair pair, int row)
{
    if (row == pair.second)
        pair.second = pair.first;
    pair.first = row;
    return pair;
}

inline Pair withSecond(Pair pair, int row)
{
    if (row == pair.first)
        pair.first = pair.second;
    pair.second = row;
    return pair;
}

/// The divider kept within the plane the two layers cover, so it cannot be lost
/// off the edge of both (a drag past the image, a pair whose footprint changed).
inline double clampedDivider(double divider, double lo, double hi)
{
    if (!(lo <= hi))
        return divider;
    return std::clamp(divider, lo, hi);
}

/// Whether a click at @p position is on the divider, within @p tolerance (both in
/// the plane's units, along the divider's axis).
inline bool nearDivider(double position, double divider, double tolerance)
{
    return std::fabs(position - divider) <= tolerance;
}

}   // namespace visivo::swipe
