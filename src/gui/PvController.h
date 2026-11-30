#ifndef PvController_h
#define PvController_h

// ---------------------------------------------------------------------------
// PvController
//
// Owns the backend fetch + data decoding for a single PV (position-velocity)
// diagram extraction request:
//   1. Receive a polyline (vertices + width) from vtkWindowCube
//   2. Dispatch fetchRemotePv() off the UI thread via QFutureWatcher
//   3. On completion: call onRunFinished() so the cube window can re-enable
//      the PV action, then call onCompleted() with the RemotePvFetchResult
//      (success) or log + show errors directly (failure)
//
// Dependencies injected at construction time:
//   - backend context (backendUrl, datasetId, sessionId, backendToken)
//   - parent widget (for QMessageBox parent + status-bar access)
//   - onRunFinished: called immediately after dispatch starts (to disable
//     action) and again when the watcher finishes (to re-enable it)
//   - onCompleted: called only on success; vtkWindowCube uses the result to
//     build spectral axis values, provenance strings, and populate
//     PvDiagramWidget
//
// vtkWindowCube retains:
//   - all VTK overlay actors and interaction state (pvPolylineVertices,
//     pvWidthPixels, pvModeActive, pvDragging, pvValid, pvCursorValid)
//   - setPvModeActive(), finalizePvInteraction(), updatePvFromDisplayPosition(),
//     refreshPvOverlay(), clearPv()
//   - pvSampledPath(), pvLocalNormalForSample()   (used by refreshPvOverlay)
//   - PvDiagramWidget ownership and population
//   - extractCurrentPvDiagram() as a thin wrapper that validates state then
//     calls startExtraction()
// ---------------------------------------------------------------------------

#include "PvTypes.h"
#include "app/BackendClient.h"

#include <QObject>

#include <array>
#include <functional>
#include <memory>
#include <vector>

class QWidget;
namespace visivo {
struct BackendTaskControl;
}

class PvController : public QObject
{
    Q_OBJECT

public:
    // onRunFinished – called when the watcher transitions busy state:
    //   • once just after dispatch begins  (so the PV action is disabled)
    //   • once when the watcher finishes   (so it can be re-enabled)
    //
    // onCompleted – called only on successful extraction with the fully
    //   decoded RemotePvFetchResult (including capturedVertices /
    //   capturedWidthPixels so provenance strings can be built without
    //   depending on shared mutable state in vtkWindowCube).
    explicit PvController(
            const QString &backendUrl,
            const QString &datasetId,
            const QString &sessionId,
            const QString &backendToken,
            QWidget *parentWindow,
            std::function<void()> onRunFinished,
            std::function<void(const RemotePvFetchResult &)> onCompleted,
            QObject *parent = nullptr);
    // Stops the task under way on the backend: nobody is left to show it.
    ~PvController() override;

    // Stops the PV under way on the backend and drops any queued one; its
    // result is not shown. For a window that is closing: it waits for the
    // run to end, which this makes immediate.
    void cancel();

    // True while an async PV extraction is in progress.
    // Queried by vtkWindowCube::isBusy() and
    // updateBackendDerivedActionsAvailability().
    bool isBusy() const;

public slots:
    // Dispatches the async fetch. While one runs, a new request is QUEUED and
    // replaces any request already queued, and the one running is cancelled
    // on the backend: the latest path wins, so editing a path live never piles
    // up computations nor loses the final shape.
    // @p interactive: an error goes to the status bar instead of a message box
    // (a live edit must not throw a dialog at every intermediate shape).
    // @p controlVertices: the vertices the user placed when @p vertices is a
    // smooth curve through them; empty when the path is its own control path.
    void startExtraction(const std::vector<std::array<double, 2>> &vertices,
                         int widthPixels, bool interactive = false,
                         const std::vector<std::array<double, 2>> &controlVertices = {});

    /// The part of the band the diagram covers (issue #520), asked of the window
    /// each time a run starts. Without one: the whole band.
    void setSpectralRangeProvider(std::function<BackendSpectralRange()> provider)
    {
        m_spectralRange = std::move(provider);
    }

    /// The spectral axis the diagram's coordinates are given in (issue #496),
    /// asked of the window each time a run starts. Without one: the file's own.
    void setSpectralChoiceProvider(std::function<BackendSpectralChoice()> provider)
    {
        m_spectralChoice = std::move(provider);
    }

private:
    const QString m_backendUrl;
    const QString m_datasetId;
    const QString m_sessionId;
    const QString m_backendToken;
    QWidget *m_parentWindow;
    std::function<void()> m_onRunFinished;
    std::function<void(const RemotePvFetchResult &)> m_onCompleted;
    std::function<BackendSpectralChoice()> m_spectralChoice;
    std::function<BackendSpectralRange()> m_spectralRange;

    bool m_busy{ false };
    // The run under way: shared with its worker, which follows the backend
    // task and sends the cancellation when asked.
    std::shared_ptr<visivo::BackendTaskControl> m_control;
    struct Pending
    {
        std::vector<std::array<double, 2>> vertices;
        int widthPixels{ 1 };
        bool interactive{ false };
        std::vector<std::array<double, 2>> controlVertices;
    };
    bool m_hasPending{ false };
    Pending m_pending;
};

#endif // PvController_h
