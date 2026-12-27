#include "vtkWindowCube.h"
#include "VolumeColorbar.h"

#include <QScopedValueRollback>

#include "BackendClient.h"
#include "ui_vtkWindowCube.h"
#include "CubeViewportGeometry.h"

#include "qcustomplot.h"
#include "ColorMaps.h"
#include "ChannelOverlay.h"
#include "CubeUiAssembler.h"
#include "CubeVRController.h"
#include "DiagnosticsWindow.h"
#include "theme/SegmentedToggle.h"
#include "CatalogueOverlayUtils.h"
#include "CatalogueTableModel.h"
#include "LUTCustomizerDialog.h"
#include "MomentMapController.h"
#include "NoiseController.h"
#include "app/ThumbnailCache.h"
#include "theme/VisivoTheme.h"
#include "ToolResultDialog.h"
#include "ProfileWidget.h"
#include "PvController.h"
#include "PvDiagramWidget.h"
#include "RemoteCameraPreset.h"
#include "RemoteLevels.h"
#include "RegionPlaneDrawing.h"
#include "RaytraceViewport.h"
#include "RemoteRenderWidget.h"
#include "RenderSessionCalls.h"
#include "RemoteSessionRecovery.h"
#include "SidebarPanel.h"
#include "Settings.h"
#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"
#include "app/ThemeManager.h"
#include "vtkInteractorStyleProfile.h"
#include "vtkLegendScaleActorWCS.h"
#include "wcs.h"

#include <QVTKInteractor.h>
#include <vtkActor.h>
#include <vtkAxisActor2D.h>
#include <vtkAxesActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkColorTransferFunction.h>
#include <vtkContourTriangulator.h>
#include <vtkCoordinate.h>
#include <vtkFloatArray.h>
#include <vtkFlyingEdges2D.h>
#include <vtkFlyingEdges3D.h>
#include <vtkGPUVolumeRayCastMapper.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageMapToColors.h>
#include <vtkImageProperty.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkInteractorStyleImage.h>
#include <vtkInteractorStyleUser.h>
#include <vtkCubeSource.h>
#include <vtkLineSource.h>
#include <vtkLookupTable.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkCallbackCommand.h>
#include <vtkCommand.h>
#include <vtkCubeAxesActor.h>
#include <vtkOutlineFilter.h>
#include <vtkPropPicker.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkPlaneSource.h>
#include <vtkPiecewiseFunction.h>
#include <vtkTexture.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRegularPolygonSource.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkRenderWindow.h>
#include <vtkScalarBarActor.h>
#include <vtkTextActor.h>
#include <vtkTransform.h>
#include <vtkTransformPolyDataFilter.h>
#include <vtkDataArray.h>
#include <vtkIdTypeArray.h>
#include <vtkPointData.h>
#include <vtkTextProperty.h>
#include <vtkTrivialProducer.h>
#include <vtkVolume.h>
#include <vtkVolumeProperty.h>

#include <QFileInfo>
#include <QActionGroup>
#include <QAction>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QLineEdit>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolBar>
#include <QToolButton>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleValidator>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include "ChannelMapsSettings.h"
#include "ChannelMapsWindow.h"

#include <QFileDialog>
#include <QStandardPaths>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLocale>
#include <QList>
#include <QMetaObject>
#include <QMenu>
#include <QMessageBox>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QTimer>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QGroupBox>
#include <QSlider>
#include <QSpinBox>
#include <QTableView>
#include <QThread>
#include <QtConcurrentRun>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>

using namespace Qt::StringLiterals;
using namespace CubeGeom;

// ── Server-side (remote) rendering session control ───────────────────────────
// Extracted verbatim from vtkWindowCube.cpp. Manages the SSR session lifecycle,
// transport wiring, connection/FPS state callbacks and render-mode badges.

void vtkWindowCube::requestRemoteRenderSession()
{
    if (!this->m_renderNam) {
        this->m_renderNam = new QNetworkAccessManager(this);
    }
    if (this->remoteBackendUrl.isEmpty() || this->remoteDatasetId.isEmpty()) {
        qWarning() << "[remote-render] cannot create session: backendUrl or datasetId empty";
        this->applyRenderMode(RenderMode::Local, false);
        return;
    }

    // Probe /v1/render/diagnostics::transports first so we know which
    // transport to set on the widget before connectToSession fires.
    // Result is cached on m_remoteBackendSupportsWebRTC and reused on
    // subsequent Local↔Remote flips within the same backend session.
    // Once per switch: not again on each request of a wait in the queue or
    // for a pyramid build.
    if (!this->m_remoteQueuePlace.waiting() && !this->m_remotePreparing) {
        QUrl diagUrl(this->remoteBackendUrl);
        diagUrl.setPath(u"/v1/render/diagnostics"_s);
        QNetworkRequest diagReq(diagUrl);
        BackendClient::applySessionHeaders(diagReq, this->remoteBackendUrl,
                                           this->remoteBackendToken, this->remoteSessionId);
        QNetworkReply *diagReply = this->m_renderNam->get(diagReq);
        QObject::connect(diagReply, &QNetworkReply::finished, this,
                         [this, diagReply]() {
            diagReply->deleteLater();
            if (diagReply->error() != QNetworkReply::NoError) {
                qDebug().noquote() << "[remote-render] diagnostics probe failed; "
                                       "assuming JPEG-WS only";
                this->m_remoteBackendSupportsWebRTC = false;
                return;
            }
            const QJsonDocument doc = QJsonDocument::fromJson(diagReply->readAll());
            const QJsonArray transports = doc.object().value(u"transports"_s).toArray();
            bool haveWebRtc = false;
            for (const auto &t : transports) {
                // "h264-webrtc" names the stream; "h265-webrtc" is the name an
                // older backend gives the same H.264 stream.
                if (t.toString() == QLatin1String("h264-webrtc")
                    || t.toString() == QLatin1String("h265-webrtc")) {
                    haveWebRtc = true;
                    break;
                }
            }
            this->m_remoteBackendSupportsWebRTC = haveWebRtc;
            QStringList tlist;
            for (const auto &t : transports) tlist << t.toString();
            qDebug().noquote() << QStringLiteral(
                    "[remote-render] backend transports: [%1] (WebRTC=%2)")
                    .arg(tlist.join(u", "_s))
                    .arg(haveWebRtc ? u"yes"_s : u"no"_s);
        });
    }

    // Always willing to wait (issue #4): with every slot busy the backend gives
    // a place in its queue (202) instead of refusing, and the place goes back
    // with each request until a slot is free.
    const QByteArray payload =
            QJsonDocument(this->m_remoteQueuePlace.requestBody(this->remoteDatasetId))
                    .toJson(QJsonDocument::Compact);
    // Through the application's manager, not this window's: a window closed
    // while the request is in flight must not abort it unanswered, or the
    // session (or place) the backend makes for it would be nobody's.
    QNetworkReply *reply = visivo::postCreateRenderSession(
            this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId, payload);
    const quint64 generation = this->m_remoteSwitchGeneration;
    const QPointer<vtkWindowCube> self(this);
    const QString backendUrl = this->remoteBackendUrl, token = this->remoteBackendToken,
                  sessionId = this->remoteSessionId;
    QObject::connect(reply, &QNetworkReply::finished, reply, [=]() {
        reply->deleteLater();
        const QJsonObject doc = QJsonDocument::fromJson(reply->readAll()).object();
        const visivo::RenderSessionAnswer answer = visivo::parseRenderSessionAnswer(
                reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                reply->error() != QNetworkReply::NoError, doc);
        if (!self || generation != self->m_remoteSwitchGeneration) {
            // The window closed, the user went back to Local, or the watchdog
            // gave up, while this was in flight. Answering now would reconnect
            // and flip to Remote behind their back; and what the backend made
            // for it, a session or a place in the queue, is nobody's.
            qDebug().noquote() << "[remote-render] discarding a stale create_session reply";
            const visivo::RenderQueuePlace::Decision d =
                    visivo::RenderQueuePlace().decide(false, answer);
            visivo::deleteRenderSession(backendUrl, token, sessionId, d.sessionToDelete);
            visivo::cancelRenderQueuePlace(backendUrl, token, sessionId, d.placeToCancel);
            return;
        }
        self->m_renderBackendProbed = true;
        using Step = visivo::RenderQueuePlace::Step;
        const visivo::RenderQueuePlace::Decision d = self->m_remoteQueuePlace.decide(true, answer);
        visivo::cancelRenderQueuePlace(backendUrl, token, sessionId, d.placeToCancel);
        if (d.step == Step::AskLater) {
            // Every slot busy: wait for one with the preview on screen. The
            // watchdog counts from this answer: the backend has its own limit
            // on the wait (a 503), and a backend that stops answering is still
            // given up on.
            self->m_remotePreparing = false;
            self->m_remoteSwitchElapsed.restart();
            self->m_remoteQueueStatus = visivo::queueStatusText(answer);
            self->m_remoteQueueAnswer = answer;
            self->showRemoteQueueState(true);
            self->showRenderHint(self->m_remoteQueueStatus, RenderHintChip::OfferLocal);
            // Leaving is leaving the queue: keep rendering on this machine.
            if (self->m_renderHint)
                self->m_renderHint->setLocalText(u"Give up place"_s);
            qDebug().noquote() << "[remote-render] queued:" << answer.message;
            QTimer::singleShot(visivo::queuePollDelayMs(answer), self, [self, generation]() {
                if (self && generation == self->m_remoteSwitchGeneration
                    && self->m_remoteSwitchInProgress)
                    self->requestRemoteRenderSession();
            });
            return;
        }
        if (d.step == Step::AskNow) {
            // The place was dropped (a poll came too late): to the back of the queue.
            qDebug().noquote() << "[remote-render] queue place gone, asking again";
            self->m_remoteQueueStatus.clear();
            self->requestRemoteRenderSession();
            return;
        }
        self->m_remoteQueueStatus.clear();
        if (d.step == Step::Preparing) {
            // 202: the backend is building the cube's brick pyramid (issue #80).
            // Keep the preview, show the progress, ask again in a moment.
            const double progress = answer.progress;
            // The watchdog counts from the last progress, not the last answer:
            // a build that stops advancing is still given up on.
            if (!self->m_remotePreparing || progress > self->m_remotePreparingProgress)
                self->m_remoteSwitchElapsed.restart();
            self->m_remotePreparing = true;
            self->m_remotePreparingProgress = progress;
            QTimer::singleShot(2000, self, [self, generation]() {
                if (self && generation == self->m_remoteSwitchGeneration
                    && self->m_remoteSwitchInProgress)
                    self->requestRemoteRenderSession();
            });
            return;
        }
        self->m_remotePreparing = false;
        if (d.step != Step::Connect && self->m_remoteReplacement.failed()) {
            // A replacement that could not be made: the backend unreachable
            // (no HTTP status), or its new render process ended too (503).
            qWarning().noquote() << "[remote-render] the replacement session was not made:"
                                 << reply->errorString() << "(HTTP" << answer.httpStatus << ")";
            self->failRemoteReplacement(
                    visivo::replacementFailure(answer.httpStatus, answer.message));
            return;
        }
        if (d.step != Step::Connect) {
            // The pyramid build failed: the backend can render, this cube could
            // not be prepared. Say why, and keep Remote available.
            if (answer.message.startsWith(u"Preparing the cube"_s)) {
                self->abortRemoteSwitch(answer.message + u" Staying local."_s);
                return;
            }
            // Every slot busy and no place: the queue is full, or the wait
            // passed the backend's limit. The backend can render: keep Remote
            // available and say why.
            if (answer.kind == visivo::RenderSessionAnswerKind::Refused && answer.capacity) {
                self->abortRemoteSwitch(answer.message
                                        + u" Staying local; retry Remote later."_s);
                return;
            }
            if (answer.kind == visivo::RenderSessionAnswerKind::Failed
                && answer.httpStatus >= 200 && answer.httpStatus < 300) {
                qWarning() << "[remote-render] create_session returned no session_id";
                self->abortRemoteSwitch(
                        u"The backend accepted the request but returned no render session - "
                        u"staying local."_s);
                return;
            }
            qWarning().noquote()
                    << "[remote-render] create_session failed:" << reply->errorString()
                    << "(HTTP" << answer.httpStatus << ")";
            if (answer.httpStatus == 0) {
                // No answer at all: the backend is down or out of reach, which
                // says nothing about whether it can render.
                self->abortRemoteSwitch(
                        u"Could not reach the backend - staying local. Retry Remote when "
                        u"it is back."_s);
                return;
            }
            self->m_renderBackendSupportsSsr = false;
            // Stay on Local (current page) and tell the user why.
            if (self->statusBar()) {
                self->statusBar()->showMessage(
                        u"Remote rendering unavailable on this backend, staying local"_s,
                        5000);
            }
            self->abortRemoteSwitch(
                    u"Remote rendering unavailable on this backend (HTTP %1), staying local."_s
                            .arg(answer.httpStatus));
            return;
        }
        self->finishRemoteSessionCreated(answer.sessionId, doc);
    });
}

