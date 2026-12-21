#include "DecompressBeforeOpen.h"

#include "ToolRunStrip.h"
#include "app/BackendClient.h"
#include "app/BackendTaskFollow.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QPointer>
#include <QScopeGuard>
#include <QElapsedTimer>
#include <QThread>
#include <QtConcurrent/QtConcurrentRun>

#include <memory>

using namespace Qt::Literals::StringLiterals;

namespace visivo {

DecompressBeforeOpenResult decompressBeforeOpen(ToolRun *run, const BackendClient &client,
                                                const QString &path,
                                                const QElapsedTimer &requestedAt,
                                                const std::function<void()> &onTaskStarted)
{
    DecompressBeforeOpenResult out;
    // Asked of the backend for any FITS name, not only the ones that say "compressed": it
    // decides by content, and a compressed file under another name (cube.gz.fits) would
    // otherwise be decompressed inside the open request, with no "Decompressing" and no bar.
    if (!BackendClient::mayBeCompressedFits(path))
        return out;

    // One at a time. The strip is not modal (below), so File ▸ Open stays
    // reachable while it is up, and a second decompression would nest its
    // wait inside the first one's: the first could not finish before it.
    // Taken before the create request, which waits in an event loop too.
    static bool busy = false;
    if (busy) {
        // An ordinary-looking name is not worth a refusal: the backend decompresses inside the
        // open, as before this check existed.
        if (!BackendClient::isCompressedFitsName(path))
            return out;
        out.proceed = false;
        out.busy = true;
        out.error = u"Another file is being decompressed (progress and Cancel are in the status bar). "
                    u"Wait for it to open, or cancel it, then open %1 again."_s.arg(QFileInfo(path).fileName());
        return out;
    }
    busy = true;
    const auto release = qScopeGuard([]() { busy = false; });

    const BackendTaskCreateResult created = client.createDecompressTask(path);
    // An older backend has no route; a missing file is a 404 as well. Either
    // way the open that follows says what is wrong, in its own words.
    if (isMissingTaskRoute(created) || BackendClient::decompressionAlreadyDone(created))
        return out;
    if (!created.valid || created.taskId.isEmpty()) {
        // A name that did not say "compressed" was only asked about: whatever went wrong with
        // the question, the open that follows is what it always was and says its own reason.
        if (!BackendClient::isCompressedFitsName(path))
            return out;
        out.proceed = false;
        out.error = created.error.isEmpty()
                ? u"The backend did not start decompressing %1."_s.arg(QFileInfo(path).fileName())
                : created.error;
        return out;
    }

    auto control = std::make_shared<BackendTaskControl>();
    ToolRunOptions options;
    options.control = control;
    options.requestedAt = requestedAt;
    out.ranOnStrip = true;
    const quint64 runId = run->begin(
            (BackendClient::isDatasetDirectory(path) ? u"Converting %1 to FITS"_s
                                                     : u"Decompressing %1"_s)
                    .arg(QFileInfo(path).fileName()),
            options);
    // The strip is not modal, so Quit stays reachable on macOS: quitting ends
    // the wait below, and the task is stopped as Cancel stops it (the run's own
    // quit hook does it too).
    if (onTaskStarted)
        onTaskStarted();

    TaskPollPolicy policy;
    policy.maxPollMs = 1000;            // the bar moves every second, not every three
    policy.progressIsMeasured = true;   // the backend counts the bytes it has read
    // A quit waits for the DELETE (below): bounded within that wait.
    policy.cancelTimeoutMs = 2000;

    // Followed on a pool thread, as every task is (followBackendTask sleeps);
    // this thread waits in a local event loop, so the window keeps painting
    // and the strip's Cancel button works.
    const BackendClient worker = client;
    QFutureWatcher<TaskFollowResult> watcher;
    QEventLoop loop;
    QObject::connect(&watcher, &QFutureWatcher<TaskFollowResult>::finished, &loop,
                     &QEventLoop::quit);
    watcher.setFuture(QtConcurrent::run([worker, created, control, policy]() {
        return followBackendTask(worker, created, u"[decompress][task]"_s, control.get(), policy);
    }));
    // Quitting the application ends this loop too, with the task still under
    // way: ask the backend to stop it rather than leave a decompression
    // nobody will open behind.
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, &loop,
                     [control]() { control->requestAbort(); });
    if (!watcher.isFinished())
        loop.exec();
    if (!watcher.isFinished()) {
        // The application is quitting. Stop the task as Cancel does: the
        // worker notices within 100 ms and sends the DELETE from its own
        // thread. Give it a moment (bounded: a quit must not hang on an
        // unreachable backend), so the request leaves before the process,
        // and the local backend with it, goes away.
        control->requestAbort();
        run->finish(runId, ToolRun::End::Cancelled);
        QElapsedTimer waited;
        waited.start();
        // The worker ends within one abort check (100 ms) plus the DELETE's
        // own bound, policy.cancelTimeoutMs: the thread pool is not left
        // holding the exit on an unresponsive backend.
        while (!watcher.isFinished() && waited.elapsed() < policy.cancelTimeoutMs + 1000)
            QThread::msleep(20);
        out.proceed = false;
        out.cancelled = true;
        return out;
    }
    const TaskFollowResult followed = watcher.result();
    // Cancel may have been pressed after the worker returned and before its
    // answer reached this thread: the user's request wins.
    const bool abortedHere = control->aborted();

    if (followed.outcome == TaskOutcome::Completed && !abortedHere) {
        run->finish(runId, ToolRun::End::Done);
        return out;
    }
    if (followed.outcome == TaskOutcome::Completed) {
        run->finish(runId, ToolRun::End::Cancelled, u"Opening %1 cancelled."_s.arg(QFileInfo(path).fileName()));
        out.proceed = false;
        out.cancelled = true;
        return out;
    }
    run->finish(runId,
                followed.stoppedByUser() ? ToolRun::End::Cancelled : ToolRun::End::Failed,
                followed.stoppedByUser() ? u"Opening %1 cancelled."_s.arg(QFileInfo(path).fileName())
                                         : followed.error);   // the reason stays on the strip
    out.proceed = false;
    out.cancelled = followed.stoppedByUser();
    out.error = followed.error;
    return out;
}

}   // namespace visivo
