// The cube window's spectral tools whose parameters are blocks of the right
// Inspector (issue #685, second batch): the line-width map, baseline
// subtraction and stacking. They used to open a window each; now each is a
// checkable Tools entry, its block (built on ToolParamBlock) is mounted in the
// Parameters tab while the tool is on, and its button runs it.
//
// The block is made when the tool is first switched on and kept until the
// window closes, so the settings are still there when the tool is switched on
// again. The run is the window's, not the block's: it goes to the thread pool
// with copies of the values (ToolBackgroundRun.h), and its answer is used even
// if the tool was switched off, or the window closed, while it ran.
//
// Results go where they went before: a product pane (line-width map), a row of
// Session Data with its new cube (baseline), a spectrum product (stack).

#include "ToolRowText.h"
#include "vtkWindowCube.h"

#include "BackendClient.h"
#include "BaselineBlock.h"
#include "DiagnosticsManager.h"
#include "LinewidthBlock.h"
#include "NoiseController.h"
#include "SpectralToolParams.h"
#include "StackBlock.h"
#include "ToolBackgroundRun.h"
#include "ToolRunStrip.h"
#include "app/DatasetName.h"
#include "app/DatasetRelease.h"
#include "app/ProductRegistry.h"
#include "ui_vtkWindowCube.h"

#include <QAction>
#include <QFileInfo>
#include <QStatusBar>

#include <vtkImageData.h>
#include <vtkSmartPointer.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

using namespace Qt::StringLiterals;

namespace {
// The captions of the Parameters tab: the tool's own name.
const QString kLinewidthTool = u"Line-Width Map"_s;
const QString kBaselineTool = u"Baseline Subtraction"_s;
const QString kStackTool = u"Stack Cubes"_s;
}   // namespace

ToolRun *vtkWindowCube::toolRun(ToolRun *&slot)
{
    if (!slot) {
        slot = new ToolRun(this);
        ToolRunStrip::inStatusBar(this, slot, ToolRunStrip::Role::Fallback);
    }
    return slot;
}

ToolRun *vtkWindowCube::windowRun(ToolRun *&slot)
{
    if (!slot) {
        slot = new ToolRun(this);
        ToolRunStrip::inStatusBar(this, slot, ToolRunStrip::Role::Primary);
    }
    return slot;
}

QString vtkWindowCube::spectralToolBlocker() const
{
    return this->isBusy() ? tr("Wait for the cube to finish loading, then press the button again.")
                          : QString();
}

// ── Line-Width Map ───────────────────────────────────────────────────────────

void vtkWindowCube::setupLinewidthTool()
{
    QAction *action = ui->actionLinewidthMap;
    action->setCheckable(true);
    ToolRowText::markPanelTool(action);
    QObject::connect(action, &QAction::toggled, this,
                     [this](bool on) { this->setLinewidthToolOn(on); });
}

void vtkWindowCube::setLinewidthToolOn(bool on)
{
    if (!on) {
        if (m_linewidthBlock)
            this->unmountToolBlock(kLinewidthTool, m_linewidthBlock);
        return;
    }
    if (!this->hasBackendVisibleDataset()) {
        ui->actionLinewidthMap->setChecked(false);   // runs this again, for "off"
        return;
    }
    if (!m_linewidthBlock) {
        auto *block = new LinewidthBlock(this->remoteDatasetDepth,
                                         static_cast<double>(this->lowerBound),
                                         this->remoteSpectralAxisType,
                                         this->remoteSpectralAxisUnit, this);
        block->hide();   // mounted below
        if (this->m_noiseSigma > 0.0)
            block->setNoiseEstimate(this->m_noiseSigma, this->m_noiseWhere);
        block->setRestFrequencyHz(this->m_restFreqHz);
        // A later re-estimate reaches the block, kept or on screen.
        if (this->noiseController)
            QObject::connect(this->noiseController, &NoiseController::noiseEstimated, block,
                             &LinewidthBlock::setNoiseEstimate);
        QObject::connect(block, &LinewidthBlock::computeRequested, this,
                         &vtkWindowCube::runLinewidth);
        block->attachRun(this->toolRun(m_linewidthRun));
        m_linewidthBlock = block;
    }
    ++m_linewidthSession;
    this->mountToolBlock(kLinewidthTool, m_linewidthBlock);
}