void vtkWindowCube::finishRemoteSessionCreated(const QString &sid, const QJsonObject &doc)
{
    this->showRemoteQueueState(false);   // admitted, if it waited
    this->m_renderSessionId = sid;
    this->m_renderBackendSupportsSsr = true;
    qDebug().noquote() << "[remote-render] session created:" << sid;
    // The session draws with the backend's threshold (issue #82): show it.
    this->adoptRemoteLevels(doc);
    if (visivo::parseRemoteLevels(doc).pending)
        this->pollRemoteLevels(sid);

    if (this->m_remoteRenderWidget) {
        this->connectRemoteRenderWidgetWithTransport(sid);
    }
    if (this->m_renderStack) {
        this->m_renderStack->setCurrentIndex(1);
    }
    this->setEffectiveRenderMode(RenderMode::Remote);
    this->applyMomentToolGate();   // Isosurface Levels follows the render mode (#685)
    this->updateRenderModeBadges();
}

void vtkWindowCube::abortRemoteSwitch(const QString &reason)
{
    // Undo the "Connecting…" state as a unit. The create_session failure paths
    // each returned early without clearing the guard, stopping the ticker or
    // re-arming the buttons, so a backend that answered with an error (or no
    // session_id) left the banner frozen on "Connecting…" with both actions
    // disabled — the user could neither retry nor load locally.
    this->m_remoteSwitchInProgress = false;
    this->m_remotePreparing = false;
    this->m_remoteReconnectingKept = false;
    this->m_remoteReplacement.ended();
    this->cancelRemoteReconnect();       // the view is Local now
    ++this->m_remoteSwitchGeneration;   // a reply landing later is stale
    this->cancelRemoteQueuePlace();      // a place nobody waits in any more
    // …and stop the transport itself. The generation check only guards the HTTP
    // completion: a negotiation already under way could still reach Live, hide
    // this very banner and stream on behind the Local page. Its own
    // Disconnected is ours, so it must not overwrite the reason below.
    if (this->m_remoteRenderWidget) {
        const QScopedValueRollback<bool> quiet(this->m_ignoreSyntheticDisconnect, true);
        this->m_remoteRenderWidget->disconnectFromSession();
    }
    if (this->m_remoteSwitchProgressTimer)
        this->m_remoteSwitchProgressTimer->stop();
    // Back to the Local page: the badge alone said "Local" while the stack could
    // still be showing the (frameless) remote page.
    this->showLocalRenderPage();
    // …and the channel slider with it. It is reparented onto whichever render
    // widget is visible, so a negotiation that reconnected a retained session
    // moved it onto the remote widget; aborting without moving it back left the
    // slider stranded on the hidden page and the user without the cutting-plane
    // channel control. Same steps as applyRenderMode's Local branch.
    if (this->m_volumeColorbar)
        this->refreshVolumeColorbar();   // Linear: the preview's range again
    if (this->channelOverlay && ui->vtkCube && !this->m_renderHost
        && this->channelOverlay->parentWidget() != ui->vtkCube) {
        if (QWidget *current = this->channelOverlay->parentWidget())
            current->removeEventFilter(this->channelOverlay);
        this->channelOverlay->setParent(ui->vtkCube);
        ui->vtkCube->installEventFilter(this->channelOverlay);
        this->channelOverlay->show();
        // A synthetic resize is what makes the overlay re-position over its new
        // parent (repositionOverParent() is private).
        QResizeEvent ev(ui->vtkCube->size(), ui->vtkCube->size());
        QApplication::sendEvent(ui->vtkCube, &ev);
    }
    // The reason, with the way to try again (and to the full grid, as before).
    this->showRenderHint(reason, RenderHintChip::OfferRemote | RenderHintChip::OfferLoadFull);
    this->setEffectiveRenderMode(RenderMode::Local);
    // Drawn as on a switch to Local (#1044). The frame only: re-applying the
    // threshold would ask the unreachable backend for the surface again, and drop
    // the one on screen when that fails.
    ui->vtkCube->renderWindow()->Render();
    this->applyMomentToolGate();   // Isosurface Levels follows the render mode (#685)
    // The toggle says what is shown: an explicit Remote that could not start
    // is Local now (Auto stays Auto, which chose Local).
    if (this->m_renderMode == RenderMode::Remote)
        this->showRenderModeChoice(RenderMode::Local);
    this->updateRenderModeBadges();
    this->applyDeferredPreviewWhenLocal();
    this->m_carryCameraToRemote = false;
    if (std::exchange(this->m_remoteViewIsUsers, false))
        this->takeRemoteCameraToLocal();
    this->restoreRaytraced();
}

void vtkWindowCube::showRenderModeChoice(RenderMode mode)
{
    this->m_renderMode = mode;
    // Checked, not triggered: triggered() is what applies a mode.
    if (this->m_actionRenderAuto)   this->m_actionRenderAuto->setChecked(mode == RenderMode::Auto);
    if (this->m_actionRenderLocal)  this->m_actionRenderLocal->setChecked(mode == RenderMode::Local);
    if (this->m_actionRenderRemote) this->m_actionRenderRemote->setChecked(mode == RenderMode::Remote);
}

void vtkWindowCube::failRemoteReplacement(const QString &why)
{
    this->m_remoteReplacement.ended();
    this->m_remoteSwitchInProgress = false;
    this->m_remotePreparing = false;
    ++this->m_remoteSwitchGeneration;   // a reply landing later is stale
    this->cancelRemoteQueuePlace();
    if (this->m_remoteSwitchProgressTimer)
        this->m_remoteSwitchProgressTimer->stop();
    // A replacement that waited in the backend's queue: the page no longer
    // waits for a slot ("Waiting for a server-side rendering slot…").
    this->m_remoteQueueStatus.clear();
    this->showRemoteQueueState(false);
    if (this->m_remoteRenderWidget)
        this->m_remoteRenderWidget->showStatus(u"No stream"_s);
    // Shown as it is: the remote page, in Remote, waiting for the next
    // attempt, or for Reconnect or ✕.
    if (this->m_renderStack)
        this->m_renderStack->setCurrentIndex(1);
    this->setEffectiveRenderMode(RenderMode::Remote);
    this->applyMomentToolGate();   // Isosurface Levels follows the render mode (#685)
    if (this->m_renderMode == RenderMode::Local)
        this->showRenderModeChoice(RenderMode::Remote);
    this->updateRenderModeBadges();
    // A backend out of reach (a tunnel being reopened, a backend restarting)
    // is asked again a few times before the view gives up.
    this->m_remoteReconnectWhy = why;
    const visivo::ReconnectStep step = this->m_remoteReconnect.onAttemptFailed();
    if (step == visivo::ReconnectStep::Ignore)
        this->offerRemoteRetry(why);
    else
        this->runRemoteReconnectStep(step);
}

