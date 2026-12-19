// The cube window's analysis tools whose parameters are blocks of the right
// Inspector (issue #685): Moments, Channel Maps, Estimate Noise and Isosurface
// Levels. They used to open a dialog each; now each is switched on in Tools, its
// block (built on ToolParamBlock, the one layout) is mounted in the Parameters
// tab through the window's tool-settings stack while the tool is on, and its
// Compute / Generate / Estimate / Apply button runs it. Results go where they
// went before: a product pane (moment), a window of its own that is also a
// Session Data row (channel maps, noise result), the 3-D view (levels).

#include "ToolRowText.h"
#include "vtkWindowCube.h"

#include "ChannelMapsSettings.h"
#include "ChannelMapsWindow.h"
#include "IsoLevelsPanel.h"
#include "MomentMapController.h"
#include "MomentToolBlock.h"
#include "NoiseController.h"
#include "ResultPlotRowModel.h"
#include "ui_vtkWindowCube.h"

#include <QAction>
#include <QStatusBar>

using namespace Qt::StringLiterals;

namespace {
// The captions of the Parameters tab: the tool's own name.
const QString kMomentTool = u"Moment Maps"_s;
const QString kNoiseTool = u"Estimate Noise"_s;
const QString kChannelMapsTool = u"Channel Maps"_s;
const QString kIsoLevelsTool = u"Isosurface Levels"_s;
}   // namespace

void vtkWindowCube::mountToolBlock(const QString &toolName, QWidget *block)
{
    if (!block)
        return;
    if (this->lassoInspectorPanel()) {
        this->claimToolSettings(toolName, block);
        return;
    }
    // No workspace chrome, so no Inspector: the block opens as a small tool
    // window of its own rather than leaving the tool with nowhere to show.
    block->setParent(this, Qt::Tool);
    block->show();
    block->raise();
}

void vtkWindowCube::unmountToolBlock(const QString &toolName, QWidget *block)
{
    this->releaseToolSettings(toolName);
    this->refreshToolSettingsPanel(/*reveal=*/false);
    if (block && !this->lassoInspectorPanel())
        block->hide();
}

// ── Moments ──────────────────────────────────────────────────────────────────

void vtkWindowCube::setupMomentTool()
{
    QAction *action = ui->actionComputeMoment;
    action->setCheckable(true);
    ToolRowText::markPanelTool(action);
    QObject::connect(action, &QAction::toggled, this, [this](bool on) {
        if (!this->momentController)
            return;
        if (on) {
            const int order = this->m_momentOrderRequest;
            this->m_momentOrderRequest = 0;   // the next switch-on starts from M0 again
            this->momentController->startComputation(order);
        } else
            this->momentController->closeSettings();
    });
    QObject::connect(this->momentController, &MomentMapController::settingsRequested, this,
                     [this](QWidget *block) { this->mountToolBlock(kMomentTool, block); });
    QObject::connect(this->momentController, &MomentMapController::settingsClosed, this,
                     [this]() { this->unmountToolBlock(kMomentTool, nullptr); });
    // The cube still loading (a slice or a surface in flight) is not a time to
    // start a moment; the block says so instead of doing nothing.
    this->momentController->setStartBlocker([this]() -> QString {
        return this->isBusy() ? tr("Wait for the cube to finish loading, then press Compute again.")
                              : QString();
    });
}

void vtkWindowCube::setMomentOrder(int order)
{
    if (!this->hasBackendVisibleDataset() || !this->momentController)
        return;
    QAction *action = ui->actionComputeMoment;
    // The tool is greyed while the cube loads, and a press then must not start it.
    if (!action->isChecked() && !action->isEnabled())
        return;
    this->m_momentOrderRequest = order;
    if (action->isChecked())
        this->momentController->startComputation(order);   // already on: pick the order
    else
        action->setChecked(true);   // toggled() shows the block
}

// ── Estimate Noise ───────────────────────────────────────────────────────────

void vtkWindowCube::setupNoiseTool()
{
    if (!this->actionEstimateNoise || !this->noiseController)
        return;
    this->actionEstimateNoise->setCheckable(true);
    ToolRowText::markPanelTool(this->actionEstimateNoise);
    QObject::connect(this->actionEstimateNoise, &QAction::toggled, this, [this](bool on) {
        if (on)
            this->noiseController->startEstimation();
        else
            this->noiseController->closeSettings();
    });
    QObject::connect(this->noiseController, &NoiseController::settingsRequested, this,
                     [this](QWidget *block) { this->mountToolBlock(kNoiseTool, block); });
    QObject::connect(this->noiseController, &NoiseController::settingsClosed, this,
                     [this]() { this->unmountToolBlock(kNoiseTool, nullptr); });
    // The estimate is a tab of the results row: the button is lit only while its block is
    // open, so it goes off with the block once the numbers are up (#969).
    QObject::connect(this->noiseController, &NoiseController::estimateShown, this,
                     [this]() { ToolRowText::releasePanelTool(this->actionEstimateNoise); });
}

// ── Channel Maps ─────────────────────────────────────────────────────────────

void vtkWindowCube::setupChannelMapsTool()
{
    if (!this->m_actChannelMaps)
        return;
    this->m_actChannelMaps->setCheckable(true);
    ToolRowText::markPanelTool(this->m_actChannelMaps);
    QObject::connect(this->m_actChannelMaps, &QAction::toggled, this,
                     [this](bool on) { this->setChannelMapsToolOn(on); });
}