void vtkWindowCube::runLinewidth()
{
    QPointer<LinewidthBlock> block = m_linewidthBlock;
    if (!block || m_linewidthRunning)
        return;
    if (const QString blocker = this->spectralToolBlocker(); !blocker.isEmpty()) {
        block->setStatus(blocker, /*error=*/true);
        return;
    }
    const auto request = block->request();
    if (!request)
        return;   // the block says why

    // Copies only: nothing in the worker reads widget state.
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString sessionId = this->remoteSessionId, datasetId = this->remoteDatasetId;
    const LinewidthBlock::Request req = *request;

    // The tool session this run began in; 0 off, so a run ending after an off/on does not
    // close the block the user opened since (#969).
    const quint64 startedIn = ui->actionLinewidthMap->isChecked() ? m_linewidthSession : 0;
    m_linewidthRunning = true;
    block->setBusy(true);
    block->setStatus({});   // the run strip says what is going on
    // A backend task: Cancel stops the fits on the backend (DELETE /v1/tasks/{id}).
    auto control = std::make_shared<visivo::BackendTaskControl>();
    ToolRun *run = this->toolRun(m_linewidthRun);
    ToolRun::Options runOptions;
    runOptions.control = control;
    const quint64 runId = run->begin(
            req.method.fastPath ? tr("Computing the line-width map")
                                : tr("Computing the line-width map, one Gaussian fit per pixel"),
            runOptions);

    QPointer<vtkWindowCube> self(this);
    QPointer<ToolRun> runGuard(run);
    visivo::runToolInBackground<BackendLinewidthResult>(
            [url, token, sessionId, datasetId, req, control]() {
                BackendClient client(url, token);
                client.setSessionId(sessionId);
                return client.fetchLinewidthFollowingTask(
                        datasetId, req.channelStart, req.channelEnd, req.maskEnabled,
                        req.threshold, req.restFreqHz, req.method.fastPath, control.get());
            },
            [self, block, runGuard, runId, req, sessionId, datasetId, startedIn, control](BackendLinewidthResult result) mutable {
                if (block)
                    block->setBusy(false);
                if (!self)
                    return;
                self->m_linewidthRunning = false;
                const auto end = [&](ToolRun::End how, const QString &note = {}) {
                    if (runGuard)
                        runGuard->finish(runId, how, note);
                };
                const auto fail = [&](const QString &message, DiagnosticsLevel level) {
                    end(ToolRun::End::Failed);   // the block's status line gives the reason
                    if (block)
                        block->setStatus(message, /*error=*/true);
                    self->statusBar()->showMessage(message, 8000);
                    DiagnosticsManager::instance()->publish(
                            level, DiagnosticsCategory::Scientific, u"LinewidthBlock"_s, message,
                            datasetId, sessionId, u"linewidth"_s);
                };
                // Cancel can land after the worker's last check and before this handler:
                // the user's request wins and the map is not applied.
                if (result.cancelled || control->aborted()) {
                    // The user stopped it: nothing was cached, nothing to report as an error.
                    end(ToolRun::End::Cancelled, tr("Cancelled: no map was made."));
                    return;
                }
                if (!result.valid) {
                    fail(result.error.isEmpty() ? u"Backend returned an error with no detail."_s
                                                : result.error,
                         DiagnosticsLevel::Error);
                    return;
                }

                // Two concatenated binary frames: FWHM, then EW.
                int offset = 0;
                BinaryArrayResult fwhmFrame, ewFrame;
                const bool ok1 = BackendClient::parseBinaryFrame(result.binaryPayload, offset,
                                                                 fwhmFrame);
                const bool ok2 = BackendClient::parseBinaryFrame(result.binaryPayload, offset,
                                                                 ewFrame);
                const bool wantFwhm = req.method.frame == u"fwhm"_s;
                const BinaryArrayResult &frame = wantFwhm ? fwhmFrame : ewFrame;
                if (!(wantFwhm ? ok1 : ok2) || frame.data.isEmpty()) {
                    fail(u"Failed to parse the %1 result frame from the server."_s.arg(
                                 wantFwhm ? u"FWHM"_s : u"EW"_s),
                         DiagnosticsLevel::Error);
                    return;
                }
                if (result.width == 0 || result.height == 0) {
                    fail(u"Result is empty: all pixels failed to fit. Try widening the channel "
                         u"range or lowering the threshold."_s,
                         DiagnosticsLevel::Warning);
                    return;
                }
                const QString unit = wantFwhm ? result.fwhmUnit : result.ewUnit;
                const QString label = (wantFwhm ? u"FWHM"_s : u"EW"_s)
                        + (unit.isEmpty() ? QString() : u" ["_s + unit + u"]"_s);
                self->addLinewidthProduct(frame.data, result.width, result.height, label, unit,
                                          req.recipe, result.notes);
                // What the blank pixels are, one line per reason, under the done line.
                const QString noteLines = result.notes.split(u" | "_s, Qt::SkipEmptyParts)
                                                  .join(u'\n');
                const QString done = u"Done, %1 map: %2 × %3 px"_s.arg(label).arg(result.width)
                                             .arg(result.height)
                        + (noteLines.isEmpty() ? QString() : u"\n"_s + noteLines);
                end(ToolRun::End::Done);
                if (block)
                    block->setStatus(done);
                self->statusBar()->showMessage(done.section(u'\n', 0, 0), 8000);
                // It has run: its button is lit only while its block is open, and the block
                // has nothing left to ask (the result is a product; a failure stays in it).
                ToolRowText::finishRun(
                        self->ui->actionLinewidthMap, /*succeeded=*/true, startedIn,
                        self->ui->actionLinewidthMap->isChecked() ? self->m_linewidthSession : 0);
            });
}

