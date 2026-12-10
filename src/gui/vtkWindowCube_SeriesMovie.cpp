// A movie over a run's outputs (issue #826) — partial class of vtkWindowCube.
//
// The third mode of Export Movie: one frame per output of the run, with the view as
// the user set it (variable, colour map and range, threshold, slice, panes, camera).
// It is a MovieExporter job like the channel scan and the orbit, so the size, the
// encoder, the progress window, the Cancel and the PNG-folder fallback are theirs; a
// frame's callback answers later, when its output is loaded and drawn.
//
// Stepping to an output is the timeline's (vtkWindowCube_Timeline.cpp): the next output
// is opened and the host makes a new window of it, which takes this one's view and its
// place. The movie therefore cannot belong to one window. Its state is a SeriesMovieRun
// shared by the windows in turn: each window that replaces the one before takes it over
// (adoptSeriesMovie) with the exporter and the progress window, and a timer that lives
// with the run asks the window it is in whether its output is ready.
//
// What the frames keep: the view is captured once, when the movie starts, and every
// output takes that view (the user's later changes are not in the movie). The colour
// range is the one shown at the start unless each output's own is asked for
// (seriesmovie::applyRangePolicy). The step back to the output the movie started from
// takes the view as it was before the movie, range policy included.
//
// What is let go: each window frees the output it showed when the next replaces it, as
// in any step; the last step returns to the starting output.

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "MovieExporter.h"
#include "RaytraceOverlay.h"
#include "RemoteRenderWidget.h"
#include "RaytraceViewport.h"
#include "app/BackendClient.h"
#include "vtk/RenderExport.h"

#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>

#include <QApplication>
#include <QElapsedTimer>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QProgressDialog>
#include <QScopedValueRollback>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>

#include <memory>

using namespace Qt::StringLiterals;
namespace vs = visivo::volseries;
namespace sm = visivo::seriesmovie;

struct vtkWindowCube::SeriesMovieRun
{
    sm::Options options;
    QPointer<vtkWindowCube> window;              ///< the window the movie is in now
    QPointer<visivo::MovieExporter> exporter;
    QPointer<QProgressDialog> progress;
    QPointer<QTimer> timer;
    SeriesCarry startCarry;                      ///< the view before the movie: what the step back takes
    SeriesCarry movieCarry;                      ///< the view of the frames (range policy applied)
    int originalIndex = -1;

    enum class Phase { Frames, Returning, Over };
    Phase phase = Phase::Frames;
    /// What the movie is waiting for: to step (the window is busy or on another output),
    /// for the step's new window, for the output to be drawn.
    enum class Wait { None, Step, Arrive, Ready };
    Wait wait = Wait::None;
    int target = -1;                             ///< the output asked for, a position in the series
    visivo::MovieExporter::FrameDone done;
    QPointer<vtkWindowCube> stepFrom;            ///< the window that began the step
    QElapsedTimer waited;
    QString lastError;
    bool lostView = false;                       ///< the window of this output could not take the view over
    bool carried = false;                        ///< the window shown was made by a step of the movie
    Phase windowPhase = Phase::Frames;           ///< the phase it was made in (which view it took over)
    bool aborted = false;                        ///< the window was closed by the user
    // What the exporter said when it ended, shown once the window is back on its output:
    // the encoding usually ends while the windows are still stepping back, and a window
    // that is replaced takes a message (or a modal box) with it.
    bool finishedSeen = false;
    bool failed = false;
    bool reported = false;
    QString message;

    void ask(int frame, visivo::MovieExporter::FrameDone d);
    void framesOver();
    void tick();
    void failFrame(const QString &why);
    void deliver(vtkWindowCube *win);
    void abort(const QString &why);
    void over();
    void report();
};

bool vtkWindowCube::seriesMovieRunning() const
{
    return m_seriesMovie && m_seriesMovie->phase != SeriesMovieRun::Phase::Over;
}

