#ifndef WINDOWPLACEMENT_H
#define WINDOWPLACEMENT_H

// WindowPlacement.h
// Shows a viewer window maximised on the screen it was asked for from, and keeps
// it inside that screen whatever its content asks for (issue #637). The rule is
// app/WindowGeometry.h; this is its application to a widget.

#include "app/WindowGeometry.h"

#include <QApplication>
#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QWidget>

namespace visivo {

/// The screen a window opened on behalf of @p requester belongs on: the screen of
/// the window the user is working in (the particle window a smoothed slice was
/// made in, not a main window on another screen), else the requester's, else the
/// primary one.
inline QScreen *screenForNewWindow(const QWidget *requester)
{
    if (const QWidget *active = QApplication::activeWindow())
        if (QScreen *s = active->screen())
            return s;
    if (requester)
        if (QScreen *s = requester->screen())
            return s;
    return QGuiApplication::primaryScreen();
}

/// Put @p win on @p screen, inside its available area: its normal geometry is set
/// there first, so the window is created on that screen (and un-maximising it lands
/// on the screen too); a minimum size larger than the screen is lowered to it. The
/// window is at the area's corner, or in its middle when @p centred.
/// @return the available area (empty when no screen is known).
inline QRect placeInside(QWidget *win, QScreen *screen, bool centred = false)
{
    const QRect available = win && screen ? screen->availableGeometry() : QRect();
    if (available.isEmpty())
        return available;
    // What the window needs is its explicit minimum or what its layout asks for
    // (the layout's is not in minimumSize() until the window is first shown).
    const QSize need = win->minimumSize().expandedTo(win->minimumSizeHint());
    const QSize room = windowgeom::minimumOn(need, available);
    if (room != need)
        win->setMinimumSize(room);
    win->setScreen(screen);
    // A size the layout will ask for is the size it opens at: it is clamped now.
    const QSize size = centred ? win->size().expandedTo(room) : win->size();
    QRect wanted(available.topLeft(), size);
    if (centred)
        wanted.moveCenter(available.center());
    win->setGeometry(windowgeom::fitInside(wanted, available));
    return available;
}

/// A window the system has left partly outside @p available once shown is pulled
/// back (a maximised one is left alone).
inline void pullBackInside(QWidget *win, const QRect &available)
{
    if (!win || available.isEmpty())
        return;
    const QPointer<QWidget> guard(win);
    QTimer::singleShot(0, win, [guard, available]() {
        if (!guard || guard->isMaximized() || guard->isFullScreen())
            return;
        guard->setGeometry(windowgeom::fitInside(guard->geometry(), available));
    });
}

/// Put a dialog that is about to be shown at its own size inside the screen it opens on,
/// centred over the window it was asked from. The size is cut to the screen's room and its
/// minimum size lowered to it, so the buttons at the foot are never under the dock.
inline void placeDialogInScreen(QWidget *dialog)
{
    if (!dialog)
        return;
    QScreen *screen = dialog->parentWidget() ? dialog->parentWidget()->screen() : nullptr;
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const QRect available = screen ? screen->availableGeometry() : QRect();
    const QRect around = dialog->parentWidget() ? dialog->parentWidget()->frameGeometry() : QRect();
    if (!available.isEmpty()) {
        const QSize need = dialog->minimumSize().expandedTo(dialog->minimumSizeHint());
        const QSize room = windowgeom::minimumOn(need, available.adjusted(0, windowgeom::kDialogTitleBar, 0, 0));
        if (room != need)
            dialog->setMinimumSize(room);
    }
    dialog->setGeometry(windowgeom::dialogRect(dialog->size(), available, around));
}

/// Show @p win maximised on @p screen, its normal geometry on that screen, and
/// pulled back inside it if the system leaves it partly outside.
inline void showMaximisedOn(QWidget *win, QScreen *screen)
{
    if (!win)
        return;
    const QRect available = placeInside(win, screen);
    win->showMaximized();
    pullBackInside(win, available);
}

}   // namespace visivo

#endif   // WINDOWPLACEMENT_H
