#ifndef WINDOWPLACEMENT_H
#define WINDOWPLACEMENT_H

// WindowPlacement.h
// Shows a viewer window at a bounded size on the screen it was asked for from, and
// keeps it inside that screen whatever its content asks for (issues #637, #1019).
// The rules are in app/WindowGeometry.h; this is their application to a widget.

#include "app/WindowGeometry.h"

#include <QApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QSettings>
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

/// Remembers where the user leaves a viewer window, per kind of window, so the next one
/// of that kind opens there. Parented to the window; it acts when the window closes.
class ViewerFrameKeeper : public QObject
{
public:
    ViewerFrameKeeper(QWidget *win, const QString &key) : QObject(win), m_key(key) {}

    static QString settingsKey(const QWidget *win)
    {
        return QStringLiteral("ViewerWindows/") + QString::fromLatin1(win->metaObject()->className())
               + QStringLiteral("/frame");
    }

    static QRect saved(const QWidget *win)
    {
        return QSettings().value(settingsKey(win)).toRect();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Close) {
            if (auto *win = qobject_cast<QWidget *>(watched); win && !win->isFullScreen()) {
                // The normal frame, so a window closed zoomed comes back un-zoomed.
                const QRect frame = win->normalGeometry();
                if (frame.isValid())
                    QSettings().setValue(m_key, frame);
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QString m_key;
};

/// Have the frame of @p win remembered when it closes (once: a second call changes nothing).
/// A window that takes the place of another (WindowSwap) is not shown through showViewerOn
/// and asks for this itself.
inline void rememberViewerFrame(QWidget *win)
{
    const QString name = QStringLiteral("viewerFrameKeeper");
    if (!win || win->findChild<QObject *>(name, Qt::FindDirectChildrenOnly))
        return;
    auto *keeper = new ViewerFrameKeeper(win, ViewerFrameKeeper::settingsKey(win));
    keeper->setObjectName(name);
    win->installEventFilter(keeper);
}

/// Show a viewer window on @p screen: where the last window of its kind was left when
/// that frame fits the screen, else at a bounded default size centred on it (not the
/// whole screen: #1019). It is pulled back inside the screen if the system leaves it
/// partly outside, and its frame is remembered when it closes.
inline void showViewerOn(QWidget *win, QScreen *screen)
{
    if (!win)
        return;
    const QRect available = screen ? screen->availableGeometry() : QRect();
    if (available.isEmpty()) {
        win->show();
        return;
    }
    // What the window needs is its explicit minimum or what its layout asks for.
    const QSize need = win->minimumSize().expandedTo(win->minimumSizeHint());
    const QSize room = windowgeom::minimumOn(need, available);
    if (room != need)
        win->setMinimumSize(room);
    win->setScreen(screen);
    win->setGeometry(windowgeom::viewerOpeningFrame(ViewerFrameKeeper::saved(win), available, room));
    rememberViewerFrame(win);
    win->show();
    pullBackInside(win, available);
}

}   // namespace visivo

#endif   // WINDOWPLACEMENT_H