void vtkWindowCube::addLinewidthProduct(const QByteArray &data, int w, int h,
                                        const QString &label, const QString &unit,
                                        const QVariantMap &recipe, const QString &notes)
{
    if (w <= 0 || h <= 0
        || data.size() != static_cast<qsizetype>(w) * h * static_cast<qsizetype>(sizeof(float)))
        return;
    auto img = vtkSmartPointer<vtkImageData>::New();
    img->SetExtent(0, w - 1, 0, h - 1, 0, 0);
    img->AllocateScalars(VTK_FLOAT, 1);
    std::memcpy(img->GetScalarPointer(), data.constData(),
                static_cast<std::size_t>(w) * h * sizeof(float));
    // FWHM and EW are distinct maps, so distinct stable ids: a re-run of the
    // same method updates its product, like a moment recompute.
    const QString key = label.startsWith(u"FWHM"_s) ? u"linewidth_fwhm"_s : u"linewidth_ew"_s;
    QVariantMap params = recipe;   // method, channels, mask
    params.insert(u"Type"_s, label);
    if (!unit.isEmpty())
        params.insert(u"Unit"_s, unit);
    // How many pixels have no width, and why: a blank pixel is a result, not a gap.
    if (!notes.isEmpty())
        params.insert(u"Blank pixels"_s, notes.split(u" | "_s, Qt::SkipEmptyParts).join(u'\n'));
    // A width is >= 0: sequential Viridis, like the second moment.
    this->showComputedMap(
            this->addImageProduct(u"linewidth"_s, key, label, img, unit, params, u"Viridis"_s));
}

// ── Baseline subtraction ─────────────────────────────────────────────────────

void vtkWindowCube::setupBaselineTool()
{
    QAction *action = ui->actionBaselineSubtract;
    action->setCheckable(true);
    ToolRowText::markPanelTool(action);
    QObject::connect(action, &QAction::toggled, this,
                     [this](bool on) { this->setBaselineToolOn(on); });
}

void vtkWindowCube::setBaselineToolOn(bool on)
{
    if (!on) {
        if (m_baselineBlock)
            this->unmountToolBlock(kBaselineTool, m_baselineBlock);
        return;
    }
    if (!this->hasBackendVisibleDataset()) {
        ui->actionBaselineSubtract->setChecked(false);
        return;
    }
    if (!m_baselineBlock) {
        auto *block = new BaselineBlock(this->remoteDatasetDepth, this);
        block->hide();   // mounted below
        QObject::connect(block, &BaselineBlock::subtractRequested, this,
                         &vtkWindowCube::runBaseline);
        block->attachRun(this->toolRun(m_baselineRun));
        m_baselineBlock = block;
    }
    ++m_baselineSession;
    this->mountToolBlock(kBaselineTool, m_baselineBlock);
}

