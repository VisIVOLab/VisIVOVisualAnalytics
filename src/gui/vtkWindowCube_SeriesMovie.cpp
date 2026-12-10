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
#include <vtkLookupTable.h>
#include "Pane2DView.h"
#include "RaytraceOverlay.h"
#include "RemoteRenderWidget.h"
#include "RaytraceViewport.h"
#include "app/BackendClient.h"
#include "vtk/RenderExport.h"

#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>

#include <QApplication>
#include <QGuiApplication>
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

namespace {
// The progress window of a movie moves to the window that takes the movie over. A widget
// is hidden when it is given another parent, so it is shown again if it was on screen.
void sm_adoptProgress(const QPointer<QProgressDialog> &progress, QWidget *window)
{
    if (!progress)
        return;
    const bool wasShown = progress->isVisible();
    progress->setParent(window, progress->windowFlags());
    if (wasShown)
        progress->show();
}
} // namespace

struct vtkWindowCube::SeriesMovieRun
{
    sm::Options options;
    QPointer<vtkWindowCube> window;              ///< the window the movie is in now
    /// Every window the movie has been in (the one now, the ones it left, and the ones made and
    /// not yet shown): when the user closes one, the ones not yet shown are closed with it.
    QList<QPointer<vtkWindowCube>> windows;
    sm::CloseState close;                        ///< the user closed a window of the movie
    QPointer<visivo::MovieExporter> exporter;
    QPointer<QProgressDialog> progress;
    QPointer<QTimer> timer;
    SeriesCarry startCarry;                      ///< the view before the movie: what the step back takes
    SeriesCarry movieCarry;                      ///< the view of the frames (range policy applied)
    visivo::panevars::Looks startLooks;          ///< how the variables looked in their panes, and
    visivo::panevars::Looks movieLooks;          ///< as the frames show them (range policy applied)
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
    void stop();                                 ///< the window is closed: no frame, no output, no file
    /// A close was asked for: when the exporter has ended and no step is still being opened,
    /// every window of the run is closed (except @p keep, whose own close this is). True when done.
    bool closeIfStopped(bool force, vtkWindowCube *keep = nullptr);
    void over();
    void report();
    void bringBack();
};

bool vtkWindowCube::seriesMovieRunning() const
{
    return m_seriesMovie && m_seriesMovie->phase != SeriesMovieRun::Phase::Over;
}

bool vtkWindowCube::seriesMovieEncoding() const
{
    // The run is over (the window is the user's again) and its movie is still being written.
    return m_seriesMovieTail && m_seriesMovieTail->exporter && m_seriesMovieTail->exporter->running();
}

QString vtkWindowCube::seriesMoviePaneKey(int slot) const
{
    if (slot < 0 || slot > 3)
        return QString();
    const PaneView &v = m_slots[slot].view;
    switch (v.kind) {
    case ViewId::View3D:   return sm::paneKey(u"3d"_s, QString());
    case ViewId::Slice2D:  return sm::paneKey(u"slice"_s, QString());
    // The spectrum's probe and its data are not carried to the window of the next output.
    case ViewId::Spectrum: break;
    case ViewId::Product:  return sm::paneKey(QString(), this->variableOfRow(v.productId));
    case ViewId::None:     break;
    }
    return QString();
}

QStringList vtkWindowCube::seriesMovieScreenKeys(bool *allSupported) const
{
    QStringList keys;
    bool supported = true;
    for (int i = 0; i < 4; ++i) {
        const PaneSlot &s = m_slots[i];
        if (s.view.isNone() || !s.frame || !s.frame->isVisible())
            continue;
        const QString key = this->seriesMoviePaneKey(i);
        supported = supported && !key.isEmpty();
        keys << u"%1:%2"_s.arg(i).arg(key);
    }
    if (allSupported)
        *allSupported = supported;
    return keys;
}

