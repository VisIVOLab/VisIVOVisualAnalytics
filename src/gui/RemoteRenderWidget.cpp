#include "RemoteRenderWidget.h"

#include "BackendClient.h"
#include "RemoteCameraPreset.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QTimer>
#include <QUrlQuery>
#include <QWebSocket>
#include <QWheelEvent>

#include <algorithm>

using namespace std::chrono_literals;

namespace {
// VTK's vtkInteractorStyleTrackballCamera uses delta_azimuth =
// -20 / window_width * MotionFactor (default MotionFactor = 10) per
// drag pixel, applied INCREMENTALLY to the current camera. For a
// typical 1000-pixel viewport that's ~0.2°/px. With the server now
// running the same incremental model (see render_session.py
// `_apply_command_on_thread` → `cam.Azimuth(delta)`), this constant
// gives a one-to-one match with the local VTK widget feel.
constexpr double kRotateSensitivity = 0.2;
constexpr double kPanSensitivity    = 1.0;
// Push transport: frames the server may send ahead of our acks, and its rate
// cap. Three frames cover a ~100 ms tunnel round trip at 30 FPS; more would
// only queue frames that are already stale when they arrive.
constexpr int    kPushWindow        = 8;
constexpr int    kPushMaxFps        = 30;
// Well inside the backend's default idle limit (300 s), so one lost or
// delayed keepalive does not end a session someone is still looking at.
constexpr int    kKeepaliveMs       = 60 * 1000;
// Silence after which a stream is taken for lost: pings unanswered on the
// WebSocket, no frame on WebRTC (whose frames come continuously). Well above a
// slow frame of a large cube; the WebRTC peer's own checks take about as long.
constexpr qint64 kStallMs           = 20 * 1000;
// A WebRTC stream is Live when its peer connects, before its first frame,
// which a large cube can take a while to render: the silence counts from
// this much later. A Live stream that never sends a frame is still caught.
constexpr qint64 kFirstFrameGraceMs = 60 * 1000;
} // namespace

RemoteRenderWidget::RemoteRenderWidget(QWidget *parent)
    : QWidget(parent),
      m_lastFrameTime(std::chrono::steady_clock::now())
{
    // Black is the right starting backdrop for an astronomical volume
    // — matches the backend's default background and prevents a flash
    // of system-grey before the first frame lands.
    setAutoFillBackground(true);
    QPalette pal = palette();
    pal.setColor(QPalette::Window, Qt::black);
    setPalette(pal);
    setMouseTracking(false);   // no commands until the user clicks
    setFocusPolicy(Qt::StrongFocus);
    m_keepaliveTimer = new QTimer(this);
    m_keepaliveTimer->setInterval(kKeepaliveMs);
    connect(m_keepaliveTimer, &QTimer::timeout, this, &RemoteRenderWidget::sendKeepalive);
    m_watchdogTimer = new QTimer(this);
    m_watchdogTimer->setInterval(int(visivo::StreamWatchdog::kCheckMs));
    connect(m_watchdogTimer, &QTimer::timeout, this, &RemoteRenderWidget::checkStream);
    m_clock.start();
}

RemoteRenderWidget::~RemoteRenderWidget()
{
    // CRITICAL — block signals BEFORE tearing down.
    //
    // ``disconnectFromSession`` emits ``connectionStateChanged("Disconnected")``
    // as it cleans up the transports. ``vtkWindowCube``'s slot for
    // that signal writes to a ``QLabel*`` it owns. When the cube
    // window is closing, ``~vtkWindowCube``'s ``~QWidget`` step
    // recursively deletes its children — the QLabel goes first
    // (it lives directly under the dock), then later the QStackedWidget
    // → RemoteRenderWidget chain reaches us. By the time WE run our
    // destructor, the parent slot's QLabel pointer is a dangling
    // reference. Emitting the signal from here is a use-after-free
    // straight into ``QLabel::setText``.
    //
    // ``blockSignals(true)`` prevents the emit from triggering any
    // connected slot, which is exactly what we want during teardown:
    // the parent is going away too, it doesn't need the notification.
    blockSignals(true);
    disconnectFromSession();
}

// ── Connection lifecycle ────────────────────────────────────────────────────

#ifdef VISIVO_HAS_WEBRTC
#include "RemoteRenderWebRTCClient.h"
#endif