void vtkWindowCube::connectRemoteRenderWidgetWithTransport(const QString &sessionId)
{
    // The reset inside connectToSession() emits Disconnected; ignore only that.
    const QScopedValueRollback<bool> guard(this->m_ignoreSyntheticDisconnect, true);
    // Pick the best transport based on backend capability. The
    // policy ("H.265 always when available") was set during the Phase
    // 3 architecture sign-off — see project_h265_backend_e2e.md. If
    // the build wasn't compiled with VISIVO_HAS_WEBRTC, the widget's
    // ``setTransport`` is a no-op so we just fall through to JPEG.
#ifdef VISIVO_HAS_WEBRTC
    if (this->m_remoteBackendSupportsWebRTC) {
        this->m_remoteRenderWidget->setTransport(
                RemoteRenderWidget::Transport::H265WebRTC);
        qDebug().noquote()
                << "[remote-render] transport: H.264 WebRTC (h265-webrtc capable)";
    } else
#endif
    {
        this->m_remoteRenderWidget->setTransport(
                RemoteRenderWidget::Transport::JpegWS);
        qDebug().noquote()
                << "[remote-render] transport: JPEG WebSocket (legacy / fallback)";
    }
    this->m_remoteRenderWidget->connectToSession(
            this->remoteBackendUrl, sessionId, this->remoteBackendToken);
}

void vtkWindowCube::releaseRemoteRenderSession()
{
    // Release cancels any switch still negotiating too: a create_session reply
    // that lands afterwards would reconnect a session this call is tearing down
    // — and if the close it came from is then declined (a compute still busy),
    // the surviving window ends up streaming a session it had released.
    this->m_remoteSwitchInProgress = false;
    this->m_remoteReconnectingKept = false;
    this->m_remoteReplacement.ended();
    this->cancelRemoteReconnect();   // no attempt after the session is let go
    ++this->m_remoteSwitchGeneration;
    // A view still waiting in the backend's queue gives its place up.
    this->cancelRemoteQueuePlace();
    if (this->m_remoteSwitchProgressTimer)
        this->m_remoteSwitchProgressTimer->stop();
    if (this->m_remoteRenderWidget) {
        this->m_remoteRenderWidget->disconnectFromSession();
    }
    if (this->m_renderSessionId.isEmpty()) {
        return;
    }
    // Through the application's manager: this runs as the window closes, and
    // the window's own manager would abort the DELETE with it.
    visivo::deleteRenderSession(this->remoteBackendUrl, this->remoteBackendToken,
                                this->remoteSessionId, this->m_renderSessionId);
    this->m_renderSessionId.clear();
}

void vtkWindowCube::showRemoteQueueState(bool queued)
{
    if (!queued) {
        if (!this->m_remoteQueueUiShown)
            return;
        this->m_remoteQueueUiShown = false;
        this->refreshVolumeColorbar();   // the view is drawn again (or local): its bar follows
        this->updateDataStatePanel();
        return;
    }
    // The page the session will be shown on, saying that it waits: the
    // "Disconnected" of an idle widget (or the local page's loading text) said
    // otherwise while the banner said "Queued".
    this->m_remoteQueueUiShown = true;
    if (this->m_renderStack)
        this->m_renderStack->setCurrentIndex(1);
    // No colour bar over a view that is not drawn yet (a kept session's was
    // still there); Live attaches it again, with the new session's range. The one
    // decision (refreshVolumeColorbar) reads the flag set above.
    this->refreshVolumeColorbar();
    if (this->m_remoteRenderWidget) {
        const visivo::RenderSessionAnswer &a = this->m_remoteQueueAnswer;
        this->m_remoteRenderWidget->showStatus(
                a.position > 0 ? u"Waiting for a server-side rendering slot (%1 of %2)…"_s
                                         .arg(a.position)
                                         .arg(std::max(a.position, a.queueLength))
                               : u"A server-side rendering slot is free: starting…"_s);
    }
    this->updateRenderModeBadges();   // and the data-state panel with it
}

void vtkWindowCube::cancelRemoteQueuePlace()
{
    this->m_remoteQueueStatus.clear();
    this->showRemoteQueueState(false);
    visivo::cancelRenderQueuePlace(this->remoteBackendUrl, this->remoteBackendToken,
                                   this->remoteSessionId, this->m_remoteQueuePlace.take());
}

void vtkWindowCube::checkKeptRenderSession(const QString &sid)
{
    // The backend closes a session nobody is connected to when requests wait
    // for a slot (the disconnect grace) or after the idle timeout; a WebSocket
    // to it is then refused ("unknown session_id", which reaches Qt as a failed
    // handshake, not as a close code). /levels answers 404 for exactly that.
    if (!this->m_renderNam)
        this->m_renderNam = new QNetworkAccessManager(this);
    QUrl url(this->remoteBackendUrl);
    url.setPath(u"/v1/render/%1/levels"_s.arg(sid));
    QNetworkRequest req(url);
    BackendClient::applySessionHeaders(req, this->remoteBackendUrl,
                                       this->remoteBackendToken, this->remoteSessionId);
    QNetworkReply *reply = this->m_renderNam->get(req);
    const quint64 generation = this->m_remoteSwitchGeneration;
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, generation, sid]() {
        reply->deleteLater();
        if (generation != this->m_remoteSwitchGeneration || !this->m_remoteSwitchInProgress
            || sid != this->m_renderSessionId)
            return;   // the switch was cancelled or replaced meanwhile
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code == 404) {
            qDebug().noquote() << "[remote-render] kept session" << sid
                               << "is gone on the backend; creating a new one";
            this->m_renderSessionId.clear();
            // The new session is turned to the view the old one had.
            this->m_remoteCameraRestore = !this->m_remoteCamera.isEmpty();
            // Nothing draws remotely until the new session is live: the
            // badges say Local (or "queued for remote") meanwhile.
            this->setEffectiveRenderMode(RenderMode::Local);
            this->applyMomentToolGate();   // Isosurface Levels follows the render mode (#685)
            this->updateRenderModeBadges();
            // The remote page stays; its banner follows the new request (a
            // place in the queue, if every slot is busy now).
            this->requestRemoteRenderSession();
            return;
        }
        // The session is there (or the backend did not answer): a transport
        // failure, as any other. The session is kept for a retry.
        this->abortRemoteSwitch(
                u"Remote rendering could not reconnect to the backend's view - "
                u"click Switch to Remote to retry."_s);
    });
}

void vtkWindowCube::handleRemoteDrop(const visivo::RemoteDrop &drop)
{
    qDebug().noquote() << "[remote-render] stream of session" << this->m_renderSessionId
                       << "dropped after" << drop.liveMs << "ms live, reason:"
                       << (drop.closeReason.isEmpty() ? u"(none)"_s : drop.closeReason);
    this->m_remoteReconnectWhy = visivo::sessionEnded(drop)
            ? u"the backend's view ended"_s
            : u"the connection to the backend was lost"_s;
    this->runRemoteReconnectStep(this->m_remoteReconnect.onDrop(drop));
}

void vtkWindowCube::runRemoteReconnectStep(visivo::ReconnectStep step)
{
    using Step = visivo::ReconnectStep;
    if (this->m_remoteReconnectTimer)
        this->m_remoteReconnectTimer->stop();
    if (!this->m_remoteReconnectTimer) {
        this->m_remoteReconnectTimer = new QTimer(this);
        this->m_remoteReconnectTimer->setSingleShot(true);
        QObject::connect(this->m_remoteReconnectTimer, &QTimer::timeout, this,
                         &vtkWindowCube::onRemoteReconnectTimer);
    }
    switch (step) {
    case Step::Ignore:
        return;
    case Step::CheckSession:
        this->showRemoteReconnecting(0);
        if (this->m_renderSessionId.isEmpty()) {
            // A new session that could not be made: there is none to ask about.
            this->runRemoteReconnectStep(this->m_remoteReconnect.onCheck(404));
            return;
        }
        this->checkRemoteSessionForReconnect();
        return;
    case Step::SameSession:
        qDebug().noquote() << "[remote-render] session" << this->m_renderSessionId
                           << "is still there; connecting its stream again";
        this->showRemoteReconnecting(0);
        if (this->m_remoteRenderWidget)
            this->connectRemoteRenderWidgetWithTransport(this->m_renderSessionId);
        // After the call: its own teardown says Disconnected first, which is
        // not this attempt failing.
        this->m_remoteReconnectingSame = true;
        // A negotiation may hang without ever saying so.
        this->m_remoteReconnectTimer->start(visivo::kReconnectAttemptTimeoutMs);
        return;
    case Step::NewSession:
        qDebug().noquote() << "[remote-render] session" << this->m_renderSessionId
                           << "is gone on the backend; asking for a new one";
        // The new session is turned to the view the user had.
        this->m_remoteCameraRestore = !this->m_remoteCamera.isEmpty();
        this->replaceRemoteRenderSession();
        return;
    case Step::Wait:
        this->showRemoteReconnecting(this->m_remoteReconnect.delayMs());
        this->m_remoteReconnectTimer->start(this->m_remoteReconnect.delayMs());
        return;
    case Step::GiveUp:
        qDebug().noquote() << "[remote-render] reconnection given up:" << this->m_remoteReconnectWhy;
        this->m_remoteReconnectingSame = false;
        this->offerRemoteRetry(this->m_remoteReconnectWhy);
        return;
    }
}