void vtkWindowCube::runBaseline()
{
    QPointer<BaselineBlock> block = m_baselineBlock;
    if (!block || m_baselineRunning)
        return;
    if (const QString blocker = this->spectralToolBlocker(); !blocker.isEmpty()) {
        block->setStatus(blocker, /*error=*/true);
        return;
    }
    const auto request = block->request();
    if (!request)
        return;

    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString sessionId = this->remoteSessionId, datasetId = this->remoteDatasetId;
    const BaselineBlock::Request req = *request;

    // The row is registered when the run STARTS, so it is visible while it runs,
    // and completed when the result lands: its new dataset id and output path are
    // what make the cube reachable after the tool is switched off (the cube is a
    // file in Workspace Exports, listed in Session Data).
    //
    // The same fit on the same channels is the same row: its id comes from the
    // parameters, so a repeated run updates it (and frees the cube it made before)
    // instead of adding a twin. Another fit is another row, with the next number.
    QStringList runParts{ req.method == u"median"_s ? u"median"_s
                                                    : u"poly%1"_s.arg(req.polyOrder) };
    // Sorted and merged, as the backend reads them: 1-10, 5-20 is 1-20.
    for (const auto &range : visivo::spectral::normalizedRanges(req.lineFree))
        runParts << u"%1-%2"_s.arg(range.first).arg(range.second);
    const QString rowId = this->scopedProductId(
            u"baseline-"_s + visivo::spectral::runKey(runParts));
    const QString source = visivo::datasetDisplayName(this->filepath);
    // The number in the name is the one of the file the backend writes, known when the run
    // ends: the row is named by it then, so the row and the file in Workspace Exports agree.
    // A repeated run keeps the name it had.
    const QString baseLabel = u"Baseline-subtracted cube"_s;
    const AnalysisProduct previous = ProductRegistry::instance().product(rowId);
    const QString label = previous.label.isEmpty()
            ? visivo::spectral::numberedProductLabel(baseLabel, 0, source)
            : previous.label;
    // A repeated run keeps what the row had (its file, its dataset) while it runs: if it
    // fails, the cube of the run before is still the row's, and still opens.
    const QVariantMap previousParams = previous.params;
    QVariantMap runningParams = previousParams;
    runningParams.insert(u"Status"_s, u"running…"_s);
    const QString baselineId = this->registerAnalysisProduct(
            u"baseline"_s, label, runningParams, nullptr, rowId);

    // The tool session this run began in; 0 off, so a run ending after an off/on does not
    // close the block the user opened since (#969).
    const quint64 startedIn = ui->actionBaselineSubtract->isChecked() ? m_baselineSession : 0;

    m_baselineRunning = true;
    block->setBusy(true);
    block->setStatus({});   // the run strip says what is going on
    // One synchronous request: Cancel stops waiting, frees the tool and puts the row back as
    // it was; the cube the backend still makes is released when its answer arrives.
    ToolRun *run = this->toolRun(m_baselineRun);
    QPointer<vtkWindowCube> self(this);
    QPointer<ToolRun> runGuard(run);
    ToolRun::Options runOptions;
    runOptions.onCancel = [self, block, baselineId, previousParams]() {
        if (block)
            block->setBusy(false);
        if (!self)
            return;
        self->m_baselineRunning = false;
        ProductRegistry::instance().setParams(
                baselineId, previousParams.isEmpty() ? QVariantMap{ { u"Status"_s, u"cancelled"_s } }
                                                     : previousParams);
        ProductRegistry::instance().setStatus(baselineId, u"cancelled"_s);
    };
    const quint64 runId = run->begin(tr("Subtracting the baseline"), runOptions);
    visivo::runToolInBackground<BackendBaselineResult>(
            [url, token, sessionId, datasetId, req]() {
                BackendClient client(url, token);
                client.setSessionId(sessionId);
                return client.requestBaseline(datasetId, 0, 0,   // channel range unused
                                              req.polyOrder, req.method, req.lineFree);
            },
            [self, block, runGuard, runId, baselineId, baseLabel, source, previousParams, url, token,
             sessionId, datasetId, startedIn](BackendBaselineResult result) mutable {
                // The user stopped waiting (Cancel): the answer is not wanted, and the cube
                // the backend made for it has no owner.
                if (!runGuard || !runGuard->owns(runId)) {
                    if (result.valid)
                        visivo::closeDatasetInBackground(url, token, sessionId, result.newDatasetId);
                    return;
                }
                if (block)
                    block->setBusy(false);
                if (!self) {
                    // The window closed while the run went on: the cube the backend
                    // registered for it has no owner (#683).
                    visivo::closeDatasetInBackground(url, token, sessionId, result.newDatasetId);
                    return;
                }
                self->m_baselineRunning = false;
                const auto end = [&](ToolRun::End how, const QString &note = {}) {
                    runGuard->finish(runId, how, note);
                };
                // The "running" row was removed from Session Data while the run
                // went on: the cube has no owner left (#683), and the registry
                // would take no update for it.
                if (result.valid && ProductRegistry::instance().product(baselineId).productId.isEmpty()) {
                    visivo::closeDatasetInBackground(url, token, sessionId, result.newDatasetId);
                    end(ToolRun::End::Done);
                    if (block)
                        block->setStatus(tr("The baseline row was removed; its cube was released."));
                    return;
                }
                if (!result.valid) {
                    const QString message = result.error.isEmpty()
                            ? u"Backend returned an error with no detail."_s
                            : result.error;
                    end(ToolRun::End::Failed);   // the block's status line gives the reason
                    if (block)
                        block->setStatus(message, /*error=*/true);
                    self->statusBar()->showMessage(message, 8000);
                    // A failed run leaves no row of its own; a repeat of an earlier run keeps
                    // that run's row (its cube still opens), as it was.
                    if (previousParams.isEmpty()) {
                        ProductRegistry::instance().removeProduct(baselineId);
                    } else {
                        ProductRegistry::instance().setParams(baselineId, previousParams);
                        ProductRegistry::instance().setStatus(baselineId, u"ready"_s);
                    }
                    DiagnosticsManager::instance()->publish(
                            DiagnosticsLevel::Error, DiagnosticsCategory::Scientific,
                            u"BaselineBlock"_s, message, datasetId, sessionId, u"baseline"_s);
                    return;
                }
                // A fit can succeed and still be the wrong fit. The backend says so in
                // `warning` (a baseline extrapolated far past the line-free channels, a
                // residual RMS larger than the input's), and it goes at the TOP of the
                // summary, which also reaches the product's Provenance, so the caveat
                // outlives the status line.
                const QString caveat = result.warning.isEmpty()
                        ? QString()
                        : u"⚠ %1\n\n"_s.arg(result.warning);
                const QString summary = caveat +
                        u"Baseline subtraction complete.\n\n"
                        u"Method: %1\n"
                        u"New dataset ID: %2\n"
                        u"Output path: %3\n"
                        u"RMS before: %4\n"
                        u"RMS after:  %5\n"
                        u"Fit channels: %6\n"
                        u"Dimensions: %7 × %8 × %9 (W×H×D)\n\n"
                        u"The cube is saved in Workspace Exports (Data Hub) and listed in "
                        u"Session Data, where Open, Enter or the right-click menu opens it in "
                        u"a new cube window."_s
                                .arg(result.method.isEmpty() ? u"n/a"_s : result.method)
                                .arg(result.newDatasetId)
                                .arg(result.outputPath.isEmpty() ? u"n/a"_s : result.outputPath)
                                .arg(result.rmsBefore, 0, 'g', 6)
                                .arg(result.rmsAfter, 0, 'g', 6)
                                .arg(result.fitChannels)
                                .arg(result.width).arg(result.height).arg(result.depth);
                DiagnosticsManager::instance()->publish(
                        DiagnosticsLevel::Info, DiagnosticsCategory::Scientific,
                        u"BaselineBlock"_s,
                        u"Baseline subtraction completed. New dataset: %1"_s.arg(
                                result.newDatasetId),
                        datasetId, sessionId, u"baseline"_s);
                // Method, RMS before/after and the fit channels ride as one Provenance row.
                QVariantMap recipe;
                if (!summary.isEmpty())
                    recipe.insert(u"Summary"_s, summary);
                const QString label = visivo::spectral::numberedProductLabel(
                        baseLabel, visivo::spectral::exportNumber(result.outputPath), source);
                const QString resultRow = self->recordResultCube(
                        u"baseline"_s, label, result.outputPath, result.newDatasetId, recipe,
                        baselineId);

                // The warning marker rides on the short form too: a caveat that only
                // exists in a closed popup is a caveat nobody read.
                const QString shortMsg =
                        u"%1Done, saved as %2 in Workspace Exports  (RMS %3 → %4)%5"_s
                                .arg(result.warning.isEmpty() ? QString() : u"⚠ "_s)
                                .arg(QFileInfo(result.outputPath).fileName())
                                .arg(result.rmsBefore, 0, 'g', 4)
                                .arg(result.rmsAfter, 0, 'g', 4)
                                .arg(result.warning.isEmpty()
                                             ? QString()
                                             : u" - see the product's Provenance for a caveat"_s);
                end(ToolRun::End::Done);
                if (block)
                    block->setStatus(shortMsg);
                // The result is in; a caveat is in the status line and the product's Provenance,
                // so a run that has one closes the block like any other.
                ToolRowText::finishRun(
                        self->ui->actionBaselineSubtract, /*succeeded=*/true, startedIn,
                        self->ui->actionBaselineSubtract->isChecked() ? self->m_baselineSession : 0);
                // The block is gone or going: the cube is opened from the status-bar Open, or
                // later from its Session Data row (right-click Open, Enter).
                if (!result.outputPath.isEmpty())
                    self->announceResultCube(
                            u"%1Baseline subtracted: “%2” saved in Workspace Exports as %3."_s
                                    .arg(result.warning.isEmpty() ? QString() : u"⚠ "_s, label,
                                         QFileInfo(result.outputPath).fileName()),
                            resultRow);
            });
}

