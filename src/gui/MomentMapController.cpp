// MomentMapController.cpp
// Owns the moment-map computation flow that was previously split across
// vtkWindowCube.cpp: momentComputeWatcher connection, setMomentOrder(),
// configureMomentRequest(), describeMomentOrder(), describeMomentScope(),
// and formatMomentChannelRange().

#include "MomentMapController.h"
#include "ToolRowText.h"

#include "MomentToolBlock.h"
#include "ToolRunStrip.h"

#include "AnalysisParamStore.h"
#include "app/DiagnosticsManager.h"

#include <QFutureWatcher>
#include <QMainWindow>
#include <QPointer>
#include <QStatusBar>
#include <QtConcurrent>

#include <vtkImageData.h>

#include <algorithm>
#include <memory>
#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

// ─────────────────────────────────────────────────────────────────────────────
// MomentMapController
// ─────────────────────────────────────────────────────────────────────────────

MomentMapController::MomentMapController(
        const QString &filepath,
        const QString &backendUrl,
        const QString &datasetId,
        const QString &sessionId,
        const QString &backendToken,
        int depth,
        double initialThreshold,
        QWidget *parentWindow,
        std::function<void()> onRunFinished,
        std::function<void(const MomentMapComputeResult &,
                           const Config &,
                           const QString &,
                           const QString &)> onCompleted,
        QObject *parent)
    : QObject(parent)
    , m_filepath(filepath)
    , m_backendUrl(backendUrl)
    , m_datasetId(datasetId)
    , m_sessionId(sessionId)
    , m_backendToken(backendToken)
    , m_depth(depth)
    , m_parentWindow(parentWindow)
    , m_onRunFinished(std::move(onRunFinished))
    , m_onCompleted(std::move(onCompleted))
{
    m_currentConfig.thresholdValue = initialThreshold;
}

MomentMapController::~MomentMapController()
{
    if (m_busy && m_taskControl)
        m_taskControl->requestAbort();
}

void MomentMapController::cancel()
{
    if (m_busy && m_taskControl)
        m_taskControl->requestAbort();
}

bool MomentMapController::isBusy() const
{
    return m_busy;
}

void MomentMapController::setNoiseEstimate(double sigma, const QString &where)
{
    m_noiseSigma = sigma;
    m_noiseWhere = where;
    if (m_block)
        m_block->setNoiseEstimate(sigma, where);
}

double MomentMapController::displayScale() const
{
    return BackendClient::displayValueScale(m_datasetId);
}

void MomentMapController::rescaleThreshold(double factor)
{
    m_noiseSigma *= factor;
    if (m_currentConfig.maskEnabled && !m_currentConfig.thresholdAuto)
        m_currentConfig.thresholdValue *= factor;
    if (m_block)
        m_block->rescaleThreshold(factor);
}

void MomentMapController::closeSettings()
{
    if (!m_block)
        return;
    // Out of the Inspector first (the window releases its slot), then gone: the
    // next switch-on builds the block again from what was saved.
    QPointer<MomentToolBlock> block = m_block;
    emit settingsClosed();
    if (block)
        block->deleteLater();
    m_block.clear();
}

void MomentMapController::startComputation(int defaultOrder)
{
    // A tool that is already on keeps what the user typed: only the order is
    // chosen again, and the block is brought to the front. While a run is going
    // on the block is shown all the same, with Compute greyed.
    if (m_block) {
        m_block->setOrder(defaultOrder);
        emit settingsRequested(m_block);
        return;
    }
    this->showBlock(defaultOrder);
}

void MomentMapController::showBlock(int order)
{
    // Restore the channel range + mask last used for THIS dataset so the block
    // comes back with them across sessions (the order comes from the menu entry,
    // so it is NOT persisted).
    Config config = m_currentConfig;
    config.order = order;
    bool restored = false;
    config = visivo::moment::fromSaved(
            config, AnalysisParamStore().load(m_filepath, u"moment"_s), m_depth, &restored,
            this->displayScale());   // stored in the file's unit, shown in the unit of the window (#582)
    config.order = order;

    auto *block = new MomentToolBlock(m_depth, describeMomentScope(m_backendUrl), m_parentWindow);
    block->hide();   // the window mounts it
    m_block = block;
    block->attachRun(this->run());
    ++m_blockSession;
    if (m_noiseSigma > 0.0)
        block->setNoiseEstimate(m_noiseSigma, m_noiseWhere);
    block->setConfig(config);
    block->setRestored(restored);
    block->setBusy(m_busy);
    QObject::connect(block, &MomentToolBlock::computeRequested, this,
                     &MomentMapController::computeFromBlock);
    emit settingsRequested(block);
}