void RemoteRenderWidget::connectToSession(const QString &baseUrl,
                                          const QString &sessionId,
                                          const QString &token)
{
    disconnectFromSession();
    m_close.connecting();   // either transport: nothing of an earlier stream

#ifdef VISIVO_HAS_WEBRTC
    // ── H.264-over-WebRTC branch ─────────────────────────────────
    if (m_transport == Transport::H265WebRTC) {
        m_webrtc = new RemoteRenderWebRTCClient(this);
        // The widget's frame buffer is shared between transports — the
        // paint event doesn't care if the QImage came from JPEG decode
        // or H.264 decode. We just copy on the signal.
        //
        // VERTICAL FLIP: the WebRTC backend sends pixels bottom-up
        // (OpenGL framebuffer order) without flipping server-side —
        // doing that flip in numpy used to cost ~20 ms per frame at
        // 1080p on Power9 because of the negative stride + sliced
        // last axis. Qt's ``QImage::mirrored(false, true)`` is the
        // SIMD-vectorised equivalent and runs in roughly 1-3 ms on
        // Apple Silicon. Setting ``m_currentFrame`` to the mirrored
        // copy keeps the rest of paintEvent simple.
        connect(m_webrtc, &RemoteRenderWebRTCClient::frameReady,
                this, [this](const QImage &img) {
            m_currentFrame = img.mirrored(false, true);
            ++m_framesReceived;
            m_sinceFrame.restart();
            if (!m_live) {
                m_live = true;
            }
            // Frames come continuously: their silence is a stream that stopped.
            if (!m_watchdog.running())
                startWatchdog();
            sawTraffic();
            update();
        });
        connect(m_webrtc, &RemoteRenderWebRTCClient::framesPerSecondChanged,
                this, &RemoteRenderWidget::framesPerSecondChanged);
        connect(m_webrtc, &RemoteRenderWebRTCClient::connectionStateChanged,
                this, [this](const QString &state) {
            m_status = state;
            // How this stream ended, read by the viewer on the state below.
            m_close.webrtcState(state, m_live);
            if (visivo::StreamCloseRecorder::isTerminal(state)) {
                m_live = false;
                // Ended, and said so: not a stall to report a second time.
                m_watchdogTimer->stop();
                m_watchdog.stop();
            }
            // Flip ``m_live`` here, BEFORE emitting connectionStateChanged.
            // vtkWindowCube hooks the same signal and runs the bootstrap
            // (LUT / threshold / blend / cutting-plane) when it sees
            // "Live". That bootstrap calls sendStateCommand, which guards
            // on isLive(). If we waited for the first frameReady to flip
            // m_live, every bootstrap SEND would race-drop and the user
            // would see a galaxy at the wrong threshold / wrong LUT /
            // wrong cutting plane until they wiggled the controls.
            if (state == QLatin1String("Live")) {
                m_live = true;
                m_keepaliveTimer->start();
                // From Live on, a stream that sends no frame is caught too.
                if (!m_watchdog.running())
                    startWatchdog(kFirstFrameGraceMs);
            } else {
                // Any other state is not a channel a keepalive could cross;
                // commands posted now would only queue up for a channel that
                // may never open again.
                m_keepaliveTimer->stop();
            }
            // On Live transition, push an initial ``resize`` so the
            // backend renders at our PHYSICAL pixel count instead of
            // the SessionViewState default (1024×768). Fire TWICE
            // with a delay so the second one catches up to the dock's
            // deferred layout: ``setupWorkspaceDocks`` queues a
            // ``resizeDocks`` call on the next event-loop turn, so the
            // widget's width() returned right at Live transition can
            // still be the smaller pre-layout value. Re-firing 250 ms
            // later lets that settle.
            if (state == QLatin1String("Live") && m_webrtc) {
                // Track the last size we sent so the 250 ms-delayed
                // re-fire below is a no-op when the dock layout didn't
                // actually change the viewport. Without this guard we
                // send a SECOND resize with the same dimensions, which
                // aiortc treats as a frame-size change and rebuilds
                // the NVENC encoder context — that costs ~300 ms +
                // forces a fresh IDR, killing first-second FPS for
                // nothing.
                auto sendResize = [this]() {
                    if (!m_webrtc) return;
                    const qreal dpr = devicePixelRatioF();
                    const int physW = qRound(width()  * dpr);
                    const int physH = qRound(height() * dpr);
                    if (physW == m_lastResizeSent.width()
                            && physH == m_lastResizeSent.height()) {
                        qDebug().noquote() << QStringLiteral(
                                "[webrtc] skipping resize: %1×%2 == last sent")
                                .arg(physW).arg(physH);
                        return;
                    }
                    const QVariantMap sz = resizeToSend();
                    qDebug().noquote() << QStringLiteral(
                            "[webrtc] sending resize: %1×%2 logical -> "
                            "%3×%4 physical (dpr=%5)")
                            .arg(width()).arg(height()).arg(physW)
                            .arg(physH).arg(dpr);
                    noteViewCommand();
                    m_webrtc->sendStateCommand(sz);
                    emit resizeSent();
                };
                sendResize();   // immediate
                QTimer::singleShot(250, this, sendResize);   // post-layout
            }
            // After the first resize: the bootstrap this starts sends the
            // view's camera, framed for this pane, and a later resize would
            // move it again (#1051). The JPEG stream resizes on connect.
            emit connectionStateChanged(state);
            update();
        });
        m_status = QStringLiteral("Connecting…");
        emit connectionStateChanged(m_status);
        update();
        m_webrtc->connectToSession(baseUrl, sessionId, token);
        return;
    }
#endif

    // ── JPEG-over-WebSocket branch (legacy / always-available) ───
    // Build ws://host:port/v1/render/<id>/ws?token=...
    QUrl wsUrl(baseUrl);
    const QString scheme = (wsUrl.scheme() == QLatin1String("https"))
                                   ? QStringLiteral("wss")
                                   : QStringLiteral("ws");
    wsUrl.setScheme(scheme);
    wsUrl.setPath(QStringLiteral("/v1/render/") + sessionId + QStringLiteral("/ws"));
    QUrlQuery q;
    // Auth rides the query string here, so applySessionHeaders() cannot help:
    // resolve the rotation ourselves, or the render session created with the
    // refreshed token would reject this socket's stale one.
    q.addQueryItem(QStringLiteral("token"),
                   BackendClient::effectiveToken(baseUrl, token));
    wsUrl.setQuery(q);

    m_ws = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);
    connect(m_ws, &QWebSocket::connected,
            this, &RemoteRenderWidget::onWebSocketConnected);
    connect(m_ws, &QWebSocket::disconnected,
            this, &RemoteRenderWidget::onWebSocketDisconnected);
    connect(m_ws, &QWebSocket::textMessageReceived,
            this, &RemoteRenderWidget::onTextMessageReceived);
    connect(m_ws, &QWebSocket::binaryMessageReceived,
            this, &RemoteRenderWidget::onBinaryMessageReceived);
    // The server answers pings by itself (the WebSocket protocol), while the
    // view is still too: the watchdog's sign of life.
    connect(m_ws, &QWebSocket::pong, this,
            [this](quint64, const QByteArray &) { sawTraffic(); });
    // A large JPEG over a slow tunnel arrives in many frames: its progress is
    // a sign of life before it is whole.
    connect(m_ws, &QWebSocket::binaryFrameReceived, this,
            [this](const QByteArray &, bool) { sawTraffic(); });
    // Qt6 unified error signal:
    connect(m_ws, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        const QString msg = m_ws ? m_ws->errorString() : QStringLiteral("(no socket)");
        m_status = QStringLiteral("Error: ") + msg;
        emit connectionStateChanged(m_status);
        update();
    });

    m_status = QStringLiteral("Connecting…");
    emit connectionStateChanged(m_status);
    update();
    m_ws->open(wsUrl);
}