void vtkWindowCube::cancelSeriesMovie()
{
    // A window that gave its place to the next goes on in that one.
    if (!m_seriesMovie || m_seriesMovieHandedOver)
        return;
    const std::shared_ptr<SeriesMovieRun> run = m_seriesMovie;   // abort() lets go of the window's
    run->abort(u"The window was closed."_s);
}

QString vtkWindowCube::seriesMovieSourceProblem(sm::Source source) const
{
    if (source != sm::Source::Slice2D && m_renderStack
        && m_renderStack->currentWidget() == m_rtView) {
        return u"The ray-traced view makes its movies from its own Movie… button, which "
               u"renders them on the backend."_s;
    }
    if (source == sm::Source::AllPanes) {
        if (!m_paneSplitter || !m_paneSplitter->isVisible())
            return u"The panes are not on screen: show them, then export again."_s;
        return QString();
    }
    const bool slice = source == sm::Source::Slice2D;
    if (slice && !m_sliceBackdropProductId.isEmpty()) {
        return u"The 2-D Slice is showing a map, not the output's own variable. Choose 2D Slice "
               u"in its pane menu, then export the movie."_s;
    }
    const ViewId needed = slice ? ViewId::Slice2D : ViewId::View3D;
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == needed && m_slots[i].frame && m_slots[i].frame->isVisible())
            return QString();
    return slice ? u"The movie records the 2-D Slice as it is on screen: show it in a pane, then "
                   u"export again."_s
                 : u"The movie records the 3-D view as it is on screen: show it in a pane, then "
                   u"export again."_s;
}

bool vtkWindowCube::seriesMovieStreamed() const
{
    return m_renderStack && m_renderStack->currentIndex() == 1 && m_remoteRenderWidget;
}

bool vtkWindowCube::seriesMovieStep(int target)
{
    if (m_seriesSwitching || !this->seriesBusyReason().isEmpty())
        return false;
    const QScopedValueRollback<bool> allow(m_seriesMovieStepAllowed, true);
    this->switchSeriesIndex(target);
    return m_seriesSwitching;
}

bool vtkWindowCube::seriesMovieReady() const
{
    sm::Readiness r;
    r.shown = !m_seriesRevealPending;
    r.idle = this->seriesBusyReason().isEmpty();
    // Only the picture of a view drawn on the server has to settle; a slice is drawn here.
    const bool source3d = m_seriesMovie
            && (m_seriesMovie->options.source == sm::Source::View3D
                || (m_seriesMovie->options.source == sm::Source::AllPanes && this->view3dVisible()));
    if (source3d && this->seriesMovieStreamed()) {
        r.streamed = true;
        r.continuous = m_remoteRenderWidget->continuousStream();
        r.framesSince = m_remoteRenderWidget->framesReceived();
        r.sinceViewCommandMs = m_remoteRenderWidget->msSinceViewCommand();
        r.sinceFrameMs = m_remoteRenderWidget->msSinceFrame();
    }
    return sm::readyForFrame(r);
}

vtkWindowCube::SeriesCarry vtkWindowCube::seriesCarryForStep() const
{
    if (m_seriesMovie && m_seriesMovie->phase != SeriesMovieRun::Phase::Over) {
        // Frozen: the movie's own view, not what the window has become since.
        return m_seriesMovie->phase == SeriesMovieRun::Phase::Frames ? m_seriesMovie->movieCarry
                                                                     : m_seriesMovie->startCarry;
    }
    return this->captureSeriesView();
}

void vtkWindowCube::adoptSeriesMovie(vtkWindowCube *old)
{
    if (!old)
        return;
    // A movie that ended but still encodes stays known through the steps the user takes after.
    if (old->m_seriesMovieEncoding && old->m_seriesMovieEncoding->running())
        m_seriesMovieEncoding = old->m_seriesMovieEncoding;
    if (!old->m_seriesMovie || old->m_seriesMovie->phase == SeriesMovieRun::Phase::Over)
        return;
    const std::shared_ptr<SeriesMovieRun> run = old->m_seriesMovie;
    m_seriesMovie = run;
    old->m_seriesMovieHandedOver = true;
    run->window = this;
    run->carried = true;
    run->windowPhase = run->phase;
    run->lostView = !m_seriesViewKept;
    // The progress window goes with the movie: the one that closes now would take it.
    if (run->progress) {
        run->progress->setParent(this, run->progress->windowFlags());
        run->progress->show();
    }
    this->updateSeriesTimelineUi();
}

