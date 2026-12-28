// vtkWindowCube_Timeline.cpp
// A simulation run's outputs as a timeline in the cube window (issue #586), as a
// partial class of vtkWindowCube.
//
// The particle window has a snapshot timeline (#424): a slider over a run's
// outputs, Previous / Play / Next, and the rules for which output a step may
// land on (SnapshotTimelineSteps.h). The cube window hosts the same card
// (SnapshotTimelineCard) over the outputs the backend lists for the open volume
// (POST /v1/volumes/series, with the simulation time of each).
//
// Everything this window draws belongs to its dataset: the planes, the preview,
// the regions, the products, the remote render session. As in the particle
// window, a step therefore opens the next output and makes a window of it,
// which takes this one's view and takes its place. The host (MainWindow) makes
// the window through the one path every cube opens by; this file is what is
// asked of the window on both sides of the step:
//   * captureSeriesView(): the view as plain values (VolumeSeries.h View);
//   * adoptSeriesFrom(): the replacement applies it, each part as soon as what
//     it needs exists (the slice's look at once, its camera when the plane is
//     drawn, the volume's colours, camera and surfaces when the preview is).
// The next output is opened, and the plane on screen read, while this one is
// looked at, so a step lands on a window whose first plane is already there.
//
// The user sees one window change its data (WindowSwap.h): the replacement is put
// over the old window, drawn where nobody can see it, and shown in its place, the
// old one closing in the same turn, when its first plane and the view it took over
// are drawn (takeSeriesPlace, revealSeriesWindow). It was weighed whether this
// window could bind to the next output in place instead; it cannot at a reasonable
// risk: the dataset id is held by the planes, the preview, the render session, the
// regions, the products, the spectra, the VR share and the links, each with caches
// keyed by it, spread over the fifty files of this class.

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "ColorMaps.h"
#include "ContourSettingsPanel.h"
#include "SnapshotTimelineCard.h"
#include "VolumeRaytracePanel.h"
#include "WorkspaceChrome.h"
#include "theme/DockWidgets.h"
#include "SnapshotTimelineSteps.h"
#include "app/BackendClient.h"
#include "app/SimulationVolume.h"
#include "app/VolumeSeries.h"

#include <vtkCamera.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkColorTransferFunction.h>
#include <vtkTrivialProducer.h>
#include <QVTKOpenGLNativeWidget.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDockWidget>   // WorkspaceChrome.h holds a QPointer to one
#include <QFrame>
#include <QFutureWatcher>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QStatusBar>
#include <QTimer>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

using namespace Qt::StringLiterals;
namespace vs = visivo::volseries;
namespace Steps = SnapshotTimelineSteps;

namespace {

/// One output of the series opened on the backend, and (when @p planeAxis is
/// not empty) the plane of the slice on screen read from it: what the
/// replacement window shows first. Runs on a worker thread.
SeriesOpened openSeriesOutput(const QString &url, const QString &token, const QString &session,
                              const QString &path, int index, bool physical,
                              const QString &planeAxis, int planeIndex)
{
    SeriesOpened out;
    out.path = path;
    out.index = index;
    BackendClient client(url, token);
    client.setSessionId(session);
    out.opened = client.openDataset(path);
    if (!out.opened.valid || planeAxis.isEmpty() || planeIndex < 0)
        return out;
    // The values in the units the window shows, as its own dataset's are: the
    // scale is the dataset's, and the plane carries the one it was read with.
    BackendClient::setDisplayValueScale(
            out.opened.datasetId,
            visivo::units::columnScale(out.opened.physicalUnits, visivo::units::valueColumn(),
                                       physical));
    out.plane = fetchRemoteFieldSlice(url, out.opened.datasetId, planeIndex,
                                      out.opened.sessionId.isEmpty() ? session
                                                                     : out.opened.sessionId,
                                      token, planeAxis);
    out.hasPlane = out.plane.valid && out.plane.imageData;
    return out;
}

/// A dataset opened ahead and never used: closed on the backend.
void closeUnused(const QString &url, const QString &token, const QString &session,
                 const QString &datasetId)
{
    if (datasetId.isEmpty())
        return;
    (void)QtConcurrent::run([url, token, session, datasetId]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        QString error;
        client.closeDataset(datasetId, error);
    });
}

/// One output opened on a worker thread, its result handed to @p deliver on the
/// GUI thread while @p owner is alive. The watcher belongs to the application,
/// not to the window: a result that lands after the window is gone has nobody
/// to take it, so the dataset the worker opened is closed here and an open still
/// in flight when the window goes does not stay on the backend.
void openSeriesInBackground(const QPointer<vtkWindowCube> &owner, const QString &url,
                            const QString &token, const QString &session, const QString &path,
                            int index, bool physical, const QString &planeAxis, int planeIndex,
                            std::function<void(const SeriesOpened &)> deliver)
{
    auto *watcher = new QFutureWatcher<SeriesOpened>(qApp);
    QObject::connect(watcher, &QFutureWatcher<SeriesOpened>::finished, qApp,
                     [watcher, owner, url, token, session, deliver = std::move(deliver)]() {
                         const SeriesOpened step = watcher->result();
                         watcher->deleteLater();
                         if (owner) {
                             deliver(step);
                             return;
                         }
                         if (step.opened.valid)
                             closeUnused(url, token, session, step.opened.datasetId);
                     });
    watcher->setFuture(QtConcurrent::run(&openSeriesOutput, url, token, session, path, index,
                                         physical, planeAxis, planeIndex));
}

/// The data's centre and diagonal, which the 3-D camera is kept relative to
/// (as the linked views do: another output of the run has the same box).
bool dataCentreAndDiagonal(vtkImageData *image, double centre[3], double &diagonal)
{
    if (!image)
        return false;
    double b[6];
    image->GetBounds(b);
    if (b[1] < b[0] || b[3] < b[2] || b[5] < b[4])
        return false;
    centre[0] = 0.5 * (b[0] + b[1]);
    centre[1] = 0.5 * (b[2] + b[3]);
    centre[2] = 0.5 * (b[4] + b[5]);
    diagonal = std::sqrt((b[1] - b[0]) * (b[1] - b[0]) + (b[3] - b[2]) * (b[3] - b[2])
                         + (b[5] - b[4]) * (b[5] - b[4]));
    return diagonal > 1e-9;
}

