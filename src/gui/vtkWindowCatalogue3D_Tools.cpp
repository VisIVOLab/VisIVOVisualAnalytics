// vtkWindowCatalogue3D_Tools.cpp
// The window's tools (issue #684): one table, CatalogueToolGate.h, feeds the
// Tools menu and Inspector > Analysis, as cubeTools() and imageTools() do in the
// other viewers. The actions are made here once; which of them is offered or may
// run is CatalogueToolGate::decide(), applied by refreshToolStates().
//
// The four diagnostics (selection diagnostics, the gas phase diagram, the profiles and
// the star formation of a SubFind object) are tools whose parameters are a block of the
// Inspector's Parameters tab while the tool is on (issue #685), and whose result is a
// window of its own: setDiagnosticsToolOn(). Smoothed Slice / Cube and Velocity Field are
// the same kind of tool (issue #818), with the product the main window opens as their
// result: setSmoothToolOn().
//
// The cosmology calculator, the unplaced-sources list and "Add another quantity"
// used to be buttons of the left dock as well. The left dock is for products and
// how they are drawn; what can be computed is here.

#include "vtkWindowCatalogue3D.h"

#include "CosmologyCalculatorDialog.h"
#include "InspectorPanel.h"
#include "ResultPlotRowModel.h"
#include "ParticleSmoothBlock.h"
#include "SimulationDiagnosticsDialog.h"
#include "ToolParamBlock.h"
#include "ToolRowText.h"
#include "WorkspaceChrome.h"
#include "app/ParticleProfiles.h"
#include "theme/DockWidgets.h"
#include "ui_vtkWindowCatalogue3D.h"

#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaMethod>
#include <QPointer>
#include <QSignalBlocker>
#include <QTimer>

using namespace Qt::StringLiterals;
using CatalogueToolGate::Tool;

namespace {

constexpr std::size_t idx(Tool t) { return static_cast<std::size_t>(t); }

}   // namespace

QVector<vtkWindowCatalogue3D::CatalogueTool> vtkWindowCatalogue3D::catalogueTools() const
{
    // Grouped by what the astronomer is trying to DO, in the order of
    // CatalogueToolGate::kTable. The QAction carries its own text, tooltip and
    // state, and every surface reads them from there.
    QVector<CatalogueTool> t;
    for (const CatalogueToolGate::Entry &e : CatalogueToolGate::kTable) {
        QAction *a = m_toolActions[idx(e.tool)];
        if (a)
            t.append({ QString::fromUtf16(e.group), a });
    }
    return t;
}

