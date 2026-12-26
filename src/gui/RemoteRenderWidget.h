#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QUrl>
#include <QVariantMap>
#include <QWidget>

#include "CameraFraming.h"
#include "RemoteSessionRecovery.h"
#include <chrono>

class QPaintEvent;
class QMouseEvent;
class QWheelEvent;
class QResizeEvent;
class QTimer;
class QWebSocket;
class QLabel;
class RemoteRenderWebRTCClient;

/**
 * @brief Client-side widget that displays JPEG frames streamed from the
 *        VisIVO backend's server-side rendering session.
 *
 * Responsibilities:
 *   - Open a WebSocket to ``ws://<backend>/v1/render/<session_id>/ws``
 *     with the bearer token in the URL query (matches the backend
 *     auth path).
 *   - Decode each incoming binary frame as a JPEG, display it, paint
 *     a status overlay while loading.
 *   - Translate mouse / wheel / resize events into JSON commands sent
 *     to the server (rotate, zoom, pan, resize).
 *   - Throttle frame REQUESTS to the screen refresh rate so the
 *     server doesn't render dozens of frames the user will never see.
 *
 * The widget does NOT own the session lifecycle — that's done via
 * BackendClient REST calls (``POST /v1/render/create_session``,
 * ``DELETE /v1/render/{id}``). The widget only handles the live
 * channel between session-create and session-delete.
 */
class RemoteRenderWidget : public QWidget {
    Q_OBJECT
public:
    /// Transport selector. Affects how the widget receives frames AND
    /// sends camera commands:
    ///
    ///   * ``JpegWS``       — existing WebSocket + JPEG path. Always
    ///                        available. Used when the backend has no
    ///                        H.265/NVENC stack or as a fallback.
    ///   * ``H265WebRTC``   — H.264 over WebRTC via libdatachannel.
    ///                        Requires VISIVO_HAS_WEBRTC at build time
    ///                        and ``h265-webrtc`` advertised on
    ///                        ``/v1/render/diagnostics::transports``.
    ///   * ``Auto``         — try H265WebRTC if VISIVO_HAS_WEBRTC AND
    ///                        the diagnostics probe (done elsewhere)
    ///                        confirmed availability; otherwise JpegWS.
    ///                        The caller controls the auto policy by
    ///                        explicitly calling ``setTransport`` with
    ///                        the resolved choice before connect.
    enum class Transport { Auto, JpegWS, H265WebRTC };

    explicit RemoteRenderWidget(QWidget *parent = nullptr);
    ~RemoteRenderWidget() override;

    /// Set the transport BEFORE calling :c:`connectToSession`. After
    /// connect, switching transports requires disconnect/reconnect.
    void setTransport(Transport t) { m_transport = t; }
    Transport transport() const { return m_transport; }

    /// Where the last frame is drawn in this widget: scaled to fit and
    /// centred (paintEvent), so a click can be mapped into the backend's
    /// picture. The whole widget before the first frame.
    QRect frameRect() const
    {
        if (m_currentFrame.isNull())
            return rect();
        const QSize fitted = m_currentFrame.size().scaled(size(), Qt::KeepAspectRatio);
        return QRect(QPoint((width() - fitted.width()) / 2, (height() - fitted.height()) / 2),
                     fitted);
    }

    /// View commands sent so far (a turn, pan, zoom, resize or any state command
    /// of the viewer) and how long ago the last went: what the viewer needs to
    /// tell that the view it asked the backend about has moved since.
    quint64 viewCommandCount() const { return m_viewCommands; }
    qint64 msSinceViewCommand() const
    {
        return m_sinceViewCommand.isValid() ? m_sinceViewCommand.elapsed() : -1;
    }

    /// The last frame the stream showed (null before the first), as decoded:
    /// what Save View As keeps of a view drawn on the server.
    QImage currentFrame() const { return m_currentFrame; }
    /// Frames the stream has shown since this widget was made: a movie of a run waits
    /// for a few after a step before it takes the picture (the first ones are the
    /// output before's).
    quint64 framesReceived() const { return m_framesReceived; }
    /// How long ago the last frame came (-1: none yet), and whether the server sends frames
    /// all the time (WebRTC) rather than when the scene changes (JPEG over the socket, which
    /// sends nothing for a view that did not change).
    qint64 msSinceFrame() const { return m_sinceFrame.isValid() ? m_sinceFrame.elapsed() : -1; }
    bool continuousStream() const { return m_transport == Transport::H265WebRTC; }

    /// Open a session channel. The branch — JPEG-WS vs H.264-WebRTC
    /// — is chosen by the current :c:`transport` setting at the time
    /// of this call. Both branches share the same paint pipeline so
    /// the widget code outside this class doesn't care which is live.
    /// ``baseUrl`` is the same URL the operator configured in Settings
    /// → Remote Backends, e.g. ``http://localhost:8000``.
    void connectToSession(const QString &baseUrl,
                          const QString &sessionId,
                          const QString &token);