constexpr qint64 kCarryGiveUpMs = 60000;   ///< a part of the carry that never found its moment
constexpr qint64 kRevealGiveUpMs = 10000;  ///< a replacement not drawn by then is shown as it is
constexpr int kPaintSettleMs = 80;         ///< what a window needs to paint what it was given
constexpr int kPlayIntervalMs = 1500;

}   // namespace

// ── The card ─────────────────────────────────────────────────────────────────

void vtkWindowCube::addSeriesDisplaySection(QVBoxLayout *rootLay)
{
    if (!rootLay || !m_simulationVolume)
        return;
    // The time of the run is display, like the units next to it: which output
    // is drawn is not an analysis. The section is shown once the run is known
    // to have more than this output.
    auto *section = new visivo::dock::CollapsibleSection(u"TIME SERIES"_s, true, false,
                                                         rootLay->parentWidget());
    rootLay->addWidget(section);
    m_seriesSection = section;
    section->hide();
    auto *card = new SnapshotTimelineCard(
            QString(),
            u"Open another output of this run in place of this one. The variable, the slice "
            u"and its position, the camera, the colour map and its range (when fixed), the "
            u"contours, the isosurfaces and the added fields stay."_s,
            QString(), QString());
    card->body()->setContentsMargins(0, 0, 0, 0);
    m_seriesCard = card;
    m_seriesSummary = card->summary();
    m_seriesSlider = card->slider();
    m_seriesPrevious = card->previous();
    m_seriesPlay = card->play();
    m_seriesNext = card->next();
    m_seriesTimer = new QTimer(card);
    m_seriesTimer->setInterval(kPlayIntervalMs);
    QObject::connect(m_seriesPrevious, &QPushButton::clicked, this,
                     [this]() { this->stepSeries(-1); });
    QObject::connect(m_seriesNext, &QPushButton::clicked, this,
                     [this]() { this->stepSeries(1); });
    QObject::connect(m_seriesPlay, &QPushButton::clicked, this,
                     &vtkWindowCube::toggleSeriesPlayback);
    QObject::connect(m_seriesSlider, &QSlider::valueChanged, this,
                     &vtkWindowCube::switchSeriesIndex);
    QObject::connect(m_seriesTimer, &QTimer::timeout, this, [this]() { this->stepSeries(1); });
    section->contentLayout()->addWidget(card);

    // The output read ahead and never used is closed on the backend when the
    // window goes: the lambda holds what it needs, not the window.
    {
        const QString url = this->remoteBackendUrl, token = this->remoteBackendToken,
                      session = this->remoteSessionId;
        const std::shared_ptr<QString> held = m_seriesHeldAhead;
        QObject::connect(this, &QObject::destroyed, qApp, [url, token, session, held]() {
            closeUnused(url, token, session, *held);
        });
    }

    // A window made by a step is handed the series; any other asks for it.
    QTimer::singleShot(0, this, [this]() {
        if (!m_series.valid)
            this->startSeriesTimeline();
    });
}

void vtkWindowCube::startSeriesTimeline()
{
    if (m_seriesAsked || !m_simulationVolume || this->remoteDatasetId.isEmpty()
        || this->remoteBackendUrl.isEmpty())
        return;
    m_seriesAsked = true;
    QObject::connect(&m_seriesWatcher, &QFutureWatcher<vs::Series>::finished, this, [this]() {
        const vs::Series reply = m_seriesWatcher.result();
        // A window made by a step already holds its own, in step with it.
        if (m_series.valid || !reply.valid)
            return;
        m_series = reply;
        m_seriesAvailable = QVector<bool>(static_cast<qsizetype>(m_series.paths.size()), true);
        this->updateSeriesTimelineUi();
        this->startSeriesAhead();
    });
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken,
                  session = this->remoteSessionId, dataset = this->remoteDatasetId;
    m_seriesWatcher.setFuture(QtConcurrent::run([url, token, session, dataset]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        return client.requestVolumeSeries(dataset);
    }));
}

void vtkWindowCube::updateSeriesTimelineUi()
{
    const bool available = vs::hasTimeline(m_series);
    if (m_seriesSection)
        m_seriesSection->setVisible(available);
    if (!available)
        return;
    const int index = m_series.index;
    const int count = static_cast<int>(m_series.paths.size());
    if (m_seriesSummary) {
        QString text = vs::outputText(m_series, index, m_physicalUnits, m_showPhysical);
        const auto skipped = static_cast<int>(m_seriesAvailable.count(false));
        if (skipped > 0)
            text += u"\n%1 output(s) that do not open are skipped."_s.arg(skipped);
        if (this->seriesMovieRunning())
            text += u"\nA movie is recording the outputs."_s;
        else if (m_seriesSwitching)
            text += u"\nOpening the next output..."_s;
        m_seriesSummary->setText(text);
    }
    // The movie over the outputs (#826) is the one stepping while it records.
    const bool free = !m_seriesSwitching && !this->seriesMovieRunning();
    if (m_seriesSlider) {
        const QSignalBlocker block(m_seriesSlider);
        m_seriesSlider->setRange(0, count - 1);
        m_seriesSlider->setValue(index);
        m_seriesSlider->setEnabled(free);
    }
    if (m_seriesPrevious)
        m_seriesPrevious->setEnabled(free && Steps::stepTarget(m_seriesAvailable, count, index, -1) >= 0);
    if (m_seriesNext)
        m_seriesNext->setEnabled(free && Steps::stepTarget(m_seriesAvailable, count, index, 1) >= 0);
    if (m_seriesPlay) {
        m_seriesPlay->setText(m_seriesPlaying ? u"Pause"_s : u"Play"_s);
        m_seriesPlay->setEnabled(free);
    }
}