void RemoteRenderWidget::disconnectFromSession()
{
    teardownTransports();
    m_close.connecting();   // a teardown asked for, not a stream that dropped
    m_status = QStringLiteral("Disconnected");
    emit connectionStateChanged(m_status);
}

void RemoteRenderWidget::teardownTransports()
{
    m_keepaliveTimer->stop();
    m_watchdogTimer->stop();
    m_watchdog.stop();
    if (m_ws) {
        // Nothing more from this socket: its own disconnected (or an error)
        // can arrive after close() returns, once a new connection is already
        // under way, and would be taken for that connection's state. The
        // caller says Disconnected once.
        QObject::disconnect(m_ws, nullptr, this, nullptr);
        m_ws->close();
        m_ws->deleteLater();
        m_ws = nullptr;
    }
#ifdef VISIVO_HAS_WEBRTC
    if (m_webrtc) {
        // Same for the WebRTC client: a state it queued before this teardown
        // (a late Live) would mark this widget live again with no stream.
        QObject::disconnect(m_webrtc, nullptr, this, nullptr);
        m_webrtc->disconnectFromSession();
        m_webrtc->deleteLater();
        m_webrtc = nullptr;
    }
#endif
    m_live = false;
    // Here, not only in onWebSocketDisconnected(): the close handshake is
    // asynchronous, and a reconnect to a server without push must start in
    // request mode or its first frame is never asked for.
    m_push = false;
    // The next connection, perhaps to a new session, is told the size again.
    m_lastResizeSent = QSize();
    m_frameInFlight = false;
    m_frameRequestPending = false;
}

void RemoteRenderWidget::startWatchdog(qint64 firstTrafficGraceMs)
{
    m_watchdog.start(m_clock.elapsed(), firstTrafficGraceMs);
    m_watchdogTimer->start();
}

void RemoteRenderWidget::sawTraffic()
{
    m_watchdog.traffic(m_clock.elapsed());
    m_close.markTraffic();   // a drop's live time ends at the last sign of life
}