bool vtkWindowCube::seriesMovieVariablesDrawn(int pane, QString *error) const
{
    QStringList names;
    if (pane == sm::kAllPanes)
        names = this->variablesInPanes();
    else if (pane >= 0 && pane < 4 && m_slots[pane].view.kind == ViewId::Product)
        names << this->variableOfRow(m_slots[pane].view.productId);
    for (const QString &name : names) {
        if (name.isEmpty())
            continue;
        if (m_variableErrors.contains(name)) {
            if (error)
                *error = u"%1 could not be read: %2"_s.arg(name, m_variableErrors.value(name));
            return false;
        }
        // Read, and its plane for the slice on screen drawn in the pane.
        const SimField *f = this->variableNamed(name);
        if (!f || f->datasetId.isEmpty() || m_variablePlane.value(name, -1) != m_displayedSliceIndex)
            return false;
    }
    return true;
}

void vtkWindowCube::cancelSeriesMovie()
{
    // Called when this window is closed (a window that gave its place to the next has handed
    // its run and tail over). The progress window stands on this window and goes with it, so
    // a movie still being written has no Cancel left: it is stopped here, in whatever phase
    // it is (the way back included; abort() alone lets that one finish). Held in locals:
    // stopping it clears the window's run and tail.
    const std::shared_ptr<SeriesMovieRun> tail = m_seriesMovieTail;
    const std::shared_ptr<SeriesMovieRun> run = m_seriesMovieHandedOver ? nullptr : m_seriesMovie;
    if (tail)
        tail->stop();
    if (run)
        run->stop();
}

bool vtkWindowCube::seriesMovieClosing() const
{
    const auto run = m_seriesClosingRun ? m_seriesClosingRun
                                        : (m_seriesMovie ? m_seriesMovie : m_seriesMovieTail);
    return run && run->close.closing && !run->close.finished;
}

// The user closes a window of a movie that is still alive. The windows of the run come and go
// while it stops (a step in flight makes a window later, a staged one waits to be shown), so
// the close is not carried out where it is asked for: the run is stopped, every window of it
// is hidden, and when nothing of it is left going they are all closed from one place.
bool vtkWindowCube::holdCloseForSeriesMovie()
{
    const std::shared_ptr<SeriesMovieRun> run = m_seriesClosingRun
            ? m_seriesClosingRun : (m_seriesMovie ? m_seriesMovie : m_seriesMovieTail);
    if (!run)
        return false;
    const bool alive = run->phase != SeriesMovieRun::Phase::Over
            || (run->exporter && run->exporter->running());
    const bool first = !run->close.closing;
    if (!run->close.hold(alive, m_seriesYielding))
        return false;
    // Gone for the user from now on; and every window of the run keeps the run, which stopping
    // it lets go of (a step still in flight finds the movie closing).
    this->hide();
    m_seriesClosingRun = run;
    if (!run->windows.contains(this))
        run->windows.append(this);   // the one asked to close is closed with the others
    for (const QPointer<vtkWindowCube> &w : std::as_const(run->windows))
        if (w) {
            w->hide();
            w->m_seriesClosingRun = run;
        }
    if (first) {
        run->stop();
        // The way to the end: looked at every moment until the windows are closed.
        auto *poll = new QTimer(qApp);
        poll->setInterval(100);
        auto *clock = new QElapsedTimer;
        clock->start();
        QObject::connect(poll, &QTimer::timeout, poll, [run, poll, clock]() {
            if (run->closeIfStopped(clock->elapsed() > sm::kGiveUpMs)) {
                poll->stop();
                poll->deleteLater();
                delete clock;
            }
        });
        poll->start();
    }
    // Stopped already and nothing in flight (the usual case): no reason to wait for a tick.
    if (run->closeIfStopped(false, this))
        return false;
    return true;
}

QList<QPair<int, QString>> vtkWindowCube::seriesMoviePanes() const
{
    // The ray-traced light is not drawn here: its movies are its own.
    const bool rayTraced = m_renderStack && m_renderStack->currentWidget() == m_rtView;
    QList<QPair<int, QString>> panes;
    for (int i = 0; i < 4; ++i) {
        const PaneSlot &s = m_slots[i];
        if (s.view.isNone() || !s.frame || !s.frame->isVisible())
            continue;
        if (rayTraced && s.view.kind == ViewId::View3D)
            continue;
        // A product of the session (a moment map) is not carried to the window of the next
        // output: only the views and the variables of the run can be followed.
        if (this->seriesMoviePaneKey(i).isEmpty())
            continue;
        panes.append({ i, this->viewTitle(s.view) });
    }
    // Two panes of one title (a variable twice) are told apart by their place.
    for (auto &p : panes) {
        int same = 0;
        for (const auto &q : panes)
            same += q.second == p.second ? 1 : 0;
        if (same > 1)
            p.second += u" (pane %1)"_s.arg(p.first + 1);
    }
    return panes;
}