    /// Cleanly close the WebSocket. Does NOT call the DELETE endpoint;
    /// the caller still owns the session lifetime.
    void disconnectFromSession();

    /// Not connected, and why, in the middle of the view: a view waiting for
    /// a backend slot says so instead of "Disconnected" over an old frame.
    /// The frame of an earlier session is dropped.
    void showStatus(const QString &text);

    /// Render-quality preference (passed to the server as a JSON
    /// command). 0..100; sensible default 85 — the backend's default
    /// JPEG quality.
    void setJpegQuality(int q);

    /// Send an arbitrary state-mutation command to the server (LUT
    /// changes, threshold, blend mode, cutting plane visibility, …)
    /// and ask for a fresh frame so the user sees the effect.
    /// No-op if not currently connected — the next reconnect should
    /// re-push the desired state from vtkWindowCube's stored values.
    /// The map is JSON-serialised as ``{ "type": <type>, ... }``;
    /// callers must include the ``type`` key themselves.
    Q_INVOKABLE void sendStateCommand(const QVariantMap &command);

    /// True once the WebSocket has connected AND the first JPEG frame
    /// has been received and drawn. Used by the cube viewer to gate
    /// "loading…" → "ready" UI transitions.
    bool isLive() const { return m_live; }

    /// How the last connection ended, on either transport: whether it had
    /// frames on screen, for how long, and the server's close reason ("session
    /// ended" when the session itself is gone; none over WebRTC). Reset by
    /// connectToSession() and disconnectFromSession() (RemoteSessionRecovery.h).
    bool wasLiveAtClose() const { return m_close.wasLive(); }
    QString lastCloseReason() const { return m_close.reason(); }
    qint64 liveMsAtClose() const { return m_close.liveMs(); }

    /// §5.1b: the same "not active ⇒ no input" gate the VTK interactor gets. When false the
    /// widget swallows mouse/wheel input (it renders a server stream through its own QWidget
    /// handlers, so the Qt-level pane swallow alone can't stop it). Driven by
    /// refreshPaneInteractors() so only the active pane's remote view interacts.
    void setInteractive(bool on);
    bool interactive() const { return m_interactive; }
    /// Logical pixels at the bottom that an overlay covers (the cube window's channel slider).
    /// They go out with every resize command so the backend frames the scene in the rest; set
    /// before the session goes live.
    void setBottomInset(int logicalPx);
    /// Tells the session the pane's size now, not after the resize debounce, so that a camera
    /// sent next is taken as framed for this pane. Nothing before Live or with no change.
    void flushPendingResize();
    /// The pane shape the session was last told of: what its camera is framed for, also once
    /// disconnected. Aspect 0 before the first resize.
    visivo::framing::ViewShape sessionViewShape() const { return m_sessionShape; }

signals:
    /// Emitted on every successful frame draw — exposes the wall-clock
    /// frame interval as observed by the client so the status bar can
    /// show "Render: X FPS".
    void framesPerSecondChanged(double fps);

    /// Emitted on connection state changes (connecting, connected,
    /// error, closed). String is human-readable; mapped to a UI badge.
    void connectionStateChanged(const QString &state);

    /// The user finished turning or zooming the view (a drag released, a
    /// wheel gesture over): the viewer keeps the session's camera then, to
    /// give it back to a new session if this one is lost (issue #411).
    void viewTurnedByUser();

    /// A resize command went to the backend (after the debounce, or when the stream went
    /// live). The picture and the camera the backend reports belong to the new size only
    /// from here on, so a viewer that reads the camera for its overlays does it after this,
    /// not when the widget's own Resize event fires.
    void resizeSent();

    /// A left press and release on the view that did not turn it (the pointer
    /// stayed within a few pixels): a click, at @p pos in this widget's
    /// coordinates. The viewer picks with it, since the picture has no scene
    /// of its own to pick in.
    void viewClicked(const QPointF &pos);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void onWebSocketConnected();
    void onWebSocketDisconnected();
    void onTextMessageReceived(const QString &message);
    void onBinaryMessageReceived(const QByteArray &bytes);
    /// Fired by ``m_dragSendTimer`` to coalesce mouseMove deltas into
    /// one rotate/pan command per ~16 ms (60 Hz). Without this the
    /// data channel saw 70-100 commands/s on a fast Retina trackpad,
    /// which stacked apply_command calls in the executor and stole
    /// time from render_rgb_frame.
    void flushPendingDrag();

private:
    // JPEG/WS path (existing).
    void sendCommand(const QByteArray &jsonBytes);
    void requestFrame();

    // Transport selection.
    Transport m_transport{ Transport::JpegWS };

