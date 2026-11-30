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

}   // namespace visivo::windowgeom

#endif   // WINDOWGEOMETRY_H
