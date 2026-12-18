// PvController.cpp
// Owns the backend PV fetch + data decoding that was previously inlined in
// vtkWindowCube.cpp as the free function fetchRemotePv() and the body of
// extractCurrentPvDiagram() that is unrelated to rendering.
//
// The async dispatch (QtConcurrent::run) replaces the previous synchronous
// call: fetchRemotePv() did blocking network I/O on the UI thread.

#include "PvController.h"

#include "app/BackendClient.h"
#include "app/BackendTaskFollow.h"
#include "app/DiagnosticsManager.h"

#include <QFutureWatcher>
#include <QMainWindow>
#include <QMessageBox>
#include <QPointer>
#include <QStatusBar>
#include <QtConcurrent>

#include <utility>

using namespace Qt::StringLiterals;

// ─────────────────────────────────────────────────────────────────────────────
// Free worker function – runs off the UI thread via QtConcurrent::run.
// All inputs are value-copied; no captures that could dangle.
// Moved verbatim from vtkWindowCube.cpp where it was a file-scope free fn.
// ─────────────────────────────────────────────────────────────────────────────

static RemotePvFetchResult fetchRemotePv(const QString &backendUrl,
                                         const QString &datasetId,
                                         const std::vector<std::array<double, 2>> &vertices,
                                         int widthPixels,
                                         const QString &sessionId,
                                         const QString &backendToken,
                                         visivo::BackendTaskControl *control,
                                         const BackendSpectralChoice &spectral,
                                         const BackendSpectralRange &range)
{
    RemotePvFetchResult result;

    BackendClient client(backendUrl, backendToken);
    client.setSessionId(sessionId);

    // The task route, followed to its end like a moment's (issue #3): a PV
    // through an SKA-scale cube reads every channel along the path. The
    // synchronous route only on a backend with no task route; a task that
    // failed, was cancelled or was lost is never computed again behind the
    // user's back.
    BackendCubePvResult response;
    const visivo::TaskFollowResult followed = visivo::followBackendTask(
            client, client.createPvTask(datasetId, vertices, widthPixels, spectral, range),
            QStringLiteral("[pv][task]"), control);
    if (followed.outcome == visivo::TaskOutcome::Completed) {
        response = BackendClient::parsePvResultObject(followed.status.resultObject);
    } else if (followed.fallBackToSync()) {
        qWarning().noquote() << QStringLiteral("[pv][task] no task route on this backend, "
                                               "using the synchronous request");
        response = client.requestPv(datasetId, vertices, widthPixels, spectral, range);
    } else {
        result.errorMessage = followed.error;
        result.cancelled = followed.stoppedByUser();
        return result;
    }

    if (!response.valid) {
        result.errorMessage =
                response.error.isEmpty() ? u"Remote PV request failed."_s : response.error;
        return result;
    }
    if (response.scalarType != u"float32"_s) {
        result.errorMessage = u"Unsupported remote PV scalar type."_s;
        return result;
    }
    if (response.numSamples <= 0 || response.depth <= 0) {
        result.errorMessage = u"Remote PV payload has invalid dimensions."_s;
        return result;
    }

    const qsizetype expectedPositionsBytes =
            static_cast<qsizetype>(response.numSamples) * static_cast<qsizetype>(sizeof(float));
    const qsizetype expectedDataBytes =
            static_cast<qsizetype>(response.numSamples) * response.depth
            * static_cast<qsizetype>(sizeof(float));
    if (response.positions.size() != expectedPositionsBytes
        || response.data.size() != expectedDataBytes) {
        result.errorMessage = u"Invalid remote PV payload."_s;
        return result;
    }

    const auto *rawPositions = reinterpret_cast<const float *>(response.positions.constData());
    result.positions.resize(response.numSamples);
    for (int i = 0; i < response.numSamples; ++i) {
        result.positions[i] = static_cast<double>(rawPositions[i]);
    }

    // Populate physical arcsecond positions when the backend returns them.
    if (!response.positionsArcsec.isEmpty()
        && response.positionsArcsec.size() == expectedPositionsBytes) {
        const auto *rawArcsec =
                reinterpret_cast<const float *>(response.positionsArcsec.constData());
        result.positionsArcsec.resize(response.numSamples);
        for (int i = 0; i < response.numSamples; ++i) {
            result.positionsArcsec[i] = static_cast<double>(rawArcsec[i]);
        }
        result.spatialUnit = response.spatialUnit;
    }

    const auto *rawValues = reinterpret_cast<const float *>(response.data.constData());
    result.values.resize(response.numSamples * response.depth);
    for (int i = 0; i < response.numSamples * response.depth; ++i) {
        result.values[i] = static_cast<double>(rawValues[i]);
    }

    result.valid = true;
    result.numSamples = response.numSamples;
    result.depth = response.depth;
    result.computedOn = response.computedOn;
    result.widthPixels = response.widthPixels;
    result.widthArcsec = response.widthArcsec;
    result.vertexOffsetsArcsec = response.vertexOffsetsArcsec;
    result.channelStart = response.channelStart;
    result.channelEnd = response.channelEnd;
    result.vertexCount = response.vertexCount;
    result.totalLength = response.totalLength;
    result.validSamples = response.validSamples;
    result.pixelScaleArcsecPerPixel = response.pixelScaleArcsecPerPixel;
    result.spectralAxisType = response.spectralAxisType;
    result.spectralAxisUnit = response.spectralAxisUnit;
    result.spectralFrame = response.spectralFrame;
    if (response.spectralCoordinates.size() == response.depth)
        result.spectralCoordinates = response.spectralCoordinates;
    result.bunit = response.bunit;
    result.skyMatrixArcsec = response.skyMatrixArcsec;
    return result;
}