// ── Stack ────────────────────────────────────────────────────────────────────

void vtkWindowCube::setupStackTool()
{
    QAction *action = ui->actionStackCubes;
    action->setCheckable(true);
    ToolRowText::markPanelTool(action);
    QObject::connect(action, &QAction::toggled, this,
                     [this](bool on) { this->setStackToolOn(on); });
}

void vtkWindowCube::setStackToolOn(bool on)
{
    if (!on) {
        if (m_stackBlock)
            this->unmountToolBlock(kStackTool, m_stackBlock);
        return;
    }
    if (!this->hasBackendVisibleDataset()) {
        ui->actionStackCubes->setChecked(false);
        return;
    }
    if (!m_stackBlock) {
        auto *block = new StackBlock(this->remoteDatasetId, this);
        block->hide();   // mounted below
        QObject::connect(block, &StackBlock::stackRequested, this, &vtkWindowCube::runStack);
        QObject::connect(block, &StackBlock::refreshRequested, this,
                         &vtkWindowCube::refreshStackList);
        block->attachRun(this->toolRun(m_stackRun));
        m_stackBlock = block;
    }
    ++m_stackSession;
    this->mountToolBlock(kStackTool, m_stackBlock);
    this->refreshStackList();   // a cube may have been opened since
}

void vtkWindowCube::refreshStackList()
{
    if (!m_stackBlock)
        return;
    // ALL cubes open in this backend session, not just this window's own, so
    // there are two or more to stack. BackendClient is synchronous: a worker.
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString sessionId = this->remoteSessionId;
    QPointer<StackBlock> block = m_stackBlock;
    visivo::runToolInBackground<BackendSessionDatasetsResult>(
            [url, token, sessionId]() {
                BackendClient c(url, token);
                c.setSessionId(sessionId);
                return c.listSessionDatasets(sessionId);
            },
            [block](BackendSessionDatasetsResult listing) {
                if (!block)
                    return;
                if (!listing.valid) {
                    block->setListError(listing.error);
                    return;
                }
                // A cube a tool made is named as its Session Data row is ("Baseline-subtracted
                // cube 1 (WALLABY.fits)"), not by its file; the path is the tooltip.
                QVector<visivo::spectral::DerivedCube> derived;
                for (const AnalysisProduct &ap : ProductRegistry::instance().all()) {
                    const QString path = ap.params.value(u"Output path"_s).toString();
                    const QString id = ap.params.value(u"New dataset ID"_s).toString();
                    if (!path.isEmpty() && !id.isEmpty())
                        derived.append({ ap.label, id, path });
                }
                const auto canonical = [](const QString &p) {
                    const QString c = QFileInfo(p).canonicalFilePath();
                    return c.isEmpty() ? p : c;
                };
                QVector<visivo::spectral::StackEntry> entries;
                entries.reserve(static_cast<qsizetype>(listing.datasets.size()));
                for (const auto &d : listing.datasets) {
                    // The row's name for a derived cube, else the file's name; the id when
                    // the backend reported no path. The path travels too, so a file
                    // registered twice is listed once.
                    const QString fileName = QFileInfo(d.path).fileName();
                    const QString derivedName =
                            visivo::spectral::derivedCubeName(derived, d.datasetId, d.path, canonical);
                    entries.append({ d.datasetId, d.kind,
                                     !derivedName.isEmpty() ? derivedName
                                     : fileName.isEmpty()   ? d.datasetId
                                                            : fileName,
                                     d.width, d.height, d.depth, d.path });
                }
                block->setDatasets(entries);
            });
}

