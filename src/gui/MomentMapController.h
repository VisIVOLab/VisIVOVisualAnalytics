#ifndef MomentMapController_h
#define MomentMapController_h

// ---------------------------------------------------------------------------
// MomentMapController
//
// Owns the full moment-map computation flow extracted from vtkWindowCube:
//   1. Offer the parameters in the Inspector (MomentToolBlock, issue #685); the
//      block's Compute button starts the run
//   2. Dispatch async computeMomentMap() via QFutureWatcher
//   3. On completion: call onRunFinished() so the cube window can
//      re-enable moment actions, then call onCompleted() with the result
//      and pre-built provenance strings for the cube window to apply
//
// Dependencies injected at construction time:
//   - dataset/backend context (filepath, backendUrl, datasetId, …)
//   - cube spectral depth (for channel-range pre-fill in the dialog)
//   - initial threshold value (used as default mask threshold)
//   - parent widget (dialog parent + status-bar access)
//   - onRunFinished callback: called both immediately after dispatch starts
//     (to refresh action availability) and when the watcher finishes
//   - onCompleted callback: called on success with the result, the config
//     that was used, and pre-built provenance summary/details strings;
//     vtkWindowCube uses these to apply the rendering and update the label
//
// vtkWindowCube retains:
//   - applyMomentMapResult()   (VTK rendering – too entangled to move)
//   - updateMomentProvenancePanel()  (reads a QLabel pointer)
//   - setMomentActionsEnabled() / updateBackendDerivedActionsAvailability()
//   - showPersistentStatusMessage() / clearPersistentStatusMessage()
//   - setMomentOrder() as a thin wrapper (adds the cross-system isBusy guard)
// ---------------------------------------------------------------------------

#include "app/BackendWording.h"
#include "BackendLocality.h"
#include "MomentMapComputeTask.h"
#include "MomentParams.h"

#include <QObject>
#include <QPointer>

#include <functional>
#include <memory>

class QWidget;
class ToolRun;
class MomentToolBlock;

class MomentMapController : public QObject
{
    Q_OBJECT

public:
    // The parameters of one moment map (MomentParams.h, where they are unit-tested);
    // the name stays for the callers that take it from here.
    using Config = visivo::moment::Config;

    // onRunFinished – called when the watcher transitions busy state:
    //   • once just after dispatch begins  (so actions are disabled immediately)
    //   • once when the watcher finishes   (so actions are re-enabled)
    //
    // onCompleted – called on successful completion with:
    //   result           – the full MomentMapComputeResult from the worker
    //   config           – the Config that was passed to the worker
    //   provenanceSummary – short one-liner for the status-bar label
    //   provenanceDetails – full multi-line tooltip string
    //   (note: vtkWindowCube appends spectralAxisTitle/wcsFrameLabel to details)
    explicit MomentMapController(
            const QString &filepath,
            const QString &backendUrl,
            const QString &datasetId,
            const QString &sessionId,
            const QString &backendToken,
            int depth,
            double initialThreshold,
            QWidget *parentWindow,
            std::function<void()> onRunFinished,
            std::function<void(const MomentMapComputeResult &result,
                               const Config &config,
                               const QString &provenanceSummary,
                               const QString &provenanceDetails)> onCompleted,
            QObject *parent = nullptr);

    /// Aborts a run still in flight: the cube window is going away, nobody will
    /// read the result, and the backend task is cancelled rather than left to
    /// hold a compute slot for tens of minutes.
    ~MomentMapController() override;

    // True while an async moment computation is in progress.
    // Queried by vtkWindowCube::isBusy() and updateBackendDerivedActionsAvailability().
    bool isBusy() const;
    /// Stop the moment under way on the backend, for a window that is closing:
    /// its result would have nowhere to go. The run then ends as cancelled.
    void cancel();

    // The configuration of the last run started from the Inspector block.
    // Valid only after a run has started (isBusy() == true).
    const Config &lastAcceptedConfig() const { return m_currentConfig; }

    // Error message from the most recent failed computation.
    // Empty if the last computation succeeded or none has run yet.
    const QString &lastError() const { return m_lastError; }

    // Stateless provenance-string formatters (used by the Inspector › Provenance
    // params too, so exposed publicly — §3.0b).
    static QString describeMomentOrder(int order);
    static QString describeMomentScope(const QString &backendUrl);
    /// The mask, as provenance says it: none, auto, or the threshold and its source.
    static QString describeMask(const Config &config);

    /// The session's noise estimate (Tools › Estimate Noise): offered in the
    /// Inspector block as the mask threshold, 3σ, so σ is measured once and used here.
    void setNoiseEstimate(double sigma, const QString &where);

