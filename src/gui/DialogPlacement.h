#ifndef DialogPlacement_h
#define DialogPlacement_h

// DialogPlacement.h
// Where a confirmation the main window asks (Exit, Disconnect) opens. Qt centres
// a dialog on its parent, and the main window is often not where the user is
// looking: hidden behind a viewer, or left on a screen that is no longer there
// (a saved position on a disconnected display put "Do you want to exit?" at
// y = -846, out of reach). The dialog is centred on the window the user is in,
// and kept inside that window's screen. Pure geometry; no widgets.

#include <QPoint>
#include <QRect>
#include <QSize>

#include <algorithm>

namespace visivo::dialogs {

/// Top-left corner of a dialog of size ``dialog``, centred on ``anchor`` (the
/// frame of the window the user is in) and kept inside ``screen`` (that
/// window's available screen area). A dialog larger than the screen is put at
/// the screen's top-left corner. An empty anchor centres on the screen.
inline QPoint centredOn(const QRect &anchor, const QRect &screen, const QSize &dialog)
{
    const QRect around = anchor.isValid() && anchor.intersects(screen) ? anchor : screen;
    QPoint topLeft(around.center().x() - dialog.width() / 2,
                   around.center().y() - dialog.height() / 2);
    if (!screen.isValid())
        return topLeft;
    const int maxX = std::max(screen.left(), screen.right() + 1 - dialog.width());
    const int maxY = std::max(screen.top(), screen.bottom() + 1 - dialog.height());
    topLeft.setX(std::clamp(topLeft.x(), screen.left(), maxX));
    topLeft.setY(std::clamp(topLeft.y(), screen.top(), maxY));
    return topLeft;
}

}   // namespace visivo::dialogs

#endif