void vtkWindowCube::onRemoteReconnectTimer()
{
    if (this->m_remoteReconnectingSame) {
        // The same session's stream did not come back in time.
        this->m_remoteReconnectingSame = false;
        if (this->m_remoteRenderWidget) {
            const QScopedValueRollback<bool> quiet(this->m_ignoreSyntheticDisconnect, true);
            this->m_remoteRenderWidget->disconnectFromSession();
        }
        this->m_remoteReconnectWhy = u"the stream did not come back"_s;
        this->runRemoteReconnectStep(this->m_remoteReconnect.onAttemptFailed());
        return;
    }
    this->runRemoteReconnectStep(this->m_remoteReconnect.onWaited());
}

void vtkWindowCube::checkRemoteSessionForReconnect()
{
    // GET .../levels answers 404 for a session that is gone (closed for
    // idling, its process ended), 200 for one still there.
    const QString sid = this->m_renderSessionId;
    if (!this->m_renderNam)
        this->m_renderNam = new QNetworkAccessManager(this);
    QUrl url(this->remoteBackendUrl);
    url.setPath(u"/v1/render/%1/levels"_s.arg(sid));
    QNetworkRequest req(url);
    // A backend out of reach (a dead tunnel) may not refuse, only stay silent.
    req.setTransferTimeout(5000);
    BackendClient::applySessionHeaders(req, this->remoteBackendUrl,
                                       this->remoteBackendToken, this->remoteSessionId);
    QNetworkReply *reply = this->m_renderNam->get(req);
    const quint64 serial = ++this->m_remoteReconnectSerial;
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, sid, serial]() {
        reply->deleteLater();
        // The user went Local or switched again, the window let the session
        // go, or another check is under way: not this check's to act on.
        if (serial != this->m_remoteReconnectSerial || !this->m_remoteReconnect.active())
            return;
        if (!visivo::dropCheckStillWanted(this->m_effectiveRenderMode == RenderMode::Remote,
                                          sid == this->m_renderSessionId,
                                          this->m_remoteSwitchInProgress)) {
            // Something else has the view now: this reconnection is over, or
            // it would stay "under way" with nothing to end it.
            this->cancelRemoteReconnect();
            return;
        }
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code == 0 || code >= 500)
            this->m_remoteReconnectWhy = visivo::replacementFailure(code, QString());
        else if (code == 401 || code == 403)
            this->m_remoteReconnectWhy =
                    u"the backend refused this client's token (HTTP %1)"_s.arg(code);
        this->runRemoteReconnectStep(this->m_remoteReconnect.onCheck(code));
    });
}

void vtkWindowCube::showRemoteReconnecting(int waitMs)
{
    const QString text = visivo::reconnectStatus(this->m_remoteReconnect.attempt(),
                                                 visivo::RemoteReconnect::maxAttempts(), waitMs);
    this->showRenderHint(u"Remote - "_s + text, RenderHintChip::OfferLocal);
    if (this->m_renderFpsBadge)
        this->m_renderFpsBadge->setText(u"reconnecting"_s);
    // In the view, rather than its last frame: that frame is not live.
    if (this->m_remoteRenderWidget)
        this->m_remoteRenderWidget->showStatus(text);
}

void vtkWindowCube::cancelRemoteReconnect()
{
    this->m_remoteReconnect.cancel();
    this->m_remoteReconnectingSame = false;
    this->m_remoteCameraRestore = false;   // for a replacement, not the next switch
    ++this->m_remoteReconnectSerial;   // a check under way answers nobody
    if (this->m_remoteReconnectTimer)
        this->m_remoteReconnectTimer->stop();
}

QJsonObject vtkWindowCube::localViewCamera() const
{
    auto *win = ui->vtkCube->renderWindow();
    auto *ren = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
    auto *cam = ren ? ren->GetActiveCamera() : nullptr;
    if (!cam)
        return {};
    const double *p = cam->GetPosition(), *f = cam->GetFocalPoint(), *u = cam->GetViewUp();
    return QJsonObject{ { u"position"_s, QJsonArray{ p[0], p[1], p[2] } },
                        { u"focal_point"_s, QJsonArray{ f[0], f[1], f[2] } },
                        { u"view_up"_s, QJsonArray{ u[0], u[1], u[2] } },
                        { u"view_angle"_s, cam->GetViewAngle() },
                        { u"parallel"_s, cam->GetParallelProjection() != 0 },
                        { u"parallel_scale"_s, cam->GetParallelScale() } };
}

void vtkWindowCube::setLocalViewCamera(const QJsonObject &camera, bool userMove)
{
    auto *win = ui->vtkCube->renderWindow();
    auto *ren = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
    const std::optional<visivo::framing::Camera> to = visivo::framing::cameraFromJson(camera);
    if (!ren || !to)
        return;
    vtkCamera *cam = ren->GetActiveCamera();
    cam->SetPosition(to->position[0], to->position[1], to->position[2]);
    cam->SetFocalPoint(to->focal[0], to->focal[1], to->focal[2]);
    cam->SetViewUp(to->viewUp[0], to->viewUp[1], to->viewUp[2]);
    cam->SetViewAngle(to->viewAngle);
    cam->SetParallelProjection(to->parallel ? 1 : 0);
    if (camera.value(u"parallel_scale"_s).toDouble() > 0.0)
        cam->SetParallelScale(to->parallelScale);
    ren->ResetCameraClippingRange();
    if (!userMove)
        this->m_linkCameraTracker.adopt(this->cubeCameraPose());
    win->Render();
}

bool vtkWindowCube::sendViewCameraToRemote()
{
    // A window that opened on the backend has no view of its own yet: the
    // session keeps its camera (front-on, as this window's would be).
    if (!(this->currentCubeVisibleRange[1] > this->currentCubeVisibleRange[0]))
        return false;
    // The session takes a camera as framed for the size of its last resize: it is told the
    // pane's size now, and given the camera framed for that one. This window's is framed for
    // the Local view's shape, and the panes are reshaped while a switch goes on (#1059).
    visivo::framing::ViewShape session{ 0.0, 0.0 };
    if (this->m_remoteRenderWidget) {
        this->m_remoteRenderWidget->flushPendingResize();
        session = this->m_remoteRenderWidget->sessionViewShape();
    }
    const QJsonObject camera = visivo::remote::reframedCamera(
            visivo::remote::resampledCamera(this->localViewCamera(), this->m_displaySampling, {}),
            this->m_cube3dShape, session);
    const QVariantMap command = visivo::remote::setCameraCommand(camera);
    if (command.isEmpty())
        return false;
    this->sendRemoteRenderStateCommand(command);
    this->m_remoteCamera = camera;
    this->m_remoteCameraShape = session;
    this->scheduleRemoteCameraSnapshot();
    return true;
}

void vtkWindowCube::takeRemoteCameraToLocal()
{
    // What is known of the camera at once, so the view does not wait ...
    this->m_carriedCamera = this->localViewCamera();
    this->m_cameraForLocal = this->m_remoteCamera;
    this->m_cameraForLocalShape = this->m_remoteCameraShape;
    const visivo::framing::ViewShape session = this->m_remoteRenderWidget
            ? this->m_remoteRenderWidget->sessionViewShape()
            : visivo::framing::ViewShape{ 0.0, 0.0 };
    this->applyCameraForLocal();
    const QString sid = this->m_renderSessionId;
    if (sid.isEmpty())
        return;
    // ... then the session's own answer: the last gesture may not have been read
    // back yet. Not over a camera turned here meanwhile.
    this->requestRemoteViewCamera(
            u"the view switch"_s, u"the 3-D view"_s,
            [this, sid, session](const QJsonObject &camera, const QString &error) {
                if (!error.isEmpty() || sid != this->m_renderSessionId
                    || this->m_effectiveRenderMode != RenderMode::Local
                    || this->m_remoteSwitchInProgress
                    || (this->m_cameraForLocal.isEmpty()
                        && this->localViewCamera() != this->m_carriedCamera))
                    return;
                this->m_cameraForLocal = camera;
                this->m_cameraForLocalShape = session;
                this->applyCameraForLocal();
            });
}

void vtkWindowCube::applyCameraForLocal()
{
    if (this->m_cameraForLocal.isEmpty() || this->m_effectiveRenderMode != RenderMode::Local
        || !(this->currentCubeVisibleRange[1] > this->currentCubeVisibleRange[0]))
        return;
    // A preview that waited for this switch re-centres the camera: after it.
    if (this->m_deferredPreview && !this->usingHighResCube)
        return;
    // This window's framing follows its pane as it is now; the session's camera is then
    // brought to it from the session's pane shape (#1059).
    if (auto *win = ui->vtkCube->renderWindow())
        CubeGeom::reframeForPaneShape(win->GetRenderers()->GetFirstRenderer(), this->m_cube3dShape,
                                      ui->vtkCube->width(), ui->vtkCube->height(),
                                      this->cube3dBottomInset());
    const QJsonObject camera = visivo::remote::reframedCamera(
            visivo::remote::resampledCamera(std::exchange(this->m_cameraForLocal, {}), {},
                                            this->m_displaySampling),
            this->m_cameraForLocalShape, this->m_cube3dShape);
    // The session's late answer reaches the ray-traced form of this view too, unless
    // that was turned meanwhile.
    // As the view took it on entry (framed, or as carried when linked).
    const bool rtUntouched = this->localRaytracedOnScreen()
            && (this->m_rtView->camera() == this->m_carriedCamera
                || this->m_rtView->camera() == this->m_rtView->entryCamera(this->m_carriedCamera));
    this->setLocalViewCamera(camera, /*userMove=*/false);
    this->m_carriedCamera = this->localViewCamera();
    if (rtUntouched)
        this->m_rtView->setCamera(this->m_linkViews
                                          ? this->m_carriedCamera
                                          : this->m_rtView->entryCamera(this->m_carriedCamera));
}