void RemoteRenderWidget::checkStream()
{
    const auto verdict = m_watchdog.check(m_clock.elapsed(), kStallMs);
    if (verdict == visivo::StreamWatchdog::Verdict::Off) {
        m_watchdogTimer->stop();
        return;
    }
    if (verdict == visivo::StreamWatchdog::Verdict::Fine) {
        if (m_ws && m_ws->state() == QAbstractSocket::ConnectedState)
            m_ws->ping();
        return;
    }
    // Nothing from the backend for kStallMs: the stream is over, whatever its
    // transport still says. Ended here, as a drop without a close reason, so
    // the viewer asks the backend about the session and reconnects.
    qWarning().noquote() << QStringLiteral(
            "[remote-render] no sign of life from the stream for %1 s: taken for lost")
            .arg(kStallMs / 1000);
    const bool wasLive = m_live;
    teardownTransports();
    m_close.closed(wasLive, QString());
    m_status = QStringLiteral("Disconnected");
    emit connectionStateChanged(m_status);
    update();
}

void RemoteRenderWidget::showStatus(const QString &text)
{
    if (m_live)
        return;   // a stream on screen says more than any status
    m_status = text;
    m_currentFrame = QImage();
    update();
}

void RemoteRenderWidget::setJpegQuality(int q)
{
    m_jpegQuality = qBound(1, q, 100);
    if (m_live) {
        QJsonObject cmd;
        cmd[QStringLiteral("type")]    = QStringLiteral("jpeg_quality");
        cmd[QStringLiteral("quality")] = m_jpegQuality;
        sendCommand(QJsonDocument(cmd).toJson(QJsonDocument::Compact));
    }
}