void vtkWindowCatalogue3D::setupToolsMenu()
{
    auto *toolsMenu = new QMenu(u"Tools"_s, this);
    toolsMenu->setToolTipsVisible(true);
    this->menuBar()->insertMenu(ui->menuView->menuAction(), toolsMenu);
    m_toolsMenu = toolsMenu;

    // A tool with a block in the Inspector (#685): its action is a switch that stays
    // on while the block is mounted, and no check mark is drawn in the Analysis list,
    // as for the cube's panel tools.
    const auto makePanelTool = [this](Tool tool, const QString &text, const QString &tip) {
        auto *a = new QAction(text, this);
        if (!tip.isEmpty())
            a->setToolTip(tip);
        a->setCheckable(true);
        ToolRowText::markPanelTool(a);
        QObject::connect(a, &QAction::toggled, this, [this, tool](bool on) {
            if (tool == Tool::SmoothedSlice || tool == Tool::VelocityField)
                this->setSmoothToolOn(tool, on);
            else
                this->setDiagnosticsToolOn(tool, on);
        });
        m_toolActions[idx(tool)] = a;
        return a;
    };

    // Every tool is made through this, so that the table and the actions cannot
    // disagree about which tools exist.
    const auto make = [this](Tool tool, const QString &text, const QString &tip,
                             auto &&onTriggered) {
        auto *a = new QAction(text, this);
        if (!tip.isEmpty())
            a->setToolTip(tip);
        QObject::connect(a, &QAction::triggered, this, onTriggered);
        m_toolActions[idx(tool)] = a;
        return a;
    };

    // ── Selection ───────────────────────────────────────────────────────────
    // The filter list and its buttons are parameters: they live in the Inspector.
    // This entry takes the user there.
    make(Tool::Filters, u"Filter Rows…"_s,
         u"Keep only the rows that match field conditions or a box or sphere of the "
         u"scene: the list and its buttons are in Inspector ▸ Analysis."_s,
         [this]() { this->revealFilters(); });
    makePanelTool(Tool::SelectionDiagnostics, u"Selection Diagnostics"_s,
                  u"Exact histogram and statistics for the complete population matching "
                  u"the active scalar and spatial selections. Its parameters are in "
                  u"Inspector ▸ Parameters; the result opens in its own window."_s);

    // ── Quantities ──────────────────────────────────────────────────────────
    // One entry for "open another quantity of these particles": the left dock's
    // button and this menu's Compare Quantity were the same slot.
    make(Tool::AddQuantity, u"Add Another Quantity…"_s,
         u"Open another physical quantity of these simulation rows with a linked camera and "
         u"selection, without reopening the backend dataset. Its colour settings stay "
         u"independent."_s,
         [this]() { this->openQuantityComparison(); });
    // The three quantities of the outflow studies in one step (#598); grey, with the
    // reason in its tooltip, when the table lacks one of them.
    m_compareQuantitiesAction = make(Tool::CompareQuantities,
                                     u"Compare Density, Temperature, Sound Speed"_s, QString(),
                                     [this]() { this->openCompareQuantitiesPreset(); });
    // The maps of one object: surface density and the mass-weighted temperature and
    // entropy, on one framing and depth (#393).
    m_objectMapsAction = make(Tool::ObjectMaps, u"Object Maps: Density, Temperature, Entropy"_s,
                              QString(), [this]() { this->openObjectMapsPreset(); });
    make(Tool::RestoreComparison, u"Restore Last Comparison"_s,
         u"Bring back the panes, quantities and layout this table was last compared in."_s,
         [this]() { this->scheduleRestorePanes(); });

    // ── Cosmology ───────────────────────────────────────────────────────────
    // Opened on the model the sources are placed with; it is also where the
    // Custom entry of the Model selector is defined.
    make(Tool::CosmologyCalculator, u"Cosmology Calculator…"_s,
         u"Distances, lookback time, age and kpc per arcsecond for any redshift under this "
         u"window's cosmology, or a custom one."_s,
         [this]() { this->openCosmologyCalculator(); });
    // The sources with no distance, left out of the scene (issue #265).
    m_actionUnplaced = make(Tool::UnplacedSources, CatalogueToolGate::unplacedLabel(0),
                            u"The sources left out of the scene for want of a distance: no "
                            u"usable distance value, and a redshift that is ≤ 0, zero or "
                            u"missing."_s,
                            [this]() { this->showUnplacedSources(); });

    // ── Simulation ──────────────────────────────────────────────────────────
    // These four are never greyed: a native macOS menu shows no tooltip, so a click
    // says why instead. Their tooltip is refreshed by refreshToolStates().
    makePanelTool(Tool::PhaseDiagram, u"Phase Diagram (all gas)"_s, QString());
    makePanelTool(Tool::SmoothedSlice, u"Smoothed Slice / Cube"_s, QString());
    makePanelTool(Tool::VelocityField, u"Velocity Field"_s, QString());
    make(Tool::CopyRegion, u"Copy Region to This Computer…"_s, QString(),
         [this]() { this->openCropDialog(); });
    {
        auto *particles = new QAction(u"Treat Rows as Simulation Particles"_s, this);
        particles->setToolTip(
                u"Particles get the particle defaults (splats or points, no object glyphs); "
                u"off, the rows are a catalogue of objects. Remembered for this file; the "
                u"table opens again."_s);
        // A check, wired on toggled like the other viewers' toggles.
        particles->setCheckable(true);
        particles->setChecked(this->m_pointTable);
        QObject::connect(particles, &QAction::toggled, this,
                         &vtkWindowCatalogue3D::setParticleChoice);
        m_toolActions[idx(Tool::TreatAsParticles)] = particles;
    }

    // ── SubFind objects ─────────────────────────────────────────────────────
    // From a SubFind object to its profiles and star formation (#597): the dialog of the
    // snapshot's gas with the selected object as the centre. Clickable when it cannot run,
    // with the reason in a message.
    makePanelTool(Tool::ObjectProfiles, u"Profiles of This Object"_s,
                  u"Gas density, temperature, entropy and radial velocity profiles of the "
                  u"selected group or subhalo, in physical kpc or units of its R_200, from the "
                  u"gas of its snapshot."_s);
    makePanelTool(Tool::ObjectStarFormation, u"Star Formation of This Object"_s,
                  u"The instantaneous star formation rate of the gas and the star formation "
                  u"history of the stars within an aperture of the selected group or "
                  u"subhalo."_s);
    // The stellar mass - black-hole mass relation and the properties of every object
    // (#596): from the catalogue and the snapshot's stars, gas and black holes.
    make(Tool::ObjectProperties, u"Object Properties…"_s,
         u"Stellar, gas and black-hole mass, star formation rate and particle counts of every "
         u"group or subhalo, as a table and a scatter plot (the stellar mass - black-hole mass "
         u"relation, with the observed relations over it). Selecting an object frames it "
         u"here."_s,
         [this]() { this->openObjectProperties(); });

    // ── Black holes ─────────────────────────────────────────────────────────
    // The history of the black hole picked here, from the run's detail logs (#708).
    make(Tool::BlackHoleHistory, u"Black-Hole History…"_s,
         u"Mass, accretion rate and Eddington ratio of the selected black hole (by its ID) over "
         u"the run, with its mergers, from the black-hole logs the run writes. The logs stay on "
         u"the backend's machine."_s,
         [this]() { this->openBlackHoleHistory(); });

    // ── Views ───────────────────────────────────────────────────────────────
    // The same table in a Quest headset, in this backend session (issue #190).
    make(Tool::OpenInVrHeadset, u"Open in VR Headset…"_s,
         u"Draw these points in a Meta Quest connected by USB (WebXR page), refined by the "
         u"backend when still."_s,
         [this]() { this->openInVrHeadset(); });

    // The menu, regrouped from the table: one submenu per group. Asked each time
    // it opens, because the rows and their dataset arrive after it is built.
    QString current;
    QMenu *sub = nullptr;
    for (const CatalogueTool &t : catalogueTools()) {
        if (t.group != current) {
            current = t.group;
            sub = toolsMenu->addMenu(current);
            if (sub) {
                sub->setToolTipsVisible(true);   // not inherited from the parent menu
                m_toolSubmenus.insert(current, sub);
            }
        }
        if (sub)
            sub->addAction(t.action);
    }
    QObject::connect(toolsMenu, &QMenu::aboutToShow, this,
                     [this]() { this->refreshComparePresetAction(); });
    this->refreshToolStates();
    // The caller connects reopenRequested after the constructor returns, and the
    // Inspector does not wait for the menu to open: asked again once it has.
    QTimer::singleShot(0, this, [this]() { this->refreshComparePresetAction(); });
}