void vtkWindowCube::scheduleRemoteCameraSnapshot()
{
    // A moment after the gesture: the last commands of a drag are applied by
    // then, and a burst of turns asks once.
    if (!this->m_remoteCameraTimer) {
        this->m_remoteCameraTimer = new QTimer(this);
        this->m_remoteCameraTimer->setSingleShot(true);
        this->m_remoteCameraTimer->setInterval(250);
        QObject::connect(this->m_remoteCameraTimer, &QTimer::timeout, this, [this]() {
            const QString sid = this->m_renderSessionId;
            if (sid.isEmpty() || !this->m_remoteRenderWidget
                || !this->m_remoteRenderWidget->isLive())
                return;
            if (!this->m_renderNam)
                this->m_renderNam = new QNetworkAccessManager(this);
            QUrl url(this->remoteBackendUrl);
            url.setPath(u"/v1/render/%1/camera"_s.arg(sid));
            QNetworkRequest req(url);
            req.setTransferTimeout(5000);
            BackendClient::applySessionHeaders(req, this->remoteBackendUrl,
                                               this->remoteBackendToken, this->remoteSessionId);
            const visivo::framing::ViewShape shape =
                    this->m_remoteRenderWidget->sessionViewShape();
            QNetworkReply *reply = this->m_renderNam->get(req);
            QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, sid, shape]() {
                reply->deleteLater();
                if (sid != this->m_renderSessionId)
                    return;   // another session by now
                const QJsonObject camera = QJsonDocument::fromJson(reply->readAll()).object();
                const bool usable = reply->error() == QNetworkReply::NoError
                        && !visivo::remote::setCameraCommand(camera).isEmpty();
                // What is known of the camera belongs to one session.
                if (this->m_remoteStreamCameraSid != sid) {
                    this->m_remoteStreamCamera.reset();
                    this->m_remoteStreamHealth.reset();
                    this->m_remoteStreamCameraSid = sid;
                }
                const auto parsed = usable ? visivo::framing::cameraFromJson(camera)
                                           : std::optional<visivo::framing::Camera>();
                // Not kept when a resize went out meanwhile: the answer may be framed for
                // either size. The resize asks for the camera again (resizeSent).
                const visivo::framing::ViewShape now =
                        this->m_remoteRenderWidget->sessionViewShape();
                if (usable && now.aspect == shape.aspect
                    && now.bottomFraction == shape.bottomFraction) {
                    this->m_remoteCamera = camera;
                    this->m_remoteCameraShape = shape;
                }
                if (parsed) {
                    this->m_remoteStreamCamera = parsed;
                    this->m_remoteStreamHealth.noteRead();
                } else {
                    // A failed read keeps the camera, the mode and the position the bars have
                    // (a switch resizes the stream); asked again meanwhile, and only a page that
                    // stays blind puts them beside the view (StreamCameraHealth).
                    const long long now = QDateTime::currentMSecsSinceEpoch();
                    this->m_remoteStreamHealth.noteFailure(now);
                    if (!this->m_remoteStreamHealth.blind()) {
                        this->scheduleRemoteCameraSnapshot();
                        return;
                    }
                }
                if (this->m_barColumn3d)
                    this->m_barColumn3d->refreshMode();
            });
        });
    }
    this->m_remoteCameraTimer->start();
}

void vtkWindowCube::replaceRemoteRenderSession()
{
    // Not once the user chose Local (a drop check or a click that arrives
    // after ✕), and not while a switch is under way: a second one would be
    // refused by applyRenderMode and leave the view with none.
    if (!visivo::RemoteReplacement::mayStart(this->m_renderMode == RenderMode::Local,
                                             this->m_remoteSwitchInProgress)) {
        this->cancelRemoteReconnect();
        return;
    }
    if (this->m_remoteRenderWidget) {
        const QScopedValueRollback<bool> quiet(this->m_ignoreSyntheticDisconnect, true);
        this->m_remoteRenderWidget->disconnectFromSession();
    }
    // Given back: a session that ended answers 404, one that is still there
    // (the connection dropped, not the session) is freed; either way it
    // leaves the list the quit closes.
    visivo::deleteRenderSession(this->remoteBackendUrl, this->remoteBackendToken,
                                this->remoteSessionId, this->m_renderSessionId);
    this->m_renderSessionId.clear();
    if (this->m_renderFpsBadge)
        this->m_renderFpsBadge->clear();
    // Nothing draws remotely until the new session is live: the badges say
    // Local meanwhile, the remote page stays with its chip.
    this->setEffectiveRenderMode(RenderMode::Local);
    this->applyMomentToolGate();   // Isosurface Levels follows the render mode (#685)
    this->updateRenderModeBadges();
    this->showRenderHint(u"Remote - starting a new view on the backend…"_s,
                         RenderHintChip::OfferLocal);
    this->m_remoteReplacement.started();
    // The view's state goes to the new session when it is live, and its
    // camera with it when one was kept (m_remoteCameraRestore).
    this->applyRenderMode(this->m_renderMode, false);
    // Auto may have chosen Local: then no create is under way to replace with.
    if (!this->m_remoteSwitchInProgress) {
        this->m_remoteReplacement.ended();
        this->cancelRemoteReconnect();
    }
}

void vtkWindowCube::offerRemoteRetry(const QString &why)
{
    if (this->m_renderFpsBadge)
        this->m_renderFpsBadge->setText(u"no stream"_s);
    this->showRenderHint(u"Remote stopped: "_s + why,
                         RenderHintChip::OfferReconnect | RenderHintChip::OfferLocal);
    if (this->m_remoteRenderWidget)
        this->m_remoteRenderWidget->showStatus(u"Remote rendering stopped"_s);
}