void RemoteRenderWidget::sendStateCommand(const QVariantMap &command)
{
    noteViewCommand();
#ifdef VISIVO_HAS_WEBRTC
    // WebRTC path: forward to the DataChannel client. The WebRTC
    // transport pushes frames continuously at server-paced FPS, so we
    // don't issue a request_frame after the command — the next frame
    // in the stream will already reflect the new state.
    if (m_transport == Transport::H265WebRTC && m_webrtc) {
        m_webrtc->sendStateCommand(command);
        return;
    }
#endif
    if (!m_ws || m_ws->state() != QAbstractSocket::ConnectedState) {
        return;
    }
    const QJsonObject obj = QJsonObject::fromVariantMap(command);
    sendCommand(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    // Mutating state without re-rendering would leave the user staring
    // at a stale frame, so always nudge the server for a fresh one.
    // requestFrame() is throttled (one in-flight at a time) so this is
    // safe to call after every command.
    requestFrame();
}

void RemoteRenderWidget::sendKeepalive()
{
    // Not through sendStateCommand(): that asks for a frame, and a keepalive
    // must not make the backend render or the client repaint.
#ifdef VISIVO_HAS_WEBRTC
    if (m_transport == Transport::H265WebRTC) {
        if (m_webrtc && m_live)
            m_webrtc->sendStateCommand({ { QStringLiteral("type"), QStringLiteral("keepalive") } });
        return;
    }
#endif
    if (m_ws && m_ws->state() == QAbstractSocket::ConnectedState)
        m_ws->sendTextMessage(QStringLiteral("{\"type\":\"keepalive\"}"));
}

// ── WebSocket callbacks ─────────────────────────────────────────────────────

void RemoteRenderWidget::onWebSocketConnected()
{
    m_keepaliveTimer->start();
    startWatchdog();
    m_status = QStringLiteral("Connected, awaiting first frame…");
    emit connectionStateChanged(m_status);
    // Tell the server our REAL render size (physical pixels) BEFORE we
    // ask for the first frame — otherwise the bootstrap frame arrives
    // at the SessionViewState default (1024×768) and gets upscaled,
    // looking blurry until the next resize event.
    const QJsonObject sz = QJsonObject::fromVariantMap(resizeToSend());
    noteViewCommand();
    sendCommand(QJsonDocument(sz).toJson(QJsonDocument::Compact));
    // Ask the server to push a frame whenever the view changes, a few frames
    // ahead of our acks: one round trip through a tunnel per frame was what
    // bounded the frame rate. A server that predates push ignores this and
    // answers the request below; one that has it answers {"stream":"on"}.
    QJsonObject stream;
    stream[QStringLiteral("type")]    = QStringLiteral("stream");
    stream[QStringLiteral("window")]  = kPushWindow;
    stream[QStringLiteral("max_fps")] = kPushMaxFps;
    sendCommand(QJsonDocument(stream).toJson(QJsonDocument::Compact));
    requestFrame();
    update();
}

void RemoteRenderWidget::onWebSocketDisconnected()
{
    m_keepaliveTimer->stop();
    m_watchdogTimer->stop();
    m_watchdog.stop();
    // Read before the state below is reset: the viewer decides from them
    // whether to ask for a new session (RemoteSessionRecovery.h).
    m_close.closed(m_live, m_ws ? m_ws->closeReason() : QString());
    m_live = false;
    m_push = false;
    m_frameInFlight = false;
    m_frameRequestPending = false;
    m_status = QStringLiteral("Disconnected");
    emit connectionStateChanged(m_status);
    update();
}

void RemoteRenderWidget::onTextMessageReceived(const QString &message)
{
    // Diagnostic JSON from the server (e.g. {"error": "…"}). We don't
    // expose it to the UI directly yet; future commit can wire it.
    qDebug().noquote() << "[remote-render] server text:" << message;
    sawTraffic();
    // The server's answer to ``stream``: from here on it sends the frames.
    // It comes before any pushed frame, so every frame after it is acked.
    const QJsonObject obj = QJsonDocument::fromJson(message.toUtf8()).object();
    if (obj.value(QStringLiteral("stream")).toString() == QLatin1String("on")) {
        m_push = true;
        m_frameInFlight = false;
        m_frameRequestPending = false;
    }
}

void RemoteRenderWidget::onBinaryMessageReceived(const QByteArray &bytes)
{
    sawTraffic();
    // Acknowledged at once, before decoding: the server sends the next frame
    // as soon as the ack frees a slot in its window.
    if (m_push && m_ws && m_ws->state() == QAbstractSocket::ConnectedState)
        m_ws->sendTextMessage(QStringLiteral("{\"type\":\"frame_ack\"}"));
    QImage img;
    if (!img.loadFromData(bytes, "JPEG")) {
        qWarning() << "[remote-render] received invalid JPEG, size=" << bytes.size();
        m_frameInFlight = false;   // answered, if badly: do not block the next request
        if (m_frameRequestPending) {
            m_frameRequestPending = false;
            requestFrame();
        }
        return;
    }
    m_currentFrame = std::move(img);
    ++m_framesReceived;
    m_sinceFrame.restart();

    // FPS EMA (alpha ~ 0.2, smoothing window ~ 5 frames).
    const auto now = std::chrono::steady_clock::now();
    const double dt = std::chrono::duration<double>(now - m_lastFrameTime).count();
    m_lastFrameTime = now;
    if (dt > 0.0 && dt < 10.0) {
        const double instant = 1.0 / dt;
        m_fpsEma = (m_fpsEma == 0.0) ? instant : (0.8 * m_fpsEma + 0.2 * instant);
        emit framesPerSecondChanged(m_fpsEma);
    }

    if (!m_live) {
        m_live = true;
        m_close.markLive();
        m_status = QStringLiteral("Live");
        emit connectionStateChanged(m_status);
    }
    m_frameInFlight = false;
    if (m_frameRequestPending) {
        m_frameRequestPending = false;
        requestFrame();
    }
    update();
}

// ── Painting ────────────────────────────────────────────────────────────────

void RemoteRenderWidget::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);

    if (!m_currentFrame.isNull()) {
        // We may receive frames at the backend's default render size
        // (1024×768) before our resize-on-Live event has propagated.
        // Scale-to-fit ensures the frame ALWAYS fills the widget
        // area with the correct aspect ratio — at worst the backend
        // catches up to our resize on the next frame and we drop the
        // up-scaling cost. ``Qt::SmoothTransformation`` is bilinear;
        // good enough at the typical 30-60 FPS render cadence.
        //
        // When the backend already renders at our physical pixel
        // count (post-resize, Retina display), this becomes a no-op
        // 1:1 paint with no upscale blur.
        const QImage scaled = m_currentFrame.scaled(
                size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        const int x = (width()  - scaled.width())  / 2;
        const int y = (height() - scaled.height()) / 2;
        painter.drawImage(QPoint(x, y), scaled);
    }

    if (!m_live) {
        // Status overlay until the first frame arrives.
        painter.setPen(Qt::white);
        painter.setFont(QFont(QStringLiteral("Sans-Serif"), 14, QFont::Light));
        painter.drawText(rect(), Qt::AlignCenter, m_status);
    }
}

// ── Input → commands ────────────────────────────────────────────────────────

void RemoteRenderWidget::setInteractive(bool on)
{
    if (m_interactive == on)
        return;
    m_interactive = on;
    // §5.1b: if we go inactive MID-DRAG (e.g. a render-mode / pane-layout change lands during
    // a rotation), finish the gesture cleanly — flush pending deltas and drop the backend's
    // interactive LOD — so neither the client nor the server latches a stale "dragging" state.
    if (!on && m_dragActive) {
        m_dragActive = false;
        if (m_dragSendTimer && m_dragSendTimer->isActive()) {
            m_dragSendTimer->stop();
            flushPendingDrag();
        }
        if (m_live) {
            QJsonObject cmd;
            cmd[QStringLiteral("type")] = QStringLiteral("set_interactive");
            cmd[QStringLiteral("value")] = false;
            sendCommand(QJsonDocument(cmd).toJson(QJsonDocument::Compact));
            requestFrame();   // as on release: the full-quality frame is only rendered on request
        }
    }
}

