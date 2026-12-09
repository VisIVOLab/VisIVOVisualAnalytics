#ifndef WINDOWGEOMETRY_H
#define WINDOWGEOMETRY_H

// WindowGeometry.h
// Where a new window may sit on a screen (issue #637): an image window opened
// from a large product came up 3440 pt wide at x = -838, y = -1410, partly off
// the screen it opened on. The rule is pure (QRect only, no widgets) so the
// unit tests reach it; WindowPlacement.h applies it to a window.

#include <QRect>
#include <QSize>

#include <algorithm>

namespace visivo::windowgeom {

/// @p wanted brought inside @p available: no larger than it, and moved the least
/// that puts every edge within it. An empty @p available (no screen known) leaves
/// @p wanted as it is.
inline QRect fitInside(const QRect &wanted, const QRect &available)
{
    if (available.isEmpty())
        return wanted;
    const int width = std::clamp(wanted.width(), 1, available.width());
    const int height = std::clamp(wanted.height(), 1, available.height());
    const int x = std::clamp(wanted.x(), available.left(), available.right() - width + 1);
    const int y = std::clamp(wanted.y(), available.top(), available.bottom() - height + 1);
    return QRect(x, y, width, height);
}

/// The smallest size a window may have on a screen: its own minimum, or the
/// screen's room when the minimum is larger (a window that cannot shrink to the
/// screen is the one that ends up off it).
inline QSize minimumOn(const QSize &minimum, const QRect &available)
{
    if (available.isEmpty())
        return minimum;
    return QSize(std::min(minimum.width(), available.width()),
                 std::min(minimum.height(), available.height()));
}

/// The strip a window frame (title bar) takes above the content, which a screen's available
/// area counts but the content's geometry does not.
inline constexpr int kDialogTitleBar = 40;

/// Where a dialog of @p wanted size opens: centred over @p around (the window it was asked
/// from) and wholly inside @p available, cut to it when it is larger. @p titleBar is the
/// strip the window frame takes above the content, which @p available does not count: a
/// dialog as tall as the screen would have its buttons below the dock and its title above
/// the menu bar. An empty @p available leaves the size and centres on @p around.
inline QRect dialogRect(const QSize &wanted, const QRect &available, const QRect &around,
                        int titleBar = kDialogTitleBar)
{
    QRect rect(QPoint(0, 0), wanted);
    if (!around.isEmpty())
        rect.moveCenter(around.center());
    if (available.isEmpty())
        return rect;
    return fitInside(rect, available.adjusted(0, titleBar, 0, 0));
}

/// The frame to give a window that is about to be shown zoomed or full screen in
/// place of another: its NORMAL frame, so that leaving that state goes back where
/// the user had the old window (the zoomed frame would become its normal one). A
/// window in neither state takes @p frame.
inline QRect frameBeforeShowing(const QRect &frame, const QRect &normal, bool maximised,
                                bool fullScreen)
{
    return (maximised || fullScreen) && normal.isValid() && !normal.isEmpty() ? normal : frame;
}

/// Whether a replacement window takes the keyboard: the old window had it now, or
/// had it when the replacement was put over it (the system may have handed it on
/// meanwhile) and the user is still in this application.
inline bool takesKeyboard(bool oldActiveNow, bool activeWhenStaged, bool applicationActive)
{
    return oldActiveNow || (activeWhenStaged && applicationActive);
}

}   // namespace visivo::windowgeom

#endif   // WINDOWGEOMETRY_H
