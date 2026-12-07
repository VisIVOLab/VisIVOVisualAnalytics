#pragma once

// LinkViewsMessage.h
// What the status bar says when a cube window turns Link Views on (issue #753).
// No widgets, so it can be tested.

#include <QString>

namespace visivo::linkviews {

/// @p peers: the other linked viewers (cube and image windows) the window is now
/// in step with; @p joined: how many of the cube windows among them were off and
/// were brought in by this press.
inline QString statusText(int peers, int joined)
{
    if (peers <= 0)
        return QStringLiteral("Linked views: on. No other cube window is open and no image window "
                              "has Link Views on, so nothing follows this one yet.");
    QString text = QStringLiteral("Linked views: on (%1 linked viewer(s) synced").arg(peers);
    if (joined > 0)
        text += QStringLiteral(", %1 cube window(s) brought in; switch Linked off in a window to "
                               "leave the group").arg(joined);
    return text + QStringLiteral(").");
}

} // namespace visivo::linkviews
