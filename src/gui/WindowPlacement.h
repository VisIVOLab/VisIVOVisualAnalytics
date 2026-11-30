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

/// Show @p win maximised on @p screen. Its normal geometry is set on that screen
/// first, so the window is created there and un-maximising it lands on the screen
/// too; a minimum size larger than the screen is lowered to it, and a window the
/// system has left partly outside the available area once shown is pulled back.
inline void showMaximisedOn(QWidget *win, QScreen *screen)
{
    if (!win)
        return;
    const QRect available = screen ? screen->availableGeometry() : QRect();
    if (!available.isEmpty()) {
        // What the window needs is its explicit minimum or what its layout asks for
        // (the layout's is not in minimumSize() until the window is first shown).
        const QSize need = win->minimumSize().expandedTo(win->minimumSizeHint());
        const QSize room = windowgeom::minimumOn(need, available);
        if (room != need)
            win->setMinimumSize(room);
        win->setScreen(screen);
        win->setGeometry(windowgeom::fitInside(QRect(available.topLeft(), win->size()), available));
    }
    win->showMaximized();
    if (available.isEmpty())
        return;
    const QPointer<QWidget> guard(win);
    QTimer::singleShot(0, win, [guard, available]() {
        if (!guard || guard->isMaximized() || guard->isFullScreen())
            return;
        guard->setGeometry(windowgeom::fitInside(guard->geometry(), available));
    });
}

}   // namespace visivo

#endif   // WINDOWPLACEMENT_H
