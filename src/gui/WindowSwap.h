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
// this replaces one. The decisions that need no window are in
// app/WindowGeometry.h (frameBeforeShowing, takesKeyboard).
//
// A full-screen window is the exception: macOS gives a full-screen window a
// Space of its own, so the replacement cannot be staged over it. It enters full
// screen itself (one slide to its Space) and the old window goes only then.

#include <QList>
#include <QRect>
#include <QtGlobal>

class QScreen;
class QWidget;

namespace visivo::windowswap {

/// Where a window is and whether the user is in it.
struct Look
{
    bool valid{ false };
    QRect frame;                 ///< its geometry on the screen
    QRect normal;                ///< the frame it returns to when it leaves zoomed or full screen
    bool maximised{ false };     ///< zoomed
    bool fullScreen{ false };
    bool active{ false };        ///< the user's keyboard is in it
    QScreen *screen{ nullptr };
    /// The application's other visible windows by system number, as they stacked
    /// around this one (macOS): the ones below it and the ones above it, each
    /// front to back. Put back after the replacement is shown, whatever the
    /// system did with the order meanwhile.
    QList<qint64> stackedBelow;
    QList<qint64> stackedAbove;
};

/// The look of @p window now; not valid for none.
Look lookOf(const QWidget *window);

/// Puts @p window where @p look says, over @p old (may be null), and has it
/// drawn while it cannot be seen (fully transparent, not taking clicks, not
/// taking the keyboard); the application's other windows stay where they were
/// and the keyboard stays in @p old. A window system animation of its opening
/// is switched off. A full-screen look cannot be staged: the window waits unshown.
void stage(QWidget *window, QWidget *old, const Look &look);

/// Shows the staged @p window in place of @p old: the old window's look is read
/// again (the user may have moved it meanwhile; @p fallback, the look when it
/// was staged, when it is gone), the new one takes it, becomes the active window
/// when the old one was, and the old one is hidden and closed. @p old may be null
/// (closed meanwhile). From full screen the new window enters full screen first,
/// hidden, and the old one goes when it is there.
void reveal(QWidget *window, QWidget *old, const Look &fallback);

/// Without the window system's open/close animation, where the system has one
/// (macOS); nothing elsewhere.
void disableAnimation(QWidget *window);

}   // namespace visivo::windowswap

#endif   // WINDOWSWAP_H