QString vtkWindowCube::seriesBusyReason() const
{
    if (m_seriesSwitching)
        return u"the output being opened is ready"_s;
    if (m_seriesCarryPending && QDateTime::currentMSecsSinceEpoch() < m_seriesCarryDeadlineMs)
        return u"this output is drawn"_s;
    // The full-resolution load that follows the preview, and any other read of
    // this window: a step during it would leave this window loading, hidden,
    // while the next one starts its own reads, and Play would pile them up.
    if (this->isBusy())
        return u"this output has finished loading"_s;
    return {};
}

// ── Stepping ─────────────────────────────────────────────────────────────────

void vtkWindowCube::stepSeries(int delta)
{
    if (!vs::hasTimeline(m_series) || m_seriesSwitching)
        return;
    // A window the user closed while it was busy goes on loading until it is
    // idle: it must not open another output meanwhile.
    if (m_closeWhenIdle) {
        this->stopSeriesPlayback();
        return;
    }
    m_seriesLastDelta = delta < 0 ? -1 : 1;
    const int target = Steps::stepTarget(m_seriesAvailable, static_cast<int>(m_series.paths.size()),
                                         m_series.index, delta);
    if (target < 0) {
        this->stopSeriesPlayback();
        return;
    }
    this->switchSeriesIndex(target);
}

void vtkWindowCube::switchSeriesIndex(int requested)
{
    if (!vs::hasTimeline(m_series) || m_seriesSwitching || m_closeWhenIdle
        || this->seriesMovieClosing())
        return;
    // While a movie records the outputs, only the movie steps.
    if (this->seriesMovieRunning() && !m_seriesMovieStepAllowed) {
        this->statusBar()->showMessage(
                u"A movie is recording the outputs: wait for it, or cancel it, before changing output."_s,
                5000);
        this->updateSeriesTimelineUi();
        return;
    }
    const int count = static_cast<int>(m_series.paths.size());
    int target = Steps::sliderTarget(m_seriesAvailable, count, m_series.index, requested);
    // The movie builds every frame's window from its own view, so it may ask for the output
    // that is shown (the first frame, the way back): a new window of the same output.
    if (m_seriesMovieStepAllowed && requested == m_series.index && requested >= 0
        && requested < count && (requested >= m_seriesAvailable.size() || m_seriesAvailable.at(requested)))
        target = requested;
    if (target < 0) {
        this->updateSeriesTimelineUi();
        return;
    }
    if (requested != m_series.index)
        m_seriesLastDelta = requested < m_series.index ? -1 : 1;
    const QString busy = this->seriesBusyReason();
    if (!busy.isEmpty()) {
        // Play tries again on its next tick; a click is told why.
        if (!m_seriesPlaying)
            this->statusBar()->showMessage(u"Wait until %1 before changing output."_s.arg(busy), 5000);
        this->updateSeriesTimelineUi();
        return;
    }
    // Where the keyboard is, before the card's buttons are disabled and it moves
    // off them: the next window puts it back (revealSeriesWindow).
    m_seriesFocusKind = 0;
    if (this->isActiveWindow()) {
        const QWidget *focus = this->focusWidget();
        if (focus && focus == m_seriesSlider)
            m_seriesFocusKind = 1;
        else if (focus && focus == m_seriesPrevious)
            m_seriesFocusKind = 2;
        else if (focus && focus == m_seriesPlay)
            m_seriesFocusKind = 3;
        else if (focus && focus == m_seriesNext)
            m_seriesFocusKind = 4;
        else
            m_seriesFocusKind = 5;   // somewhere else in the window
    }
    m_seriesSwitching = true;
    m_seriesWanted = target;
    // Disabling the card's buttons moves the focus on, and the column scrolls to wherever it
    // lands: the sidebar stays where the user has it (#1141).
    QScrollArea *column = m_workspaceChrome ? m_workspaceChrome->sessionColumn() : nullptr;
    const int sidebar = column ? column->verticalScrollBar()->value() : 0;
    this->updateSeriesTimelineUi();
    if (column)
        column->verticalScrollBar()->setValue(sidebar);
    if (m_seriesAhead && m_seriesAhead->index == target) {
        // Read ahead: ready now.
        const SeriesOpened ready = *m_seriesAhead;
        m_seriesAhead.reset();
        m_seriesHeldAhead->clear();   // adopted: no longer this window's to close
        m_seriesAheadIndex = -1;
        this->finishSeriesStep(ready);
        return;
    }
    if (m_seriesAheadRunning && m_seriesAheadIndex == target) {
        // Being read ahead: its end completes the step.
        this->statusBar()->showMessage(u"Opening output %1..."_s.arg(m_series.numbers.value(target)));
        return;
    }
    // Not read ahead (a jump of the slider, a first step): opened now, in the
    // background, and the window waits for it.
    this->statusBar()->showMessage(u"Opening output %1..."_s.arg(m_series.numbers.value(target)));
    openSeriesInBackground(
            QPointer<vtkWindowCube>(this), this->remoteBackendUrl, this->remoteBackendToken,
            this->remoteSessionId, m_series.paths.at(target), target, m_showPhysical, QString(), -1,
            [this, target](const SeriesOpened &step) {
                if (m_seriesWanted != target || !m_seriesSwitching) {
                    // Not wanted any more: what it opened goes back.
                    if (step.opened.valid)
                        closeUnused(this->remoteBackendUrl, this->remoteBackendToken,
                                    this->remoteSessionId, step.opened.datasetId);
                    return;
                }
                if (!step.opened.valid) {
                    this->failSeriesStep(step.opened.error);
                    return;
                }
                this->finishSeriesStep(step);
            });
}

