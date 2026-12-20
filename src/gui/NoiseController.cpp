// NoiseController.cpp
// Owns the noise-estimation flow that was previously split across
// vtkWindowCube.cpp: fetchRemoteNoise() free function, noiseEstimateWatcher
// connection, startNoiseEstimation(), and showNoiseEstimateResult().

#include "NoiseController.h"
#include "ToolRowText.h"

#include "ToolRunStrip.h"

#include "AnalysisParamStore.h"
#include "CubeNoiseTypes.h"
#include "NoiseRegionBlock.h"
#include "ToolResultDialog.h"
// vtkWindowCube is included in the .cpp (not the .h) so the controller's
// header stays decoupled. We need the full type here to qobject_cast the
// parent widget for the live preview-rectangle hookup.
#include "vtkWindowCube.h"
#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"

#include <QFutureWatcher>
#include <QMainWindow>
#include <QPointer>
#include <QStatusBar>
#include <QtConcurrent>

#include <algorithm>

#include <array>
#include <cmath>
#include <limits>
#include <numeric>

using namespace Qt::StringLiterals;

// ─────────────────────────────────────────────────────────────────────────────
// Free worker function – called off the UI thread by QtConcurrent::run.
// No captures that could dangle; all inputs are value-copied by the lambda.
// ─────────────────────────────────────────────────────────────────────────────
static CubeNoiseEstimateResult runNoiseRequest(const QString &backendUrl,
                                               const QString &datasetId,
                                               const QString &sessionId,
                                               const QString &backendToken,
                                               int x0, int x1,
                                               int y0, int y1,
                                               int channelStart,
                                               int channelEnd)
{
    CubeNoiseEstimateResult result;

    BackendClient client(backendUrl, backendToken);
    client.setSessionId(sessionId);

    const auto response =
            client.requestNoise(datasetId, x0, x1, y0, y1, channelStart, channelEnd);

    if (!response.valid) {
        result.errorMessage =
                response.error.isEmpty() ? u"Backend noise estimation failed."_s
                                         : response.error;
        return result;
    }

    result.valid         = true;
    result.channelStart  = response.channelStart;
    result.channelEnd    = response.channelEnd;
    result.numChannels   = response.numChannels;
    result.mad           = response.mad;
    result.sigma         = response.sigma;
    result.x0            = response.x0;
    result.x1            = response.x1;
    result.y0            = response.y0;
    result.y1            = response.y1;
    result.blankFraction = response.blankFraction;
    return result;
}

// ─────────────────────────────────────────────────────────────────────────────
// NoiseController
// ─────────────────────────────────────────────────────────────────────────────

NoiseController::NoiseController(const QString &backendUrl, const QString &datasetId,
                                 const QString &sessionId, const QString &backendToken,
                                 int width, int height, int depth,
                                 QWidget *parentWindow,
                                 std::function<void()> onRunFinished,
                                 QObject *parent)
    : QObject(parent)
    , m_backendUrl(backendUrl)
    , m_datasetId(datasetId)
    , m_sessionId(sessionId)
    , m_backendToken(backendToken)
    , m_width(width)
    , m_height(height)
    , m_depth(depth)
    , m_parentWindow(parentWindow)
    , m_onRunFinished(std::move(onRunFinished))
{
}

bool NoiseController::isBusy() const
{
    return m_busy;
}

