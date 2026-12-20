// vtkWindowCube_Lte.cpp
// The cube window's side of the LTE analysis of CO isotopologues (issue #416):
// a checkable Tools entry whose parameters are an Inspector block (#685), what
// the window hands that block, and where the results go: a window of its own
// (the table, the maps, the assumptions) and a Session Data row per run.

#include "ToolRowText.h"
#include "vtkWindowCube.h"

#include "LteParamBlock.h"
#include "LteResultView.h"
#include "ResultPlotRowModel.h"
#include "MomentMapController.h"
#include "ProfileWidget.h"
#include "RegionModel.h"
#include "app/LteCoRequest.h"
#include "ui_vtkWindowCube.h"

#include <QAction>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace {
const QString kLteTool = u"CO Isotopologues (LTE)"_s;
}

void vtkWindowCube::setupLteTool()
{
    if (!m_actLteCo)
        return;
    m_actLteCo->setCheckable(true);
    ToolRowText::markPanelTool(m_actLteCo);
    QObject::connect(m_actLteCo, &QAction::toggled, this,
                     [this](bool on) { this->setLteToolOn(on); });
}

void vtkWindowCube::setLteToolOn(bool on)
{
    if (!on) {
        if (m_lteBlock)
            this->unmountToolBlock(kLteTool, m_lteBlock);
        return;
    }
    if (!this->hasBackendVisibleDataset()) {
        m_actLteCo->setChecked(false);   // runs this again, for "off"
        return;
    }
    LteParamBlock::Context ctx;
    ctx.backendUrl = this->remoteBackendUrl;
    ctx.backendToken = this->remoteBackendToken;
    ctx.sessionId = this->remoteSessionId;
    ctx.hostDatasetId = this->remoteDatasetId;
    ctx.hostRestFreqHz = this->m_restFreqHz;

    // The window prefilled is the one the user is looking at: the spectrum's
    // zoom or typed fit range first, then the channels of the moment map on
    // screen. Only a velocity axis can say it in km/s.
    const QString unit = this->spectralAxisDescriptor().unit;
    const auto setWindow = [&ctx, &unit](double a, double b, const QString &source) {
        const auto lo = visivo::lte::toKms(std::min(a, b), unit);
        const auto hi = visivo::lte::toKms(std::max(a, b), unit);
        if (!lo || !hi || !(*lo < *hi))
            return false;
        ctx.vMinKms = lo;
        ctx.vMaxKms = hi;
        ctx.windowSource = source;
        return true;
    };
    bool haveWindow = false;
    // A spectrum pane can hold a product on another axis (a stack is in
    // channels): its range is in this cube's unit only when its axis says so.
    if (this->m_spectrumTarget && this->m_spectrumTarget->hasSpectrum()
        && this->m_spectrumTarget->spectrumXAxisLabel() == this->spectralAxisTitle()) {
        const auto w = this->m_spectrumTarget->currentFitWindow();
        if (w.active)
            haveWindow = setWindow(w.xMin, w.xMax, u"the spectrum's fit range"_s);
    }
    if (!haveWindow && this->momentProvenanceState.valid && this->momentController) {
        const auto c = this->momentController->lastAcceptedConfig();
        bool ok0 = false, ok1 = false, okStep = false;
        const double v0 = this->spectralAxisValue(c.channelStart, &ok0);
        const double v1 = this->spectralAxisValue(c.channelEnd, &ok1);
        const double vNext = this->spectralAxisValue(c.channelStart + 1, &okStep);
        // Channel centres as the edges would put the end channels on the
        // boundary, where rounding can drop them: half a channel either side.
        const double half = okStep ? 0.5 * std::abs(vNext - v0) : 0.0;
        if (ok0 && ok1 && c.channelEnd > c.channelStart)
            setWindow(std::min(v0, v1) - half, std::max(v0, v1) + half,
                      u"the moment map's channels %1–%2"_s.arg(c.channelStart + 1)
                              .arg(c.channelEnd + 1));
    }

    ctx.regions = LteParamBlock::areaRegionChoices(this->m_regions);

    // Kept while the tool is off: its settings stay, and a run still in flight
    // has somewhere to report to. Shown again, it offers the regions drawn since.
    if (m_lteBlock) {
        m_lteBlock->refreshHostContext(ctx);
    } else {
        auto *block = new LteParamBlock(ctx, this);
        block->hide();   // mounted below
        QObject::connect(block, &LteParamBlock::runFinished, this,
                         [this](const LteRun &run) {
                             this->showLteResult(run);
                             ToolRowText::releasePanelTool(m_actLteCo);   // it has run (#947)
                         });
        m_lteBlock = block;
    }
    this->mountToolBlock(kLteTool, m_lteBlock);
}

void vtkWindowCube::showLteResult(const LteRun &run)
{
    // Each run is its own Session Data row and its own tab: two runs with other assumptions
    // are two results to compare, not one to overwrite. The run is kept with the row, so the
    // row reopens the tab after its X deleted it.
    const QString productId = this->scopedProductId(u"lte%1"_s.arg(++m_lteRuns));
    m_lteRunRecords.insert(productId, std::make_shared<LteRun>(run));
    m_resultTabs.bind(productId, visivo::resultrow::productTabKey(u"lte"_s, productId),
                      [this, productId]() { this->openLteTab(productId); });
    this->registerAnalysisProduct(u"lte"_s, LteResultView::recordedLabel(run),
                                  LteResultView::recordedParams(run), nullptr, productId);
    this->openLteTab(productId);
}

void vtkWindowCube::openLteTab(const QString &productId)
{
    const auto it = m_lteRunRecords.constFind(productId);
    if (it == m_lteRunRecords.cend())
        return;
    auto *view = LteResultView::createTab(this);
    QObject::connect(view, &LteResultView::openMapRequested, this,
                     [this](const QString &path, const QString &label) {
                         emit this->openBackendFitsRequested(path, label);
                     });
    view->showRun(**it);
    this->addResultPlot(view, u"CO LTE"_s,
                        visivo::resultrow::productTabKey(u"lte"_s, productId));
}