QImage vtkWindowCube::seriesMovieFrame(const sm::Options &o, QString *error)
{
    const QScopedValueRollback<bool> frame(m_movieFrameActive, true);
    QImage image;
    switch (o.source) {
    case sm::Source::View3D: {
        const bool streamed = this->seriesMovieStreamed();
        if (!streamed && !ui->vtkCube->isVisible()) {
            if (error)
                *error = u"The 3-D view is no longer on screen."_s;
            return QImage();
        }
        std::optional<ColourBarColumn::Snapshot> bar;
        if (o.barStrip && m_barColumn3d) {
            const ColourBarColumn::Snapshot snapshot = m_barColumn3d->snapshot();
            if (!snapshot.bars.isEmpty())
                bar = snapshot;
        }
        QImage fromServer;
        if (streamed) {
            // The picture the server last streamed, the output's once the stream has caught up.
            fromServer = m_remoteRenderWidget->currentFrame();
            if (fromServer.isNull()) {
                if (error)
                    *error = u"The server has not sent the 3-D view yet."_s;
                return QImage();
            }
        }
        image = this->renderView3dFrame(o.frameSize, bar, {}, error, fromServer);
        break;
    }
    case sm::Source::Slice2D: {
        auto *rw = ui->vtkImage->renderWindow();
        auto *ren = rw ? rw->GetRenderers()->GetFirstRenderer() : nullptr;
        if (!ren || !ui->vtkImage->isVisible()) {
            if (error)
                *error = u"The 2-D Slice is no longer on screen."_s;
            return QImage();
        }
        image = visivo::renderexport::renderFrame(rw, ren, o.frameSize, {}, error);
        break;
    }
    case sm::Source::AllPanes: {
        if (!m_paneSplitter || !m_paneSplitter->isVisible()) {
            if (error)
                *error = u"The panes are no longer on screen."_s;
            return QImage();
        }
        // The panes as they stand, drawn by their own widgets (the server's picture
        // included), fitted into the frame.
        image = sm::letterbox(m_paneSplitter->grab().toImage(), o.frameSize,
                              this->palette().window().color());
        if (image.isNull() && error)
            *error = u"The panes could not be read back."_s;
        break;
    }
    }
    if (image.isNull())
        return image;

    // The output's time and number, as a simulation movie's frame carries them.
    const visivo::stamp::FrameStamp st = sm::stampFor(m_series, m_series.index, m_physicalUnits,
                                                      m_showPhysical, o.stampTime, o.stampOutput);
    if (!st.title.isEmpty() || !st.date.isEmpty()) {
        visivo::RaytraceOverlay overlay;
        overlay.box = false;
        overlay.colourbar = false;
        overlay.stamp = st;
        overlay.font = this->font();
        QPainter painter(&image);
        visivo::paintRaytraceOverlay(painter, QRectF(QPointF(0, 0), image.size()), QJsonObject(),
                                     overlay);
    }
    return image;
}

// ── The run ──────────────────────────────────────────────────────────────────

void vtkWindowCube::SeriesMovieRun::ask(int frame, visivo::MovieExporter::FrameDone d)
{
    if (aborted || phase != Phase::Frames || frame < 0 || frame >= options.outputs.size()) {
        d(QImage());
        return;
    }
    target = options.outputs.at(frame);
    done = std::move(d);
    wait = Wait::Step;
    waited.restart();
}

