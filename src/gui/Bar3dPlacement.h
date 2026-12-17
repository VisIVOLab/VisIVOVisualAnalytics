#pragma once

// Bar3dPlacement.h
// Where the colour bars stand over a 3-D view (#846). The view keeps its whole width and the
// mouse; the bars' column is an overlay on an opaque plate. It stands right of the box's
// framed area, a moderate distance from it; when a zoom or a pan brings the projected data up to
// the plate it slides to the pane's right edge, and comes back only once the data has left it
// with room to spare (no flicker). In a pane much wider than tall the framed spot would leave a
// wide empty band right of the bars (#980), so there the bars simply stand at the edge, as they
// do beside the 2-D picture. Pure maths (no VTK, no widgets) so it can be unit-tested.

#include "ColourBarLayout.h"
#include "SubfindTargetFraming.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace visivo::colourbar {

inline constexpr int kBoxGap = 16;            ///< from the box's framed area to the plate
inline constexpr int kAsideGap = 8;           ///< the data this close to the plate counts as reaching it
inline constexpr int kAsideHysteresis = 24;   ///< it comes back once the data is this far clear
inline constexpr int kMinPlacementPx = 16;    ///< a host shorter than this is not placed against
inline constexpr int kFramedMaxRoom = 48;     ///< the framed spot is used only this close to the edge

/// The column's x when the bars stand against the pane's edge.
inline int bar3dEdgeX(int paneW, int columnW)
{
    return std::max(0, paneW - columnW);
}

/// The column's x when the bars stand beside the box's framed area: the box is centred and, in a
/// wide pane, about as wide as the view is tall (the camera fits the vertical angle), so the plate
/// starts `kBoxGap` right of centre + half the height. Never further right than the pane's edge
/// (in a pane about as wide as it is tall it simply is the edge) and never left of 0. Where the
/// edge is more than `kFramedMaxRoom` further right, the bars stand at the edge instead: only a
/// spot that is close to the edge anyway is worth framing (#980).
inline int bar3dFramedX(int paneW, int paneH, int columnW)
{
    const int plateLeft = paneW / 2 + paneH / 2 + kBoxGap;
    const int edge = bar3dEdgeX(paneW, columnW);
    const int framed = plateLeft - kDataGap;
    if (edge - framed > kFramedMaxRoom)
        return edge;
    return std::clamp(framed, 0, edge);
}

/// The x of the column: beside the framed area, or at the pane's edge once the bars have moved
/// aside. A host too short to place against keeps them at the edge.
inline int bar3dColumnX(int paneW, int paneH, int columnW, bool aside)
{
    if (aside || paneH < kMinPlacementPx)
        return bar3dEdgeX(paneW, columnW);
    return bar3dFramedX(paneW, paneH, columnW);
}

/// How far the bars can move aside in a pane: from where they stand beside the framed area to
/// the pane's edge, in pixels (never negative). In a pane about as wide as tall it is 0.
inline int bar3dAsideRoom(int paneW, int paneH, int columnW)
{
    const int framedUnclamped = paneW / 2 + paneH / 2 + kBoxGap - kDataGap;
    return std::max(0, bar3dEdgeX(paneW, columnW) - framedUnclamped);
}

/// A pane with less than this much room to move aside gets its bars BESIDE the view instead of
/// over it: the overlay could hide data it cannot step away from, and the view then stops at the
/// bars, so there is no dead zone. A pane gives up the overlay below `kMinAsideRoom` and takes
/// it back from `kMinAsideRoom + kAsideRoomHysteresis`, so a resize near the line does not flip
/// the layout back and forth.
inline constexpr int kMinAsideRoom = 32;
inline constexpr int kAsideRoomHysteresis = 24;

/// Whether the bars stand beside the view (it stops at them) rather than over it. `wasBeside` is
/// the state now; a host too short to judge (still being laid out) keeps it, and so does a
/// column with nothing in it.
inline bool bar3dBesideView(bool wasBeside, int paneW, int paneH, int columnW)
{
    if (columnW <= 0 || paneH < kMinPlacementPx)
        return wasBeside;
    const int room = bar3dAsideRoom(paneW, paneH, columnW);
    return wasBeside ? room < kMinAsideRoom + kAsideRoomHysteresis : room < kMinAsideRoom;
}

/// Whether the bars stand aside (at the edge): when the projected data's right edge
/// (`dataRightPx`, in the pane's pixels) comes within `kAsideGap` of where the plate stands
/// beside the framed area (`plateLeftPx`), and, once aside, until it is `kAsideHysteresis` clear.
inline bool bar3dMovesAside(bool wasAside, double dataRightPx, double plateLeftPx)
{
    const double reach = dataRightPx + kAsideGap + (wasAside ? kAsideHysteresis : 0);
    return reach > plateLeftPx;
}