QString vtkWindowCube::seriesMovieSourceProblem(int pane) const
{
    const bool rayTraced = m_renderStack && m_renderStack->currentWidget() == m_rtView;
    if (pane == sm::kAllPanes) {
        if (rayTraced && this->view3dVisible()) {
            return u"The ray-traced view makes its movies from its own Movie… button, which "
                   u"renders them on the backend."_s;
        }
        if (!m_paneSplitter || !m_paneSplitter->isVisible())
            return u"The panes are not on screen: show them, then export again."_s;
        return QString();
    }
    for (const auto &p : this->seriesMoviePanes())
        if (p.first == pane)
            return QString();
    return u"That pane is not on screen: show it, then export again."_s;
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
    r.idle = this->seriesBusyReason().isEmpty()
            && this->seriesMovieVariablesDrawn(m_seriesMovie ? m_seriesMovie->options.pane
                                                             : sm::kAllPanes, nullptr);
    // Only the picture of a view drawn on the server has to settle; a slice is drawn here.
    const int pane = m_seriesMovie ? m_seriesMovie->options.pane : sm::kAllPanes;
    const bool source3d = m_seriesMovie
            && (pane == sm::kAllPanes ? this->view3dVisible()
                                      : (pane >= 0 && pane < 4
                                         && m_slots[pane].view.kind == ViewId::View3D));
    if (source3d && this->seriesMovieStreamed()) {
        r.streamed = true;
        r.continuous = m_remoteRenderWidget->continuousStream();
        r.framesSince = m_remoteRenderWidget->framesReceived();
        r.sinceViewCommandMs = m_remoteRenderWidget->msSinceViewCommand();
        r.sinceFrameMs = m_remoteRenderWidget->msSinceFrame();
    }
    return sm::readyForFrame(r);
}

visivo::panevars::Looks vtkWindowCube::seriesLooksForStep() const
{
    if (m_seriesMovie && m_seriesMovie->phase != SeriesMovieRun::Phase::Over)
        return m_seriesMovie->phase == SeriesMovieRun::Phase::Frames ? m_seriesMovie->movieLooks
                                                                     : m_seriesMovie->startLooks;
    return m_variableLooks;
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
    // A movie that ended but still encodes stays known through the steps the user takes
    // after, and its end is told to this window.
    if (old->m_seriesMovieTail) {
        m_seriesMovieTail = old->m_seriesMovieTail;
        m_seriesMovieTail->window = this;
        m_seriesMovieTail->windows.append(this);
        // Its progress window stands on a window that is about to close: no parentless
        // top-level ever exists (the system would hand the key to another window when it
        // appears or goes).
        sm_adoptProgress(m_seriesMovieTail->progress, this);
        old->m_seriesMovieTail.reset();   // the window that goes on owns it: a close below cancels it
    }
    if (!old->m_seriesMovie || old->m_seriesMovie->phase == SeriesMovieRun::Phase::Over)
        return;
    const std::shared_ptr<SeriesMovieRun> run = old->m_seriesMovie;
    m_seriesMovie = run;
    old->m_seriesMovieHandedOver = true;
    run->window = this;
    run->windows.append(this);
    run->carried = true;
    run->windowPhase = run->phase;
    run->lostView = !m_seriesViewKept;
    // The progress window goes with the movie: the one that closes now would take it.
    sm_adoptProgress(run->progress, this);
    this->updateSeriesTimelineUi();
}