// Headless compute (no block): the scientific copilot builds a Config from its
// action parameters and computes+displays the moment via the same worker + the
// same onCompleted product-registration path as the interactive dialog.
void MomentMapController::startComputationHeadless(Config config)
{
    if (m_busy)
        return;
    const int maxCh = std::max(0, m_depth - 1);
    config.channelStart = std::clamp(config.channelStart, 0, maxCh);
    config.channelEnd = std::clamp(config.channelEnd, 0, maxCh);
    if (config.channelEnd < config.channelStart) {   // inverted range → full cube (defensive)
        config.channelStart = 0;
        config.channelEnd = std::max(1, m_depth) - 1;
    }
    m_currentConfig = config;
    AnalysisParamStore().save(m_filepath, u"moment"_s,
                              visivo::moment::toSaved(config, this->displayScale()));
    this->dispatch(config);
}

// Dispatch the async moment computation for an already-resolved Config. Shared by
// the interactive startComputation() and the headless copilot path.
void MomentMapController::dispatch(const Config &config, quint64 fromBlock)
{
    const int requestId = ++m_currentRequestId;

    if (auto *win = qobject_cast<QMainWindow *>(m_parentWindow)) {
        win->statusBar()->showMessage(u"Computing moment map..."_s);
    }

    m_busy = true;
    if (m_block)
        m_block->setBusy(true);
    m_taskControl = std::make_shared<visivo::BackendTaskControl>();
    ToolRun::Options runOptions;
    runOptions.control = m_taskControl;
    const quint64 runId = this->run()->begin(u"Computing the moment map"_s, runOptions);

    // Notify immediately so vtkWindowCube can disable moment actions.
    if (m_onRunFinished) {
        m_onRunFinished();
    }

    // Capture by value – safe across thread boundary and if window closes.
    const QString filepath     = m_filepath;
    const QString backendUrl   = m_backendUrl;
    const QString datasetId    = m_datasetId;
    const QString sessionId    = m_sessionId;
    const QString backendToken = m_backendToken;
    const std::shared_ptr<visivo::BackendTaskControl> control = m_taskControl;
    // The window's spectral axis now (issue #496), read on the UI thread.
    const BackendSpectralChoice spectral = m_spectralChoice ? m_spectralChoice()
                                                            : BackendSpectralChoice{};

    QPointer<MomentMapController> self(this);
    auto *watcher = new QFutureWatcher<MomentMapComputeResult>();
    QObject::connect(watcher, &QFutureWatcher<MomentMapComputeResult>::finished,
                     watcher, [self, watcher, requestId, runId, config, fromBlock]() {
        const auto result = watcher->result();
        watcher->deleteLater();

        if (!self) {
            return; // controller was destroyed while request was in-flight
        }

        if (requestId != self->m_currentRequestId) {
            return; // stale result from a superseded request – discard
        }
        self->m_busy = false;
        if (self->m_block)
            self->m_block->setBusy(false);

        // Re-enable moment actions first (same ordering as the original code).
        if (self->m_onRunFinished) {
            self->m_onRunFinished();
        }

        if (result.cancelled) {
            // Asked for by the user: said in the status bar and the log, not
            // raised as an error.
            self->m_lastError = u"MomentMap M%1: cancelled."_s.arg(config.order);
            self->run()->finish(runId, ToolRun::End::Cancelled,
                                u"Cancelled: no moment map was made."_s);
            if (auto *win = qobject_cast<QMainWindow *>(self->m_parentWindow))
                win->statusBar()->showMessage(u"Moment map cancelled. %1"_s.arg(result.errorMessage));
            DiagnosticsManager::instance()->publish(
                    DiagnosticsLevel::Info, DiagnosticsCategory::Scientific,
                    QStringLiteral("MomentMapController"),
                    u"Moment M%1 cancelled by the user. %2"_s.arg(config.order).arg(result.errorMessage),
                    self->m_datasetId, self->m_sessionId, QStringLiteral("moment"));
            return;
        }
        if (!result.valid || !result.imageData) {
            self->m_lastError = result.errorMessage.isEmpty()
                    ? u"MomentMap M%1: backend returned an error with no detail."_s.arg(config.order)
                    : u"MomentMap M%1: %2"_s.arg(config.order).arg(result.errorMessage);
            self->run()->finish(runId, ToolRun::End::Failed,
                                result.errorMessage.isEmpty() ? self->m_lastError
                                                              : result.errorMessage);
            if (auto *win = qobject_cast<QMainWindow *>(self->m_parentWindow)) {
                win->statusBar()->showMessage(self->m_lastError);
            }
            DiagnosticsManager::instance()->publish(
                    DiagnosticsLevel::Error, DiagnosticsCategory::Scientific,
                    QStringLiteral("MomentMapController"),
                    self->m_lastError, self->m_datasetId, self->m_sessionId,
                    QStringLiteral("moment"));
            return;
        }
        self->m_lastError.clear();
        self->run()->finish(runId, ToolRun::End::Done);
        DiagnosticsManager::instance()->publish(
                DiagnosticsLevel::Info, DiagnosticsCategory::Scientific,
                QStringLiteral("MomentMapController"),
                QStringLiteral("Moment M%1 computed (channels %2-%3, mask=%4, threshold=%5).")
                        .arg(config.order)
                        .arg(config.channelStart)
                        .arg(config.channelEnd)
                        .arg(config.maskEnabled ? QStringLiteral("on") : QStringLiteral("off"))
                        .arg(config.thresholdValue, 0, 'g', 6),
                self->m_datasetId, self->m_sessionId, QStringLiteral("moment"));

        // Build provenance strings (pure string work – no UI access needed here).
        // vtkWindowCube's onCompleted lambda appends the two WCS-specific fields
        // (spectralAxisTitle, currentWcsFrameLabel) that require window state.
        const QString maskSummary = describeMask(config);
        const QString unitLabel = result.momentUnit.isEmpty() ? u"-"_s : result.momentUnit;

        const QString summary =
                u"Moment map: %1 | Unit: %2 | Ch: %3 | Mask: %4 | Scope: %5"_s
                        .arg(describeMomentOrder(config.order))
                        .arg(unitLabel)
                        .arg(formatMomentChannelRange(config))
                        .arg(maskSummary)
                        .arg(describeMomentScope(self->m_backendUrl));

        // The caller (vtkWindowCube) appends "\nAxis 3 semantics: …\nWCS frame: …"
        // to complete the tooltip, using spectralAxisTitle() / currentWcsFrameLabel().
        const QString details =
                u"Moment type: %1\n"
                u"Unit: %2\n"
                u"Intensity unit: %3\n"
                u"Spectral axis: %4 [%5]\n"
                u"Channel range: %6\n"
                u"Mask: %7\n"
                u"Threshold: %8\n"
                u"NaN/blanking: excluded from computation\n"
                u"Valid-pixel policy: only finite unmasked voxels contribute\n"
                u"Source scope: %9"_s
                        .arg(describeMomentOrder(config.order))
                        .arg(unitLabel)
                        .arg(result.bunit.isEmpty() ? u"-"_s : visivo::units::prettyUnit(result.bunit))
                        .arg((result.spectralAxisType.isEmpty() ? u"-"_s
                                                                : result.spectralAxisType)
                             + (result.spectralFrame.isEmpty()
                                        ? QString()
                                        : u" (%1)"_s.arg(result.spectralFrame)))
                        .arg(result.spectralAxisUnit.isEmpty() ? u"-"_s
                                                               : result.spectralAxisUnit)
                        .arg(formatMomentChannelRange(config))
                        .arg(config.maskEnabled ? u"enabled"_s : u"none"_s)
                        .arg(config.maskEnabled
                                     ? (config.thresholdAuto
                                                ? u"auto (≈ 3σ, from MAD)"_s
                                                : QString::number(config.thresholdValue, 'g', 8))
                                     : u"n/a"_s)
                        .arg(describeMomentScope(self->m_backendUrl));

        if (self->m_onCompleted) {
            self->m_onCompleted(result, config, summary, details);
        }
        // Last, so nothing the result opened can re-light the button (#969).
        if (ToolRowText::runReleasesTool(fromBlock, self->m_block ? self->m_blockSession : 0))
            emit self->blockRunFinished();
    });

    watcher->setFuture(QtConcurrent::run(
            &computeMomentMap,
            MomentMapComputeRequest{ filepath,
                                     datasetId,
                                     backendUrl,
                                     sessionId,
                                     backendToken,
                                     config.order,
                                     config.channelStart,
                                     config.channelEnd,
                                     config.maskEnabled,
                                     config.thresholdValue,
                                     config.thresholdAuto,
                                     control,
                                     spectral }));
}