void vtkWindowCube::onRemoteRenderConnectionStateChanged(const QString &state)
{
    // The stream takes input from here on: settle whether its pane is the
    // active one now, not at whatever focus or layout change came last.
    // The stream stopped or came back: what the failed camera reads of the one before said means
    // nothing now (a verdict kept would flip the bars twice around a reconnect).
    {
        const bool wasBlind = this->m_remoteStreamHealth.blind();
        this->m_remoteStreamHealth.reset();
        if (wasBlind && this->m_barColumn3d)
            this->m_barColumn3d->refreshMode();
    }
    if (state == QLatin1String("Live")) {
        this->refreshPaneInteractors();
        // Where the data stands in this picture, for the colour bars.
        this->scheduleRemoteCameraSnapshot();
    }
    if (state == QLatin1String("Live")) {
        // Streaming: the header's Remote switch says so, the chip has nothing to add.
        this->clearRenderHint();
    } else if (!this->m_remoteReconnect.active() && this->m_renderStack
               && this->m_renderStack->currentIndex() == 1) {
        // While reconnecting the chip says which attempt this is; the transport's own
        // states would hide it. Only on the Remote page: going back to Local ends the
        // stream, and that is not news.
        this->showRenderHint(u"Remote - " + state);
    }
    // Clear the switch-in-progress guard on any terminal/failure
    // state too, so the user can retry instead of being stuck if the
    // negotiation broke (network blip, backend error, timeout). Also
    // surface the failure reason in the recommendation banner so the
    // user gets honest feedback instead of a frozen "Connecting…".
    // One Disconnected is synthetic: connectToSession() begins with
    // disconnectFromSession(), and that reached here and re-armed both buttons
    // before the connection had even been attempted. Suppress exactly THAT one
    // — a window opened around the call — and nothing else: WebRTC reports
    // Failed, Closed and Disconnected all as "Disconnected", so ignoring every
    // Disconnected "while negotiating" swallowed genuine failures and left the
    // banner stuck on Connecting… for good.
    if (this->m_ignoreSyntheticDisconnect && state == QLatin1String("Disconnected"))
        return;
    if (state == QLatin1String("Live")) {
        this->m_remoteReconnectingKept = false;
        this->m_remoteReplacement.ended();
        if (this->m_remoteReconnect.active())
            qDebug().noquote() << "[remote-render] reconnected to session" << this->m_renderSessionId;
        this->m_remoteReconnect.onLive();
        this->m_remoteReconnectingSame = false;
        if (this->m_remoteReconnectTimer)
            this->m_remoteReconnectTimer->stop();
    }
    // The same session's stream did not come back (the backend refused it, or
    // it closed before its first frame): an attempt that failed.
    if (this->m_remoteReconnectingSame
        && visivo::StreamCloseRecorder::isTerminal(state)) {
        this->m_remoteReconnectingSame = false;
        if (this->m_remoteRenderWidget) {
            // Its own Disconnected, after an error, is not a second failure.
            const QScopedValueRollback<bool> quiet(this->m_ignoreSyntheticDisconnect, true);
            this->m_remoteRenderWidget->disconnectFromSession();
        }
        this->m_remoteReconnectWhy = u"the stream could not be opened again ("_s + state + u")"_s;
        this->runRemoteReconnectStep(this->m_remoteReconnect.onAttemptFailed());
        return;
    }
    // A live stream dropped: the session ended under it (its render process
    // gone), or the backend or the network went away. Not left on a dead
    // stream with its last frame rate (RemoteSessionRecovery.h).
    if (visivo::StreamCloseRecorder::isTerminal(state) && this->m_remoteRenderWidget) {
        visivo::RemoteDrop drop;
        drop.showingRemote = this->m_effectiveRenderMode == RenderMode::Remote
                && !this->m_remoteSwitchInProgress;
        drop.wasLive = this->m_remoteRenderWidget->wasLiveAtClose();
        drop.closeReason = this->m_remoteRenderWidget->lastCloseReason();
        drop.liveMs = this->m_remoteRenderWidget->liveMsAtClose();
        if (drop.showingRemote && drop.wasLive) {
            this->handleRemoteDrop(drop);
            return;
        }
    }
    // The session kept across a switch to Local would not reconnect: the
    // backend may have closed it meanwhile (issue #4: a session nobody is
    // connected to gives its slot up to a waiting request). Ask, and make a new
    // one if it is gone, instead of offering a retry that would fail the same
    // way for ever.
    if (this->m_remoteReconnectingKept && this->m_remoteSwitchInProgress
        && (state == QLatin1String("Disconnected") || state.startsWith(QLatin1String("Error")))) {
        this->m_remoteReconnectingKept = false;
        if (this->m_remoteRenderWidget) {
            // Drop the failed transport now, so its own Disconnected (the
            // socket's, after this error) is not taken for a second failure.
            const QScopedValueRollback<bool> quiet(this->m_ignoreSyntheticDisconnect, true);
            this->m_remoteRenderWidget->disconnectFromSession();
        }
        this->checkKeptRenderSession(this->m_renderSessionId);
        return;
    }
    if ((state == QLatin1String("Disconnected") || state.startsWith(QLatin1String("Error")))
        && this->m_remoteSwitchInProgress && this->m_remoteReplacement.failed()) {
        // The replacement was created but its stream failed before its first
        // frame: Retry on the remote page, like a create that failed.
        if (this->m_remoteRenderWidget) {
            const QScopedValueRollback<bool> quiet(this->m_ignoreSyntheticDisconnect, true);
            this->m_remoteRenderWidget->disconnectFromSession();
        }
        visivo::deleteRenderSession(this->remoteBackendUrl, this->remoteBackendToken,
                                    this->remoteSessionId, this->m_renderSessionId);
        this->m_renderSessionId.clear();
        this->failRemoteReplacement(u"the new view on the backend did not start"_s);
        return;
    }
    if (state == QLatin1String("Disconnected")
        || state.startsWith(QLatin1String("Error"))) {
        this->m_remoteSwitchInProgress = false;
        this->m_remoteReplacement.ended();
        this->cancelRemoteQueuePlace();   // nothing polls for it any more
        if (this->m_remoteSwitchProgressTimer) {
            this->m_remoteSwitchProgressTimer->stop();
        }
        // Said where the user can act on it: the chip's menu retries.
        this->showRenderHint(u"Remote: " + state,
                             RenderHintChip::OfferRemote | RenderHintChip::OfferLoadFull);
    }
    // When the WebSocket turns Live (first frame received), the server
    // is up but still running on its initial defaults. Push the user's
    // current state — LUT, threshold, blend, cutting plane — so the
    // very next frame reflects what they see locally.
    if (state == QLatin1String("Live")) {
        // The user IS now seeing full-resolution data, just streamed
        // from the V100 instead of computed locally. Update the cube
        // open state label so it stops saying "Preview" / "Loading
        // full resolution" once the remote stream is up — that text
        // is misleading when the displayed frames are already
        // full-quality remote renders.
        if (this->m_effectiveRenderMode == RenderMode::Remote) {
            this->setRemoteCubeDisplayState(RemoteCubeDisplayState::FullResolution);
            this->clearPersistentStatusMessage();
        }
        // Connection is up — clear the switch-in-progress guard, stop
        // the elapsed-time ticker, hide the "Connecting…" banner, and
        // restore the Switch button to its idle text/state in case
        // the user goes back to Local and then wants to switch again.
        this->m_remoteSwitchInProgress = false;
        if (this->m_remoteSwitchProgressTimer) {
            this->m_remoteSwitchProgressTimer->stop();
        }
        this->clearRenderHint();
        this->pushRenderStateToRemote();

        // First-time Remote entry race: the Auto-trigger calls
        // applyRenderMode at +150 ms, but the channel scrubber overlay
        // is created LATER (in applyCubeOpenResult, when the preview
        // lands). On that first switch the reparenting in
        // applyRenderMode runs against a null channelOverlay and does
        // nothing — so the user sees no slider on the remote view
        // until they manually flip Local→Remote again. Retry the
        // reparenting here: by the time the WS is Live, the cube
        // preview has long since finished, channelOverlay exists, and
        // we're already on the Remote stack page.
        if (this->m_volumeColorbar && this->m_effectiveRenderMode == RenderMode::Remote)
            this->refreshVolumeColorbar();   // Linear: the backend's own range
        // The slider lives on the pane's host (both stack pages): only a window
        // without one moves it onto the remote page.
        if (this->channelOverlay && !this->m_renderHost
            && this->m_effectiveRenderMode == RenderMode::Remote
            && this->m_remoteRenderWidget
            && this->channelOverlay->parentWidget() != this->m_remoteRenderWidget) {
            QWidget *oldParent = this->channelOverlay->parentWidget();
            if (oldParent) {
                oldParent->removeEventFilter(this->channelOverlay);
            }
            this->channelOverlay->setParent(this->m_remoteRenderWidget);
            this->m_remoteRenderWidget->installEventFilter(this->channelOverlay);
            this->channelOverlay->show();
            QResizeEvent ev(this->m_remoteRenderWidget->size(),
                            this->m_remoteRenderWidget->size());
            QApplication::sendEvent(this->m_remoteRenderWidget, &ev);
        }
    }
}

void vtkWindowCube::onRemoteRenderFpsChanged(double fps)
{
    if (this->m_renderFpsBadge) {
        this->m_renderFpsBadge->setText(QStringLiteral("%1 FPS").arg(fps, 0, 'f', 1));
    }
}

void vtkWindowCube::resendThresholdToRemote(bool force)
{
    // Idempotent re-push of the slider's CURRENT value. Cheap on the
    // server (just rebuilds the opacity TF + flags a render). Used as
    // a defensive companion to other stateful commands so MIP/MinIP
    // switches, LUT changes, etc. always render with the threshold
    // the user is actually looking at on the local slider — bypasses
    // any race where the backend's TF could be stale (e.g. the
    // bootstrap state push happened before applyCubeOpenResult set
    // m_initialThresholdApplied=true).
    // A threshold the user did not choose is the backend's own (issue #82).
    // MinIP's start, the top of the range, and the threshold a switch gives back are the
    // client's (#1002), and a switch across MinIP always tells the session.
    if (!force
        && !visivo::volramp::clientOwnsThreshold(this->m_userSetThreshold, this->m_thresholdByBlend,
                                                 this->m_volumeBlendMode))
        return;
    if (ui->lineThreshold->text().isEmpty())
        return;
    QVariantMap m;
    m[u"type"_s]  = u"set_threshold"_s;
    // Read from the line-edit, NOT from this->lowerBound — the latter
    // is the LOWER EDGE of the cube's visible range (cubeRange[0] +
    // 3 % span, set once in applyCubeOpenResult and never modified).
    // The actual threshold the user is looking at lives in
    // ui->lineThreshold (kept in sync by applyThreshold). Reading
    // lowerBound here used to push a negative dummy on bootstrap,
    // forcing the user to click "Enter" on the threshold field to
    // resync the backend.
    m[u"value"_s] = ui->lineThreshold->value();
    this->sendRemoteRenderStateCommand(m);
    // set_threshold returns the backend to its linear ramp: on another scale
    // the functions go again (a blend-mode switch comes this way).
    this->pushVolumeTransferFunctionsToRemote();
}