QImage vtkWindowCube::seriesMovieFrame(const sm::Options &o, QString *error)
{
    const QScopedValueRollback<bool> frame(m_movieFrameActive, true);
    // The stamp stands in a band above the picture: never over the data, its axes or its bars.
    const visivo::stamp::FrameStamp st = sm::stampFor(m_series, m_series.index, m_physicalUnits,
                                                      m_showPhysical, o.stampTime, o.stampOutput);
    const QString line = sm::stampLine(st);
    const int band = sm::bandHeight(o.frameSize.height(), !line.isEmpty());
    const QSize inner(o.frameSize.width(), o.frameSize.height() - band);
    const QColor background = this->palette().window().color();
    const auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return QImage();
    };

    const bool all = o.pane == sm::kAllPanes;
    if (!all && (o.pane < 0 || o.pane > 3 || !m_slots[o.pane].frame
                 || !m_slots[o.pane].frame->isVisible()))
        return fail(u"The pane is no longer on screen."_s);
    const ViewId kind = all ? ViewId::None : m_slots[o.pane].view.kind;
    // The pane of this output's window shows what the pane of the first one did.
    if (!all && this->seriesMoviePaneKey(o.pane) != o.paneKey)
        return fail(u"The pane no longer shows what the movie started with."_s);
    if (all && this->seriesMovieScreenKeys(nullptr) != o.allKeys)
        return fail(u"The panes are not laid out as they were when the movie started."_s);

    QImage image;
    if (kind == ViewId::View3D) {
        const bool streamed = this->seriesMovieStreamed();
        if (!streamed && !ui->vtkCube->isVisible())
            return fail(u"The 3-D view is no longer on screen."_s);
        std::optional<ColourBarColumn::Snapshot> bar;
        if (o.barStrip && m_barColumn3d) {
            const ColourBarColumn::Snapshot snapshot = m_barColumn3d->snapshot();
            if (!snapshot.bars.isEmpty())
                bar = snapshot;
        }
        QImage fromServer;
        if (streamed) {
            // The picture the server last streamed, the output's once the stream has settled.
            fromServer = m_remoteRenderWidget->currentFrame();
            if (fromServer.isNull())
                return fail(u"The server has not sent the 3-D view yet."_s);
        }
        image = this->renderView3dFrame(inner, bar, {}, error, fromServer);
    } else if (kind == ViewId::Slice2D) {
        auto *rw = ui->vtkImage->renderWindow();
        auto *ren = rw ? rw->GetRenderers()->GetFirstRenderer() : nullptr;
        if (!ren || !ui->vtkImage->isVisible())
            return fail(u"The 2-D Slice is no longer on screen."_s);
        image = visivo::renderexport::renderFrame(rw, ren, inner, {}, error);
    } else {
        // Any other pane, or all of them: as they stand on screen, drawn by their own widgets
        // (the colour bar beside a variable, the server's picture), fitted into the frame.
        QWidget *shown = all ? static_cast<QWidget *>(m_paneSplitter.data())
                             : static_cast<QWidget *>(m_slots[o.pane].frame.data());
        if (!shown || !shown->isVisible())
            return fail(u"The panes are no longer on screen."_s);
        image = sm::letterbox(shown->grab().toImage(), inner, background);
        if (image.isNull())
            return fail(u"The panes could not be read back."_s);
    }
    if (image.isNull() || band == 0)
        return image;

    QImage framed(o.frameSize, QImage::Format_RGB32);
    framed.fill(background);
    QPainter painter(&framed);
    painter.drawImage(0, band, image);
    // The overlay sizes its text by the height of the target it is given: the frame's, as the
    // band was reckoned by. It is drawn on a layer of its own and only the band is taken from
    // it, so a band cut short by a very small frame clips the text, not the picture.
    QImage layer(o.frameSize, QImage::Format_ARGB32_Premultiplied);
    layer.fill(Qt::transparent);
    {
        QPainter text(&layer);
        visivo::RaytraceOverlay overlay;
        overlay.box = false;
        overlay.colourbar = false;
        overlay.stamp.title = line;
        overlay.font = this->font();
        visivo::paintRaytraceOverlay(text, QRectF(QPointF(0, 0), layer.size()), QJsonObject(),
                                     overlay);
    }
    painter.drawImage(0, 0, layer, 0, 0, o.frameSize.width(), band);
    painter.end();
    return framed;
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
        QString variableError;
        if (win->m_series.index == target && !win->seriesMovieVariablesDrawn(options.pane, &variableError)
            && !variableError.isEmpty()) {
            failFrame(variableError);
            return;
        }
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

