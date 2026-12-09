#ifndef WINDOWSWAP_H
#define WINDOWSWAP_H

// WindowSwap.h
// A viewer window that takes the place of another one (a step of a run's
// timeline makes a new window for the next output, as the particle window's
// does): the user sees the same window change its data, not one window appear
// and another vanish. The new window is put exactly over the old one, drawn
// where nobody can see it, and shown (the old one gone) in one turn of the
// event loop; the geometry, the zoomed state, the screen, the z-order and the
// keyboard focus are the old window's. WindowPlacement.h places a new window;
// this replaces one.

#include <QRect>

class QScreen;
class QWidget;

namespace visivo::windowswap {

/// Where a window is and whether the user is in it.
struct Look
{
    bool valid{ false };
    QRect frame;                 ///< its geometry on the screen
    bool maximised{ false };     ///< zoomed
    bool fullScreen{ false };
    bool active{ false };        ///< the user's keyboard is in it
    QScreen *screen{ nullptr };
};

/// The look of @p window now; not valid for none.
Look lookOf(const QWidget *window);

/// Puts @p window where @p look says, over @p old (may be null), and has it
/// drawn while it cannot be seen (fully transparent, not taking clicks, not
/// taking the keyboard). A window system animation of its opening is switched
/// off. A full-screen look cannot be staged (the system opens a full-screen
/// window on a Space of its own): the window waits unshown.
void stage(QWidget *window, QWidget *old, const Look &look);

/// Shows the staged @p window in place of @p old: the old window's look is read
/// again (the user may have moved it meanwhile; @p fallback when it is gone),
/// the new one takes it, becomes the active window when the old one was, and
/// the old one is hidden and closed. @p old may be null (closed meanwhile).
void reveal(QWidget *window, QWidget *old, const Look &fallback);

/// Without the window system's open/close animation, where the system has one
/// (macOS); nothing elsewhere.
void disableAnimation(QWidget *window);

}   // namespace visivo::windowswap

#endif   // WINDOWSWAP_H