void vtkWindowCube::startSeriesAhead()
{
    // The output a step would go to next, in the direction the user is going.
    if (!vs::hasTimeline(m_series) || m_seriesSwitching || m_seriesAheadRunning)
        return;
    const int count = static_cast<int>(m_series.paths.size());
    const int next = vs::prefetchTarget(m_seriesAvailable, count, m_series.index, m_seriesLastDelta);
    if (next < 0 || (m_seriesAhead && m_seriesAhead->index == next))
        return;
    if (m_seriesAhead) {
        // Another output was read ahead before: it is not the one wanted now.
        closeUnused(this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId,
                    m_seriesAhead->opened.datasetId);
        m_seriesAhead.reset();
        m_seriesHeldAhead->clear();
    }
    m_seriesAheadIndex = next;
    m_seriesAheadRunning = true;
    // The plane on screen, so the next output's first plane is there at once.
    const QString axis = visivo::simvol::axisLetter(m_sliceAxis);
    const int plane = m_displayedSliceIndex >= 0 ? m_displayedSliceIndex
                                                  : this->currentRequestedRemoteSliceIndex;
    openSeriesInBackground(
            QPointer<vtkWindowCube>(this), this->remoteBackendUrl, this->remoteBackendToken,
            this->remoteSessionId, m_series.paths.at(next), next, m_showPhysical, axis, plane,
            [this](const SeriesOpened &step) {
                m_seriesAheadRunning = false;
                if (!step.opened.valid) {
                    m_seriesAheadIndex = -1;
                    // A step waiting for it learns it did not open; reading ahead
                    // never reports an error by itself.
                    if (m_seriesSwitching && m_seriesWanted == step.index)
                        this->failSeriesStep(step.opened.error);
                    return;
                }
                if (m_seriesSwitching && m_seriesWanted == step.index) {
                    m_seriesAheadIndex = -1;
                    this->finishSeriesStep(step);
                    return;
                }
                m_seriesAhead = step;
                *m_seriesHeldAhead = step.opened.datasetId;
            });
}

void vtkWindowCube::finishSeriesStep(const SeriesOpened &step)
{
    // Closed while the output was opening: nothing replaces it; the output
    // that was opened goes back.
    // Nor does a movie that is being closed: the output goes back, no window is made.
    if (m_closeWhenIdle || this->seriesMovieClosing()) {
        closeUnused(this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId,
                    step.opened.datasetId);
        m_seriesSwitching = false;
        return;
    }
    // A member that opens as anything but a volume cannot take this window's
    // place (the host makes a cube window of it).
    if (step.opened.kind != u"cube"_s) {
        closeUnused(this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId,
                    step.opened.datasetId);
        this->failSeriesStep(u"it is not a volume."_s);
        return;
    }
    m_seriesStep = step;
    m_seriesStep.index = m_seriesWanted;
    // The host makes the replacement window and closes this one; nothing of
    // this window is touched after the signal.
    emit this->seriesOutputReady();
}

void vtkWindowCube::failSeriesStep(const QString &why)
{
    const int target = m_seriesWanted;
    m_seriesSwitching = false;
    m_seriesWanted = -1;
    if (target >= 0 && target < m_seriesAvailable.size())
        m_seriesAvailable[target] = false;
    // Play stops: trying again every tick put up one message after another.
    const bool wasPlaying = m_seriesPlaying;
    this->stopSeriesPlayback();
    this->statusBar()->showMessage(
            u"Output %1 not opened: %2%3 It is skipped from now on."_s
                    .arg(m_series.numbers.value(target))
                    .arg(why.isEmpty() ? u"it could not be opened."_s : why)
                    .arg(wasPlaying ? u" Playback stopped."_s : QString()),
            15000);
    this->updateSeriesTimelineUi();
}

void vtkWindowCube::toggleSeriesPlayback()
{
    m_seriesPlaying = !m_seriesPlaying;
    if (m_seriesTimer) {
        m_seriesTimer->stop();
        if (m_seriesPlaying)
            m_seriesTimer->start();
    }
    this->updateSeriesTimelineUi();
}

void vtkWindowCube::stopSeriesPlayback()
{
    if (m_seriesPlaying)
        this->toggleSeriesPlayback();
}

// ── What a step takes over ───────────────────────────────────────────────────

void vtkWindowCube::captureCamera3d(vs::View &v) const
{
    // The 3-D camera relative to the data, as the linked views share it.
    if (auto *rw = ui->vtkCube->renderWindow()) {
        auto *ren = rw->GetRenderers()->GetFirstRenderer();
        auto *cam = ren ? ren->GetActiveCamera() : nullptr;
        double dataCentre[3], diagonal = 0.0;
        if (cam
            && dataCentreAndDiagonal(
                    vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0)),
                    dataCentre, diagonal)) {
            double pos[3], foc[3], up[3];
            cam->GetPosition(pos);
            cam->GetFocalPoint(foc);
            cam->GetViewUp(up);
            double dir[3] = { pos[0] - foc[0], pos[1] - foc[1], pos[2] - foc[2] };
            const double dist = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
            bool finite = dist > 1e-9 && std::isfinite(cam->GetParallelScale());
            for (int i = 0; i < 3; ++i)
                finite = finite && std::isfinite(pos[i]) && std::isfinite(foc[i]) && std::isfinite(up[i]);
            if (finite) {
                v.hasCamera = true;
                for (int i = 0; i < 3; ++i) {
                    v.cameraDirection[i] = dir[i] / dist;
                    v.cameraUp[i] = up[i];
                    v.cameraOffset[i] = (foc[i] - dataCentre[i]) / diagonal;
                }
                v.cameraDistance = dist / diagonal;
                v.cameraScale = cam->GetParallelScale() / diagonal;
                v.cameraViewAngle = cam->GetViewAngle();
            }
        }
    }
}