    /// Asked before a run from the block starts: a reason it cannot (the cube is
    /// still loading), or empty. The block shows the reason; nothing starts.
    void setStartBlocker(std::function<QString()> blocker) { m_startBlocker = std::move(blocker); }

    /// Take the block out of the Inspector (the tool was switched off in Tools).
    /// The next startComputation() builds a fresh one.
    void closeSettings();

    /// The brightness unit shown changed by @p factor (issue #582): a manual mask
    /// threshold, in that unit, keeps its physical value.
    /// The block in the Inspector, when the tool is on, follows: its threshold box
    /// and the noise threshold it offers.
    void rescaleThreshold(double factor);

    /// The spectral axis M1/M2 are computed on (issue #496: WCS > Spectral
    /// Axis), asked of the window each time a run starts. Without one: the
    /// file's own axis.
    void setSpectralChoiceProvider(std::function<BackendSpectralChoice()> provider)
    {
        m_spectralChoice = std::move(provider);
    }

signals:
    /// A computation has actually STARTED (Compute pressed and validated), with
    /// the accepted config. The settings window is non-modal now, so the caller
    /// cannot learn this by checking isBusy() right after opening it — which is
    /// what requestMomentMode() and setMomentOrder() used to do, and why the
    /// Computing card and the start diagnostics stopped happening.
    void computationStarted(const MomentMapController::Config &config);
    /// The parameters block is ready and wants to be on screen: the cube window
    /// mounts it in the Inspector's Parameters tab.
    void settingsRequested(QWidget *block);
    /// The block is gone (closeSettings()): the window releases its slot.
    void settingsClosed();
    /// A run started from the block that is still on screen has produced its map: the tool
    /// has nothing left to ask. Not emitted for a headless run, a failed one, or one whose
    /// block was closed (and maybe made again) meanwhile.
    void blockRunFinished();

public slots:
    // Shows the parameters in the Inspector with defaultOrder selected (the block's
    // Compute button then dispatches the async computation).  Safe to call while a
    // run is going on: the block is only shown, Compute stays greyed.
    void startComputation(int defaultOrder);

    // Compute + display a moment map WITHOUT the block, from an explicit Config
    // (the scientific copilot's compute_moment action). Channels are clamped to
    // the cube depth; an empty range means the full cube. Same worker + product
    // registration path as the interactive flow.
    void startComputationHeadless(Config config);

private:
    std::function<BackendSpectralChoice()> m_spectralChoice;
    /// What the brightness unit shown multiplies the file's values by: the
    /// threshold is kept in the file's unit between sessions (issue #582).
    double displayScale() const;
    double m_noiseSigma{ 0.0 };   ///< 0: no estimate this session
    QString m_noiseWhere;
    /// async compute for a resolved Config (shared). @p fromBlock: the session number of the
    /// block the run was started from, 0 for a headless run (see ToolRowText::runReleasesTool).
    void dispatch(const Config &config, quint64 fromBlock = 0);
    /// Compute pressed in the block: validate, remember the parameters for this
    /// cube, raise the progress sheet and dispatch. The block stays on screen and
    /// is ready for the next set of parameters.
    void computeFromBlock();
    void showBlock(int order);
    std::function<QString()> m_startBlocker;
    static QString formatMomentChannelRange(const Config &config);

    const QString m_filepath;
    const QString m_backendUrl;
    const QString m_datasetId;
    const QString m_sessionId;
    const QString m_backendToken;
    const int m_depth;
    QWidget *m_parentWindow;
    std::function<void()> m_onRunFinished;
    std::function<void(const MomentMapComputeResult &,
                       const Config &,
                       const QString &,
                       const QString &)> m_onCompleted;

    Config m_currentConfig;
    int m_currentRequestId{ 0 };
    bool m_busy{ false };
    ToolRun *run();
    /// The run in flight, shown in the block (or, with the tool off, in the window's status
    /// bar); made on first use. Its Cancel aborts m_taskControl. See ToolRunStrip.h.
    ToolRun *m_run{ nullptr };
    /// Abort + phase of the run in flight, shared with its worker and sheet.
    /// A new one per run, so a superseded run's abort cannot hit the next.
    std::shared_ptr<visivo::BackendTaskControl> m_taskControl;
    /// The parameters block, alive while the tool is on in Tools.
    QPointer<MomentToolBlock> m_block;
    quint64 m_blockSession{ 0 };   ///< bumped for each block made: tells a run which block it began in
    QString m_lastError;
};

#endif // MomentMapController_h