void RemoteRenderWidget::mousePressEvent(QMouseEvent *event)
{
    if (!m_interactive) {   // §5.1b: non-active pane takes no input
        event->ignore();
        return;
    }
    qDebug().noquote() << QStringLiteral(
            "[remote-render] mousePressEvent button=%1 live=%2 transport=%3")
            .arg(int(event->button())).arg(m_live ? 1 : 0)
            .arg(int(m_transport));
    if (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton) {
        m_dragActive = true;
        m_dragButton = event->button();
        m_pressPos = event->position();
        m_dragMoved = false;
        m_lastMouseX = event->position().x();
        m_lastMouseY = event->position().y();
        // Interactive LOD: tell the backend to drop the volume + cutting
        // plane and render only the bounding-box wireframe while we drag.
        // VTK volume render is the dominant frame cost (~30 ms at 1080p
        // on V100); wireframe is sub-millisecond. The encoder + RTP send
        // budget is plenty for 60 FPS, so the rotation feels instant.
        // ``mouseReleaseEvent`` re-enables full quality with an IDR.
        if (m_live) {
            QJsonObject cmd;
            cmd[QStringLiteral("type")]  = QStringLiteral("set_interactive");
            cmd[QStringLiteral("value")] = true;
            sendCommand(QJsonDocument(cmd).toJson(QJsonDocument::Compact));
        }
    }
    event->accept();
}

void RemoteRenderWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_interactive || !m_dragActive || !m_live) {   // §5.1b: gate on active pane too
        event->ignore();
        return;
    }
    // Latched: coming back to the press point does not turn a drag into a click.
    constexpr qreal kClickSlop = 4.0;
    if (!m_dragMoved && (event->position() - m_pressPos).manhattanLength() > kClickSlop)
        m_dragMoved = true;
    const int dx = event->position().x() - m_lastMouseX;
    const int dy = event->position().y() - m_lastMouseY;
    m_lastMouseX = event->position().x();
    m_lastMouseY = event->position().y();

    if (dx == 0 && dy == 0) {
        return;
    }

    // Throttle to 60 Hz max. Qt fires mouseMoveEvent at the platform's
    // pointer poll rate — on a Retina trackpad that's often 120 Hz, and
    // a fast drag can hit 70-100 events/s. Sending each one as its own
    // ``rotate`` command floods the data channel and stacks tiny camera
    // updates ahead of the renderer, which has no benefit visually
    // (we already pace frames at 60 FPS) and just adds executor
    // contention with render_rgb_frame. Coalesce deltas into a
    // pending buffer and send at most once per ~16 ms.
    m_pendingAzimuthDelta   += -dx * kRotateSensitivity;
    m_pendingElevationDelta +=  dy * kRotateSensitivity;
    m_pendingPanDx          += dx * kPanSensitivity;
    m_pendingPanDy          += dy * kPanSensitivity;
    m_pendingPanButton       = bool(event->buttons() & Qt::MiddleButton);

    if (!m_dragSendTimer) {
        m_dragSendTimer = new QTimer(this);
        m_dragSendTimer->setSingleShot(true);
        connect(m_dragSendTimer, &QTimer::timeout, this,
                &RemoteRenderWidget::flushPendingDrag);
    }
    if (!m_dragSendTimer->isActive()) {
        m_dragSendTimer->start(16);   // ~60 Hz
    }
}

void RemoteRenderWidget::flushPendingDrag()
{
    if (!m_live) return;
    QJsonObject cmd;
    if (m_pendingPanButton) {
        if (m_pendingPanDx == 0.0 && m_pendingPanDy == 0.0) return;
        cmd[QStringLiteral("type")] = QStringLiteral("pan");
        cmd[QStringLiteral("dx")]   = m_pendingPanDx;
        cmd[QStringLiteral("dy")]   = m_pendingPanDy;
    } else {
        if (m_pendingAzimuthDelta == 0.0 && m_pendingElevationDelta == 0.0) return;
        cmd[QStringLiteral("type")]        = QStringLiteral("rotate");
        cmd[QStringLiteral("d_azimuth")]   = m_pendingAzimuthDelta;
        cmd[QStringLiteral("d_elevation")] = m_pendingElevationDelta;
    }
    m_pendingAzimuthDelta   = 0.0;
    m_pendingElevationDelta = 0.0;
    m_pendingPanDx          = 0.0;
    m_pendingPanDy          = 0.0;
    noteViewCommand();
    sendCommand(QJsonDocument(cmd).toJson(QJsonDocument::Compact));
    requestFrame();
}

void RemoteRenderWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_interactive) {   // §5.1b: non-active pane takes no input
        event->ignore();
        return;
    }
    const bool wasDragging = m_dragActive;
    m_dragActive = false;
    // Make sure any in-flight deltas reach the backend before the
    // wireframe LOD is turned off, so the final still-frame
    // orientation matches what the user let go on.
    if (wasDragging && m_dragSendTimer && m_dragSendTimer->isActive()) {
        m_dragSendTimer->stop();
        flushPendingDrag();
    }
    // Interactive LOD off — backend re-enables volume + cutting plane
    // and emits an IDR so the very first still frame is clean.
    if (wasDragging && m_live) {
        QJsonObject cmd;
        cmd[QStringLiteral("type")]  = QStringLiteral("set_interactive");
        cmd[QStringLiteral("value")] = false;
        sendCommand(QJsonDocument(cmd).toJson(QJsonDocument::Compact));
        // The JPEG transport renders only on request: without one the last
        // frame on screen stays the wireframe of the drag.
        requestFrame();
        emit viewTurnedByUser();
        if (m_dragButton == Qt::LeftButton && event->button() == Qt::LeftButton && !m_dragMoved)
            emit viewClicked(event->position());
    }
    event->accept();
}

void RemoteRenderWidget::wheelEvent(QWheelEvent *event)
{
    if (!m_interactive || !m_live) {   // §5.1b: gate on active pane too
        event->ignore();
        return;
    }
    // ANALOG zoom — proportional to the FRACTIONAL angle delta, not
    // to integer notches. The previous integer-notch logic discarded
    // every Mac trackpad event with ``|deltaY| < 120`` (almost all
    // of them — a slow two-finger pan delivers deltas of 3-30 per
    // event), then "ate" big bursts as a single ``factor = 1.1``
    // step. The user perceived that as chunky 10 % zoom jumps even
    // though LOD was active underneath. Treating the delta as a
    // continuous quantity makes one notch (delta=120) still equal
    // ``kWheelZoomPerNotch`` exactly, while small trackpad bursts compose
    // as tiny multiplicative factors that the user feels as smooth
    // continuous zoom. Identical mathematically for the discrete
    // wheel; smooth for the trackpad.
    const double deltaY = static_cast<double>(event->angleDelta().y());
    if (deltaY == 0.0) {
        return;
    }
    const double factor = visivo::framing::wheelZoomFactor(deltaY);

    // Wheel-zoom LOD — make zoom feel as fluid as a drag (60+ FPS
    // wireframe during the gesture, full-quality IDR at rest).
    //
    // The hard part is detecting "gesture start" and "gesture end"
    // for a wheel. macOS trackpads give us that for free via
    // ``QWheelEvent::phase()`` — ScrollBegin/ScrollEnd brackets the
    // entire two-finger pan. For a traditional notched mouse there's
    // no phase info; every notch is a NoScrollPhase event with no
    // explicit "release". We then fall back to an inactivity timer
    // but with a 1 s grace window — long enough that the natural
    // pauses between bursts (which we measured at 300-700 ms) don't
    // flip LOD off and trigger an NVENC encoder rebuild.
    // Lazy-create the LOD-exit timer once.
    if (!m_zoomLodIdleTimer) {
        m_zoomLodIdleTimer = new QTimer(this);
        m_zoomLodIdleTimer->setSingleShot(true);
        connect(m_zoomLodIdleTimer, &QTimer::timeout, this, [this]() {
            if (!m_zoomLodActive || !m_live) return;
            m_zoomLodActive = false;
            QJsonObject lodOff;
            lodOff[QStringLiteral("type")]  = QStringLiteral("set_interactive");
            lodOff[QStringLiteral("value")] = false;
            sendCommand(QJsonDocument(lodOff).toJson(QJsonDocument::Compact));
            emit viewTurnedByUser();
        });
    }

    // Simplified policy — every wheel event extends the LOD session,
    // regardless of phase. The previous version tried to act on
    // ScrollBegin/ScrollEnd directly, which sounded right but failed
    // on Mac trackpads: a continuous-looking two-finger pan actually
    // arrives as MANY back-to-back ScrollBegin/ScrollUpdate/ScrollEnd
    // bursts with 300-700 ms gaps. Honouring ScrollEnd immediately
    // flapped LOD off every burst (each flap = ~300 ms NVENC rebuild)
    // and the user felt the resulting stutter. With a single 500 ms
    // inactivity timer on top, those gaps look like a single LOD
    // session: any wheel event in <500 ms re-arms the timer, LOD
    // exits only after sustained inactivity. Identical UX whether
    // the input device is a trackpad or a notched mouse.
    if (!m_zoomLodActive) {
        m_zoomLodActive = true;
        QJsonObject lodOn;
        lodOn[QStringLiteral("type")]  = QStringLiteral("set_interactive");
        lodOn[QStringLiteral("value")] = true;
        sendCommand(QJsonDocument(lodOn).toJson(QJsonDocument::Compact));
    }
    m_zoomLodIdleTimer->start(500);

    QJsonObject cmd;
    cmd[QStringLiteral("type")]   = QStringLiteral("zoom");
    cmd[QStringLiteral("factor")] = factor;
    // The camera moves, as in the Local view (an older backend narrows its angle instead).
    cmd[QStringLiteral("dolly")] = true;
    noteViewCommand();
    sendCommand(QJsonDocument(cmd).toJson(QJsonDocument::Compact));
    requestFrame();
    event->accept();
}