vtkWindowCube::SeriesCarry vtkWindowCube::captureSeriesView() const
{
    SeriesCarry carry;
    vs::View &v = carry.view;
    v.valid = true;
    v.grid.size = { this->remoteDatasetWidth, this->remoteDatasetHeight, this->remoteDatasetDepth };
    v.grid.spacing = this->remoteDatasetSpacing;
    v.grid.origin = this->remoteDatasetOrigin;
    v.geometry = this->geometry();
    v.maximised = this->isMaximized();
    v.playing = m_seriesPlaying;
    v.renderMode = static_cast<int>(m_renderMode);
    v.showPhysical = m_showPhysical;

    // The slice: where it is cut, its colours, and what range policy it is on.
    v.sliceAxis = static_cast<int>(m_sliceAxis);
    v.sliceIndex = m_displayedSliceIndex >= 0 ? m_displayedSliceIndex
                                              : this->currentRequestedRemoteSliceIndex;
    v.sliceColormap = m_activeSliceLutName;
    v.sliceScaleMode = static_cast<int>(m_sliceScaleMode);
    v.sliceGamma = m_sliceScaleGamma;
    v.sliceInvert = m_sliceInvert;
    v.sliceRangeLocked = m_sliceRangeLocked;
    const double *sliceRange = this->lutSlice->GetTableRange();
    v.sliceRange = { sliceRange[0], sliceRange[1] };
    double centre[2] = { 0.0, 0.0 };
    double height = 0.0;
    if (this->sliceCameraNormalized(centre, height) && height > 0.0) {
        v.hasSliceCamera = true;
        v.sliceCenter = { centre[0], centre[1] };
        v.sliceWorldHeight = height;
    }

    // The volume: colours (the range only when typed), how it is drawn, the cut.
    v.volumeColormap = m_activeColorMapName;
    v.volumeScaleMode = static_cast<int>(m_volumeScaleMode);
    v.volumeGamma = m_volumeScaleGamma;
    const double *volumeRange = this->lutVolume->GetTableRange();
    vs::takeVolumeRange(v, volumeRange[0], volumeRange[1], m_volumeLutUserRange,
                        m_volumeRangeIsDefault);
    v.blendMode = m_volumeBlendMode;
    v.isosurface = ui->actionIsosurface && ui->actionIsosurface->isChecked();
    bool thresholdOk = false;
    const double threshold = ui->lineThreshold->value(&thresholdOk);
    v.hasThreshold = thresholdOk && std::isfinite(threshold);
    // The level the user chose, not the one this output had to clamp it to.
    const auto [spanLo, spanHi] = this->thresholdSpan();
    v.threshold = vs::thresholdToCarry(threshold, m_carriedThreshold, spanLo, spanHi);
    v.thresholdUserSet = m_userSetThreshold;
    this->captureSeriesSwitches(v.switches);

    this->captureCamera3d(v);

    // Contours, and the isosurface levels.
    // The slice's own set, shown with the tool on (#681: contours are a Tools entry).
    carry.contoursShown = m_actContours && m_actContours->isChecked() && m_sliceContoursStarted
            && m_contourLayer && m_contourLayer->visible();
    // The slice's own settings: the panel may be editing a map's set.
    if (m_contourLayer) {
        carry.contours = m_contourLayer->settings();
        carry.contourBoundsTyped = m_contourBoundsTyped;
    }
    carry.isoLevels = m_isoLevels;
    carry.layout = this->captureLayout(/*resolveDirection=*/true);

    // The fields added to the view.
    v.fieldLayout = static_cast<int>(m_fieldLayout);
    v.hasFieldSeam = m_fieldSeam.has_value();
    v.fieldSeam = m_fieldSeam.value_or(0.0);
    v.mainFieldShown = m_mainFieldShown;
    v.mainFieldOpacity = m_mainFieldOpacity;
    for (const auto &field : m_fields) {
        vs::FieldLook look;
        look.name = field->name;
        look.shown = field->shown;
        look.opacity = field->opacity;
        look.colourMap = field->colourMap;
        look.scale = static_cast<int>(field->scale);
        look.hasLo = field->lo.has_value();
        look.lo = field->lo.value_or(0.0);
        look.hasHi = field->hi.has_value();
        look.hi = field->hi.value_or(0.0);
        look.hasThreshold = field->threshold.has_value();
        look.threshold = field->threshold.value_or(0.0);
        v.fields.append(look);
    }
    return carry;
}

void vtkWindowCube::adoptSeriesFrom(vtkWindowCube *old)
{
    if (!old)
        return;
    m_series = old->m_series;
    m_series.index = old->m_seriesStep.index;
    m_seriesAvailable = old->m_seriesAvailable;
    m_seriesLastDelta = old->m_seriesLastDelta;
    // The variables the panes show keep their colours from output to output (#798); the layout
    // carried below names them, this is how they look.
    for (int i = 0; i < 4; ++i)
        old->rememberVariableLook(i);
    m_variableLooks = old->seriesLooksForStep();
    m_seriesFocusKind = old->m_seriesFocusKind;
    m_seriesCarry = old->seriesCarryForStep();
    this->updateSeriesTimelineUi();

    // The panes and docks as the user had them: not a part of the view, so
    // they are kept whatever the grid.
    this->applyLayoutState(m_seriesCarry.layout);

    // Another grid (a restart that changed resolution): the view is a place on
    // the old one, so it is not kept; the timeline is.
    vs::Grid grid;
    grid.size = { this->remoteDatasetWidth, this->remoteDatasetHeight, this->remoteDatasetDepth };
    grid.spacing = this->remoteDatasetSpacing;
    grid.origin = this->remoteDatasetOrigin;
    const bool keepView = m_simulationVolume && vs::sameGrid(m_seriesCarry.view.grid, grid);
    m_seriesViewKept = keepView;
    if (!keepView) {
        m_seriesCarry.view.valid = false;
        this->statusBar()->showMessage(
                u"This output is on another grid than the previous one: the view was not kept."_s,
                10000);
    }

    if (keepView) {
        // The plane read ahead goes in the cache, so it is the first thing drawn;
        // only when it was read in the units this window shows.
        const SeriesOpened &step = old->m_seriesStep;
        this->applySeriesCarry();
        if (step.hasPlane
            && step.plane.valueScale == BackendClient::displayValueScale(this->remoteDatasetId))
            this->cacheRemoteSliceResult(step.plane);
        // The plane the carry asked for, now that the cache may hold it.
        this->requestRemoteSlice(m_seriesCarry.view.sliceIndex);
    }

    // The tools the carry turned on reveal their settings in the Inspector: the
    // docks are put back as they were after them, not before.
    this->applyDockState(m_seriesCarry.layout);

    if (old->m_seriesPlaying) {
        m_seriesPlaying = true;
        if (m_seriesTimer)
            m_seriesTimer->start();
        this->updateSeriesTimelineUi();
    }
    // Read ahead once this window has drawn what it came for (advanceSeriesCarry);
    // a window that keeps no view starts now.
    if (!keepView)
        this->startSeriesAhead();
    // A movie over the outputs goes on in this window.
    this->adoptSeriesMovie(old);
}

