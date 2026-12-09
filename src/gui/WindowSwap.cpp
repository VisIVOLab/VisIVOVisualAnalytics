// WindowSwap.cpp
// See WindowSwap.h.

#include "WindowSwap.h"

#include "app/WindowGeometry.h"

#include <QGuiApplication>
#include <QMetaObject>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QWidget>
#include <QWindow>

#include <memory>

#ifdef Q_OS_MACOS
#include <objc/message.h>
#include <objc/runtime.h>
#endif

namespace visivo::windowswap {

namespace {

constexpr int kFullScreenGiveUpMs = 3000;   ///< a window not full screen by then is shown as it is
constexpr int kFullScreenPollMs = 40;

#ifdef Q_OS_MACOS
// The system's own calls, through the Objective-C runtime (this file is plain
// C++: a few messages are not worth an Objective-C++ source and its build
// language). Qt's native id on macOS is the window's content NSView.
template <typename Result, typename... Args>
Result send(id receiver, const char *selector, Args... args)
{
    using Message = Result (*)(id, SEL, Args...);
    return reinterpret_cast<Message>(objc_msgSend)(receiver, sel_registerName(selector), args...);
}

id nativeWindow(QWidget *widget)
{
    if (!widget)
        return nullptr;
    const WId view = widget->winId();   // makes the native window
    if (!view)
        return nullptr;
    return send<id>(reinterpret_cast<id>(view), "window");
}

constexpr long kOrderAbove = 1;    // NSWindowAbove
constexpr long kOrderBelow = -1;   // NSWindowBelow

long numberOf(id nsWindow)
{
    return send<long>(nsWindow, "windowNumber");
}

// The application's visible windows, front to back, by system number.
QList<qint64> visibleWindowNumbers()
{
    QList<qint64> numbers;
    id app = send<id>(reinterpret_cast<id>(objc_getClass("NSApplication")), "sharedApplication");
    id ordered = app ? send<id>(app, "orderedWindows") : nullptr;
    if (!ordered)
        return numbers;
    const unsigned long count = send<unsigned long>(ordered, "count");
    for (unsigned long i = 0; i < count; ++i) {
        id window = send<id>(ordered, "objectAtIndex:", i);
        if (window && send<unsigned char>(window, "isVisible"))
            numbers.append(numberOf(window));
    }
    return numbers;
}

id windowWithNumber(qint64 number)
{
    id app = send<id>(reinterpret_cast<id>(objc_getClass("NSApplication")), "sharedApplication");
    return app ? send<id>(app, "windowWithWindowNumber:", static_cast<long>(number)) : nullptr;
}

// The new window directly above the old one, in the old one's Space: not above
// every other window.
void orderAboveNative(QWidget *window, QWidget *old)
{
    id newWindow = nativeWindow(window);
    id oldWindow = old && old->windowHandle() ? nativeWindow(old) : nullptr;
    if (!newWindow || !oldWindow)
        return;
    send<void>(newWindow, "orderWindow:relativeTo:", kOrderAbove, numberOf(oldWindow));
}

// The application's other windows as they stacked around the old one. Showing a
// window can bring another one of the application (the main window, the Data
// Hub) in front of the old and the new one; the order is put back by ordering
// each directly below the old window (back to front), the ones that were above
// it directly above the new one (front first). Ordering moves no key or main
// status.
void restoreStacking(QWidget *window, QWidget *old, const Look &look)
{
    id newWindow = nativeWindow(window);
    id oldWindow = old && old->windowHandle() ? nativeWindow(old) : nullptr;
    if (!newWindow || !oldWindow)
        return;
    // Only windows still on screen: one the user hid meanwhile is not brought back.
    const auto shown = [](id w) { return w && send<unsigned char>(w, "isVisible"); };
    for (qsizetype i = look.stackedBelow.size() - 1; i >= 0; --i)
        if (id w = windowWithNumber(look.stackedBelow.at(i)); shown(w))
            send<void>(w, "orderWindow:relativeTo:", kOrderBelow, numberOf(oldWindow));
    for (qsizetype i = 0; i < look.stackedAbove.size(); ++i)
        if (id w = windowWithNumber(look.stackedAbove.at(i)); shown(w))
            send<void>(w, "orderWindow:relativeTo:", kOrderAbove, numberOf(newWindow));
}

// While the replacement waits over the old window, clicks go to the old one. Set on
// the system window and not by Qt's WindowTransparentForInput flag: that one also makes
// Qt refuse the key window, which is the old window's to keep.
void setIgnoresMouse(QWidget *window, bool on)
{
    if (id native = nativeWindow(window))
        send<void>(native, "setIgnoresMouseEvents:", static_cast<unsigned char>(on ? 1 : 0));
}
#endif

QList<qint64> numbersAround(const QWidget *window, bool below)
{
#ifdef Q_OS_MACOS
    // The numbers are those of the window that is asked about: its own place in the
    // list splits it.
    const QList<qint64> all = visibleWindowNumbers();
    const id native = nativeWindow(const_cast<QWidget *>(window));
    if (!native)
        return {};
    const qint64 own = numberOf(native);
    const qsizetype at = all.indexOf(own);
    if (at < 0)
        return {};
    return below ? all.mid(at + 1) : all.mid(0, at);
#else
    Q_UNUSED(window);
    Q_UNUSED(below);
    return {};
#endif
}

void setIgnoresMouseOrFlag(QWidget *window, bool on)
{
#ifdef Q_OS_MACOS
    setIgnoresMouse(window, on);
#else
    // Elsewhere the flag only passes the clicks through.
    if (QWindow *handle = window->windowHandle())
        handle->setFlag(Qt::WindowTransparentForInput, on);
#endif
}

// A window that waits over the old one must not take the keyboard from it (the
// system would hand the key to the waiting window, or to the Data Hub when a short-lived
// helper window closes meanwhile): Qt refuses the key window to a window with this flag.
// Set on the platform window: the widget's own flags would re-create the system window.
void setAcceptsFocus(QWidget *window, bool on)
{
    if (!window->windowHandle())
        window->winId();   // makes the platform window
    if (QWindow *handle = window->windowHandle())
        handle->setFlag(Qt::WindowDoesNotAcceptFocus, !on);
}

// Whether the system has finished taking the window to full screen: its style is
// full screen and its frame is the screen's. (Qt's windowStateChanged is emitted
// when the state is asked for, not when the system is done; the end of the
// transition is announced by a notification only a block could take here.)
bool enteredFullScreen(QWidget *window)
{
#ifdef Q_OS_MACOS
    constexpr unsigned long kFullScreenMask = 1UL << 14;   // NSWindowStyleMaskFullScreen
    id native = nativeWindow(window);
    if (!native || !(send<unsigned long>(native, "styleMask") & kFullScreenMask))
        return false;
    QScreen *screen = window->screen();
    return screen && window->frameGeometry().size() == screen->geometry().size();
#else
    return window->isFullScreen();
#endif
}

// The old window out of sight at once (transparent first: the window system
// animates a window that closes), then closed.
void retire(QWidget *old)
{
    if (!old)
        return;
    disableAnimation(old);
    old->setWindowOpacity(0.0);
    old->hide();
    QMetaObject::invokeMethod(old, &QWidget::close, Qt::QueuedConnection);
}

// The old window goes one event-loop turn after the new one was made the key window:
// hiding the key window first would hand the key to another window of the application
// (the Data Hub) and bring it to the front.
void retireAfterKey(QWidget *old)
{
    if (!old)
        return;
    const QPointer<QWidget> oldWin(old);
    QTimer::singleShot(0, [oldWin]() { retire(oldWin); });
}

// A window system with a full-screen Space of its own: the new window enters full
// screen hidden, and the old window goes when it is there, so the user sees one
// move to the new Space and no half-made window in between.
void revealFullScreen(QWidget *window, QWidget *old, const Look &look, bool takeKeyboard)
{
    const QPointer<QWidget> win(window), oldWin(old);
    const auto done = std::make_shared<bool>(false);
    const auto finish = [win, oldWin, done, takeKeyboard]() {
        if (*done)
            return;
        *done = true;
        if (win) {
            win->setWindowOpacity(1.0);
            setAcceptsFocus(win, true);
            if (takeKeyboard) {
                win->raise();
                win->activateWindow();
            }
        }
        retireAfterKey(oldWin);
    };
    window->setAttribute(Qt::WA_ShowWithoutActivating, false);
    if (look.screen && window->screen() != look.screen)
        window->setScreen(look.screen);
    // Its normal frame is the old window's: leaving full screen lands where the user had it.
    window->setGeometry(windowgeom::frameBeforeShowing(look.frame, look.normal, false, true));
    // Nothing is seen of it before it is full screen.
    window->setWindowOpacity(0.0);
    window->showFullScreen();
    // Polled until the system is done; the old window goes then, or at the latest
    // after the give-up time.
    auto *poll = new QTimer(window);
    poll->setInterval(kFullScreenPollMs);
    QObject::connect(poll, &QTimer::timeout, window, [window, poll, finish]() {
        if (enteredFullScreen(window)) {
            poll->stop();
            finish();
        }
    });
    poll->start();
    QTimer::singleShot(kFullScreenGiveUpMs, window, finish);
}

}   // namespace

Look lookOf(const QWidget *window)
{
    Look look;
    if (!window)
        return look;
    look.valid = true;
    look.frame = window->geometry();
    look.normal = window->normalGeometry();
    look.maximised = window->isMaximized();
    look.fullScreen = window->isFullScreen();
    look.active = window->isActiveWindow();
    look.screen = window->screen();
    look.stackedBelow = numbersAround(window, true);
    look.stackedAbove = numbersAround(window, false);
    return look;
}

void disableAnimation(QWidget *window)
{
#ifdef Q_OS_MACOS
    if (id native = nativeWindow(window))
        send<void>(native, "setAnimationBehavior:", 2L);   // NSWindowAnimationBehaviorNone
#else
    Q_UNUSED(window);
#endif
}

void stage(QWidget *window, QWidget *old, const Look &look)
{
    if (!window || !look.valid || look.fullScreen)
        return;
    window->setAttribute(Qt::WA_ShowWithoutActivating, true);
    // Before it is shown: it must never take the key or main status from the old window.
    setAcceptsFocus(window, false);
    window->setWindowOpacity(0.0);
    if (look.screen)
        window->setScreen(look.screen);
    // Zoomed: its normal frame is set first, the zoom then takes it to the screen.
    window->setGeometry(windowgeom::frameBeforeShowing(look.frame, look.normal, look.maximised,
                                                       false));
    disableAnimation(window);
    if (look.maximised)
        window->showMaximized();
    else
        window->show();
    // Drawn, but nothing of it reaches the user: no click is taken from the old
    // window under it.
    setIgnoresMouseOrFlag(window, true);
#ifdef Q_OS_MACOS
    orderAboveNative(window, old);
    // Showing a window must not have brought another one of the application (the
    // Data Hub) in front, nor taken the keyboard from the old window.
    restoreStacking(window, old, look);
#else
    Q_UNUSED(old);
#endif
    if (look.active && old)
        old->activateWindow();
}

void reveal(QWidget *window, QWidget *old, const Look &fallback)
{
    if (!window)
        return;
    Look look = old ? lookOf(old) : fallback;
    if (!look.valid)
        look = lookOf(window);
    // The old window had the keyboard now, or when the new one was put over it.
    const bool takeKeyboard = windowgeom::takesKeyboard(
            look.active, fallback.active,
            QGuiApplication::applicationState() == Qt::ApplicationActive);
    if (look.fullScreen) {
        revealFullScreen(window, old, look, takeKeyboard);
        return;
    }
    // The old window may have been moved to another screen while the new one waited.
    if (look.screen && window->screen() != look.screen)
        window->setScreen(look.screen);
    // A window made for this and not shown yet (the particle window's step): shown
    // below, with no opening animation, and taking the keyboard only when the old
    // window had it.
    if (!window->isVisible()) {
        disableAnimation(window);
        window->setAttribute(Qt::WA_ShowWithoutActivating, !takeKeyboard);
        window->setGeometry(windowgeom::frameBeforeShowing(look.frame, look.normal,
                                                           look.maximised, false));
    }
    if (look.maximised && !window->isMaximized())
        window->showMaximized();
    else if (!look.maximised && window->isMaximized())
        window->showNormal();
    if (!look.maximised && window->geometry() != look.frame)
        window->setGeometry(look.frame);
    window->setWindowOpacity(1.0);
    setIgnoresMouseOrFlag(window, false);
    // From here on it is a window like any other: a click gives it the keyboard.
    setAcceptsFocus(window, true);
    window->setAttribute(Qt::WA_ShowWithoutActivating, false);
    if (!window->isVisible())
        window->show();
#ifdef Q_OS_MACOS
    orderAboveNative(window, old);
#endif
    // The keyboard goes where it was: a window the user was not in does not
    // take it from the application they are in.
    if (takeKeyboard) {
        window->raise();
        window->activateWindow();
    }
#ifdef Q_OS_MACOS
    // The other windows of the application where they were: the Data Hub stays
    // below the cube window.
    restoreStacking(window, old, fallback);
#endif
    // The old window goes once the new one is the key window.
    if (takeKeyboard)
        retireAfterKey(old);
    else
        retire(old);
}

}   // namespace visivo::windowswap
