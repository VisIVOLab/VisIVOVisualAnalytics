// Timing harness for the particle panes (issue #625). Not part of the application: it
// opens a table on a backend, creates the 3-D catalogue window, and drives the layout
// switch (1 -> 2 -> 4 -> 1 -> 4), Compare Quantities and Restore Last Comparison through
// the window's own code, with the log of VISIVO_PANE_DEBUG=1 on, so that the breakdown the
// log prints can be read for each. It has no GUI of its own and runs with
// QT_QPA_PLATFORM=offscreen.
//
// Linked by tools/pane_timing_harness.sh, which takes the application's own link line and
// puts this file's object where main.cpp's was: no second build of the application.
//
//   pane_timing_harness <backend url> <token> <table path on the backend> [scenario]
//
// scenario: layout | preset | restore | all (default). Each one starts from a fresh window.
//
// What the numbers mean: offscreen, Qt has no OpenGL on macOS, so the first-frame and GPU
// upload costs are not measured here; window construction, scene build and colour mapping
// are CPU work and are.

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QPointer>
#include <QSettings>
#include <QSurfaceFormat>
#include <QThread>
#include <QTimer>

#include <QVTKOpenGLNativeWidget.h>

// The harness reads the window's own state (is it still loading, how many panes), which
// the application keeps private. Only this file does this.
#define private public
#define protected public
#include "gui/vtkWindowCatalogue3D.h"
#undef private
#undef protected

#include "app/PaneDebug.h"

#include <cstdio>
#include <functional>

namespace {

using namespace Qt::StringLiterals;

// Runs the event loop until `done()` or the time is up. Returns whether it was done.
template<class Done>
bool waitFor(Done done, int timeoutMs)
{
    QElapsedTimer clock;
    clock.start();
    while (!done()) {
        if (clock.elapsed() > timeoutMs)
            return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return true;
}

// What the click queued (zero-timer slots, repaints) has run: 100 ms in which no pass of
// the event loop did any work (a pass longer than 15 ms counts as work).
void settle()
{
    QElapsedTimer quiet;
    quiet.start();
    while (quiet.elapsed() < 100) {
        QElapsedTimer pass;
        pass.start();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        if (pass.elapsed() > 15)
            quiet.restart();
        else
            QThread::msleep(5);
    }
}

bool windowReady(const vtkWindowCatalogue3D *w)
{
    return !w->filterBusy && !w->m_sceneBuilding && !w->m_awaitingHydration && !w->entries.empty();
}

QPointer<vtkWindowCatalogue3D> openWindow(const QString &url, const QString &token,
                                          const QString &path)
{
    visivo::panedebug::mark(u"harness"_s, u"open window"_s);
    auto *win = new vtkWindowCatalogue3D(path, url, token, {}, {}, nullptr);
    win->setAttribute(Qt::WA_DeleteOnClose);
    win->resize(1600, 900);
    win->show();
    if (!waitFor([win]() { return windowReady(win); }, 180000)) {
        std::fprintf(stderr, "window did not become ready\n");
        return nullptr;
    }
    settle();
    std::fprintf(stderr, "[harness] window ready: %d rows, %d panes, point table %d\n",
                 static_cast<int>(win->entries.size()), win->livePaneCount(),
                 win->m_pointTable ? 1 : 0);
    visivo::panedebug::mark(u"harness"_s, u"window ready"_s);
    return win;
}

void closeWindow(QPointer<vtkWindowCatalogue3D> &win)
{
    if (win)
        win->close();
    settle();
    win = nullptr;
}

double timed(const char *label, const std::function<void()> &action)
{
    QElapsedTimer clock;
    clock.start();
    action();
    const double call = clock.nsecsElapsed() / 1.0e6;
    settle();
    const double all = clock.nsecsElapsed() / 1.0e6 - 100.0;   // minus the quiet time settle() waits
    std::fprintf(stderr, "[harness] %-34s call %8.1f ms, until idle %8.1f ms\n", label, call, all);
    return all;
}

void scenarioLayout(const QString &url, const QString &token, const QString &path)
{
    auto win = openWindow(url, token, path);
    if (!win)
        return;
    timed("layout 1 -> 2 (adds a pane)", [&]() { win->requestPaneCount(2); });
    timed("layout 2 -> 4 (adds two panes)", [&]() { win->requestPaneCount(4); });
    timed("layout 4 -> 1 (existing panes)", [&]() { win->requestPaneCount(1); });
    timed("layout 1 -> 4 (existing panes)", [&]() { win->requestPaneCount(4); });
    timed("layout 4 -> 2 (existing panes)", [&]() { win->requestPaneCount(2); });
    timed("layout 2 -> 4 (existing panes)", [&]() { win->requestPaneCount(4); });
    std::fprintf(stderr, "[harness] panes now %d\n", win->livePaneCount());
    closeWindow(win);
}

void scenarioPreset(const QString &url, const QString &token, const QString &path)
{
    auto win = openWindow(url, token, path);
    if (!win)
        return;
    timed("Compare Quantities (3 panes)",
          [&]() { win->runQuantityPreset(visivo::particlepanes::PresetKind::Quantities); });
    std::fprintf(stderr, "[harness] panes now %d\n", win->livePaneCount());
    closeWindow(win);
}

void scenarioRestore(const QString &url, const QString &token, const QString &path)
{
    // The saved comparison comes from the one the previous scenario left in the settings.
    auto win = openWindow(url, token, path);
    if (!win)
        return;
    timed("Restore Last Comparison", [&]() {
        win->scheduleRestorePanes();
        waitFor([&]() { return !win->m_paneRestoreTimer && !win->m_restoringPanes; }, 120000);
    });
    std::fprintf(stderr, "[harness] panes now %d\n", win->livePaneCount());
    closeWindow(win);
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 4) {
        std::fprintf(stderr,
                     "usage: pane_timing_harness <backend url> <token> <table path> [scenario]\n");
        return 2;
    }
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
    QApplication app(argc, argv);
    // Its own settings: the saved comparison is the harness's, not the user's.
    QApplication::setOrganizationName(u"VisIVO pane timing harness"_s);
    QApplication::setApplicationName(u"pane-timing-harness"_s);
    const QString url = QString::fromLocal8Bit(argv[1]);
    const QString token = QString::fromLocal8Bit(argv[2]);
    const QString path = QString::fromLocal8Bit(argv[3]);
    const QString scenario = argc > 4 ? QString::fromLocal8Bit(argv[4]) : u"all"_s;
    // A fresh start, except for "restore", which brings back what "preset" or "all" left.
    if (scenario != u"restore")
        QSettings().clear();

    if (scenario == u"layout" || scenario == u"all")
        scenarioLayout(url, token, path);
    if (scenario == u"preset" || scenario == u"all")
        scenarioPreset(url, token, path);
    if (scenario == u"restore" || scenario == u"all")
        scenarioRestore(url, token, path);
    return 0;
}