void vtkWindowCube::SeriesMovieRun::framesOver()
{
    // No frame will be asked for any more (done, cancelled or failed): back to the output
    // the movie started from, with the view as it was.
    done = nullptr;
    wait = Wait::None;
    vtkWindowCube *win = window;
    if (aborted || !win || phase == Phase::Over) {
        over();
        return;
    }
    phase = Phase::Returning;
    // Every window the movie made took its frozen view, the colour range policy included: the
    // output it started from is opened again with the view as it was, even when it is the
    // one the movie ended on. A movie that never stepped left the window as it was.
    if (win->m_seriesSwitching || carried) {
        target = originalIndex;
        wait = Wait::Step;
        waited.restart();
        win->updateSeriesTimelineUi();
        return;
    }
    over();
}

void vtkWindowCube::SeriesMovieRun::failFrame(const QString &why)
{
    lastError = why;
    auto d = std::move(done);
    done = nullptr;
    wait = Wait::None;
    if (phase == Phase::Returning) {
        over();   // the way back failed: the window stays where it is
        return;
    }
    if (d)
        d(QImage());   // skip the output rather than end the movie
}

void vtkWindowCube::SeriesMovieRun::tick()
{
    if (phase == Phase::Over || wait == Wait::None)
        return;
    vtkWindowCube *win = window;
    if (!win) {
        abort(u"The window was closed."_s);
        return;
    }
    if (waited.elapsed() > sm::kGiveUpMs) {
        failFrame(u"Output %1 was not ready in time."_s.arg(win->m_series.numbers.value(target)));
        return;
    }
    if (wait == Wait::Step) {
        // The window shown has the view this step wants: made by the movie, in this phase.
        if (win->m_series.index == target && !win->m_seriesSwitching && carried
            && windowPhase == phase) {
            wait = Wait::Ready;
        } else if (win->m_seriesSwitching || !win->seriesBusyReason().isEmpty()) {
            return;   // the window is loading: ask again
        } else if (win->seriesMovieStep(target)) {
            stepFrom = win;
            wait = Wait::Arrive;
        } else {
            failFrame(u"Output %1 could not be opened."_s.arg(win->m_series.numbers.value(target)));
            return;
        }
    }
    if (wait == Wait::Arrive) {
        if (win != stepFrom) {
            wait = Wait::Ready;   // the output's own window has taken over
        } else if (!win->m_seriesSwitching) {
            // The step failed (the timeline said why, and marks the output as not opening).
            failFrame(u"Output %1 did not open."_s.arg(win->m_series.numbers.value(target)));
            return;
        } else {
            return;
        }
    }
    if (wait == Wait::Ready) {
        if (win->m_series.index != target) {
            // The step landed on another output than the one asked for.
            failFrame(u"Output %1 was not the one shown."_s.arg(win->m_series.numbers.value(target)));
            return;
        }
        if (!win->seriesMovieReady())
            return;
        if (phase == Phase::Returning) {
            over();
            return;
        }
        if (lostView) {
            failFrame(u"Output %1 is on another grid than the one before: its view was not kept."_s
                              .arg(win->m_series.numbers.value(target)));
            return;
        }
        deliver(win);
    }
}

void vtkWindowCube::SeriesMovieRun::deliver(vtkWindowCube *win)
{
    QString error;
    const QImage image = win->seriesMovieFrame(options, &error);
    if (image.isNull()) {
        failFrame(error);
        return;
    }
    auto d = std::move(done);
    done = nullptr;
    wait = Wait::None;
    if (d)
        d(image);
}

void vtkWindowCube::SeriesMovieRun::abort(const QString &why)
{
    if (phase == Phase::Over)
        return;
    lastError = why;
    aborted = true;
    // On the way back the frames are all drawn and the movie is being encoded: it is
    // the user's, whichever window is closed.
    if (phase == Phase::Frames) {
        if (progress)
            progress->close();
        if (exporter)
            exporter->cancel();   // its end callback comes here and ends the run
    }
    over();
}