void NoiseController::startEstimation()
{
    // The block STAYS ON SCREEN across the estimate: Estimate does not close it,
    // and when the numbers land it is there to sample another region. Switching
    // the tool on again only brings it to the front.
    if (m_regionBlock) {
        emit settingsRequested(m_regionBlock);
        return;
    }
    auto *blockPtr = new NoiseRegionBlock(m_width, m_height, m_depth, m_parentWindow);
    blockPtr->hide();   // the window mounts it
    m_regionBlock = blockPtr;
    blockPtr->attachRun(this->run());
    ++m_blockSession;
    m_blockDrewPreview = false;
    NoiseRegionBlock &dlg = *blockPtr;
    // A run started before the tool was switched off may still be going: the
    // new block must not offer an Estimate that runEstimate() would refuse.
    blockPtr->setBusy(m_busy);

    // Live preview overlays (amber rectangle on the 2D slice + amber semi-
    // transparent box inside the 3D volume): connect the block's
    // regionPreviewChanged signal to the cube viewer's preview slot so the
    // user sees their selection in both views while tuning the spinboxes.
    // qobject_cast is safe here — m_parentWindow is the cube viewer that
    // owns this controller. If the parent ever isn't a cube window (no
    // current case), the cast yields null and the connect is a no-op.
    auto *cube = qobject_cast<vtkWindowCube *>(m_parentWindow);
    if (cube) {
        QObject::connect(&dlg, &NoiseRegionBlock::regionPreviewChanged, cube,
                         [this, cube, blockPtr](int x0, int x1, int y0, int y1, int c0, int c1) {
                             // The block now owns the overlay (a newer owner than any result
                             // window): closing it clears what it drew, or puts that window's
                             // box back (closeSettings).
                             if (!m_blockDrewPreview) {
                                 m_blockDrewPreview = true;
                                 ++m_previewGeneration;
                             }
                             // Claim the shared overlay: the crop and mask windows
                             // draw the same box, and whoever is editing owns it.
                             cube->claimRegionPreview(blockPtr);
                             cube->setNoiseRegionPreview(x0, x1, y0, y1, c0, c1);
                         });
        // Restore the noise region last used for this dataset (if any).
        const QVariantMap saved =
                AnalysisParamStore().load(cube->datasetPersistKey(), u"noise"_s);
        // Require the full set so a truncated/old settings file doesn't silently
        // default missing axes to 0.
        const bool haveSaved = saved.contains(u"x0"_s) && saved.contains(u"x1"_s)
                && saved.contains(u"y0"_s) && saved.contains(u"y1"_s)
                && saved.contains(u"chStart"_s) && saved.contains(u"chEnd"_s);
        if (const auto box = cube->selectedRegionPixelBox()) {
            // A region selected in the window (issue #341) is where the user
            // is looking: its bounding box is the spatial box, and the
            // channels stay as last used (all of them the first time).
            const int c0 = haveSaved ? saved.value(u"chStart"_s).toInt() : 0;
            const int c1 = haveSaved ? saved.value(u"chEnd"_s).toInt() : std::max(0, m_depth - 1);
            dlg.setRegion((*box)[0], (*box)[1], (*box)[2], (*box)[3], c0, c1,
                          u"Spatial box from the selected region's bounds."_s);
        } else if (haveSaved) {
            dlg.setRegion(saved.value(u"x0"_s).toInt(), saved.value(u"x1"_s).toInt(),
                          saved.value(u"y0"_s).toInt(), saved.value(u"y1"_s).toInt(),
                          saved.value(u"chStart"_s).toInt(), saved.value(u"chEnd"_s).toInt());
        }
    }

    QObject::connect(blockPtr, &NoiseRegionBlock::estimateRequested, this,
                     [this, blockPtr]() { this->runEstimate(blockPtr); });
    emit settingsRequested(blockPtr);
}

void NoiseController::closeSettings()
{
    if (!m_regionBlock)
        return;
    // Switching the tool off clears the preview overlays; running an estimate
    // keeps them, because the user is still looking at the region they sampled.
    QPointer<NoiseRegionBlock> block = m_regionBlock;
    emit settingsClosed();
    if (block)
        block->deleteLater();
    m_regionBlock.clear();
    // Only what this block drew goes. If a result window is still open, the box it shows
    // comes back (the block painted over it when it opened on the saved region); a block that
    // drew nothing, or whose estimate landed (the result owns the box), leaves the overlay alone.
    if (m_blockDrewPreview) {
        m_blockDrewPreview = false;
        auto *cube = qobject_cast<vtkWindowCube *>(m_parentWindow);
        if (m_resultDialog && cube) {
            cube->setNoiseRegionPreview(m_resultRegion[0], m_resultRegion[1], m_resultRegion[2],
                                        m_resultRegion[3], m_resultRegion[4], m_resultRegion[5]);
            m_previewGeneration = m_resultGeneration;   // its closing clears the box again
        } else {
            this->clearPreviewIfCurrent(m_previewGeneration);
        }
    }
}