// The window the movie is in is closed: whatever phase it is in, the frames and the encoding
// stop and the partial file goes (abort() alone lets the way back finish its movie).
void vtkWindowCube::SeriesMovieRun::stop()
{
    // Aborted before the exporter's end reaches it: it ends the run, it does not start the way back.
    aborted = true;
    lastError = u"The window was closed."_s;
    if (exporter && exporter->running()) {
        const QPointer<visivo::MovieExporter> keep = exporter;
        if (progress)
            progress->close();
        if (keep)
            keep->cancel();   // a no-op when the close above has already cancelled it
    }
    abort(lastError);
}

bool vtkWindowCube::SeriesMovieRun::closeIfStopped(bool force, vtkWindowCube *keep)
{
    if (close.finished)
        return true;
    int stepsInFlight = 0;
    for (const QPointer<vtkWindowCube> &w : std::as_const(windows))
        if (w && w->m_seriesSwitching)
            ++stepsInFlight;
    if (!force && !close.readyToCloseAll(exporter && exporter->running(), stepsInFlight))
        return false;
    close.closeAll();
    // A window is closed when its turn comes, not inside the close of another.
    for (const QPointer<vtkWindowCube> &w : std::as_const(windows)) {
        if (!w || w == keep)
            continue;
        w->m_seriesRevealPending = false;
        QTimer::singleShot(0, w, [w]() { w->close(); });
    }
    return true;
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
    // The movie may still be encoding: its progress window stays on the window it stands on,
    // and the next window the user steps to takes it over (adoptSeriesMovie). It is never
    // made a top-level of its own.
    vtkWindowCube *win = window;
    if (win) {
        // No other movie from this window while this one encodes (and writes its .part file);
        // the window the user steps to next takes the run on (adoptSeriesMovie).
        win->m_seriesMovieTail = win->m_seriesMovie;
        win->m_seriesMovie.reset();
        win->updateSeriesTimelineUi();
    }
    report();
}

// The progress window was the one with the keyboard while the movie ran (the windows of the
// outputs came and went under it): when it closes the system hands the key to another window of
// the application (the Data Hub) and brings it over the cube. The cube window is put back in
// front, once the hand-over is done, when the application is the one the user is in.
void vtkWindowCube::SeriesMovieRun::bringBack()
{
    const QPointer<vtkWindowCube> win = window;
    if (!win)
        return;
    win->keepInFront();
}

void vtkWindowCube::SeriesMovieRun::report()
{
    if (phase != Phase::Over || !finishedSeen || reported)
        return;
    reported = true;
    vtkWindowCube *win = window;
    if (!win)
        return;
    win->m_seriesMovieTail.reset();   // the encoding is over: the window may record again
    // The progress window is closed (the movie ended before the way back did, or after): the
    // cube window is the one in front.
    bringBack();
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
    run->windows.append(this);
    run->originalIndex = m_series.index;
    // The view as it is now: what every frame is drawn with, and what comes back at the end.
    run->startCarry = this->captureSeriesView();
    run->movieCarry = run->startCarry;
    sm::applyRangePolicy(run->movieCarry.view, options.range);
    // The variables the panes show: what the pane shows now is what the movie keeps (a range
    // chosen or the plane's own), as the carry does for the main field.
    for (int i = 0; i < 4; ++i)
        this->rememberVariableLook(i);
    run->startLooks = m_variableLooks;
    run->movieLooks = m_variableLooks;
    for (int i = 0; i < 4; ++i) {
        Pane2DView *pv = m_paneViews[i];
        const QString name = pv ? this->variableOfRow(m_paneProductId[i]) : QString();
        if (!pv || name.isEmpty() || !m_slots[i].frame || !m_slots[i].frame->isVisible()
            || m_slots[i].view.kind != ViewId::Product)
            continue;
        sm::applyVariableRange(run->movieLooks, name, pv->rangeMin(), pv->rangeMax(), options.range);
    }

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
    this->keepInFront();   // the dialogs that led here are gone: the Data Hub is not to come over the cube
    this->updateSeriesTimelineUi();
    this->statusBar()->showMessage(
            u"Exporting a movie of the run in the background: %1 outputs of %2 × %3."_s
                    .arg(options.outputs.size()).arg(options.frameSize.width())
                    .arg(options.frameSize.height()),
            5000);
    return true;
}