void vtkWindowCube::runStack()
{
    QPointer<StackBlock> block = m_stackBlock;
    if (!block || m_stackRunning)
        return;
    const auto request = block->request();
    if (!request)
        return;   // stacking is never "busy": no cube-loading check

    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString sessionId = this->remoteSessionId;
    // The window's own cube goes first: the backend labels the stacked spectrum with the first
    // cube's spectral axis and unit, and that one overlays the probe spectra of this window.
    const QStringList sent = visivo::spectral::stackSendOrder(request->datasetIds, this->remoteDatasetId);
    StackBlock::Request req = *request;
    // The paths follow their cubes into the new order (the run's identity pairs them).
    QHash<QString, QString> pathOf;
    for (qsizetype i = 0; i < request->datasetIds.size() && i < request->paths.size(); ++i)
        pathOf.insert(request->datasetIds.at(i), request->paths.at(i));
    req.datasetIds = sent;
    req.paths.clear();
    for (const QString &id : sent)
        req.paths << pathOf.value(id);

    if (req.output == visivo::spectral::StackOutput::Cube) {
        this->runStackCube(req.datasetIds, req.paths, req.method, req.weightBy);
        return;
    }

    // The tool session this run began in; 0 off, so a run ending after an off/on does not
    // close the block the user opened since (#969).
    const quint64 startedIn = ui->actionStackCubes->isChecked() ? m_stackSession : 0;
    m_stackRunning = true;
    block->setBusy(true);
    block->setStatus({});   // the run strip says what is going on
    ToolRun *run = this->toolRun(m_stackRun);
    QPointer<vtkWindowCube> self(this);
    QPointer<ToolRun> runGuard(run);
    ToolRun::Options runOptions;
    runOptions.onCancel = [self, block]() {   // a synchronous request: stop waiting
        if (block)
            block->setBusy(false);
        if (self)
            self->m_stackRunning = false;
    };
    const quint64 runId = run->begin(tr("Stacking the spectra"), runOptions);
    visivo::runToolInBackground<BackendStackResult>(
            [url, token, sessionId, req]() {
                BackendClient client(url, token);
                client.setSessionId(sessionId);
                return client.fetchStack(req.datasetIds, req.method, {}, req.weightBy);
            },
            [self, block, runGuard, runId, req, startedIn](BackendStackResult result) mutable {
                if (!runGuard || !runGuard->owns(runId))
                    return;   // the user stopped waiting: the answer is not wanted
                if (block)
                    block->setBusy(false);
                if (!self)
                    return;
                self->m_stackRunning = false;
                const auto fail = [&](const QString &message) {
                    runGuard->finish(runId, ToolRun::End::Failed);   // the block's status line says why
                    if (block)
                        block->setStatus(message, /*error=*/true);
                    self->statusBar()->showMessage(message, 8000);
                };
                if (!result.valid) {
                    fail(result.error.isEmpty() ? u"Backend returned an error."_s : result.error);
                    return;
                }
                const QByteArray &data = result.spectrum.data;
                const int nPts = data.size() / static_cast<int>(sizeof(float));
                if (nPts <= 0) {
                    fail(u"The server returned an empty spectrum."_s);
                    return;
                }
                const float *ptr = reinterpret_cast<const float *>(data.constData());
                // #5: the stacked spectrum is a first-class SPEC pane product. It is drawn on the
                // spectral axis and brightness unit of the reference (first) cube, as a probe
                // spectrum of it is, so it overlays one (#1007).
                visivo::spectral::StackAxisSources src;
                src.windowIsReference = !req.datasetIds.isEmpty()
                        && req.datasetIds.first() == self->remoteDatasetId;
                if (src.windowIsReference) {
                    src.windowKey.resize(nPts);
                    for (int i = 0; i < nPts; ++i) {
                        bool ok = false;
                        const double v = self->spectralAxisValue(i, &ok);
                        src.windowKey[i] = ok ? v : static_cast<double>(i);
                    }
                    src.windowXTitle = self->spectralAxisTitle();
                    src.windowYLabel = self->intensityAxisLabel();
                    src.windowScale = BackendClient::displayValueScale(self->remoteDatasetId);
                }
                src.axis = result.spectralAxis;
                src.axisUnit = result.spectralUnit;
                src.axisType = result.spectralType;
                src.bunit = result.bunit;
                src.axesDiffer = !result.note.isEmpty()
                        && result.spectralType.compare(u"CHANNEL"_s, Qt::CaseInsensitive) == 0;
                const visivo::spectral::StackAxis axis = visivo::spectral::stackAxis(src, nPts);
                QVector<double> values(nPts);
                for (int i = 0; i < nPts; ++i)
                    values[i] = static_cast<double>(ptr[i]) * axis.valueScale;
                const QString label = u"Stacked (%1, N=%2)"_s.arg(req.method).arg(result.nCubes);
                // The recipe: method, weighting, source cubes, channel count.
                // Weighting only applies to the weighted mean.
                QVariantMap meta;
                meta.insert(u"Method"_s, req.method);
                if (req.method == u"weighted_mean"_s && !req.weightBy.isEmpty())
                    meta.insert(u"Weighting"_s, req.weightBy);
                meta.insert(u"Cubes"_s, QString::number(result.nCubes));
                meta.insert(u"Datasets"_s, req.datasetIds.join(u", "_s));
                meta.insert(u"Channels"_s, QString::number(nPts));
                // What the saved files say it is: the stack and the cubes it combines, not the
                // window's cube alone (the CSV's "dataset:" line).
                QStringList cubeNames;
                for (const QString &path : std::as_const(req.paths))
                    cubeNames << (path.isEmpty() ? QString() : QFileInfo(path).fileName());
                cubeNames.removeAll(QString());
                meta.insert(u"Source"_s, cubeNames.isEmpty()
                                                 ? label
                                                 : u"%1 of %2"_s.arg(label, cubeNames.join(u", "_s)));
                if (!result.note.isEmpty())
                    meta.insert(u"Note"_s, result.note);
                // Each stack is a DISTINCT product (to compare two stacks), so the
                // stable key carries an incrementing suffix.
                self->addSpectrumProduct(u"stack"_s, u"stack%1"_s.arg(++self->m_stackCount),
                                         label, axis.key, values, axis.xLabel, axis.yLabel, meta);
                // A caveat is said where the user looks: in the block, not only in Provenance.
                const QString done = result.note.isEmpty()
                        ? tr("Done: %1").arg(label)
                        : tr("Done: %1. %2").arg(label, result.note);
                runGuard->finish(runId, ToolRun::End::Done);
                if (block)
                    block->setStatus(done);
                self->statusBar()->showMessage(done, 8000);
                ToolRowText::finishRun(self->ui->actionStackCubes, /*succeeded=*/true, startedIn,
                                       self->ui->actionStackCubes->isChecked()
                                               ? self->m_stackSession
                                               : 0);   // it has run (#969)
            });
}