QString vtkWindowCatalogue3D::gasPhaseTip(bool *ready) const
{
    const visivo::profiles::GasPhasePreset preset =
            visivo::profiles::gasPhasePreset(this->m_tableFormat, this->m_componentMetadata);
    const bool ok = preset.available && !this->remoteDatasetId.isEmpty();
    if (ready)
        *ready = ok;
    return ok ? u"Density (n_H, or the overdensity) against temperature of all the gas of this "
                u"snapshot, weighted by mass, with mass-fraction contours; exports PNG, PDF, "
                u"FITS and CSV."_s
           : preset.available ? u"Needs the table opened on the backend."_s
                              : preset.unavailableReason;
}

CatalogueToolGate::Inputs vtkWindowCatalogue3D::toolGateInputs() const
{
    CatalogueToolGate::Inputs in;
    in.pointTable = this->m_pointTable;
    in.datasetOpen = !this->remoteDatasetId.isEmpty();
    in.cartesian = this->m_cartesian;
    in.subfind = this->m_componentMetadata.value(u"catalogue_kind"_s).toString() == u"subfind"_s;
    in.blackHoleTable = this->isBlackHoleTable();
    in.unplacedCount = this->m_unplacedCount;
    in.compareQuantitiesReady = this->quantityPreset().available();
    in.objectMapsReady =
            this->quantityPreset(visivo::particlepanes::PresetKind::ObjectMaps).available();
    // The window that holds the grid, and only while it is alone again.
    in.comparisonToRestore = !this->m_paneHost && this->livePaneCount() < 2
            && this->savedPaneSession().panes.size() >= 2;
    // Only where something opens the table again (File > Open's windows), not a
    // timeline step's or a SKAVA result's.
    in.particleChoiceReady = this->m_particleChoiceOffered
            && this->isSignalConnected(
                    QMetaMethod::fromSignal(&vtkWindowCatalogue3D::reopenRequested));
    return in;
}

