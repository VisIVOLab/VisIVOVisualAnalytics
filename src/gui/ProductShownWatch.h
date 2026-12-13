#ifndef PRODUCT_SHOWN_WATCH_H
#define PRODUCT_SHOWN_WATCH_H
// ProductShownWatch.h
// The visibility box of a product row (#883) follows a result window that the
// user can also close with its own X. This tells the viewer when such a window
// is shown or hidden, so the box is rewritten from what is on screen.
//
// Header-only and without moc: the watcher is a child of the window, so it goes
// with it and nothing is left to disconnect.

#include <QEvent>
#include <QObject>
#include <QTimer>
#include <QWidget>

#include <functional>

namespace visivo {

class ShownWatcher final : public QObject
{
public:
    ShownWatcher(QWidget *window, std::function<void()> changed)
        : QObject(window), m_changed(std::move(changed))
    {
        window->installEventFilter(this);
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Show || event->type() == QEvent::Hide) {
            // After the event: a closing window is not hidden yet when it is told
            // to close, and the viewer reads the state, not the event. Not tied to
            // this object: a window that deletes itself on close takes it along
            // before the timer fires, and the box must still be rewritten.
            QTimer::singleShot(0, [changed = m_changed]() { changed(); });
        }
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void()> m_changed;
};

/// Watch @p window once, however often the viewer asks.
inline void watchShown(QWidget *window, const std::function<void()> &changed)
{
    if (!window || window->property("visivoShownWatched").toBool())
        return;
    window->setProperty("visivoShownWatched", true);
    new ShownWatcher(window, changed);
}

}   // namespace visivo

#endif   // PRODUCT_SHOWN_WATCH_H