void vtkWindowCube::runStackCube(const QStringList &datasetIds, const QStringList &paths,
                                 const QString &method, const QString &weightBy)
{
    QPointer<StackBlock> block = m_stackBlock;
    if (!block)
        return;
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString sessionId = this->remoteSessionId;

    // The same cubes combined the same way are the same row: its id comes from the run's
    // parameters (the files, so a cube opened again is the same cube), so a repeated run
    // updates the row and its file (the backend finds its own file by the same key) instead
    // of adding a twin. Another set or method is another row, with the next number.
    QStringList identity;
    for (qsizetype i = 0; i < datasetIds.size(); ++i) {
        const QString path = i < paths.size() ? paths.at(i) : QString();
        const QString canonical = path.isEmpty() ? QString() : QFileInfo(path).canonicalFilePath();
        identity << (!canonical.isEmpty() ? canonical : !path.isEmpty() ? path : datasetIds.at(i));
    }
    identity.sort();
    QStringList runParts{ method };
    if (method == u"weighted_mean"_s)
        runParts << weightBy;
    runParts += identity;
    const QString rowId = this->scopedProductId(u"stackcube-"_s + visivo::spectral::runKey(runParts));
    const QString source = visivo::datasetDisplayName(this->filepath);
    const QString baseLabel = u"Stacked cube"_s;
    const AnalysisProduct previous = ProductRegistry::instance().product(rowId);
    const QString label = previous.label.isEmpty()
            ? visivo::spectral::numberedProductLabel(baseLabel, 0, source)
            : previous.label;
    // A repeated run keeps what the row had (its file, its dataset) while it runs, so a run
    // that fails leaves the cube of the run before as the row's.
    const QVariantMap previousParams = previous.params;
    QVariantMap runningParams = previousParams;
    runningParams.insert(u"Status"_s, u"running…"_s);
    const QString stackId = this->registerAnalysisProduct(
            u"stackcube"_s, label, runningParams, nullptr, rowId);

    const quint64 startedIn = ui->actionStackCubes->isChecked() ? m_stackSession : 0;
    m_stackRunning = true;
    block->setBusy(true);
    block->setStatus({});   // the run strip says what is going on
    // A task: Cancel on the strip stops the backend between two slabs of channels.
    auto control = std::make_shared<visivo::BackendTaskControl>();
    ToolRun::Options runOptions;
    runOptions.control = control;
    QPointer<ToolRun> runGuard(this->toolRun(m_stackRun));
    const quint64 runId = runGuard->begin(tr("Combining the cubes"), runOptions);

    QPointer<vtkWindowCube> self(this);
    visivo::runToolInBackground<BackendStackCubeResult>(
            [url, token, sessionId, datasetIds, method, weightBy, control]() {
                BackendClient client(url, token);
                client.setSessionId(sessionId);
                return client.stackCubeFollowingTask(datasetIds, method, {}, weightBy,
                                                     control.get());
            },
            [self, block, runGuard, runId, stackId, label, source, previousParams, url, token,
             sessionId, datasetIds, method, weightBy, startedIn,
             control](BackendStackCubeResult result) mutable {
                // Cancel can land after the worker's last check and before this handler.
                const bool cancelled = result.cancelled || control->aborted();
                if (runGuard) {
                    runGuard->finish(runId,
                                     cancelled ? ToolRun::End::Cancelled
                                     : result.valid ? ToolRun::End::Done : ToolRun::End::Failed,
                                     cancelled ? tr("Cancelled: no cube was written.") : QString());
                }
                if (block)
                    block->setBusy(false);
                if (!self) {
                    // The window closed while the run went on: the cube the backend registered
                    // for it has no owner left (#683).
                    visivo::closeDatasetInBackground(url, token, sessionId, result.newDatasetId);
                    return;
                }
                self->m_stackRunning = false;
                // The row was removed while the run went on: the cube has no owner.
                if (result.valid
                    && ProductRegistry::instance().product(stackId).productId.isEmpty()) {
                    visivo::closeDatasetInBackground(url, token, sessionId, result.newDatasetId);
                    if (block)
                        block->setStatus(tr("The stacked-cube row was removed; its cube was released."));
                    return;
                }
                if (!result.valid || cancelled) {
                    // A refused, cancelled or failed run leaves no row of its own; a repeat
                    // of an earlier run keeps that run's row, as it was.
                    if (previousParams.isEmpty()) {
                        ProductRegistry::instance().removeProduct(stackId);
                    } else {
                        ProductRegistry::instance().setParams(stackId, previousParams);
                        ProductRegistry::instance().setStatus(stackId, u"ready"_s);
                    }
                    // A cube a cancelled run still registered has no owner.
                    if (cancelled && result.valid)
                        visivo::closeDatasetInBackground(url, token, sessionId, result.newDatasetId);
                    const QString message = cancelled
                            ? tr("Cancelled: no cube was written.")
                            : result.error.isEmpty() ? u"Backend returned an error with no detail."_s
                                                     : result.error;
                    // A stop is said once, by the run strip under the button.
                    if (block)
                        block->setStatus(cancelled ? QString() : message, /*error=*/!cancelled);
                    self->statusBar()->showMessage(message, 8000);
                    if (!cancelled)
                        DiagnosticsManager::instance()->publish(
                                DiagnosticsLevel::Error, DiagnosticsCategory::Scientific,
                                u"StackBlock"_s, message, {}, sessionId, u"stack_cube"_s);
                    return;
                }
                QString summary = u"Cube stack complete.\n\n"
                                  u"Method: %1\n"
                                  u"Cubes: %2\n"
                                  u"New dataset ID: %3\n"
                                  u"Output path: %4\n"
                                  u"Dimensions: %5 × %6 × %7 (W×H×D)\n\n"
                                  u"The cube is saved in Workspace Exports (Data Hub) and listed in "
                                  u"Session Data, where Open, Enter or the right-click menu opens "
                                  u"it in a new cube window."_s
                                          .arg(result.method)
                                          .arg(result.nCubes)
                                          .arg(result.newDatasetId, result.outputPath)
                                          .arg(result.width).arg(result.height).arg(result.depth);
                QVariantMap recipe;
                recipe.insert(u"Summary"_s, summary);
                recipe.insert(u"Method"_s, result.method);
                if (method == u"weighted_mean"_s) {
                    QStringList w;
                    for (double v : std::as_const(result.weights))
                        w << QString::number(v, 'g', 6);
                    recipe.insert(u"Weights"_s, w.join(u", "_s));
                    recipe.insert(u"Weighting"_s, weightBy);
                }
                recipe.insert(u"Cubes"_s, QString::number(result.nCubes));
                recipe.insert(u"Datasets"_s, datasetIds.join(u", "_s));
                if (!result.note.isEmpty())
                    recipe.insert(u"Note"_s, result.note);
                const QString rowLabel = visivo::spectral::numberedProductLabel(
                        u"Stacked cube"_s, visivo::spectral::exportNumber(result.outputPath), source);
                const QString resultRow = self->recordResultCube(
                        u"stackcube"_s, rowLabel, result.outputPath, result.newDatasetId, recipe,
                        stackId);
                const QString shortMsg = u"Done, saved as %1 in Workspace Exports%2"_s.arg(
                        QFileInfo(result.outputPath).fileName(),
                        result.note.isEmpty() ? QString() : u". "_s + result.note);
                if (block)
                    block->setStatus(shortMsg);
                ToolRowText::finishRun(
                        self->ui->actionStackCubes, /*succeeded=*/true, startedIn,
                        self->ui->actionStackCubes->isChecked() ? self->m_stackSession : 0);
                self->announceResultCube(
                        u"Cubes combined: “%1” saved in Workspace Exports as %2."_s.arg(
                                rowLabel, QFileInfo(result.outputPath).fileName()),
                        resultRow);
            });
}