void vtkWindowCatalogue3D::refreshToolStates()
{
    if (!m_toolsMenu)
        return;   // the actions are made after the pages are built
    // The tooltips that carry a reason: asked each time, the rows and their
    // dataset arrive after the menu is built.
    if (QAction *a = m_toolActions[idx(Tool::PhaseDiagram)]) {
        const QString tip = this->gasPhaseTip();
        a->setToolTip(tip);
        a->setStatusTip(tip);
    }
    const auto reasoned = [this](Tool tool, const QString &why, const QString &fine) {
        if (QAction *a = m_toolActions[idx(tool)]) {
            a->setToolTip(why.isEmpty() ? fine : u"Not available here: "_s + why);
            a->setStatusTip(why);
        }
    };
    reasoned(Tool::SmoothedSlice, this->smoothUnavailableReason(),
             u"Interpolate a gas quantity with the SPH kernel on a plane (axis-aligned or the "
             u"camera's) or a grid over a box: a FITS image or cube in physical kpc that opens "
             u"in the image or cube window, for a figure."_s);
    reasoned(Tool::VelocityField, this->velocityUnavailableReason(),
             u"Grid the particles' velocity (vx, vy, vz) over a box with the SPH kernel and "
             u"open it as streamlines and arrows in the velocity viewer."_s);
    reasoned(Tool::CopyRegion, this->cropUnavailableReason(),
             u"Copy the particles inside the box or sphere regions applied here, or of the "
             u"SubFind object selected, from the backend's machine to this computer as a "
             u"Gadget HDF5 file with the same units, and open it here."_s);

    // The count of the unplaced sources rides on the label, as the left dock's
    // button carried it.
    if (m_actionUnplaced)
        m_actionUnplaced->setText(CatalogueToolGate::unplacedLabel(m_unplacedCount));

    const CatalogueToolGate::Inputs in = this->toolGateInputs();
    for (const CatalogueToolGate::Entry &e : CatalogueToolGate::kTable) {
        QAction *a = m_toolActions[idx(e.tool)];
        if (!a)
            continue;
        const CatalogueToolGate::Decision d = CatalogueToolGate::decide(e.tool, in);
        a->setVisible(d.visible);
        a->setEnabled(d.enabled);
    }
    // A submenu whose tools are all left out is left out too (the SubFind
    // objects of a plain catalogue), not shown empty.
    for (auto it = m_toolSubmenus.cbegin(); it != m_toolSubmenus.cend(); ++it) {
        if (!it.value())
            continue;
        bool any = false;
        for (QAction *a : it.value()->actions())
            any = any || a->isVisible();
        it.value()->menuAction()->setVisible(any);
    }
}