// ─────────────────────────────────────────────────────────────────────────────
// Compute pressed in the Inspector block
// ─────────────────────────────────────────────────────────────────────────────

void MomentMapController::computeFromBlock()
{
    if (!m_block || m_busy)
        return;   // the sheet is not modal: one run at a time
    if (m_startBlocker) {
        const QString reason = m_startBlocker();
        if (!reason.isEmpty()) {
            m_block->setStatus(reason, /*error=*/true);
            return;
        }
    }
    Config config;
    QString problem;
    if (!m_block->config(&config, &problem)) {
        m_block->setStatus(problem, /*error=*/true);
        return;
    }
    m_block->setStatus({});

    m_currentConfig = config;
    AnalysisParamStore().save(m_filepath, u"moment"_s,
                              visivo::moment::toSaved(config, this->displayScale()));

    emit this->computationStarted(config);
    // The run's Cancel aborts the task; the run's end ends the strip. The tool can be
    // switched off while the moment runs: the window's status bar then shows the run. A
    // second Compute meanwhile is refused above.
    this->dispatch(config, m_blockSession);
}

ToolRun *MomentMapController::run()
{
    if (!m_run) {
        m_run = new ToolRun(this);
        if (auto *window = qobject_cast<QMainWindow *>(m_parentWindow))
            ToolRunStrip::inStatusBar(window, m_run, ToolRunStrip::Role::Fallback);
    }
    return m_run;
}

