// WindowSwap.cpp
// See WindowSwap.h.

#include "WindowSwap.h"

#include <QMetaObject>
#include <QScreen>
#include <QWidget>
#include <QWindow>

#ifdef Q_OS_MACOS
#include <objc/message.h>
#include <objc/runtime.h>
#endif

namespace visivo::windowswap {

namespace {

#ifdef Q_OS_MACOS
// The NSWindow of a widget, through the Objective-C runtime (this file is plain
// C++: one message is not worth an Objective-C++ source and its build language).
// Qt's native id on macOS is the window's content NSView.
id nativeWindow(QWidget *widget)
{
    if (!widget)
        return nullptr;
    const WId view = widget->winId();   // makes the native window
    if (!view)
        return nullptr;
    using Message = id (*)(id, SEL);
    return reinterpret_cast<Message>(objc_msgSend)(reinterpret_cast<id>(view),
                                                   sel_registerName("window"));
}

// The new window above the old one, in the old one's Space: not above every
// other window.
void orderAboveNative(QWidget *window, QWidget *old)
{
    id newWindow = nativeWindow(window);
    id oldWindow = old && old->windowHandle() ? nativeWindow(old) : nullptr;
    if (!newWindow || !oldWindow)
        return;
    using Number = long (*)(id, SEL);
    using Order = void (*)(id, SEL, long, long);
    const long oldNumber =
            reinterpret_cast<Number>(objc_msgSend)(oldWindow, sel_registerName("windowNumber"));
    constexpr long kOrderAbove = 1;   // NSWindowAbove
    reinterpret_cast<Order>(objc_msgSend)(newWindow, sel_registerName("orderWindow:relativeTo:"),
                                          kOrderAbove, oldNumber);
}
#endif

void setTransparentForInput(QWidget *window, bool on)
{
    // On the native window: the widget's own flag would re-create it.
    if (QWindow *handle = window->windowHandle())
        handle->setFlag(Qt::WindowTransparentForInput, on);
}

}   // namespace

Look lookOf(const QWidget *window)
{
    Look look;
    if (!window)
        return look;
    look.valid = true;
    look.frame = window->geometry();
    look.maximised = window->isMaximized();
    look.fullScreen = window->isFullScreen();
    look.active = window->isActiveWindow();
    look.screen = window->screen();
    return look;
}

void disableAnimation(QWidget *window)
{
#ifdef Q_OS_MACOS
    if (id native = nativeWindow(window)) {
        using Set = void (*)(id, SEL, long);
        constexpr long kNone = 2;   // NSWindowAnimationBehaviorNone
        reinterpret_cast<Set>(objc_msgSend)(native, sel_registerName("setAnimationBehavior:"),
                                            kNone);
    }
#else
    Q_UNUSED(window);
#endif
}

void stage(QWidget *window, QWidget *old, const Look &look)
{
    if (!window || !look.valid || look.fullScreen)
        return;
    window->setAttribute(Qt::WA_ShowWithoutActivating, true);
    window->setWindowOpacity(0.0);
    if (look.screen)
        window->setScreen(look.screen);
    window->setGeometry(look.frame);
    disableAnimation(window);
    if (look.maximised)
        window->showMaximized();
    else
        window->show();
    // Drawn, but nothing of it reaches the user: no click is taken from the old
    // window under it.
    setTransparentForInput(window, true);
#ifdef Q_OS_MACOS
    orderAboveNative(window, old);
#else
    Q_UNUSED(old);
#endif
}

void reveal(QWidget *window, QWidget *old, const Look &fallback)
{
    if (!window)
        return;
    Look look = old ? lookOf(old) : fallback;
    if (!look.valid)
        look = lookOf(window);
    // The old window may have been moved to another screen while the new one waited.
    if (look.screen && window->screen() != look.screen)
        window->setScreen(look.screen);
    // A window made for this and not shown yet (the particle window's step): shown
    // below, with no opening animation, and taking the keyboard only when the old
    // window had it.
    if (!window->isVisible()) {
        disableAnimation(window);
        window->setAttribute(Qt::WA_ShowWithoutActivating, !look.active);
    }
    if (look.fullScreen) {
        window->setWindowOpacity(1.0);
        window->showFullScreen();
    } else {
        if (look.maximised && !window->isMaximized())
            window->showMaximized();
        else if (!look.maximised && window->isMaximized())
            window->showNormal();
        if (!look.maximised && window->geometry() != look.frame)
            window->setGeometry(look.frame);
        window->setWindowOpacity(1.0);
    }
    setTransparentForInput(window, false);
    window->setAttribute(Qt::WA_ShowWithoutActivating, false);
    if (!window->isVisible())
        window->show();
#ifdef Q_OS_MACOS
    orderAboveNative(window, old);
#endif
    // The keyboard goes where it was: a window the user was not in does not
    // take it from the application they are in.
    if (look.active) {
        window->raise();
        window->activateWindow();
    }
    if (old) {
        // Out of sight at once (transparent first: the window system animates a
        // window that closes), then closed.
        disableAnimation(old);
        old->setWindowOpacity(0.0);
        old->hide();
        QMetaObject::invokeMethod(old, &QWidget::close, Qt::QueuedConnection);
    }
}

}   // namespace visivo::windowswap