void vtkWindowCatalogue3D::mountToolsInInspector(InspectorPanel *panel)
{
    if (!panel)
        return;
    // Every tool, from the one table, as the cube and image windows do.
    for (const CatalogueTool &t : catalogueTools())
        panel->addTool(t.group, t.action->text().remove(u'&'), t.action);
}

QString vtkWindowCatalogue3D::diagnosticsCaption(Tool tool)
{
    // The Parameters tab's caption: the tool's own name.
    switch (tool) {
    case Tool::PhaseDiagram:
        return u"Phase Diagram"_s;
    case Tool::ObjectProfiles:
        return u"Profiles of This Object"_s;
    case Tool::ObjectStarFormation:
        return u"Star Formation of This Object"_s;
    default:
        break;
    }
    return u"Selection Diagnostics"_s;
}

void vtkWindowCatalogue3D::hostDiagnostics(SimulationDiagnosticsDialog *dialog, Tool tool)
{
    // Its result is a tab of the Results row, not a window of its own (#1005). Installed
    // before anything can run: a run started at creation shows its result at once.
    const QPointer<vtkWindowCatalogue3D> self(this);
    const QString caption = diagnosticsCaption(tool);
    dialog->setResultHost([self, tool, caption](QWidget *result) {
        if (!self)
            return;
        const QString productId = self->diagnosticsProductId(tool);
        self->showResultTab(productId, caption,
                            visivo::resultrow::productTabKey(u"diagnostics"_s, productId), result);
    });
}

void vtkWindowCatalogue3D::setDiagnosticsToolOn(Tool tool, bool on)
{
    using Dialog = SimulationDiagnosticsDialog;
    QPointer<Dialog> &slot = m_diagnostics[idx(tool)];
    const QString caption = diagnosticsCaption(tool);
    QAction *action = m_toolActions[idx(tool)];

    if (!on) {
        // Off the stack, and whatever tool is still on underneath comes back. The result
        // window is its own: it stays while it is on show, else it goes with the tool.
        m_toolSettings.release(caption);
        m_toolSettings.refresh(/*reveal=*/false);
        if (slot && !slot->releaseParameters())
            slot.clear();
        // No Inspector to take it off: the block was a small window of its own.
        if (!m_toolSettings.panel() && slot && slot->parametersBlock())
            slot->parametersBlock()->hide();
        return;
    }

    // A tool that cannot run says why and goes back off, as the dialogs did by not opening.
    const auto refuse = [action]() {
        if (action) {
            const QSignalBlocker blocker(action);
            action->setChecked(false);
        }
    };
    Dialog *dialog = slot.data();
    const bool reused = dialog != nullptr;   // its window was left on show
    if (tool == Tool::PhaseDiagram) {
        bool ready = false;
        const QString tip = this->gasPhaseTip(&ready);
        if (!ready) {
            QMessageBox::information(this, u"Phase Diagram (all gas)"_s, tip);
            refuse();
            return;
        }
        if (!dialog) {
            // No filters and no follower of this window's: all the gas.
            const visivo::profiles::GasPhasePreset preset = visivo::profiles::gasPhasePreset(
                    this->m_tableFormat, this->m_componentMetadata);
            dialog = new Dialog(this->backendUrl, this->backendToken, this->remoteSessionId,
                                this->remoteDatasetId, this->numericColumns(), {}, this);
            this->hostDiagnostics(dialog, tool);   // before the preset's run opens its result
            // Detached first, so that the run the preset starts opens the result window.
            dialog->detachParameters({ Dialog::Kind::Phase });
            dialog->setGasPhasePreset(preset, this->shownName());
        }
    } else if (tool == Tool::SelectionDiagnostics) {
        if (!dialog) {
            dialog = this->createDiagnosticsDialog();
            this->hostDiagnostics(dialog, tool);
            dialog->detachParameters({ Dialog::Kind::Histogram, Dialog::Kind::Profile,
                                       Dialog::Kind::Phase, Dialog::Kind::Totals,
                                       Dialog::Kind::Star });
        }
    } else {
        dialog = this->openObjectDialog(tool == Tool::ObjectStarFormation);
        if (!dialog) {
            refuse();
            return;
        }
    }
    if (!slot || slot.data() != dialog) {
        slot = dialog;
        this->hostDiagnostics(dialog, tool);
        // The tool is off when its window goes (the gas window it hangs on was closed).
        // A window this tool has left behind (its result stayed on show, the tool was
        // switched on for another object) says nothing about the tool.
        QObject::connect(dialog, &QObject::destroyed, this, [this, tool, gone = dialog]() {
            const QPointer<Dialog> &current = m_diagnostics[idx(tool)];
            if (current && current.data() != gone)
                return;
            if (QAction *a = m_toolActions[idx(tool)])
                if (a->isChecked())
                    a->setChecked(false);
        });
    }

    ToolParamBlock *block = dialog->claimParameters();
    if (!block)
        return;
    if (m_toolSettings.panel()) {
        m_toolSettings.claim(caption, block);
    } else {
        // No Inspector (no workspace chrome): the block opens as a small tool window
        // rather than leaving the tool with nowhere to show.
        block->setParent(this, Qt::Tool);
        block->show();
        block->raise();
    }
    // The tool is on again for a result still on show (or for the same object): bring
    // that window forward. A new one opens when its run starts.
    if (reused)
        dialog->showResults();
}

