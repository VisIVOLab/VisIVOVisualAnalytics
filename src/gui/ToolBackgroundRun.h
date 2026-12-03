#ifndef ToolBackgroundRun_h
#define ToolBackgroundRun_h
// ToolBackgroundRun.h
// How a tool block in the Inspector runs a backend call without freezing the
// window: the work goes to the thread pool and the answer comes back on the GUI
// thread.
//
// The watcher belongs to the application, not to the block or the window. A
// block is deleted when its tool is switched off and the window may close while
// a run is in flight; a watcher parented to either would die with it, and the
// answer (a baseline's new backend dataset, for one) would have no one to free
// it (#683, #688). So `done` is always called, and it guards what it touches
// with QPointers of its own.

#include <QCoreApplication>
#include <QFutureWatcher>
#include <QtConcurrent>

#include <utility>

namespace visivo {

/// Run @p work (no widget state, copies only) on the thread pool; call
/// @p done(result) on the GUI thread when it returns.
template <class Result, class Work, class Done>
void runToolInBackground(Work work, Done done)
{
    auto *watcher = new QFutureWatcher<Result>(QCoreApplication::instance());
    QObject::connect(watcher, &QFutureWatcher<Result>::finished, watcher,
                     [watcher, done = std::move(done)]() mutable {
                         Result result = watcher->result();
                         watcher->deleteLater();
                         done(std::move(result));
                     });
    watcher->setFuture(QtConcurrent::run(std::move(work)));
}

}   // namespace visivo

#endif   // ToolBackgroundRun_h
