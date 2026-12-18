#pragma once

// Bar3dPlacement.h
// Where the colour bars stand over a 3-D view (#846, #993). The view keeps its whole width and
// the mouse; the bars' column is an overlay on an opaque plate at the pane's right edge, the
// same place as the bars of every 2-D pane. A pane with no room right of the box's framed area
// (about as wide as tall) gets its bars BESIDE the view instead: the view stops at them, so the
// bars never cover the box. Pure maths (no VTK, no widgets) so it can be unit-tested.

#include "ColourBarLayout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace visivo::colourbar {

inline constexpr int kBoxGap = 16;            ///< from the box's framed area to the plate
inline constexpr int kMinPlacementPx = 16;    ///< a host shorter than this is not placed against

/// The column's x: the pane's right edge, in every pane.
inline int bar3dEdgeX(int paneW, int columnW)
{
    return std::max(0, paneW - columnW);
}

/// The room between the box's framed area (the box is centred and, in a wide pane, about as wide
/// as the view is tall: the camera fits the vertical angle) and the column at the pane's edge,
/// in pixels (never negative). In a pane about as wide as tall it is 0.
inline int bar3dAsideRoom(int paneW, int paneH, int columnW)
{
    const int framedUnclamped = paneW / 2 + paneH / 2 + kBoxGap - kDataGap;
    return std::max(0, bar3dEdgeX(paneW, columnW) - framedUnclamped);
}

/// A pane with less than this much room right of the box gets its bars BESIDE the view instead
/// of over it: the overlay would cover the box, and the view then stops at the bars, so there is
/// no dead zone. A pane gives up the overlay below `kMinAsideRoom` and takes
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

/// Whether a streamed page's camera can be relied on, from how its reads (GET .../camera) have
/// gone. A page keeps the mode its bars have through a stray failed read: every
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
