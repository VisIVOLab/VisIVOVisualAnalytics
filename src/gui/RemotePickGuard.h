#pragma once

// RemotePickGuard.h
// The pick on a Remote 3-D view is answered later than it is asked: the camera
// comes from the backend over HTTP, while the commands that move the view travel
// on the stream's own channel, so the two are not ordered. Two rules keep a
// late answer from picking in a view the user is no longer looking at:
//   - the request waits until the view has been still for a moment, so that a
//     turn, zoom or preset sent just before the click has reached the backend
//     (the HTTP route answers after the commands the backend HAS, not after
//     those still on their way);
//   - the answer is used only when what the click was made against is what is
//     there now: the same click, session, render mode, channel, and no view
//     command sent since.
//
// Header-only, no widgets and no VTK, so it can be tested.

#include <QString>

#include <algorithm>
#include <cstdint>

namespace visivo::planepick {

/// What a click was made against.
struct ViewRevision
{
    std::uint64_t click = 0;           ///< the pick request: a newer click makes this one stale
    QString session;                   ///< the render session the frame came from
    bool remoteShown = false;          ///< the backend's picture is what the 3-D pane shows
    int channel = -1;                  ///< the channel the cutting plane is on
    std::uint64_t viewCommands = 0;    ///< view commands sent so far (turn, zoom, camera, resize, state)

    bool operator==(const ViewRevision &o) const
    {
        return click == o.click && session == o.session && remoteShown == o.remoteShown
                && channel == o.channel && viewCommands == o.viewCommands;
    }
    bool operator!=(const ViewRevision &o) const { return !(*this == o); }
};

/// Whether an answer made for @p asked may still be used in the view @p now.
inline bool answerStillValid(const ViewRevision &asked, const ViewRevision &now)
{
    return asked.remoteShown && asked == now;
}

/// How long to wait before asking the backend for the camera: what is left of
/// @p settleMs since the last view command, @p sinceViewCommandMs ago (negative:
/// none was ever sent). Zero when the view has been still long enough.
inline int settleWaitMs(std::int64_t sinceViewCommandMs, int settleMs)
{
    if (sinceViewCommandMs < 0)
        return 0;
    return static_cast<int>(std::clamp<std::int64_t>(settleMs - sinceViewCommandMs, 0, settleMs));
}

} // namespace visivo::planepick