// ─────────────────────────────────────────────────────────────────────────────
// PvController
// ─────────────────────────────────────────────────────────────────────────────

PvController::PvController(
        const QString &backendUrl,
        const QString &datasetId,
        const QString &sessionId,
        const QString &backendToken,
        QWidget *parentWindow,
        std::function<void()> onRunFinished,
        std::function<void(const RemotePvFetchResult &)> onCompleted,
        QObject *parent)
    : QObject(parent)
    , m_backendUrl(backendUrl)
    , m_datasetId(datasetId)
    , m_sessionId(sessionId)
    , m_backendToken(backendToken)
    , m_parentWindow(parentWindow)
    , m_onRunFinished(std::move(onRunFinished))
    , m_onCompleted(std::move(onCompleted))
{
}

PvController::~PvController()
{
    if (m_control)
        m_control->requestAbort();
}

void PvController::cancel()
{
    m_hasPending = false;
    if (m_control)
        m_control->requestAbort();
}

bool PvController::isBusy() const
{
    return m_busy;
}

void PvController::startExtraction(const std::vector<std::array<double, 2>> &vertices,
                                   int widthPixels, bool interactive,
                                   const std::vector<std::array<double, 2>> &controlVertices)
{
    if (m_busy) {
        m_pending = { vertices, widthPixels, interactive, controlVertices };
        m_hasPending = true;
        // The path under way is out of date: stop it on the backend, so the
        // newest one starts as soon as it can.
        if (m_control)
            m_control->requestAbort();
        return;
    }

    if (auto *win = qobject_cast<QMainWindow *>(m_parentWindow)) {
        win->statusBar()->showMessage(u"Requesting PV diagram..."_s);
    }

    m_busy = true;
    m_control = std::make_shared<visivo::BackendTaskControl>();
    const std::shared_ptr<visivo::BackendTaskControl> control = m_control;

    // Notify immediately so vtkWindowCube can disable the PV action.
    if (m_onRunFinished) {
        m_onRunFinished();
    }

    // Capture everything by value – safe across thread boundary.
    const QString backendUrl   = m_backendUrl;
    const QString datasetId    = m_datasetId;
    const QString sessionId    = m_sessionId;
    const QString backendToken = m_backendToken;

    QPointer<PvController> self(this);
    auto *watcher = new QFutureWatcher<RemotePvFetchResult>();
    QObject::connect(watcher, &QFutureWatcher<RemotePvFetchResult>::finished,
                     watcher, [self, watcher, datasetId, sessionId, interactive, control]() {
        auto result = watcher->result();
        result.interactive = interactive;
        // Superseded after the worker finished but before this ran: the
        // result is out of date even though it came back whole.
        if (control->aborted()) {
            result.valid = false;
            result.cancelled = true;
        }
        watcher->deleteLater();

        if (!self) {
            return; // controller was destroyed while request was in-flight
        }

        self->m_busy = false;
        self->m_control.reset();
        // A newer path was asked for while this one ran: start it now. This
        // result is still shown (it is the latest available) unless it failed.
        const bool superseded = self->m_hasPending;
        if (superseded) {
            const Pending next = std::move(self->m_pending);
            self->m_hasPending = false;
            self->startExtraction(next.vertices, next.widthPixels, next.interactive,
                                  next.controlVertices);
        }

        // Re-enable the PV action first (same ordering as MomentMapController).
        if (self->m_onRunFinished) {
            self->m_onRunFinished();
        }

        if (!result.valid && (superseded || result.cancelled)) {
            return;   // the newer request will report for itself
        }
        if (!result.valid) {
            const QString message = result.errorMessage.isEmpty()
                    ? u"PV computation failed on the backend."_s
                    : result.errorMessage;

            DiagnosticsManager::instance()->publish(
                    DiagnosticsLevel::Warning, DiagnosticsCategory::Remote,
                    QStringLiteral("PvController"), message,
                    datasetId, sessionId, QStringLiteral("pv"));
            if (!interactive)
                QMessageBox::warning(self->m_parentWindow, u"PV Diagram"_s, message);
            if (auto *win = qobject_cast<QMainWindow *>(self->m_parentWindow)) {
                win->statusBar()->showMessage(message, 4000);
            }
            return;
        }

        if (self->m_onCompleted) {
            self->m_onCompleted(result);
        }
    });

    // The window's spectral axis now, taken here on the UI thread.
    const BackendSpectralChoice spectral = m_spectralChoice ? m_spectralChoice()
                                                            : BackendSpectralChoice{};
    const BackendSpectralRange range = m_spectralRange ? m_spectralRange()
                                                        : BackendSpectralRange{};
    watcher->setFuture(QtConcurrent::run(
            [backendUrl, datasetId, sessionId, backendToken,
             vertices, controlVertices, widthPixels, control, spectral, range]() -> RemotePvFetchResult {
                auto result = fetchRemotePv(backendUrl, datasetId, vertices, widthPixels,
                                            sessionId, backendToken, control.get(), spectral,
                                            range);
                // Embed the original request context so the callback can build
                // provenance strings without touching shared mutable state.
                result.capturedVertices    = vertices;
                result.capturedControlVertices = controlVertices;
                result.capturedWidthPixels = widthPixels;
                return result;
            }));
}