void RemoteRenderWidget::resizeEvent(QResizeEvent *event)
{
    // Send a resize command so the server renders at the new aspect /
    // resolution. We send PHYSICAL pixel dimensions (logical × DPR) so
    // the server renders at the native display resolution — on a 2×
    // Retina display, width()=1024 logical means we want a 2048-wide
    // frame back. Without this scale-up the JPEG arrives at 1024 and
    // gets up-sampled to 2048 by Qt → blurry compared to the local
    // QVTKOpenGLNativeWidget which always paints at native DPI.
    //
    // Debounce: during an interactive drag-resize Qt fires
    // ``resizeEvent`` for EVERY pixel of movement. Sending each one to
    // the backend triggers aiortc to rebuild the NVENC encoder context
    // (~300 ms each) because the frame size of the next ``VideoFrame``
    // differs from the codec's. We saw bursts of 8 NVENC re-opens
    // during a single drag, which is what caused the FPS to collapse
    // to single digits while resizing. Delay sending until the user
    // stops dragging for 250 ms.
    if (m_live) {
        if (!m_resizeDebounceTimer) {
            m_resizeDebounceTimer = new QTimer(this);
            m_resizeDebounceTimer->setSingleShot(true);
            connect(m_resizeDebounceTimer, &QTimer::timeout,
                    this, &RemoteRenderWidget::flushPendingResize);
        }
        m_resizeDebounceTimer->start(250);
    }
    QWidget::resizeEvent(event);
}

void RemoteRenderWidget::setBottomInset(int logicalPx)
{
    m_bottomInset = std::max(0, logicalPx);
}

QVariantMap RemoteRenderWidget::resizeToSend()
{
    const qreal dpr = devicePixelRatioF();
    m_lastResizeSent = QSize(qRound(width() * dpr), qRound(height() * dpr));
    const QVariantMap command = visivo::remote::resizeCommand(
            m_lastResizeSent.width(), m_lastResizeSent.height(), qRound(m_bottomInset * dpr));
    m_sessionShape = visivo::remote::sessionShape(command);
    return command;
}

void RemoteRenderWidget::flushPendingResize()
{
    if (!m_live) return;
    const qreal dpr = devicePixelRatioF();
    const int physW = qRound(width()  * dpr);
    const int physH = qRound(height() * dpr);
    if (m_lastResizeSent.width() == physW
            && m_lastResizeSent.height() == physH) {
        return;
    }
    const QJsonObject cmd = QJsonObject::fromVariantMap(resizeToSend());
    noteViewCommand();
    sendCommand(QJsonDocument(cmd).toJson(QJsonDocument::Compact));
    requestFrame();
    emit resizeSent();
}

// ── Helpers ─────────────────────────────────────────────────────────────────

void RemoteRenderWidget::sendCommand(const QByteArray &jsonBytes)
{
#ifdef VISIVO_HAS_WEBRTC
    // WebRTC dispatch: mouse drag / wheel / resize event handlers call
    // sendCommand() directly with a serialised JSON byte array. Under
    // the WebRTC transport we re-parse the JSON back into a
    // QVariantMap (cheap — payloads are tiny) and forward through
    // the data channel. Same JSON shape, different transport.
    if (m_transport == Transport::H265WebRTC && m_webrtc) {
        const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes);
        qDebug().noquote() << QStringLiteral(
                "[remote-render] sendCommand (WebRTC) -> %1")
                .arg(QString::fromUtf8(jsonBytes));
        m_webrtc->sendStateCommand(doc.object().toVariantMap());
        return;
    }
#endif
    if (!m_ws || m_ws->state() != QAbstractSocket::ConnectedState) {
        return;
    }
    m_ws->sendTextMessage(QString::fromUtf8(jsonBytes));
}

void RemoteRenderWidget::requestFrame()
{
#ifdef VISIVO_HAS_WEBRTC
    // Under WebRTC the server pushes frames continuously at a fixed
    // FPS — the request_frame poke that the JPEG path uses is not
    // needed and would be silently ignored by the server. No-op here
    // keeps the rest of the call-site code (mouse, wheel, resize) the
    // same across transports.
    if (m_transport == Transport::H265WebRTC) {
        return;
    }
#endif
    if (!m_ws || m_ws->state() != QAbstractSocket::ConnectedState) {
        return;
    }
    if (m_push) {
        return;   // the server sends a frame for every change on its own
    }
    if (m_frameInFlight) {
        // Don't pile up multiple in-flight requests — let the current
        // one come back first, then ask once more: the frame in flight
        // may predate the command that triggered this request, and the
        // server only renders when asked.
        m_frameRequestPending = true;
        return;
    }
    m_frameInFlight = true;
    m_ws->sendTextMessage(
            QStringLiteral("{\"type\":\"request_frame\"}"));
}