    QPointer<QWebSocket> m_ws;
    // WebRTC client — owned by this widget when m_transport ==
    // H265WebRTC. nullptr otherwise (and ``RemoteRenderWebRTCClient``
    // header is only included in builds with VISIVO_HAS_WEBRTC, but
    // the forward declaration keeps this header self-contained).
    RemoteRenderWebRTCClient *m_webrtc{ nullptr };

    QImage m_currentFrame;
    quint64 m_framesReceived{ 0 };
    QElapsedTimer m_sinceFrame;
    QString m_status{ QStringLiteral("Idle") };
    bool m_live{ false };
    visivo::StreamCloseRecorder m_close;
    bool m_interactive{ true };   // §5.1b: false on a non-active pane → swallow input
    // Last viewport size we POSTed via the WebRTC "resize" command. We
    // dedupe the double-fire (immediate + 250 ms deferred) against this
    // so a no-op size doesn't restart the NVENC encoder server-side.
    QSize m_lastResizeSent;
    visivo::framing::ViewShape m_sessionShape{ 0.0, 0.0 };   // sessionViewShape
    /// The resize command for the size the pane has now; records what the session is told.
    QVariantMap resizeToSend();
    int m_bottomInset{ 0 };   // logical px at the bottom covered by an overlay (the channel slider)
    // Coalesces bursts of ``resizeEvent`` from an interactive drag
    // into a single send 250 ms after the user lets go of the handle.
    // Saves the backend ~300 ms per spurious NVENC re-open.
    QTimer *m_resizeDebounceTimer{ nullptr };
    // Wheel-zoom LOD: there's no press/release pair to bracket a
    // scroll gesture, so we open with the first notch and close on
    // 250 ms of wheel inactivity.
    bool    m_zoomLodActive{ false };
    QTimer *m_zoomLodIdleTimer{ nullptr };

    // Drag throttling: accumulate camera deltas and ship one batched
    // rotate/pan command per 16 ms tick instead of one per mouseMove.
    QTimer *m_dragSendTimer{ nullptr };
    double  m_pendingAzimuthDelta{ 0.0 };
    double  m_pendingElevationDelta{ 0.0 };
    double  m_pendingPanDx{ 0.0 };
    double  m_pendingPanDy{ 0.0 };
    bool    m_pendingPanButton{ false };

    // Mouse drag tracking for rotation.
    bool m_dragActive{ false };
    Qt::MouseButton m_dragButton{ Qt::NoButton };   ///< the button that began the drag
    quint64 m_viewCommands{ 0 };
    QElapsedTimer m_sinceViewCommand;
    void noteViewCommand()
    {
        ++m_viewCommands;
        m_sinceViewCommand.restart();
    }
    QPointF m_pressPos;       ///< where the left press began (a click is a release near it)
    bool m_dragMoved{ false };   ///< the pointer left the click radius since the press
    int m_lastMouseX{ 0 };
    int m_lastMouseY{ 0 };

    // FPS measurement (decaying mean over the last ~1 s of frames).
    std::chrono::steady_clock::time_point m_lastFrameTime;
    double m_fpsEma{ 0.0 };

    // Settings.
    int m_jpegQuality{ 85 };

    // Throttle outgoing request_frame messages: at most one in flight
    // at a time. This makes the server skip frames the client wouldn't
    // see anyway, keeping the tunnel from filling up during fast drag.
    bool m_frameInFlight{ false };
    // A request that arrived while one was in flight. The frame in flight was
    // rendered before the latest command (the last one of a drag, the LOD
    // switch on release), so dropping the request would leave that state off
    // screen: it is sent when the frame in flight comes back.
    bool m_frameRequestPending{ false };
    // The server pushes frames on every change (it answered our ``stream``):
    // no request per frame, only an ack per frame received. Off with a server
    // that predates it, which then keeps answering request_frame.
    bool m_push{ false };
    // The backend closes a render session that has received no command for
    // VISIVO_RENDER_IDLE_TTL_SECONDS (300 s by default). Frame acks do not
    // count, so a view left still while someone looks at it would be closed:
    // a keepalive goes out on this timer while a transport is connected.
    QTimer *m_keepaliveTimer{ nullptr };
    void sendKeepalive();

    // A stream whose peer vanished without closing it (a laptop that slept,
    // a tunnel that died, a session closed under its WebRTC peer) never ends
    // by itself (issue #411). The WebSocket is pinged and the WebRTC stream
    // pushes frames continuously: silence for kStallMs ends the stream here,
    // as a drop, so the viewer reconnects.
    QTimer *m_watchdogTimer{ nullptr };
    visivo::StreamWatchdog m_watchdog;
    QElapsedTimer m_clock;
    void startWatchdog(qint64 firstTrafficGraceMs = 0);
    /// A sign of life from the backend: a frame (or part of one), a pong, a text.
    void sawTraffic();
    void checkStream();
    /// Closes the transports and forgets the stream's state, without saying
    /// why: disconnectFromSession() (asked for) and checkStream() (a stall)
    /// say it each in their own way.
    void teardownTransports();
};