void vtkWindowCube::goToSlicePlane(int index)
{
    const int plane = this->clampRemoteSliceIndex(index);
    {
        const QSignalBlocker blockSlider(ui->sliderSlice);
        const QSignalBlocker blockSpin(ui->spinSlice);
        ui->sliderSlice->setValue(plane + 1);
        ui->spinSlice->setValue(plane + 1);
    }
    this->currentRequestedRemoteSliceIndex = plane;
    this->updateChannelCursors(plane);   // the spin box above was written under a blocker
    this->syncSliceAxisUi();
}

void vtkWindowCube::applySeriesCarry()
{
    const vs::View &v = m_seriesCarry.view;
    if (!v.valid)
        return;
    // The scale was chosen in the output before (by the user, or by the rule
    // that takes Log for values over three decades): not chosen again here.
    m_defaultScaleChosen = true;
    m_defaultScalePlain = false;   // and no late mask takes it over
    // The switch of the line mask is the user's wish; the mask itself is this
    // output's, found with its preview.
    m_defaultMaskWanted = v.switches.defaultMask;

    // The units the values are shown in.
    if (v.showPhysical != m_showPhysical)
        this->setPhysicalDisplay(v.showPhysical);

    // The slice: its axis and plane, and its look. The plane itself is
    // requested by the caller, after the plane read ahead is in the cache.
    this->setSliceAxis(visivo::simvol::axisFromIndex(v.sliceAxis));
    if (v.sliceIndex >= 0)
        this->goToSlicePlane(v.sliceIndex);
    this->applySeriesSliceLook(v);
    this->applySeriesFields(v);
    this->applySeriesContours();

    // What the user chose for where it is drawn.
    if (v.renderMode != static_cast<int>(RenderMode::Auto)) {
        const auto mode = static_cast<RenderMode>(v.renderMode);
        QTimer::singleShot(0, this, [this, mode]() { this->applyRenderMode(mode, false); });
    }

    m_seriesCarryPending = true;
    m_seriesCameraPending = v.hasSliceCamera;
    m_seriesVolumePending = true;
    m_seriesCarryDeadlineMs = QDateTime::currentMSecsSinceEpoch() + kCarryGiveUpMs;
}

void vtkWindowCube::applySeriesSliceLook(const vs::View &v)
{
    // Like a linked peer takes the slice's colours, whatever the peer's own
    // link state (the guard keeps it from sending them anywhere).
    const QScopedValueRollback<bool> guard(m_applyingLinkedUpdate, true);
    const auto mode = static_cast<LutScale::Mode>(v.sliceScaleMode);
    // No plane yet: a log stretch is accepted and its floor sampled when the
    // plane arrives (anchorSliceLogFloor).
    if (this->anchorSliceLogFloor(mode))
        m_sliceScaleMode = mode;
    m_sliceScaleGamma = v.sliceGamma;
    m_sliceInvert = v.sliceInvert;
    if (vs::carriesSliceRange(v)) {
        // The range the user fixed stays for every output, as it stays for every
        // channel: the plane that arrives leaves it alone.
        LutScale::setRange(this->lutSlice, m_sliceScaleMode, v.sliceRange[0], v.sliceRange[1]);
        this->setSliceRangeLocked(true);
    }
    this->applySliceLutByName(v.sliceColormap.isEmpty() ? m_activeSliceLutName : v.sliceColormap);
    this->updateDisplaySectionForActivePane();
}

void vtkWindowCube::applySeriesFields(const vs::View &v)
{
    m_fieldLayout = static_cast<visivo::fields::Layout>(v.fieldLayout);
    m_fieldSeam = v.hasFieldSeam ? std::optional<double>(v.fieldSeam) : std::nullopt;
    m_mainFieldShown = v.mainFieldShown;
    m_mainFieldOpacity = v.mainFieldOpacity;
    for (const vs::FieldLook &look : v.fields) {
        // The same variable of this output, by name.
        const QString path = vs::fieldReference(m_siblingFieldList, look.name);
        if (path.isEmpty())
            continue;
        this->addField(look.name, path);
        SimField *field = this->fieldNamed(look.name);
        if (!field)
            continue;
        field->shown = look.shown;
        field->opacity = look.opacity;
        if (!look.colourMap.isEmpty())
            field->colourMap = look.colourMap;
        field->scale = static_cast<LutScale::Mode>(look.scale);
        field->scaleChosen = true;
        field->lo = look.hasLo ? std::optional<double>(look.lo) : std::nullopt;
        field->hi = look.hasHi ? std::optional<double>(look.hi) : std::nullopt;
        field->threshold = look.hasThreshold ? std::optional<double>(look.threshold) : std::nullopt;
    }
    // No field of the carried view is in this output: the window's own variable is the
    // whole view again, with its own start.
    this->resetMainFieldLookWhenAlone();
    this->rebuildFieldsPanel();
}

void vtkWindowCube::applySeriesContours()
{
    if (!m_contourPanel || !m_contourLayer || !m_seriesCarry.contours)
        return;
    visivo::contours::Settings s = *m_seriesCarry.contours;
    if (!m_seriesCarry.contourBoundsTyped) {
        // Levels between the data's own bounds: this output's, found when its
        // preview arrives (refreshContourBoundsFromData); the rest of the
        // settings are the previous output's.
        const visivo::contours::Settings now = m_contourPanel->settings();
        s.lower = now.lower;
        s.upper = now.upper;
    } else {
        // Typed levels are the user's: the data-driven start must not move them.
        m_contourBoundsInitialised = true;
        m_contourBoundsTyped = true;
    }
    m_contourPanel->setSettings(s);
    this->applyContourPixelScale();
    m_contourPanel->setProblem(m_contourLayer->setSettings(s));
    if (m_seriesCarry.contoursShown && m_actContours) {
        // The slice's set with the settings just applied, then the tool on: its
        // toggled() syncs the targets and the Parameters block.
        this->startSliceContours();
        if (!m_actContours->isChecked())
            m_actContours->setChecked(true);
        else
            this->refreshContourTargets(true, QString());
    }
}