void NoiseController::runEstimate(NoiseRegionBlock *block)
{
    using namespace Qt::StringLiterals;
    if (!block || m_busy)
        return;
    auto *cube = qobject_cast<vtkWindowCube *>(m_parentWindow);
    NoiseRegionBlock &dlg = *block;

    // Normalise here rather than trusting the widgets' order, and refuse an
    // inverted range outright: the block's own Estimate button is gated on
    // validity, but this is the function that PERSISTS the region and sends it
    // to the backend, so it does its own checking.
    const int x0 = std::min(dlg.x0(), dlg.x1());
    const int x1 = std::max(dlg.x0(), dlg.x1());
    const int y0 = std::min(dlg.y0(), dlg.y1());
    const int y1 = std::max(dlg.y0(), dlg.y1());
    const int channelStart = std::min(dlg.channelStart(), dlg.channelEnd());
    const int channelEnd   = std::max(dlg.channelStart(), dlg.channelEnd());
    if (x0 > x1 || y0 > y1 || channelStart > channelEnd) {
        block->setStatus(u"The selected region is empty. Check the X, Y and channel ranges."_s,
                          /*error=*/true);
        return;
    }

    block->setStatus({});
    // The block this run began in, as a session number: 0 once that block is gone (#969).
    const quint64 startedIn = block == m_regionBlock ? m_blockSession : 0;
    // Remember this region for the dataset so the block comes back pre-filled.
    if (cube) {
        AnalysisParamStore().save(cube->datasetPersistKey(), u"noise"_s, {
                { u"x0"_s, x0 }, { u"x1"_s, x1 }, { u"y0"_s, y0 }, { u"y1"_s, y1 },
                { u"chStart"_s, channelStart }, { u"chEnd"_s, channelEnd } });
    }

    DiagnosticsManager::instance()->publish(
            DiagnosticsLevel::Info, DiagnosticsCategory::Remote,
            QStringLiteral("NoiseController"),
            QStringLiteral("Noise estimation started (x:%1-%2 y:%3-%4 ch:%5-%6).")
                    .arg(x0).arg(x1).arg(y0).arg(y1).arg(channelStart + 1).arg(channelEnd + 1),
            m_datasetId, m_sessionId,
            QStringLiteral("noise"));

    if (auto *win = qobject_cast<QMainWindow *>(m_parentWindow)) {
        win->statusBar()->showMessage(u"Estimating backend noise..."_s, 2000);
    }
    ++m_previewGeneration;   // this run now owns the overlay
    block->setBusy(true);
    // One synchronous request: Cancel stops waiting and frees the tool (the estimate itself
    // runs on to its end on the backend, and its answer is dropped).
    QPointer<NoiseController> owner(this);
    ToolRun::Options runOptions;
    runOptions.onCancel = [owner]() {
        if (!owner)
            return;
        owner->m_busy = false;
        if (owner->m_regionBlock)
            owner->m_regionBlock->setBusy(false);
        if (owner->m_onRunFinished)
            owner->m_onRunFinished();
    };
    const quint64 runId = this->run()->begin(u"Estimating the noise"_s, runOptions);

    m_busy = true;

    // Notify immediately so vtkWindowCube can disable the action while busy.
    if (m_onRunFinished) {
        m_onRunFinished();
    }

    // Capture values by value – safe across thread boundary and if window closes.
    const QString backendUrl   = m_backendUrl;
    const QString datasetId    = m_datasetId;
    const QString sessionId    = m_sessionId;
    const QString backendToken = m_backendToken;

    QPointer<NoiseController> self(this);
    auto *watcher = new QFutureWatcher<CubeNoiseEstimateResult>();
    QObject::connect(watcher, &QFutureWatcher<CubeNoiseEstimateResult>::finished,
                     watcher, [self, watcher, datasetId, sessionId, startedIn, runId]() {
        const auto result = watcher->result();
        watcher->deleteLater();

        if (!self) {
            return; // controller was destroyed while request was in-flight
        }

        // The user stopped waiting (Cancel): the answer is not wanted.
        if (!self->m_run->owns(runId))
            return;
        self->m_busy = false;
        // The block on screen NOW, not the one the run started from: the user can
        // switch the tool off mid-run and on again, and the original is gone.
        // Only one run exists at a time (m_busy), so the current block is free.
        if (self->m_regionBlock)
            self->m_regionBlock->setBusy(false);

        if (!result.valid) {
            self->m_run->finish(runId, ToolRun::End::Failed,
                                result.errorMessage.isEmpty() ? u"Noise estimation failed."_s
                                                              : result.errorMessage);
            DiagnosticsManager::instance()->publish(
                    DiagnosticsLevel::Warning, DiagnosticsCategory::Remote,
                    QStringLiteral("NoiseController"),
                    result.errorMessage.isEmpty() ? QStringLiteral("Noise estimation failed.")
                                                  : result.errorMessage,
                    datasetId, sessionId,
                    QStringLiteral("noise"));

            if (auto *win = qobject_cast<QMainWindow *>(self->m_parentWindow)) {
                win->statusBar()->showMessage(
                        result.errorMessage.isEmpty() ? u"Noise estimation failed."_s
                                                      : result.errorMessage,
                        4000);
            }
        } else {
            DiagnosticsManager::instance()->publish(
                    DiagnosticsLevel::Info, DiagnosticsCategory::Remote,
                    QStringLiteral("NoiseController"),
                    QStringLiteral("Noise estimation completed."),
                    datasetId, sessionId,
                    QStringLiteral("noise"));

            self->m_run->finish(runId, ToolRun::End::Done);
            self->showResult(result);
            // Last, so nothing the result opened can re-light the button; only for a run
            // from the block still on screen (#969).
            if (ToolRowText::runReleasesTool(startedIn,
                                             self->m_regionBlock ? self->m_blockSession : 0))
                emit self->estimateShown();
        }

        // Always call back so vtkWindowCube can re-evaluate action availability.
        if (self->m_onRunFinished) {
            self->m_onRunFinished();
        }
    });

    watcher->setFuture(QtConcurrent::run(
            [backendUrl, datasetId, sessionId, backendToken,
             x0, x1, y0, y1, channelStart, channelEnd]() -> CubeNoiseEstimateResult {
                return runNoiseRequest(backendUrl, datasetId, sessionId, backendToken,
                                      x0, x1, y0, y1, channelStart, channelEnd);
            }));
}