void vtkWindowCatalogue3D::setSmoothToolOn(Tool tool, bool on)
{
    const bool velocity = tool == Tool::VelocityField;
    QPointer<ParticleSmoothBlock> &slot = m_smoothBlocks[velocity ? 1 : 0];
    const QString caption = velocity ? u"Velocity Field"_s : u"Smoothed Slice / Cube"_s;

    if (!on) {
        // Off the stack, and whatever tool is still on underneath comes back. The block goes
        // with the tool: a run still out is given up, as when the dialog was closed on it.
        // It deletes itself later: the switch may come from one of its own signals.
        m_toolSettings.release(caption);
        m_toolSettings.refresh(/*reveal=*/false);
        if (slot)
            slot->shutDown();
        slot.clear();
        return;
    }
    if (slot)
        return;
    ParticleSmoothBlock *block = this->createSmoothBlock(velocity);
    if (!block) {
        // A tool that cannot run says why (createSmoothBlock) and goes back off.
        if (QAction *action = m_toolActions[idx(tool)]) {
            const QSignalBlocker blocker(action);
            action->setChecked(false);
        }
        return;
    }
    slot = block;
    // Closed with its X when there is no Inspector: the tool is off with it.
    QObject::connect(block, &ParticleSmoothBlock::windowClosed, this, [this, tool]() {
        if (QAction *a = m_toolActions[idx(tool)])
            if (a->isChecked())
                a->setChecked(false);
    });
    if (m_toolSettings.panel()) {
        m_toolSettings.claim(caption, block);
    } else {
        // No Inspector (no workspace chrome): the block opens as a small tool window
        // rather than leaving the tool with nowhere to show.
        block->setParent(this, Qt::Tool);
        block->show();
        block->raise();
    }
}

void vtkWindowCatalogue3D::revealFilters()
{
    // The filter list belongs to the pane in use: its own Add, Remove, Clear All
    // and Apply act on it (swapPaneFiltersPage), so it is the page mounted now.
    if (m_workspaceChrome)
        m_workspaceChrome->revealInspectorTab(1);   // Analysis
    QWidget *page = m_paneFiltersPage ? m_paneFiltersPage.data() : m_pageFilters.data();
    if (auto *section = qobject_cast<visivo::dock::CollapsibleSection *>(page))
        section->setExpanded(true);
}