void vtkWindowCube::applyVolumeColourRange(double lo, double hi)
{
    if (!(hi > lo) || m_activeColorMapName.isEmpty())
        return;
    // As the LUT editor does when Min and Max are typed in it: the colours built
    // over them, the opacity ramp and the remote view following.
    const std::string name = m_activeColorMapName.toStdString();
    LutScale::build(this->lutVolume, name, m_volumeScaleMode, lo, hi, m_volumeScaleGamma);
    ColorMaps::SetColorTransferFunction(this->lutVolume, this->volumeColorTransferFunction);
    this->volumeColorTransferFunction->SetObjectName(name);
    m_volumeLutUserRange = true;
    m_volumeTypedRange = { lo, hi };
    m_volumeRangeIsDefault = false;   // applyDefaultVolumeRange says so after
    this->onVolumeScaleChanged(/*rebuildColours=*/false);
    // The bar and the open editors show this range, not the one before.
    this->refreshVolumeColorbar();
    this->rebindVolumeLutDialog();
}

void vtkWindowCube::applySeriesCamera3d(const vs::View &v, bool render)
{
    if (!v.hasCamera || m_effectiveRenderMode != RenderMode::Local)
        return;
    this->applyLinkedCamera(v.cameraDirection.data(), v.cameraUp.data(), v.cameraOffset.data(),
                            v.cameraDistance, v.cameraScale, v.cameraViewAngle, render);
}

