#include "ViewResetKey.h"

#include "RemoteCameraPreset.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QCursor>
#include <QKeyEvent>
#include <QKeySequence>
#include <QPointer>
#include <QWidget>

namespace {

constexpr char kProperty[] = "visivoResetKeyView";

/// The registered view that is @p widget or holds it, within @p window.
QWidget *viewOf(QWidget *widget, const QWidget *window)
{
    for (QWidget *w = widget; w && w->window() == window; w = w->parentWidget())
        if (w->property(kProperty).isValid())
            return w;
    return nullptr;
}

/// The window's main view on screen, else any of its views.
QWidget *mainViewOf(const QWidget *window)
{
    QWidget *any = nullptr;
    const QList<QWidget *> widgets = window->findChildren<QWidget *>();
    for (QWidget *w : widgets) {
        const QVariant main = w->property(kProperty);
        if (!main.isValid() || !w->isVisible() || w->window() != window)
            continue;
        if (main.toBool())
            return w;
        any = w;
    }
    return any;
}

class ResetKeyRouter : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (!watched->isWidgetType())
            return false;
        if (event->type() == QEvent::Wheel || event->type() == QEvent::Show) {
            takeFocus(static_cast<QWidget *>(watched), event->type());
            return false;
        }
        if (event->type() != QEvent::KeyPress)
            return false;
        auto *receiver = static_cast<QWidget *>(watched);
        const auto *key = static_cast<QKeyEvent *>(event);
        // A VTK view hands every key to its interactor: the ones the app does not offer stop
        // here (#1091). Shortcuts are matched before the key press, so they keep theirs.
        // Undo and redo pass: the cube's 2-D panes take them from the key press (region edits).
        if (receiver->inherits("QVTKOpenGLNativeWidget")
            && visivo::remote::isVtkDefaultKey(key->text(), key->key())
            && !key->matches(QKeySequence::Undo) && !key->matches(QKeySequence::Redo))
            return true;
        // Only the first delivery: not the parents an ignored key climbs to, and not the
        // copy sent to a view below.
        QWidget *focus = QApplication::focusWidget();
        if (receiver != (focus ? focus : QApplication::activeWindow()))
            return false;
        if (!visivo::remote::isCameraResetKeyPress(key->text(), key->modifiers()))
            return false;
        const QWidget *window = receiver->window();
        QWidget *pointed = viewOf(QApplication::widgetAt(QCursor::pos()), window);
        const QWidget *focused = viewOf(receiver, window);
        const bool focusIsView = focused != nullptr;
        using visivo::remote::ResetKeyRoute;
        const ResetKeyRoute route = visivo::remote::resetKeyRoute(
                // Every text field asks for an input method; a view does not count as one.
                !focusIsView && receiver->testAttribute(Qt::WA_InputMethodEnabled),
                pointed != nullptr, pointed && focused == pointed, focusIsView,
                qobject_cast<QAbstractItemView *>(receiver) != nullptr
                        || qobject_cast<QComboBox *>(receiver) != nullptr);
        QWidget *target = route == ResetKeyRoute::PointedView ? pointed
                : route == ResetKeyRoute::MainView            ? mainViewOf(window)
                                                              : nullptr;
        if (!target)
            return false;
        QKeyEvent press(QEvent::KeyPress, key->key(), key->modifiers(), key->text());
        QCoreApplication::sendEvent(target, &press);
        return true;
    }

private:
    /// A wheel zoom is use of the view, as a click is: a field left with the focus would keep
    /// "r" otherwise. A window that opens with no focus gives it to its main view, so that no
    /// text field takes it by tab order.
    static void takeFocus(QWidget *view, QEvent::Type type)
    {
        const QVariant main = view->property(kProperty);
        if (!main.isValid())
            return;
        if (type == QEvent::Wheel)
            view->setFocus(Qt::MouseFocusReason);
        else if (main.toBool() && !view->window()->focusWidget())
            view->setFocus(Qt::OtherFocusReason);
    }
};

}   // namespace

namespace visivo {

void installViewKeys()
{
    static QPointer<ResetKeyRouter> router;
    if (!router && qApp) {
        router = new ResetKeyRouter(qApp);
        qApp->installEventFilter(router);
    }
}

void addResetKeyView(QWidget *view, bool main)
{
    if (!view || !qApp)
        return;
    installViewKeys();
    view->setProperty(kProperty, main);
}

}   // namespace visivo