void vtkWindowCube::adoptRemoteLevels(const QJsonObject &answer)
{
    // Everything this adopts that reaches the volume editors (the default scale,
    // the colour bar's refresh) leaves what the user is typing in them alone.
    const QScopedValueRollback<bool> news(this->m_backendNewsShown, true);
    // The session answers in the file's unit; everything here is in the unit the
    // window shows (a simulation's physical units, a radio brightness unit), so the
    // threshold, the range and the colour bar's ticks and title agree.
    const visivo::RemoteLevels levels =
            visivo::scaled(visivo::parseRemoteLevels(answer), this->sessionValueScale());
    bool rangeChanged = false;
    if (levels.dataMin) {
        rangeChanged = !this->m_remoteRangeKnown || this->m_remoteDataMin != *levels.dataMin
                || this->m_remoteDataMax != *levels.dataMax;
        this->m_remoteRangeKnown = true;
        this->m_remoteDataMin = *levels.dataMin;
        this->m_remoteDataMax = *levels.dataMax;
    }
    // Not while the user is typing a value of their own: it becomes theirs
    // when they press Enter or leave the field.
    const bool typing = ui->lineThreshold->hasFocus() && ui->lineThreshold->isModified();
    // The session's default line mask (#755), or none: an answer without one (a
    // cube still streaming in) leaves the plain view.
    this->m_defaultMaskRemote = levels.defaultMask;
    std::optional<std::pair<double, double>> startRange;
    // A view that is Local keeps its own threshold and range: the session's are
    // in the file's unit and on the session's grid, and its answer (a session made
    // in the background, a late poll) must not replace the preview's (#769).
    const bool viewIsLocal = this->m_effectiveRenderMode == RenderMode::Local
            && !this->m_remoteSwitchInProgress && this->m_initialThresholdApplied;
    // The client's own threshold (MinIP's start, or the one a switch gave back) is not
    // replaced by the session's default once the view has one (#1002).
    const bool clientHoldsIt = this->m_initialThresholdApplied
            && visivo::volramp::clientOwnsThreshold(false, this->m_thresholdByBlend,
                                                    this->m_volumeBlendMode);
    bool minipStartPending = false;
    if (levels.threshold && !this->m_userSetThreshold && !typing && !viewIsLocal
        && !clientHoldsIt) {
        double threshold = *levels.threshold;
        std::optional<std::pair<double, double>> maskRange;
        bool throughMask = false;
        if (this->m_defaultMaskRemote) {
            // The view the switch says, not the one the session started in (it
            // draws the plain one until set_default_mask arrives).
            const auto a = visivo::defmask::adopt(*this->m_defaultMaskRemote,
                                                  this->m_defaultMaskWanted, false, false);
            if (a.threshold) {
                threshold = *a.threshold;
                maskRange = a.range;
                throughMask = true;
            }
        }
        const float value = static_cast<float>(threshold);
        const visivo::ThresholdBounds b =
                visivo::including({ this->lowerBound, this->upperBound }, value);
        this->lowerBound = b.lower;
        this->upperBound = b.upper;
        const QSignalBlocker blockLine(ui->lineThreshold);
        ui->lineThreshold->setValue(visivo::thresholdValue(value));
        this->m_initialThresholdApplied = true;
        minipStartPending = this->m_volumeBlendMode == visivo::volramp::kMinIntensityBlend;
        qDebug().noquote() << "[remote-render] threshold from the backend:" << value;
        // And, where spikes would stretch the colour map, its range (#755),
        // applied below once the editors have taken the data's.
        if (throughMask)
            startRange = maskRange;
        else if (levels.defaultLow && levels.defaultHigh)
            startRange = { *levels.defaultLow, *levels.defaultHigh };
    } else if (this->m_userSetThreshold) {
        // The user's threshold, typed before the backend answered, is the
        // first one: no default replaces it later, and the headset's look
        // can be followed from now on (issue #268).
        this->m_initialThresholdApplied = true;
    }
    this->widenThresholdBoundsToRemoteRange();
    if (minipStartPending) {
        // A view that opens in MinIP starts from the whole cube, not from the session's
        // default (#1002): the top of the range, and the session is told.
        const double top = this->thresholdSpan().second;
        const double shown = this->m_minipThreshold.enter(ui->lineThreshold->value(), top);
        {
            const QSignalBlocker blockLine(ui->lineThreshold);
            ui->lineThreshold->setValue(visivo::thresholdValue(static_cast<float>(shown)));
        }
        this->m_thresholdByBlend = true;
        QVariantMap m;
        m[u"type"_s] = u"set_threshold"_s;
        m[u"value"_s] = shown;
        this->sendRemoteRenderStateCommand(m);
    }
    // A view drawn only on the backend learns the data's range here.
    if (this->m_remoteRangeKnown)
        this->chooseDefaultScale(this->m_remoteDataMin, this->m_remoteDataMax);
    // A mask that turns up after the scale was chosen brings the masked default.
    this->adoptMaskedDefaultScale();
    this->refreshDefaultMaskSwitch();
    // The switch says what the user wants; a session whose mask turned up now (or
    // that is new) still draws plain until it is told (#769).
    if (this->m_defaultMaskPush.due(this->m_defaultMaskRemote, this->m_defaultMaskWanted,
                                    this->m_effectiveRenderMode == RenderMode::Remote
                                            && this->m_remoteRenderWidget
                                            && this->m_remoteRenderWidget->isLive()))
        this->pushDefaultMaskToRemote();
    // The field was set with its signals blocked: the colour bar's caption
    // ("threshold N") would keep the backend's first value.
    if (levels.threshold) {
        this->refreshVolumeColorbar();
        // ...and so would the share under the slider (the field was set quietly).
        this->updateThresholdShare(ui->lineThreshold->value());
    }
    // The colour map editor of a view with no voxels here opens on this range:
    // one open before the backend answered learns it now.
    if (rangeChanged)
        this->refreshVolumeEditorsForBackend(/*rebuildColours=*/true);
    if (startRange) {
        // The Local view's default range gives way to the session's (both in the
        // unit shown, see above): the bar's ticks, title and threshold agree. A
        // range the user typed stays.
        const bool replace = visivo::defmask::defaultRangeGivesWay(
                this->m_volumeLutUserRange, this->m_volumeRangeIsDefault, this->m_defaultVolumeRange,
                *startRange);
        if (replace)
            this->m_volumeLutUserRange = false;
        this->applyDefaultVolumeRange(startRange->first, startRange->second, /*reapply=*/replace);
    }
    // A look the headset set before the first threshold was known (#268).
    this->followHeadsetLook();
    // A window drawn on the backend gets no preview: the volume look it took
    // over from the output before (#586) is applied now that the backend has
    // answered (its colours, blend and surfaces; the camera is the backend's).
    this->advanceSeriesCarry(SeriesStage::Preview);
}

void vtkWindowCube::widenThresholdBoundsToRemoteRange()
{
    visivo::ThresholdBounds b{ this->lowerBound, this->upperBound };
    if (this->m_remoteRangeKnown) {
        const visivo::ThresholdBounds remote =
                visivo::boundsFromRange(this->m_remoteDataMin, this->m_remoteDataMax);
        // Before any preview the bounds are the 0..1 placeholder: replaced.
        b = this->m_boundsFromData ? visivo::unite(b, remote) : remote;
        this->m_boundsFromData = true;
    }
    // The field's threshold stays inside the bounds (a backend's p99 can lie
    // below a range's 3 % floor), so nothing later clamps it to another value.
    const float value = static_cast<float>(ui->lineThreshold->value());
    if (this->m_initialThresholdApplied)
        b = visivo::including(b, value);
    this->lowerBound = b.lower;
    this->upperBound = b.upper;
    const QSignalBlocker blockSlider(ui->sliderThreshold);
    // On the volume's scale, as every other path that places the slider.
    const auto [lo, hi] = this->thresholdSpan();
    ui->sliderThreshold->setValue(
            static_cast<int>(std::lround(100.0 * this->volumeScalePosition(value, lo, hi))));
}

void vtkWindowCube::pollRemoteLevels(const QString &sid)
{
    // A cube still streaming into the session has no threshold yet, then one
    // that may still change: ask again until the backend has all of it. Ends
    // with the session; paused while the view is Local, whose field the
    // remote values must not change.
    QTimer::singleShot(2000, this, [this, sid]() {
        if (sid != this->m_renderSessionId || !this->m_renderNam)
            return;
        if (this->m_effectiveRenderMode != RenderMode::Remote) {
            this->pollRemoteLevels(sid);
            return;
        }
        QUrl url(this->remoteBackendUrl);
        url.setPath(u"/v1/render/%1/levels"_s.arg(sid));
        QNetworkRequest req(url);
        BackendClient::applySessionHeaders(req, this->remoteBackendUrl,
                                           this->remoteBackendToken, this->remoteSessionId);
        QNetworkReply *reply = this->m_renderNam->get(req);
        QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, sid]() {
            reply->deleteLater();
            if (sid != this->m_renderSessionId)
                return;
            if (reply->error() != QNetworkReply::NoError) {
                // The session is gone (404) or the backend does not have the
                // route: stop. Anything else, such as a dropped tunnel: retry.
                const int code =
                        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (code != 404)
                    this->pollRemoteLevels(sid);
                return;
            }
            const QJsonObject answer = QJsonDocument::fromJson(reply->readAll()).object();
            if (this->m_effectiveRenderMode != RenderMode::Remote) {
                this->pollRemoteLevels(sid);   // switched to Local meanwhile
                return;
            }
            this->adoptRemoteLevels(answer);
            if (visivo::parseRemoteLevels(answer).pending)
                this->pollRemoteLevels(sid);
        });
    });
}

void vtkWindowCube::sendRemoteRenderStateCommand(const QVariantMap &command)
{
    const QString type = command.value(u"type"_s).toString();
    const bool widgetExists = (this->m_remoteRenderWidget != nullptr);
    const bool isLive = widgetExists && this->m_remoteRenderWidget->isLive();
    const bool inRemote = (this->m_effectiveRenderMode == RenderMode::Remote);
    if (!widgetExists || !isLive || !inRemote) {
        qDebug().noquote() << QStringLiteral(
                "[remote-render] DROP %1, widget=%2 live=%3 mode=%4")
                                      .arg(type)
                                      .arg(widgetExists)
                                      .arg(isLive)
                                      .arg(inRemote ? u"Remote"_s : u"Local"_s);
        return;
    }
    // The window's values are in the unit shown, the session's in the file's.
    const QVariantMap sent = visivo::toSessionUnits(command, this->sessionValueScale());
    qDebug().noquote() << QStringLiteral("[remote-render] SEND %1: %2")
                                  .arg(type, QString::fromUtf8(
                                          QJsonDocument(QJsonObject::fromVariantMap(sent))
                                                  .toJson(QJsonDocument::Compact)));
    this->m_remoteRenderWidget->sendStateCommand(sent);
}