void vtkWindowCube::SeriesMovieRun::over()
{
    if (phase == Phase::Over)
        return;
    phase = Phase::Over;
    wait = Wait::None;
    done = nullptr;
    if (timer) {
        timer->stop();
        timer->deleteLater();
    }
    // The movie may still be encoding: its progress window must not go with the window
    // it stands on.
    if (progress && exporter && exporter->running()) {
        progress->setParent(nullptr, progress->windowFlags());
        progress->show();   // a widget is hidden when it is given another parent
    }
    vtkWindowCube *win = window;
    if (win) {
        // No other movie from this window while this one encodes (and writes its .part file).
        win->m_seriesMovieEncoding = exporter;
        win->m_seriesMovie.reset();
        win->updateSeriesTimelineUi();
    }
    report();
}

void vtkWindowCube::SeriesMovieRun::report()
{
    if (phase != Phase::Over || !finishedSeen || reported)
        return;
    reported = true;
    vtkWindowCube *win = window;
    if (!win)
        return;
    if (!failed) {
        win->statusBar()->showMessage(message, 8000);
        return;
    }
    // Not modal: the window it stands on may be replaced meanwhile.
    auto *box = new QMessageBox(QMessageBox::Warning, u"Export Movie"_s, message, QMessageBox::Ok,
                                win);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

// ── Starting it ──────────────────────────────────────────────────────────────

bool vtkWindowCube::startSeriesMovie(const sm::Options &options, QString *why)
{
    if (options.outputs.isEmpty() || !vs::hasTimeline(m_series)) {
        if (why)
            *why = u"There are no outputs to record."_s;
        return false;
    }
    if (m_seriesSwitching) {
        if (why)
            *why = u"An output is being opened: wait until it is, then export again."_s;
        return false;
    }
    this->stopSeriesPlayback();

    auto run = std::make_shared<SeriesMovieRun>();
    run->options = options;
    run->window = this;
    run->originalIndex = m_series.index;
    // The view as it is now: what every frame is drawn with, and what comes back at the end.
    run->startCarry = this->captureSeriesView();
    run->movieCarry = run->startCarry;
    sm::applyRangePolicy(run->movieCarry.view, options.range);

    // The exporter and its timer belong to the application, not to a window: the window
    // that starts the movie is gone at the first step.
    auto *exporter = new visivo::MovieExporter(qApp);
    run->exporter = exporter;
    visivo::MovieExporter::Job job;
    job.frames = static_cast<int>(options.outputs.size());
    job.fps = options.fps;
    job.size = options.frameSize;
    job.output = options.output;
    job.frame = [run](int i, visivo::MovieExporter::FrameDone done) { run->ask(i, std::move(done)); };
    job.end = [run]() { run->framesOver(); };
    QString reason;
    if (!exporter->start(std::move(job), &reason)) {
        delete exporter;
        if (why)
            *why = reason;
        return false;
    }
    m_seriesMovie = run;

    auto *timer = new QTimer(qApp);
    timer->setInterval(80);
    run->timer = timer;
    QObject::connect(timer, &QTimer::timeout, timer, [weak = std::weak_ptr<SeriesMovieRun>(run)]() {
        if (const auto r = weak.lock())
            r->tick();
    });
    timer->start();

    // The progress window the other modes show; it is moved to each window in turn.
    QProgressDialog *progress = this->makeMovieProgress(exporter);
    run->progress = progress;
    QObject::connect(exporter, &visivo::MovieExporter::finished, exporter,
                     [run](bool ok, bool cancelled, const QString &message) {
        if (run->progress)
            run->progress->close();
        run->message = message;
        run->failed = !ok && !cancelled;
        if (run->failed && !run->lastError.isEmpty())
            run->message += u"\n\n"_s + run->lastError;
        run->finishedSeen = true;
        run->report();   // when the run is over too
    }, Qt::SingleShotConnection);
    QObject::connect(exporter, &visivo::MovieExporter::finished, exporter, &QObject::deleteLater);
    progress->show();
    this->updateSeriesTimelineUi();
    this->statusBar()->showMessage(
            u"Exporting a movie of the run in the background: %1 outputs of %2 × %3."_s
                    .arg(options.outputs.size()).arg(options.frameSize.width())
                    .arg(options.frameSize.height()),
            5000);
    return true;
}