void vtkWindowCube::applySeriesVolumeLook()
{
    const vs::View &v = m_seriesCarry.view;
    if (!v.valid)
        return;
    {
        // Colours, blend and camera as a linked peer takes them, sending nothing back.
        const QScopedValueRollback<bool> guard(m_applyingLinkedUpdate, true);
        const auto mode = static_cast<LutScale::Mode>(v.volumeScaleMode);
        const bool scaleDiffers = m_volumeScaleMode != mode
                || std::abs(m_volumeScaleGamma - v.volumeGamma) > 1e-9;
        m_volumeScaleMode = mode;
        m_volumeScaleGamma = v.volumeGamma;
        // Over this output's own range (its default, else its data's): the step's
        // typed range, if it has one, follows.
        if (!v.volumeColormap.isEmpty())
            this->applyColorMapByName(v.volumeColormap);
        if (scaleDiffers)
            this->onVolumeScaleChanged(/*rebuildColours=*/false);
        // A range typed in the LUT editor is the user's: it stays. A Log
        // stretch needs a positive floor.
        if (vs::carriesVolumeRange(v) && (mode != LutScale::Mode::Log || v.volumeRange[0] > 0.0))
            this->applyVolumeColourRange(v.volumeRange[0], v.volumeRange[1]);
        this->applyLinkedBlendMode(v.blendMode);
        if (vs::carriesThreshold(v)) {
            this->applyThreshold(static_cast<float>(v.threshold));
            // Set by the user (slider, typed), a surface level or a fixed range: their
            // choice, which a mask's start (blend switch, new preview) must not replace.
            // The default rule's start is not carried: this output finds its own.
            this->m_userSetThreshold = true;
            m_carriedThreshold = v.threshold;
        } else {
            m_carriedThreshold.reset();
        }
        this->applySeriesCamera3d(v);
    }
    this->applySeriesSwitches(v.switches);
    // Isosurfaces: the levels when it had them, else one at the threshold.
    if (!m_seriesCarry.isoLevels.isEmpty())
        this->setIsoLevels(m_seriesCarry.isoLevels);
    else if (v.isosurface)
        this->applyLinkedRenderMode(true);
    if (ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
}

void vtkWindowCube::advanceSeriesCarry(SeriesStage stage, int planeIndex)
{
    if (stage == SeriesStage::Plane)
        m_seriesPlaneDrawn = true;
    const auto reveal = qScopeGuard([this]() { this->checkSeriesReveal(); });
    if (!m_seriesCarryPending)
        return;
    const vs::View &v = m_seriesCarry.view;
    if (stage == SeriesStage::Plane && planeIndex == v.sliceIndex
        && static_cast<int>(m_sliceAxis) == v.sliceAxis) {
        if (m_seriesCameraPending) {
            m_seriesCameraPending = false;
            // After the plane's own fit, in its pane's frame.
            const double centre[2] = { v.sliceCenter[0], v.sliceCenter[1] };
            this->applySliceCameraNormalized(centre, v.sliceWorldHeight, /*render=*/false);
        }
        // This output is on screen: read the next one ahead.
        this->startSeriesAhead();
    } else if (stage == SeriesStage::Preview && m_seriesVolumePending) {
        m_seriesVolumePending = false;
        this->applySeriesVolumeLook();
    }
    if (!m_seriesCameraPending && !m_seriesVolumePending)
        m_seriesCarryPending = false;
}

void vtkWindowCube::captureSeriesSwitches(vs::Switches &sw) const
{
    sw.rendering3d = m_show3dRendering;
    sw.cuttingPlane = !this->actionShowCuttingPlane || this->actionShowCuttingPlane->isChecked();
    if (m_cuttingPlaneOpacitySlider)
        sw.cuttingPlanePercent = m_cuttingPlaneOpacitySlider->value();
    sw.axes3d = this->actionShow3dWcsAxes && this->actionShow3dWcsAxes->isChecked();
    sw.skyGrid = this->showWcsAxes;
    sw.colourBars = !m_actColourBars || m_actColourBars->isChecked();
    sw.cinematic = m_cinematicLighting;
    sw.defaultMask = m_defaultMaskWanted;
    sw.raytraced = this->raytracedShown();
    sw.raytrace = m_rtPanel ? m_rtPanel->state() : m_rtPendingState;
}

void vtkWindowCube::applySeriesSwitches(const vs::Switches &sw)
{
    // Each only when it differs: a switch already as the user left it is not
    // toggled again (its slots redraw and tell the backend).
    if (m_show3dRendering != sw.rendering3d) {
        m_show3dRendering = sw.rendering3d;
        if (m_layerRowVolume) {
            if (auto *box = m_layerRowVolume->findChild<QCheckBox *>()) {
                const QSignalBlocker block(box);
                box->setChecked(sw.rendering3d);
            }
        }
        this->apply3dRenderingVisibility();
    }
    const auto setAction = [](const QPointer<QAction> &action, bool on) {
        if (action && action->isChecked() != on)
            action->setChecked(on);
    };
    setAction(this->actionShowCuttingPlane, sw.cuttingPlane);
    if (m_cuttingPlaneOpacitySlider && m_cuttingPlaneOpacitySlider->value() != sw.cuttingPlanePercent)
        m_cuttingPlaneOpacitySlider->setValue(sw.cuttingPlanePercent);
    setAction(this->actionShow3dWcsAxes, sw.axes3d);
    setAction(this->actionShowWcsAxes, sw.skyGrid);
    setAction(m_actColourBars, sw.colourBars);
    if (m_cinematicCheck && m_cinematicCheck->isChecked() != sw.cinematic)
        m_cinematicCheck->setChecked(sw.cinematic);
    // The ray-traced light last: it draws what the rest of the view says, and its
    // panel starts from the settings the output before had.
    if (sw.raytraced && m_rtCheck && !m_rtCheck->isChecked()) {
        m_rtPendingState = sw.raytrace;
        m_rtCheck->setChecked(true);
    }
}

// ── The replacement takes the old window's place ─────────────────────────────

void vtkWindowCube::takeSeriesPlace(vtkWindowCube *old)
{
    if (!old)
        return;
    // A movie that is being closed shows no window: this one stays unshown until it is closed
    // with the others (a window made by a step that was already on its way).
    if (this->seriesMovieClosing())
        return;
    m_seriesReplaced = old;
    m_seriesReplacedLook = visivo::windowswap::lookOf(old);
    m_seriesRevealPending = true;
    m_seriesRevealScheduled = false;
    m_seriesRevealWait.start();
    visivo::windowswap::stage(this, old, m_seriesReplacedLook);
    // Whatever happens to its plane, it is shown at last.
    QTimer::singleShot(kRevealGiveUpMs, this, [this]() { this->revealSeriesWindow(); });
    // The window it replaces is closed by the user before this one is shown: the user asked for
    // no window, so this one goes too (it would appear in the place of the one just closed and
    // need a second close; a movie the old window handed over is cancelled by this close). A
    // later close of the old window is the reveal's own: it has cleared the pending flag.
    QObject::connect(old, &QObject::destroyed, this, [this]() {
        if (!m_seriesRevealPending)
            return;
        m_seriesRevealPending = false;
        m_seriesReplaced.clear();
        // Not inside the destruction of the other window.
        QTimer::singleShot(0, this, [this]() { this->close(); });
    });
    this->checkSeriesReveal();
}

void vtkWindowCube::checkSeriesReveal()
{
    if (!m_seriesRevealPending || m_seriesRevealScheduled)
        return;
    if (!vs::readyToShow(m_seriesViewKept, m_seriesCarryPending, m_seriesPlaneDrawn,
                         m_seriesRevealWait.elapsed(), kRevealGiveUpMs))
        return;
    // A moment to paint it, while it cannot be seen.
    m_seriesRevealScheduled = true;
    QTimer::singleShot(kPaintSettleMs, this, [this]() { this->revealSeriesWindow(); });
}

void vtkWindowCube::revealSeriesWindow()
{
    if (!m_seriesRevealPending)
        return;
    m_seriesRevealPending = false;
    if (this->seriesMovieClosing())
        return;   // closed with the rest of its movie, never shown
    // The user closed the window this one replaces and it is only waiting to finish its work
    // (a close of a busy window hides it and goes on when it is idle): this one is not shown.
    const auto *oldCube = qobject_cast<vtkWindowCube *>(m_seriesReplaced.data());
    if (oldCube && oldCube->m_closeWhenIdle) {
        m_seriesReplaced.clear();
        QTimer::singleShot(0, this, [this]() { this->close(); });
        return;
    }
    if (auto *yielding = qobject_cast<vtkWindowCube *>(m_seriesReplaced.data()))
        yielding->m_seriesYielding = true;
    // The sidebar where the user has it in the window being replaced (#1141), read at the
    // swap, so that what they scrolled while this one was made is kept.
    int sidebar = 0;
    if (oldCube && oldCube->m_workspaceChrome)
        if (const QScrollArea *column = oldCube->m_workspaceChrome->sessionColumn())
            sidebar = column->verticalScrollBar()->value();
    visivo::windowswap::reveal(this, m_seriesReplaced, m_seriesReplacedLook);
    m_seriesReplaced.clear();
    if (m_workspaceChrome)
        visivo::dock::restoreColumnScroll(m_workspaceChrome->sessionColumn(), sidebar);
    // Recording: the old window's close hands the key to the application's main window (the
    // Data Hub) and raises it over the cube. This one is put in front at once, in the same
    // turn, and again after the system's own hand-over, while the application is the one the
    // user is in.
    if (m_seriesMovie)
        this->keepInFront();
    // The keyboard where the user had it (their window was the active one).
    QWidget *target = nullptr;
    switch (m_seriesFocusKind) {
    case 1: target = m_seriesSlider; break;
    case 2: target = m_seriesPrevious; break;
    case 3: target = m_seriesPlay; break;
    case 4: target = m_seriesNext; break;
    default: break;
    }
    if (target && target->isEnabled())
        target->setFocus(Qt::OtherFocusReason);
}