void vtkWindowCube::pushIsoColourToRemote()
{
    QVariantMap m;
    m[u"type"_s] = u"set_iso_color"_s;
    m[u"color"_s] = this->m_isoSingleColour.name();
    this->sendRemoteRenderStateCommand(m);
}

double vtkWindowCube::sessionValueScale() const
{
    return this->remoteDatasetId.isEmpty() ? 1.0
                                           : BackendClient::displayValueScale(this->remoteDatasetId);
}

void vtkWindowCube::pushRenderStateToRemote()
{
    qDebug().noquote() << QStringLiteral(
            "[remote-render] BOOTSTRAP state push, widget=%1 live=%2 mode=%3 LUT=%4 threshold=%5")
                                  .arg(this->m_remoteRenderWidget != nullptr)
                                  .arg(this->m_remoteRenderWidget
                                               && this->m_remoteRenderWidget->isLive())
                                  .arg(this->m_effectiveRenderMode == RenderMode::Remote
                                               ? u"Remote"_s : u"Local"_s)
                                  .arg(this->m_activeColorMapName.isEmpty()
                                               ? u"<empty>"_s : this->m_activeColorMapName)
                                  .arg(this->m_initialThresholdApplied
                                               ? QString::number(this->lowerBound)
                                               : u"<not-applied>"_s);

    // Route every bootstrap command through sendRemoteRenderStateCommand so
    // each one is logged with the same SEND/DROP envelope as user-driven
    // changes. Easier to spot which value the server is actually being
    // told to use when something looks wrong.
    if (!this->m_activeColorMapName.isEmpty()) {
        QVariantMap m;
        m[u"type"_s] = u"set_lut"_s;
        m[u"name"_s] = this->m_activeColorMapName;
        this->sendRemoteRenderStateCommand(m);
    }
    if (!this->channelLutName().isEmpty()) {
        QVariantMap m;
        m[u"type"_s] = u"set_slice_lut"_s;
        m[u"name"_s] = this->channelLutName();   // the cutting plane shows the channel
        this->sendRemoteRenderStateCommand(m);
    }
    if (visivo::volramp::clientOwnsThreshold(this->m_userSetThreshold, this->m_thresholdByBlend,
                                             this->m_volumeBlendMode)) {
        QVariantMap m;
        m[u"type"_s]  = u"set_threshold"_s;
        // See resendThresholdToRemote() for why lineThreshold is the
        // right source — lowerBound is the cube's lower edge, not the
        // user's current threshold.
        m[u"value"_s] = ui->lineThreshold->value();
        this->sendRemoteRenderStateCommand(m);
    }
    this->pushDefaultMaskToRemote();   // the session starts on the plain view (#755)
    this->pushIsoColourToRemote();
    int blend = 0;
    if (this->m_actionMIP   && this->m_actionMIP->isChecked())   blend = 1;
    if (this->m_actionMinIP && this->m_actionMinIP->isChecked()) blend = 2;
    {
        QVariantMap m;
        m[u"type"_s] = u"set_blend_mode"_s;
        m[u"mode"_s] = blend;
        this->sendRemoteRenderStateCommand(m);
    }
    if (this->actionShowCuttingPlane) {
        QVariantMap m;
        m[u"type"_s]    = u"set_cutting_plane"_s;
        m[u"visible"_s] = this->actionShowCuttingPlane->isChecked();
        // The slider counts channels from 1, the backend from 0.
        m[u"slice_index"_s] = ui->sliderSlice
                ? this->clampRemoteSliceIndex(ui->sliderSlice->value() - 1) : 0;
        this->sendRemoteRenderStateCommand(m);
    }
    {
        QVariantMap m;
        m[u"type"_s] = u"set_cube_render_mode"_s;
        const bool iso = ui->actionIsosurface && ui->actionIsosurface->isChecked();
        m[u"mode"_s] = iso ? u"isosurface"_s : u"volume"_s;
        this->sendRemoteRenderStateCommand(m);
    }
    {
        // Order does not matter for the end state — the backend resolves mode,
        // this flag and the interactive LOD in one place — but sending it last
        // keeps the bootstrap reading in the order the scene is built up.
        QVariantMap m;
        m[u"type"_s] = u"set_show_rendering"_s;
        m[u"visible"_s] = m_show3dRendering;
        this->sendRemoteRenderStateCommand(m);
    }
    {
        // The headset's clip box when this window follows one (issue #238),
        // else none: a session kept from before may still hold a crop that
        // was cleared while this view was local.
        QVariantMap m;
        m[u"type"_s] = u"set_crop"_s;
        const bool following = this->m_headsetCropping && this->m_headsetClip.set;
        m[u"box"_s] = following ? VrHub::cropCommandBox(this->m_headsetClip,
                                                        { this->remoteDatasetWidth, this->remoteDatasetHeight,
                                                          this->remoteDatasetDepth })
                                : QVariant();
        this->sendRemoteRenderStateCommand(m);
    }
    // The region list on the session's cutting plane (#356): a session kept
    // from before may hold another list, so it is sent whatever was sent last.
    this->pushRegionsToRemote(/*force=*/true);
    // Last: on a non-linear volume scale the session draws with this window's
    // own functions, which the LUT and threshold above would otherwise replace.
    this->pushVolumeTransferFunctionsToRemote();
    // A switch from the Local view brings its camera (issue #1051). Otherwise a
    // session that replaces a lost one (issue #411) starts where the user left
    // the view, not from the default camera. The pan offset is the session's
    // own, not part of its camera: it starts centred.
    if (this->m_effectiveRenderMode != RenderMode::Remote)
        return;
    const bool restore = std::exchange(this->m_remoteCameraRestore, false);
    if (!(std::exchange(this->m_carryCameraToRemote, false) && this->sendViewCameraToRemote())
        && restore) {
        // The pane may have changed shape since that camera was read.
        this->m_remoteRenderWidget->flushPendingResize();
        const QVariantMap camera = visivo::remote::setCameraCommand(visivo::remote::reframedCamera(
                this->m_remoteCamera, this->m_remoteCameraShape,
                this->m_remoteRenderWidget->sessionViewShape()));
        if (!camera.isEmpty())
            this->sendRemoteRenderStateCommand(camera);
    }
    this->m_remoteViewIsUsers = true;
}

void vtkWindowCube::pushRegionsToRemote(bool force)
{
    // The session draws the regions on its own cutting plane: it owns the
    // camera and the depth buffer, so they sit in its frames at the plane's
    // channel, hidden by the volume where the volume is in front, and never
    // trail a drag the way a drawing laid over the stream would.
    const bool live = this->m_remoteRenderWidget && this->m_remoteRenderWidget->isLive()
            && this->m_effectiveRenderMode == RenderMode::Remote;
    if (!live) {
        // Not sent: the next connection's bootstrap sends the list then.
        this->m_remoteRegionsSent.clear();
        return;
    }
    const QJsonObject command = visivo::regions::planeDrawingCommand(
            this->m_regions, &RegionListOverlay::colour);
    const QByteArray body = QJsonDocument(command).toJson(QJsonDocument::Compact);
    if (!force && body == this->m_remoteRegionsSent)
        return;   // a selection or a redraw that changed nothing on the plane
    // A WebRTC data channel carries messages up to 256 KiB: a list that big
    // (thousands of imported shapes) is not drawn on the remote plane, and
    // the user is told so rather than left with a stale drawing.
    constexpr qsizetype kMaxBody = 256 * 1024;
    if (body.size() > kMaxBody) {
        this->m_remoteRegionsSent = body;   // said once per such list, not per click
        const QJsonObject clear{ { u"type"_s, u"set_regions"_s }, { u"regions"_s, QJsonArray() } };
        this->m_remoteRenderWidget->sendStateCommand(clear.toVariantMap());
        this->statusBar()->showMessage(
                u"%1 regions are too many to draw on the Remote 3-D view's plane; they are "
                u"on the 2-D views, and on the plane in Local rendering."_s.arg(this->m_regions.count()),
                8000);
        return;
    }
    this->m_remoteRegionsSent = body;
    // Straight to the widget: the state-command log prints whole commands,
    // and a region file's outlines would flood it.
    qDebug().noquote() << QStringLiteral("[remote-render] SEND set_regions: %1 region(s), %2 bytes")
                                  .arg(this->m_regions.count())
                                  .arg(body.size());
    this->m_remoteRenderWidget->sendStateCommand(command.toVariantMap());
}

void vtkWindowCube::updateRenderModeBadges()
{
    const bool remote = (this->m_effectiveRenderMode == RenderMode::Remote);
    this->updateDataStatePanel();   // its badge names where the view is drawn
    // A refined box is drawn here only (issue #321): a switch to the
    // backend's view ends it, and the action says why it is unavailable.
    this->updateRefineBoxAction();
    // Cinematic lighting is drawn here only (issue #101): not offered while the
    // view on screen is the backend's.
    this->refreshCinematicLighting();
    if (!this->m_renderModeBadge) return;
    this->m_renderModeBadge->setText(remote
                                             ? u"Render: REMOTE"_s
                                             : u"Render: LOCAL"_s);
    this->m_renderModeBadge->setStyleSheet(
            QStringLiteral(
                    "QLabel {"
                    "  padding: 1px 8px; margin-right: 6px;"
                    "  border-radius: 9px;"
                    "  background: rgba(%1, 0.22);"
                    "  color: palette(window-text);"
                    "  font-size: 10px; font-weight: 600;"
                    "  text-transform: uppercase; letter-spacing: 0.04em;"
                    "}")
                    .arg(remote ? u"245, 158, 11"_s : u"120, 120, 120"_s));
    if (this->m_renderFpsBadge) {
        this->m_renderFpsBadge->setVisible(remote);
    }
}