ToolRun *NoiseController::run()
{
    if (!m_run) {
        m_run = new ToolRun(this);
        if (auto *window = qobject_cast<QMainWindow *>(m_parentWindow))
            ToolRunStrip::inStatusBar(window, m_run, ToolRunStrip::Role::Fallback);
    }
    return m_run;
}

void NoiseController::showResult(const CubeNoiseEstimateResult &result)
{
    // Compute per-array statistics (mean, median, min, max) over finite values.
    auto summarize = [](const QVector<double> &values) -> std::array<double, 4> {
        QVector<double> finite;
        finite.reserve(values.size());
        for (double v : values) {
            if (std::isfinite(v)) {
                finite.push_back(v);
            }
        }
        if (finite.isEmpty()) {
            constexpr double nan = std::numeric_limits<double>::quiet_NaN();
            return { nan, nan, nan, nan };
        }
        std::sort(finite.begin(), finite.end());
        const double sum  = std::accumulate(finite.begin(), finite.end(), 0.0);
        const double mean = sum / static_cast<double>(finite.size());
        const qsizetype mid = finite.size() / 2;
        const double med  = (finite.size() % 2 != 0) ? finite[mid]
                                                    : 0.5 * (finite[mid - 1] + finite[mid]);
        return { mean, med, finite.front(), finite.back() };
    };

    const auto sigmaStats = summarize(result.sigma);
    const auto madStats   = summarize(result.mad);

    auto fmt = [](double v) -> QString {
        return QString::number(v, 'g', 8);
    };

    QString subtitle =
            u"Channels: %1..%2  (%3 planes)  ·  region x=%4..%5, y=%6..%7"_s
                    .arg(result.channelStart + 1)   // from 1, as on the channel bar
                    .arg(result.channelEnd + 1)
                    .arg(result.numChannels)
                    .arg(result.x0).arg(result.x1)
                    .arg(result.y0).arg(result.y1);

    // If the region overlaps a lot of off-source blanked pixels, MAD/σ get
    // pulled down toward the value of the blank marker (typically 0). Make
    // that explicit so the user doesn't read a misleading "σ=0" — and so
    // they know to retry with a tighter spatial box.
    if (result.blankFraction > 0.20) {
        const int pct = static_cast<int>(std::round(result.blankFraction * 100.0));
        subtitle += u"\n⚠ %1 % of the selected pixels are blank (=0). "_s.arg(pct);
        if (result.blankFraction > 0.50) {
            subtitle += u"σ excluding zeros - pick a tighter region inside "
                        u"the data footprint for a clean estimate."_s;
        } else {
            subtitle += u"Result still computed over all finite pixels."_s;
        }
    }

    // Record it in Session Data before showing the dialog: the dialog is
    // WA_DeleteOnClose, and σ is what the user reaches for next (moment-map
    // threshold, isosurface level, mask cut-off). The product carries no
    // renderer — it is a measurement, not something to draw in a pane — so it
    // shows as a statistics row whose Provenance holds these numbers.
    {
        QVariantMap params;
        params.insert(u"Region"_s, u"x=%1..%2, y=%3..%4"_s
                                           .arg(result.x0).arg(result.x1)
                                           .arg(result.y0).arg(result.y1));
        params.insert(u"Channels"_s, u"%1..%2 (%3 planes)"_s
                                             .arg(result.channelStart + 1)
                                             .arg(result.channelEnd + 1)
                                             .arg(result.numChannels));
        params.insert(u"σ mean"_s,   fmt(sigmaStats[0]));
        params.insert(u"σ median"_s, fmt(sigmaStats[1]));
        params.insert(u"σ min"_s,    fmt(sigmaStats[2]));
        params.insert(u"σ max"_s,    fmt(sigmaStats[3]));
        params.insert(u"MAD mean"_s,   fmt(madStats[0]));
        params.insert(u"MAD median"_s, fmt(madStats[1]));
        params.insert(u"MAD min"_s,    fmt(madStats[2]));
        params.insert(u"MAD max"_s,    fmt(madStats[3]));
        if (result.blankFraction > 0.0) {
            params.insert(u"Blank (=0) pixels"_s,
                          u"%1 %"_s.arg(std::round(result.blankFraction * 100.0)));
        }
        const QString stableKey = u"noise-%1_%2_%3_%4_ch%5_%6"_s
                                          .arg(result.x0).arg(result.x1)
                                          .arg(result.y0).arg(result.y1)
                                          .arg(result.channelStart).arg(result.channelEnd);
        emit noiseProvenanceReady(
                stableKey,
                u"Noise σ=%1 (x %2..%3, y %4..%5)"_s.arg(sigmaStats[1], 0, 'g', 4)
                        .arg(result.x0).arg(result.x1).arg(result.y0).arg(result.y1),
                params);
        if (std::isfinite(sigmaStats[1]) && sigmaStats[1] > 0.0)
            emit noiseEstimated(sigmaStats[1],
                                u"x %1..%2, y %3..%4, ch %5..%6"_s
                                        .arg(result.x0).arg(result.x1).arg(result.y0).arg(result.y1)
                                        .arg(result.channelStart + 1).arg(result.channelEnd + 1));
    }

    // Described ONCE, then shown and recorded from the same description, so the
    // window the Session Data row reopens is this window and not something that
    // resembles it (user report: a flat "Recorded" list where there had been a
    // Sigma and a MAD section, the product's label instead of the tool's title).
    const QVariantMap record = ToolResultDialog::makeRecord(
            u"Noise Estimation"_s, subtitle,
            { { u"Sigma"_s, { { u"Mean"_s,   fmt(sigmaStats[0]) },
                              { u"Median"_s, fmt(sigmaStats[1]) },
                              { u"Min"_s,    fmt(sigmaStats[2]) },
                              { u"Max"_s,    fmt(sigmaStats[3]) } } },
              { u"MAD"_s,   { { u"Mean"_s,   fmt(madStats[0]) },
                              { u"Median"_s, fmt(madStats[1]) },
                              { u"Min"_s,    fmt(madStats[2]) },
                              { u"Max"_s,    fmt(madStats[3]) } } } });
    emit this->noiseResultViewReady(record);

    auto *dlg = new ToolResultDialog(m_parentWindow);
    dlg->applyRecord(record);

    // Tear down the noise-region preview overlays (2D rect + 3D box) when
    // the user closes the result dialog (a tab of the results row is deleted when closed too,
    // or replaced by the next estimate).
    // Tied to the generation this result belongs to: an older result window
    // closing must not wipe the overlay of a newer estimate.
    this->watchResultForPreview(dlg, m_previewGeneration);

    // The result owns the overlay now, until its window closes or a newer estimate replaces it.
    m_blockDrewPreview = false;
    m_resultDialog = dlg;
    m_resultRegion = { result.x0, result.x1, result.y0, result.y1, result.channelStart,
                       result.channelEnd };
    m_resultGeneration = m_previewGeneration;

    if (m_resultHost)
        m_resultHost(dlg);
    else
        dlg->show();

    if (auto *win = qobject_cast<QMainWindow *>(m_parentWindow)) {
        win->statusBar()->showMessage(u"Noise estimation completed."_s, 3000);
    }
}

void NoiseController::watchResultForPreview(QWidget *dlg, quint64 generation)
{
    // QObject::destroyed fires after close() because ToolResultDialog uses WA_DeleteOnClose; the
    // controller is a QObject, so the connection ends with it.
    QObject::connect(dlg, &QObject::destroyed, this, [this, generation](QObject *gone) {
        if (gone && gone->property("visivoResultReplaced").toBool()) {
            // The same numbers reopened from Session Data: the box stays while they are shown,
            // and the window that took this one's place clears it when it closes in its turn.
            const auto successor = qvariant_cast<QPointer<QObject>>(
                    gone->property("visivoResultSuccessor"));
            if (auto *next = qobject_cast<QWidget *>(successor.data())) {
                this->watchResultForPreview(next, generation);
                if (m_resultGeneration == generation)
                    m_resultDialog = next;   // closeSettings() restores the box for the open one
            }
            return;
        }
        this->clearPreviewIfCurrent(generation);
    });
}

void NoiseController::clearPreviewIfCurrent(quint64 generation)
{
    if (generation != m_previewGeneration)
        return;   // something newer drew over it
    if (auto *cube = qobject_cast<vtkWindowCube *>(m_parentWindow))
        cube->clearNoiseRegionPreview();
}
