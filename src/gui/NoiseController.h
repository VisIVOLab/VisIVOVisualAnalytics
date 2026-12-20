#ifndef NoiseController_h
#define NoiseController_h

// ---------------------------------------------------------------------------
// NoiseController
//
// Owns the full noise-estimation flow for a single cube viewer:
//   1. Offer the region in the Inspector (NoiseRegionBlock, issue #685)
//   2. Validate the region when Estimate is pressed
//   3. Dispatch async BackendClient::requestNoise() via QFutureWatcher
//   4. On completion: log via DiagnosticsManager, show result dialog,
//      update cube status bar, call back into vtkWindowCube for
//      action-availability refresh
//
// Dependencies injected at construction time:
//   - dataset identifiers (backendUrl, datasetId, sessionId, backendToken)
//   - cube spatial + spectral dimensions (for dialog pre-fill)
//   - parent widget (for dialog ownership and status-bar access)
//   - a callback invoked after every run completes (succeeded or failed)
//     so vtkWindowCube can refresh action availability
//
// vtkWindowCube retains:
//   - ownership (NoiseController is a member)
//   - the QAction* that triggers startEstimation()
//   - action enable/disable logic in updateBackendDerivedActionsAvailability()
//     which queries isBusy()
//
// ---------------------------------------------------------------------------

#include "CubeNoiseTypes.h"

#include <QObject>
#include <QPointer>
#include <array>
#include <QPointer>

#include <functional>

// Forward declarations
class QWidget;
class NoiseRegionBlock;
class ToolRun;

// ---------------------------------------------------------------------------

class NoiseController : public QObject
{
    Q_OBJECT

public:
    // All dataset-level context is captured at construction time and never
    // changes during the lifetime of the controller.
    explicit NoiseController(
            // Backend context
            const QString &backendUrl,
            const QString &datasetId,
            const QString &sessionId,
            const QString &backendToken,
            // Cube dimensions (for the block's limits)
            int width,
            int height,
            int depth,
            // UI parent (block parent + status bar)
            QWidget *parentWindow,
            // Called after every run (success or failure) so the cube window
            // can refresh action-availability.
            std::function<void()> onRunFinished,
            QObject *parent = nullptr);

    // Returns true while an async noise estimation is in progress.
    // vtkWindowCube queries this inside updateBackendDerivedActionsAvailability().
    bool isBusy() const;

    /// Where a finished estimate's result window goes. The cube window puts it as a tab of its
    /// results row (#948); with no host it is shown as a window of its own. The host takes
    /// ownership: closing the tab deletes the dialog, which clears the preview overlay.
    void setResultHost(std::function<void(QWidget *)> host) { m_resultHost = std::move(host); }

signals:
    /// A completed estimate, ready to be recorded as a product.
    ///
    /// σ is the number the rest of the session is built on — moment-map
    /// thresholds, isosurface levels, mask cut-offs — but it used to exist only
    /// inside a WA_DeleteOnClose result dialog, so closing that window lost it
    /// and the only way back was to re-run the tool. Session Data is where a
    /// tool's output belongs (the region tools already fold their statistics
    /// into a product's Provenance), so the controller announces the result and
    /// the cube window registers it. @p stableKey identifies the region+channel
    /// range, so re-running the SAME selection updates its row in place while a
    /// different selection adds one.
    void noiseProvenanceReady(const QString &stableKey, const QString &label,
                              const QVariantMap &params);

    /// The estimate as the number the other tools use: σ (the median of the
    /// per-channel σ = 1.4826·MAD) and where it was measured, for their labels.
    void noiseEstimated(double sigma, const QString &where);

    /// The region block is ready and wants to be on screen: the cube window
    /// mounts it in the Inspector's Parameters tab.
    void settingsRequested(QWidget *block);
    /// The block is gone (closeSettings()): the window releases its slot.
    void settingsClosed();

    /// An estimate started from the block on screen has landed and its result window is up.
    /// The tool has nothing left to ask: the window releases its button. The block's close
    /// does not clear the region overlay, which the result window now owns. Not emitted for
    /// a failed run, or one whose block was closed (and maybe made again) meanwhile.
    void estimateShown();

    /// The recipe of the result window just shown, so the product can put the
    /// same window back on screen later (ToolResultDialog::makeRecord). Emitted
    /// immediately before noiseProvenanceReady's product is registered.
    void noiseResultViewReady(const QVariantMap &record);

public slots:
    // Called when Estimate Noise is switched on in Tools: puts the region block
    // in the Inspector (the block's Estimate button launches the estimation).
    void startEstimation();
    /// Take the block out of the Inspector (the tool was switched off) and clear
    /// the region overlays it drew.
    void closeSettings();

private:
    /// Run one estimate for the region currently set in @p block. The block
    /// stays on screen throughout.
    void runEstimate(NoiseRegionBlock *block);
    /// Clear the cube's region overlay only if @p generation is still the one on
    /// screen. Both the settings block and each result window can outlive the
    /// estimate that drew the overlay, so neither may clear it unconditionally.
    void clearPreviewIfCurrent(quint64 generation);
    /// Clears the overlay (as clearPreviewIfCurrent) when @p dlg closes; a result reopened from
    /// Session Data takes over the watch from the window it replaced.
    void watchResultForPreview(QWidget *dlg, quint64 generation);
    void showResult(const CubeNoiseEstimateResult &result);

    const QString m_backendUrl;
    const QString m_datasetId;
    const QString m_sessionId;
    const QString m_backendToken;
    const int m_width;
    const int m_height;
    const int m_depth;
    QWidget *m_parentWindow;
    std::function<void()> m_onRunFinished;
    std::function<void(QWidget *)> m_resultHost;

    bool m_busy{ false };
    /// Bumped by every estimate; whoever wants to clear the overlay must still
    /// hold the current value.
    quint64 m_previewGeneration{ 0 };
    quint64 m_blockSession{ 0 };          ///< bumped for each block made (ToolRowText::runReleasesTool)
    bool m_blockDrewPreview{ false };     ///< the block on screen has painted the region overlay
    // The newest result window and the box it shows: a block opened over it and closed without
    // a run puts that box back instead of wiping it.
    QPointer<QWidget> m_resultDialog;
    std::array<int, 6> m_resultRegion{};
    quint64 m_resultGeneration{ 0 };
    /// The region block, alive while the tool is on in Tools, and the run its strip shows
    /// (made on first use; with the tool off the window's status bar shows it).
    QPointer<NoiseRegionBlock> m_regionBlock;
    ToolRun *m_run{ nullptr };
    ToolRun *run();
};

#endif // NoiseController_h