/// The right-most x (pixels of a view `widthPx` x `heightPx`) of the box `bounds` (xmin, xmax,
/// ymin, ymax, zmin, zmax) as `camera` shows it: its eight corners projected. A corner at or
/// behind a perspective camera's plane counts as reaching the far edge of the view. `windowCentreX`
/// is the camera's window centre (VTK: -1..1). Nothing for a degenerate camera or view.
inline std::optional<double> projectedRightPx(const visivo::framing::Camera &camera,
                                              const std::array<double, 6> &bounds, double widthPx,
                                              double heightPx, double windowCentreX = 0.0)
{
    if (!(widthPx > 0.0) || !(heightPx > 0.0))
        return std::nullopt;
    std::array<double, 3> dir{};
    for (std::size_t i = 0; i < 3; ++i)
        dir[i] = camera.focal[i] - camera.position[i];
    const auto norm = [](const std::array<double, 3> &v) {
        return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    };
    const double len = norm(dir);
    if (!(len > 0.0))
        return std::nullopt;
    for (double &c : dir)
        c /= len;
    // The screen's right is the view direction crossed with the up vector.
    std::array<double, 3> right = { dir[1] * camera.viewUp[2] - dir[2] * camera.viewUp[1],
                                    dir[2] * camera.viewUp[0] - dir[0] * camera.viewUp[2],
                                    dir[0] * camera.viewUp[1] - dir[1] * camera.viewUp[0] };
    const double rlen = norm(right);
    if (!(rlen > 0.0))
        return std::nullopt;
    for (double &c : right)
        c /= rlen;
    const double aspect = widthPx / heightPx;
    const double halfTan =
            std::tan(std::clamp(camera.viewAngle, 1e-3, 179.0) * 0.5 * 3.14159265358979323846 / 180.0);
    double best = -std::numeric_limits<double>::infinity();
    for (int corner = 0; corner < 8; ++corner) {
        const std::array<double, 3> p = { bounds[(corner & 1) ? 1 : 0], bounds[(corner & 2) ? 3 : 2],
                                          bounds[(corner & 4) ? 5 : 4] };
        double x = 0.0, depth = 0.0;
        for (std::size_t i = 0; i < 3; ++i) {
            const double v = p[i] - camera.position[i];
            x += v * right[i];
            depth += v * dir[i];
        }
        double ndc;
        if (camera.parallel) {
            if (!(camera.parallelScale > 0.0))
                return std::nullopt;
            ndc = x / (camera.parallelScale * aspect);
        } else if (depth <= 1e-9) {
            return widthPx;   // at or behind the camera: nothing safe to say, treat as reaching
        } else {
            ndc = x / (depth * halfTan * aspect);
        }
        best = std::max(best, (ndc - windowCentreX + 1.0) * 0.5 * widthPx);
    }
    return best;
}

/// projectedRightPx for a streamed page: the backend's picture is drawn scaled and centred in
/// the widget (`frameX`, `frameW`, `frameH`: RemoteRenderWidget::frameRect()), so the camera the
/// backend reports is projected for the picture's own size and the result moved by where the
/// picture starts, into the widget's pixels.
inline std::optional<double> streamedDataRightPx(const visivo::framing::Camera &camera,
                                                 const std::array<double, 6> &bounds, double frameX,
                                                 double frameW, double frameH,
                                                 double windowCentreX = 0.0)
{
    const std::optional<double> right = projectedRightPx(camera, bounds, frameW, frameH, windowCentreX);
    if (!right)
        return std::nullopt;
    return frameX + *right;
}

/// Whether a streamed page's camera can be relied on, from how its reads (GET .../camera) have
/// gone. A page keeps the mode and position its bars have through a stray failed read: every
/// switch between beside and over changes the view's width, and on a streamed page that is a
/// resize sent to the backend (an encoder re-open and a reframe), so a flaky link must not make
/// the pane flip. Only a page that has gone blind for good stands beside the view: `kMaxFailures`
/// failed reads in a row, or a failed read more than `kMaxBlindMs` after the first of the run
/// (the reads are retried while the run lasts). The verdict is taken when a read fails and
/// kept, not re-derived from the clock, so counters left over from a stream that has since
/// dropped cannot trip it later; the window resets it when the stream stops or goes live.
/// Before the first read nothing is known and nothing is forced (the pane's room decides).
struct StreamCameraHealth
{
    static constexpr int kMaxFailures = 3;
    static constexpr long long kMaxBlindMs = 2000;

    int failures = 0;
    long long firstFailureMs = 0;
    bool gone = false;

    void noteRead() { reset(); }
    void noteFailure(long long nowMs)
    {
        if (failures == 0)
            firstFailureMs = nowMs;
        ++failures;
        if (failures >= kMaxFailures || (failures >= 2 && nowMs - firstFailureMs > kMaxBlindMs))
            gone = true;
    }
    void reset()
    {
        failures = 0;
        gone = false;
    }
    bool blind() const { return gone; }
};

}   // namespace visivo::colourbar