void vtkWindowCube::setChannelMapsToolOn(bool on)
{
    if (!on) {
        if (QPointer<ChannelMapsSettings> block = m_channelMapsBlock) {
            this->unmountToolBlock(kChannelMapsTool, block);
            block->deleteLater();
        }
        m_channelMapsBlock.clear();
        return;
    }
    if (!m_channelMapsBlock) {
        auto *block = new ChannelMapsSettings(this->remoteDatasetDepth, ui->spinSlice->value() - 1,
                                              this->m_activeSliceLutName, this);
        block->hide();   // mounted below
        QObject::connect(block, &ChannelMapsSettings::generateRequested, this,
                         &vtkWindowCube::generateChannelMaps);
        m_channelMapsBlock = block;
    }
    this->mountToolBlock(kChannelMapsTool, m_channelMapsBlock);
}

void vtkWindowCube::generateChannelMaps()
{
    if (!m_channelMapsBlock || !m_channelMapsBlock->valid())
        return;
    auto cfg = m_channelMapsBlock->config();
    // Each panel names its channel's value on the axis the window shows, with its
    // unit and frame (issue #496).
    if (this->spectralAxisDescriptor().physical) {
        for (int z = cfg.channelStart; z <= cfg.channelEnd; ++z)
            cfg.channelCaptions.append(this->formatSpectralAxisValue(z, 8));
    }
    // The recipe, not just the name: this row recorded nothing, so two runs over
    // different channel ranges were indistinguishable in the tree.
    QVariantMap cmParams;
    cmParams.insert(u"Channels"_s, u"%1..%2"_s.arg(cfg.channelStart + 1).arg(cfg.channelEnd + 1));
    cmParams.insert(u"Stride"_s, QString::number(cfg.stride));
    cmParams.insert(u"Grid"_s, u"%1 columns"_s.arg(cfg.columns));
    cmParams.insert(u"Colour map"_s, cfg.lutName);
    cmParams.insert(u"Scale"_s, cfg.sharedRange ? u"shared across panels"_s : u"per panel"_s);
    const QString productId = this->scopedProductId(u"channelmaps%1"_s.arg(++m_channelMapsCount));
    // The grid is a tab of the Results row, keyed by its product; the config is kept so the
    // row reopens it after the tab's X deleted it (it fetches its channels again).
    m_channelMapsRuns.insert(productId, std::make_shared<ChannelMapsConfig>(cfg));
    m_resultTabs.bind(productId, visivo::resultrow::productTabKey(u"channelmaps"_s, productId),
                      [this, productId]() { this->openChannelMapsTab(productId); });
    this->registerAnalysisProduct(u"channelmaps"_s,
                                  u"Channel maps %1..%2"_s.arg(cfg.channelStart + 1)
                                          .arg(cfg.channelEnd + 1),
                                  cmParams, nullptr, productId);
    this->openChannelMapsTab(productId);
    // The grid is up: the button is lit only while the block that asks for one is open (#969).
    ToolRowText::releasePanelTool(this->m_actChannelMaps);
}

void vtkWindowCube::openChannelMapsTab(const QString &productId)
{
    const auto it = m_channelMapsRuns.constFind(productId);
    if (it == m_channelMapsRuns.cend())
        return;
    auto *grid = new ChannelMapsWindow(**it, this->remoteBackendUrl, this->remoteBackendToken,
                                       this->remoteSessionId, this->remoteDatasetId,
                                       this->remoteDatasetWidth, this->remoteDatasetHeight,
                                       this->remoteDatasetDepth, this->filepath, this);
    this->addResultPlot(grid, u"Channel maps"_s,
                        visivo::resultrow::productTabKey(u"channelmaps"_s, productId));
}

// ── Isosurface Levels ────────────────────────────────────────────────────────

void vtkWindowCube::setupIsoLevelsTool()
{
    m_actIsoLevels = ui->menuTools->addAction(u"Isosurface Levels"_s);
    m_actIsoLevels->setCheckable(true);
    ToolRowText::markPanelTool(m_actIsoLevels);
    m_actIsoLevels->setToolTip(
            u"Draw several nested isosurfaces at once: a number of levels spaced linearly or "
            u"logarithmically between two values, or a list, each with its own colour and "
            u"opacity. Settings in Inspector ▸ Parameters; switching the tool off keeps the "
            u"surfaces."_s);
    QObject::connect(m_actIsoLevels, &QAction::toggled, this,
                     [this](bool on) { this->setIsoLevelsToolOn(on); });
}

void vtkWindowCube::setIsoLevelsToolOn(bool on)
{
    if (!on) {
        if (QPointer<IsoLevelsPanel> panel = m_isoLevelsPanel) {
            this->unmountToolBlock(kIsoLevelsTool, panel);
            panel->deleteLater();
        }
        m_isoLevelsPanel.clear();
        return;
    }
    if (this->m_effectiveRenderMode == RenderMode::Remote) {
        // The server draws this view with the one surface at the threshold.
        this->statusBar()->showMessage(
                tr("Surfaces at several levels are drawn by this window's own 3-D view. "
                   "Switch the 3-D view to local rendering to use them."),
                8000);
        m_actIsoLevels->setChecked(false);   // runs this again, for "off"
        return;
    }
    if (!m_isoLevelsPanel)
        m_isoLevelsPanel = this->buildIsoLevelsPanel();
    this->mountToolBlock(kIsoLevelsTool, m_isoLevelsPanel);
}

void vtkWindowCube::showIsoLevelsTool()
{
    if (m_actIsoLevels && m_actIsoLevels->isChecked() && m_isoLevelsPanel)
        this->mountToolBlock(kIsoLevelsTool, m_isoLevelsPanel);   // to the front
    else if (m_actIsoLevels)
        m_actIsoLevels->setChecked(true);
}