// ─────────────────────────────────────────────────────────────────────────────
// Static string helpers – moved from vtkWindowCube
// ─────────────────────────────────────────────────────────────────────────────

QString MomentMapController::describeMask(const Config &config)
{
    if (!config.maskEnabled)
        return u"none"_s;
    if (config.thresholdAuto)
        return u"auto (≈ 3σ)"_s;
    QString text = u">= %1"_s.arg(config.thresholdValue, 0, 'g', 8);
    if (!config.thresholdSource.isEmpty())
        text += u" (%1)"_s.arg(config.thresholdSource);
    return text;
}

QString MomentMapController::describeMomentOrder(int order)
{
    switch (order) {
    case 0:  return u"Moment 0 (Integrated intensity)"_s;
    case 1:  return u"Moment 1 (Intensity-weighted coordinate)"_s;
    // σ, not σ². The backend funnels every order-2 map through one function that
    // returns sqrt(variance) by default, matching CASA immoments, CARTA and
    // SoFiA, and the client never sets the moment2_variance flag that would keep
    // the raw variance — so these two labels said the opposite of what the user
    // was handed, and contradicted the copilot's own description of M2.
    // "Spectral", not "Velocity": the backend works in the cube's native
    // spectral coordinate and converts nothing, so on a CTYPE3=FREQ cube this
    // map is a frequency dispersion.
    case 2:  return u"Moment 2 (Spectral dispersion σ)"_s;
    case 3:  return u"Moment 3 (Skewness)"_s;
    case 4:  return u"Moment 4 (Excess kurtosis)"_s;
    case 5:  return u"Moment 5 (5th-order diagnostic)"_s;
    case 6:  return u"Moment 6 (RMS)"_s;
    case 8:  return u"Moment 8 (Maximum)"_s;
    case 10: return u"Moment 10 (Minimum)"_s;
    default: return u"Moment %1"_s.arg(order);
    }
}

QString MomentMapController::describeMomentScope(const QString &backendUrl)
{
    return visivo::momentScopeLabel(visivo::backendIsLocal(backendUrl));
}

QString MomentMapController::formatMomentChannelRange(const Config &config)
{
    return u"%1..%2"_s.arg(config.channelStart + 1).arg(config.channelEnd + 1);
}
