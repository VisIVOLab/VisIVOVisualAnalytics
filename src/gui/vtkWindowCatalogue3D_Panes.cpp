// vtkWindowCatalogue3D_Panes.cpp
// Compare Quantity as panes of one window (#604): a 1 / 2 / 4 pane grid, an active
// pane, pop-out and dock-back, a quantity per pane from the header, and the Session
// Data rows that list what the panes show. The grid is the cube window's (PaneGrid);
// the linking of the views is the comparison group's (vtkWindowCatalogue3D_Compare.cpp),
// which is why a pane is a group member whose view sits here.

#include "vtkWindowCatalogue3D.h"

#include "InspectorPanel.h"
#include "PaneGrid.h"
#include "PaneToolbar.h"
#include "ParticleLayersPanel.h"
#include "WorkspaceChrome.h"
#include "app/ProductRegistry.h"
#include "app/DatasetName.h"
#include "app/PaneDebug.h"
#include "theme/VisivoTheme.h"
#include "ui_vtkWindowCatalogue3D.h"

#include <QAction>
#include <QApplication>
#include <QCryptographicHash>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QMenu>
#include <QSettings>
#include <QSplitter>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <vtkGenericOpenGLRenderWindow.h>

#include <algorithm>
#include <memory>

using namespace Qt::StringLiterals;
using namespace visivo::panes;

namespace {

// Restore Last Comparison looks for the rows every 100 ms (the first look is at once), and
// gives up after a minute.
constexpr int kRestorePollMs = 100;
constexpr int kRestoreWaitPolls = 600;

// Takes a view out of the layout it sits in, so it can be added to another.
void takeOut(QWidget *view)
{
    if (!view)
        return;
    if (QWidget *p = view->parentWidget())
        if (QLayout *l = p->layout())
            l->removeWidget(view);
}

QString quantityText(const QComboBox *combo)
{
    return combo ? combo->currentText().remove(u"raw:"_s) : QString();
}

} // namespace

vtkWindowCatalogue3D *vtkWindowCatalogue3D::paneHostOrSelf()
{
    return this->m_paneHost ? this->m_paneHost.data() : this;
}

const vtkWindowCatalogue3D *vtkWindowCatalogue3D::paneHostOrSelf() const
{
    return this->m_paneHost ? this->m_paneHost.data() : this;
}

vtkWindowCatalogue3D *vtkWindowCatalogue3D::activePaneWindow()
{
    if (this->m_paneGrid && this->m_activePane >= 0 && this->m_activePane < kSlots
        && this->m_paneWindows[this->m_activePane])
        return this->m_paneWindows[this->m_activePane];
    return this;
}

int vtkWindowCatalogue3D::paneSlotOf(const vtkWindowCatalogue3D *window) const
{
    for (int i = 0; i < kSlots; ++i)
        if (this->m_paneWindows[i] == window)
            return i;
    return -1;
}

bool vtkWindowCatalogue3D::paneShown(const vtkWindowCatalogue3D *window) const
{
    const int slot = this->paneSlotOf(window);
    return slot < 0 || visibleSlots(this->m_paneCount, this->m_paneStacked)[slot];
}

bool vtkWindowCatalogue3D::paneStacked() const
{
    // A second click on the toolbar's "2" is the user's choice over the width heuristic.
    if (this->m_paneStackedOverride)
        return *this->m_paneStackedOverride;
    // Narrow grid: two panes one above the other (as the cube window decides). The grid's
    // own width is only true once it has been laid out; a grid just built (a restored
    // comparison builds it and asks at once) still has the default size of a new widget.
    // The page it sits in is laid out with the window, and is as wide as the grid will be.
    const QWidget *place = this->m_paneRoot ? this->m_paneRoot->parentWidget() : nullptr;
    const int gridWidth = place && place->isVisible() ? place->width() : 0;
    return visivo::panes::stackedForWidth(gridWidth, this->width());
}

void vtkWindowCatalogue3D::ensurePaneGrid()
{
    if (this->m_paneGrid || this->m_paneHost || !this->m_renderHost)
        return;
    // Opening on one pane is not a comparison to remember: the saved one stays until the
    // layout really changes.
    const QScopedValueRollback<bool> quiet(this->m_restoringPanes, true);
    QWidget *container = this->m_renderHost->parentWidget();
    QLayout *layout = container ? container->layout() : nullptr;
    if (!layout)
        return;

    this->m_paneRoot = new QWidget(container);
    auto *column = new QVBoxLayout(this->m_paneRoot);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(8);   // as the cube's column above its grid

    // The cube window's strip above the grid (PaneToolbar): 1 / 2 / 4, Linked, the render
    // chip. It is there from the start, on one pane; choosing 2 or 4 adds panes.
    auto *toolbar = new PaneToolbar(this->m_paneRoot);
    this->m_paneToolbar = toolbar;
    // The "2" glyph follows the width rule while 1 or 4 panes are shown (#991).
    toolbar->setStackedSource([this]() { return this->paneStacked(); });
    column->addWidget(toolbar);
    QObject::connect(toolbar, &PaneToolbar::paneCountRequested, this,
                     &vtkWindowCatalogue3D::requestPaneCount);
    QObject::connect(toolbar, &PaneToolbar::splitFlipRequested, this, [this]() {
        // Side by side shows slots 0 and 1, stacked 0 and 2: the second pane moves with the
        // flip, so the same two quantities are shown either way (not the pane in the other
        // slot).
        std::swap(this->m_paneWindows[1], this->m_paneWindows[2]);
        if (this->m_activePane == 1 || this->m_activePane == 2)
            this->m_activePane = 3 - this->m_activePane;
        this->m_paneStackedOverride = !this->m_paneStacked;
        this->setPaneCount(2);
    });
    // The same switch in the View menu, kept in step by the strip.
    ui->menuView->addAction(toolbar->stackPanesAction());
    toolbar->linkedButton()->setToolTip(
            u"Camera, selection, filters and timeline step follow the other panes. Each pane's own "
            u"Linked button leaves or joins the group alone."_s);
    QObject::connect(toolbar->linkedButton(), &QToolButton::clicked, this,
                     &vtkWindowCatalogue3D::setPanesLinked);
    this->m_paneRenderChip = toolbar->addChip(
            { u"render"_s,
              u"Linked: panes match the rendering (shape, size, render budget, ray-traced light). "
              u"Quantity, colour map, range and scale stay each pane's own."_s,
              true, [this](bool on) { this->setPanesRenderingLinked(on); } });
    // One action, not a toggle: density, temperature and sound speed in three linked panes.
    this->m_paneCompareButton = toolbar->addActionButton(
            u"Compare quantities"_s,
            u"Density, temperature and sound speed of this gas in three linked panes."_s,
            [this]() { this->openCompareQuantitiesPreset(); });
    // The same panes as the maps of one object: surface density, mass-weighted temperature
    // and entropy on one framing (#393).
    this->m_paneObjectMapsButton = toolbar->addActionButton(
            u"Object maps"_s,
            u"Density, temperature and entropy of this gas as projected maps of one object, "
            u"in three linked panes."_s,
            [this]() { this->openObjectMapsPreset(); });
    // The box the maps cover when the catalogue states no radius for the object, physical kpc.
    this->m_objectMapsBoxSpin = new QDoubleSpinBox(toolbar);
    this->m_objectMapsBoxSpin->setRange(1.0, 1.0e6);
    this->m_objectMapsBoxSpin->setDecimals(0);
    this->m_objectMapsBoxSpin->setSingleStep(100.0);
    this->m_objectMapsBoxSpin->setValue(visivo::particlepanes::kDefaultObjectBoxKpc);
    this->m_objectMapsBoxSpin->setSuffix(u" kpc"_s);
    this->m_objectMapsBoxSpin->setPrefix(u"box "_s);
    this->m_objectMapsBoxSpin->setFixedWidth(104);
    this->m_objectMapsBoxSpin->setStyleSheet(u"QDoubleSpinBox{font-size:10px;}"_s);
    this->m_objectMapsBoxSpin->setToolTip(
            u"Object maps: the side of the box the maps cover, in physical kpc, for an object "
            u"whose catalogue has no radius (a legacy FoF group lists only a centre of mass). "
            u"A SubFind object is framed by its own R200, R500 or half-mass radius instead. "
            u"Applied the next time Object maps runs."_s);
    toolbar->addActionWidget(this->m_objectMapsBoxSpin);
    toolbar->setLinkAvailable(false, false);   // one pane: nothing to link

    auto *splitter = new QSplitter(Qt::Horizontal, this->m_paneRoot);
    splitter->setChildrenCollapsible(false);
    column->addWidget(splitter, 1);
    // The grid sits in a vertical splitter whose second place is the Results row (#1005): the
    // plots and tables of the tools, hidden until the first one opens.
    auto *resultSplit = new QSplitter(Qt::Vertical, container);
    resultSplit->setObjectName(u"resultSplitter"_s);
    resultSplit->setChildrenCollapsible(false);
    resultSplit->addWidget(this->m_paneRoot);
    resultSplit->setStretchFactor(0, 1);
    layout->replaceWidget(this->m_renderHost, resultSplit);
    this->buildResultRow(resultSplit);

    this->m_paneGrid = new PaneGrid(splitter, this, this);
    this->m_paneGrid->setTitleProvider([this](int slot) {
        const vtkWindowCatalogue3D *w = this->m_paneWindows[slot];
        return u"%1 · %2"_s.arg(this->shownName(), quantityText(w ? w->comboMapColor : nullptr));
    });
    this->m_paneGrid->build();
    // A press anywhere in a pane (its view too) makes it the active one.
    this->m_paneGrid->setPressActivates(true);

    for (int i = 0; i < kSlots; ++i) {
        PaneGrid::Slot &slot = this->m_paneGrid->slot(i);
        // The quantity: a dropdown of the particles' columns, plus the pane's own actions.
        auto *menu = new QMenu(slot.titleBtn);
        QObject::connect(menu, &QMenu::aboutToShow, this,
                         [this, i, menu]() { this->populatePaneMenu(i, menu); });
        slot.titleBtn->setMenu(menu);
        // Linked: this pane's camera and selection follow the group (and relinking
        // adopts the group's) — the comparison card's toggle, in the header.
        auto *link = new QToolButton();
        link->setObjectName(u"paneLink"_s);
        link->setCheckable(true);
        link->setToolButtonStyle(Qt::ToolButtonTextOnly);
        link->setCursor(Qt::PointingHandCursor);
        link->setStyleSheet(QStringLiteral(
                "QToolButton{background:transparent;border:1px solid #2A3238;border-radius:2px;"
                "color:%1;font-size:10px;padding:1px 6px;}"
                "QToolButton:checked{border-color:%2;color:%2;}")
                                    .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant()),
                                         QLatin1StringView(VisivoTheme::kPrimary())));
        QObject::connect(link, &QToolButton::clicked, this, [this, i](bool linked) {
            if (vtkWindowCatalogue3D *w = this->m_paneWindows[i])
                w->setComparisonLinked(linked);
            this->refreshPaneHeaders();
        });
        slot.controls->addWidget(link);
    }
    QObject::connect(this->m_paneGrid, &PaneGrid::headerPressed, this,
                     [this](int slot) { this->setActivePane(slot); });
    QObject::connect(this->m_paneGrid, &PaneGrid::maximiseToggled, this, [this](int slot) {
        // In-workspace maximise: the pane fills the grid; the same button restores.
        if (this->m_paneGrid->isMaximised()) {
            this->m_paneGrid->resetMaximiseButtons();
            this->setPaneCount(this->m_paneCount);
        } else {
            this->setActivePane(slot);
            this->m_paneGrid->showOnly(slot);
            // One pane is on screen: the toggle reads 1 until the layout is restored or chosen.
            if (this->m_paneToolbar)
                this->m_paneToolbar->setMaximised(this->paneStacked());
        }
    });
    QObject::connect(this->m_paneGrid, &PaneGrid::paneDetached, this,
                     [this](int slot) { this->setActivePane(slot); });
    QObject::connect(this->m_paneGrid, &PaneGrid::paneDocked, this, [this](int slot) {
        // A view moved between top-level windows: draw it again where it is now.
        if (vtkWindowCatalogue3D *w = this->m_paneWindows[slot])
            if (w->renderWindow)
                w->renderWindow->Render();
    });
    this->m_paneWindows[0] = this;
    this->m_paneControlsPage = this->m_pageViz;
    this->m_paneFiltersPage = this->m_pageFilters;
    QObject::connect(this->comboMapColor, &QComboBox::currentIndexChanged, this,
                     [this]() { this->refreshPaneHeaders(); });
    this->mountPane(0);
    this->setPaneCount(1);
    this->setActivePane(0);
    this->refreshPaneToolbar();
}

void vtkWindowCatalogue3D::mountPane(int slot)
{
    if (!this->m_paneGrid || slot < 0 || slot >= kSlots)
        return;
    vtkWindowCatalogue3D *w = this->m_paneWindows[slot];
    QWidget *view = w ? w->m_renderHost.data() : nullptr;
    QHBoxLayout *host = this->m_paneGrid->slot(slot).viewHostLayout;
    if (!host)
        return;
    // Whatever else sits in this slot goes home first: another view's page, or the
    // placeholder of an empty slot.
    while (host->count()) {
        QLayoutItem *item = host->takeAt(0);
        QWidget *old = item ? item->widget() : nullptr;
        delete item;
        if (!old || old == view)
            continue;
        bool returned = false;
        for (int i = 0; i < kSlots && !returned; ++i) {
            vtkWindowCatalogue3D *other = this->m_paneWindows[i];
            if (other && other->m_renderHost == old) {
                other->returnPaneView();
                returned = true;
            }
        }
        if (!returned)
            old->deleteLater();   // an empty slot's placeholder
    }
    if (view) {
        takeOut(view);
        host->addWidget(view);
        view->show();
    }
}

void vtkWindowCatalogue3D::returnPaneView()
{
    // Back to the page of this window it was taken from, hidden: the window's own
    // view is not shown in its central area while a grid holds the panes.
    if (!this->m_renderHost || !this->m_viewHome)
        return;
    takeOut(this->m_renderHost);
    if (QLayout *l = this->m_viewHome->layout())
        l->addWidget(this->m_renderHost);
    else
        this->m_renderHost->setParent(this->m_viewHome);
    this->m_renderHost->hide();
}

bool vtkWindowCatalogue3D::addPaneWindow(vtkWindowCatalogue3D *peer, int slot)
{
    this->ensurePaneGrid();
    if (!this->m_paneGrid || !peer)
        return false;
    std::array<bool, kSlots> taken{};
    for (int i = 0; i < kSlots; ++i)
        taken[i] = this->m_paneWindows[i] != nullptr;
    int count = this->m_paneCount;
    // The layout as it is drawn (its orientation was decided when it was last laid out).
    if (slot < 0)
        slot = slotForNewPane(this->m_paneCount, this->m_paneStacked, taken, &count);
    if (slot < 0 || taken[slot])
        return false;

    this->m_paneWindows[slot] = peer;
    this->m_hadComparisonPanes = true;
    peer->m_paneHost = this;
    peer->m_ownerScope = this->m_ownerScope;
    // The pane's quantity names its header and its Session Data row (the host lists them).
    QObject::connect(peer->comboMapColor, &QComboBox::currentIndexChanged, this, [this]() {
        this->refreshPaneHeaders();
        this->refreshPaneProducts();
    });
    if (count != this->m_paneCount || this->m_paneGrid->isMaximised())
        this->setPaneCount(count);   // shows the slot, mounts every pane (and leaves maximise)
    else
        this->mountPane(slot);
    // A new layout may have moved the pane to a slot it shows.
    const int placedAt = this->paneSlotOf(peer);
    this->refreshPaneProducts();
    this->setActivePane(placedAt >= 0 ? placedAt : slot);
    this->savePaneSession();
    return true;
}

void vtkWindowCatalogue3D::setPaneCount(int panes)
{
    if (!this->m_paneGrid)
        return;
    panes = normalisedCount(panes);
    visivo::panedebug::Laps laps(u"window"_s);
    // Out of a maximised pane first: a layout change leaves maximise mode.
    this->m_paneGrid->resetMaximiseButtons();
    // Shrinking to one pane keeps the active pane's view: it moves to slot 0.
    const int swap = survivorSwapSlot(panes, this->m_paneCount, this->m_activePane);
    if (swap >= 0)
        std::swap(this->m_paneWindows[0], this->m_paneWindows[swap]);
    // A layout change re-negotiates the grid: popped-out panes come back first.
    for (int i = 0; i < kSlots; ++i)
        this->m_paneGrid->dock(i);
    laps.lap(u"setPaneCount: dock popped-out"_s);
    this->m_paneCount = panes;
    if (panes == 1)
        this->m_activePane = 0;
    // The orientation is decided here, from the width now; everything else that asks which
    // slots are shown uses this answer (m_paneStacked), so a window widened after opening
    // does not hide a pane.
    const bool stacked = panes == 2 && this->paneStacked();
    this->m_paneStacked = stacked;
    // A pane in a slot this layout hides moves into one it shows (4 -> 2, or a stacked pair
    // that is now side by side), with its view, before the views are mounted.
    {
        std::array<bool, kSlots> taken{};
        for (int i = 0; i < kSlots; ++i)
            taken[i] = this->m_paneWindows[i] != nullptr;
        const std::array<int, kSlots> to = slotsForLayout(taken, visibleSlots(panes, stacked));
        std::array<QPointer<vtkWindowCatalogue3D>, kSlots> moved;
        int active = this->m_activePane;
        for (int i = 0; i < kSlots; ++i) {
            if (!taken[i])
                continue;
            moved[to[i]] = this->m_paneWindows[i];
            if (i == this->m_activePane)
                active = to[i];
        }
        this->m_paneWindows = moved;
        this->m_activePane = active;
    }
    for (int i = 0; i < kSlots; ++i)
        this->mountPane(i);
    laps.lap(u"setPaneCount: mount views"_s);
    this->refreshPaneProducts();   // the Session Data badges name the slots the panes are in now
    laps.lap(u"setPaneCount: Session Data rows"_s);
    this->m_paneGrid->applyVisibility(visibleSlots(panes, stacked));
    this->m_paneGrid->equaliseSplits(panes, stacked);
    if (this->m_paneToolbar)
        this->m_paneToolbar->setLayoutState(panes, this->paneStacked());
    laps.lap(u"setPaneCount: show / hide slots"_s);
    if (!visibleSlots(panes, stacked)[this->m_activePane])
        this->setActivePane(0);
    else
        this->setActivePane(this->m_activePane);
    laps.lap(u"setPaneCount: active pane (Inspector pages)"_s);
    this->refreshPaneHeaders();
    // The sidebar's comparison card counts the panes shown: it follows the layout.
    this->refreshComparisonGroupUi();
    this->savePaneSession();
    laps.lap(u"setPaneCount: headers + session"_s);
}

void vtkWindowCatalogue3D::setActivePane(int slot)
{
    if (!this->m_paneGrid || slot < 0 || slot >= kSlots || !this->m_paneWindows[slot])
        return;
    const bool changed = this->m_activePane != slot;
    this->m_activePane = slot;
    for (int i = 0; i < kSlots; ++i)
        this->m_paneGrid->styleSlot(i, i == slot);
    vtkWindowCatalogue3D *w = this->m_paneWindows[slot];
    this->showPaneControls(w);
    // The Session Data row of the pane's quantity follows (without re-activating it).
    if (this->m_workspaceChrome)
        this->m_workspaceChrome->selectSessionProduct(this->paneProductId(w));
    // The pane in use is part of the session: the next window on this table opens on it.
    // (A restore saves once, at its end; savePaneSession skips it.)
    if (changed)
        this->savePaneSession();
}

void vtkWindowCatalogue3D::showPaneControls(vtkWindowCatalogue3D *window)
{
    if (!this->m_workspaceChrome || !window || !window->m_pageViz)
        return;
    QWidget *next = window->m_pageViz;
    if (this->m_paneControlsPage != next)
        this->swapPaneControlsPage(next);
    this->swapPaneFiltersPage(window->m_pageFilters);
}

void vtkWindowCatalogue3D::swapPaneControlsPage(QWidget *next)
{
    // The host's left dock shows the controls of the ACTIVE pane's window: its quantity,
    // colour map, range and scale, shape, ray-traced light and the comparison card.
    if (QWidget *current = this->m_paneControlsPage) {
        // Back to the window it belongs to, hidden (it is deleted with that window).
        vtkWindowCatalogue3D *owner = this;
        for (int i = 0; i < kSlots; ++i)
            if (this->m_paneWindows[i] && this->m_paneWindows[i]->m_pageViz == current)
                owner = this->m_paneWindows[i];
        this->m_workspaceChrome->removeSessionLayers(current, owner);
    }
    next->show();
    this->m_workspaceChrome->addSessionLayers(next);
    this->m_paneControlsPage = next;
}

void vtkWindowCatalogue3D::swapPaneFiltersPage(QWidget *filters)
{
    // The filters of the Inspector's Analysis tab are the active pane's too: its Add, Remove,
    // Clear All and Apply act on that pane's own list, so an unlinked pane filters itself
    // only and a linked one shares with the group (the host's list took every click before).
    InspectorPanel *inspector = this->m_workspaceChrome ? this->m_workspaceChrome->inspectorPanel()
                                                         : nullptr;
    if (!inspector || !filters || this->m_paneFiltersPage == filters)
        return;
    if (QWidget *current = this->m_paneFiltersPage) {
        vtkWindowCatalogue3D *owner = this;
        for (int i = 0; i < kSlots; ++i)
            if (this->m_paneWindows[i] && this->m_paneWindows[i]->m_pageFilters == current)
                owner = this->m_paneWindows[i];
        inspector->removeAnalysisSection(current, owner);
    }
    filters->show();
    inspector->addAnalysisSection(filters);
    this->m_paneFiltersPage = filters;
}

void vtkWindowCatalogue3D::populatePaneMenu(int slot, QMenu *menu)
{
    menu->clear();
    vtkWindowCatalogue3D *w = this->m_paneWindows[slot];
    if (!w) {
        menu->addAction(u"Add a quantity here"_s, this, [this]() { this->openQuantityComparison(); });
        return;
    }
    // Colour by: the same choices as the pane's own Colour by control.
    if (w->comboMapColor) {
        const int current = w->comboMapColor->currentIndex();
        for (int i = 0; i < w->comboMapColor->count(); ++i) {
            QAction *a = menu->addAction(w->comboMapColor->itemText(i).remove(u"raw:"_s));
            a->setCheckable(true);
            a->setChecked(i == current);
            QPointer<vtkWindowCatalogue3D> target = w;
            QObject::connect(a, &QAction::triggered, this, [target, i]() {
                if (target && target->comboMapColor)
                    target->comboMapColor->setCurrentIndex(i);
            });
        }
        menu->addSeparator();
    }
    const bool inGroup = !w->m_comparisonGroup.isEmpty();
    QAction *link = menu->addAction(u"Linked to the other panes"_s);
    link->setCheckable(true);
    link->setChecked(w->m_comparisonLinked && inGroup);
    link->setEnabled(inGroup);
    QObject::connect(link, &QAction::triggered, this, [this, slot](bool on) {
        if (vtkWindowCatalogue3D *p = this->m_paneWindows[slot])
            p->setComparisonLinked(on);
        this->refreshPaneHeaders();
    });
    menu->addAction(this->m_paneGrid->isDetached(slot) ? u"Dock back into the grid"_s
                                                        : u"Pop out to a window"_s,
                    this, [this, slot]() {
                        if (this->m_paneGrid->isDetached(slot))
                            this->m_paneGrid->dock(slot);
                        else
                            this->m_paneGrid->detach(slot);
                    });
    QAction *close = menu->addAction(u"Close this pane"_s, this,
                                     [this, slot]() { this->removePane(slot); });
    // The window that holds the grid is the first pane; closing it is closing the window.
    close->setEnabled(w != this);
}

void vtkWindowCatalogue3D::removePane(int slot)
{
    if (!this->m_paneGrid || slot < 0 || slot >= kSlots)
        return;
    vtkWindowCatalogue3D *w = this->m_paneWindows[slot];
    if (!w || w == this)
        return;
    w->close();   // closeEvent hands the view back and leaves the grid (forgetPane)
}

void vtkWindowCatalogue3D::forgetPane(vtkWindowCatalogue3D *window)
{
    if (!window)
        return;
    const int slot = this->paneSlotOf(window);
    if (slot < 0)
        return;
    if (this->m_paneGrid)
        this->m_paneGrid->dock(slot);
    if (this->m_paneControlsPage && this->m_paneControlsPage == window->m_pageViz
        && this->m_workspaceChrome && !this->m_closingPanes)
        this->showPaneControls(this);
    window->returnPaneView();
    this->m_paneWindows[slot] = nullptr;
    window->m_paneHost = nullptr;
    if (this->m_closingPanes)
        return;

    // The layout shrinks to what is left: the panes keep their order in the lowest slots.
    QList<vtkWindowCatalogue3D *> alive;
    for (int i = 0; i < kSlots; ++i)
        if (this->m_paneWindows[i])
            alive << this->m_paneWindows[i].data();
    const int count = alive.size() <= 1 ? 1 : alive.size() == 2 ? 2 : 4;
    const bool stacked = count == 2 && this->paneStacked();
    const std::array<bool, kSlots> visible = visibleSlots(count, stacked);
    this->m_paneWindows = {};
    int next = 0;
    for (vtkWindowCatalogue3D *w : alive) {
        while (next < kSlots && !visible[next])
            ++next;
        this->m_paneWindows[std::min(next, kSlots - 1)] = w;
        ++next;
    }
    this->m_activePane = 0;
    this->setPaneCount(count);
    this->refreshPaneProducts();
}

void vtkWindowCatalogue3D::refreshPaneHeaders()
{
    if (!this->m_paneGrid)
        return;
    for (int i = 0; i < kSlots; ++i) {
        PaneGrid::Slot &slot = this->m_paneGrid->slot(i);
        const vtkWindowCatalogue3D *w = this->m_paneWindows[i];
        if (!slot.titleBtn)
            continue;
        if (!w) {
            slot.titleBtn->setText(u"Empty pane ▾"_s);
            slot.qualifier->setText(QString());
            if (QToolButton *link = slot.controls->parentWidget()
                        ? slot.controls->parentWidget()->findChild<QToolButton *>(u"paneLink"_s)
                        : nullptr)
                link->hide();
            // The slot says how to fill it.
            if (slot.viewHostLayout && slot.viewHostLayout->count() == 0) {
                auto *hint = new QLabel(u"No quantity in this pane.\nOpen its header menu to add one."_s);
                hint->setAlignment(Qt::AlignCenter);
                hint->setStyleSheet(QStringLiteral("color:%1; font-size:11px;")
                                            .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
                slot.viewHostLayout->addWidget(hint);
            }
            continue;
        }
        slot.titleBtn->setText(quantityText(w->comboMapColor) + u" ▾"_s);
        QStringList shape;
        // The mode the pane is drawn in, not the shape kept for when ray-traced light is off.
        if (w->geometryMode == GeometryMode::Raytraced)
            shape << u"ray-traced"_s;
        else if (w->geometryMode == GeometryMode::Components)
            shape << u"components"_s;
        else if (w->comboGeometry)
            shape << w->comboGeometry->currentText().toLower();
        if (w->drawnOnBackend())
            shape << u"on backend"_s;
        slot.qualifier->setText(shape.join(u" · "_s));
        if (QToolButton *link = slot.controls->parentWidget()
                    ? slot.controls->parentWidget()->findChild<QToolButton *>(u"paneLink"_s)
                    : nullptr) {
            const bool inGroup = !w->m_comparisonGroup.isEmpty();
            const QSignalBlocker block(link);
            link->setVisible(inGroup);
            link->setChecked(w->m_comparisonLinked && inGroup);
            link->setText(w->m_comparisonLinked ? u"Linked"_s : u"Unlinked"_s);
            link->setToolTip(u"Camera and selection follow the other panes. Click to make this "
                             "pane autonomous; click again to join them (it adopts their view)."_s);
        }
    }
    this->refreshPaneToolbar();
}

int vtkWindowCatalogue3D::livePaneCount() const
{
    int n = 0;
    for (const QPointer<vtkWindowCatalogue3D> &w : this->m_paneWindows)
        n += w ? 1 : 0;
    return n;
}

void vtkWindowCatalogue3D::requestPaneCount(int panes)
{
    panes = normalisedCount(panes);
    visivo::panedebug::mark(u"window"_s, u"click: %1-pane layout"_s.arg(panes));
    visivo::panedebug::Phase total(u"window"_s, u"layout switch, click to done"_s);
    // A layout with more slots than panes is filled with the next quantities, as Compare
    // Quantity does (an explicit choice of the user's); fewer slots hide panes, which keep
    // their quantity and come back with the layout.
    int live = this->livePaneCount();
    while (live < panes) {
        this->openQuantityComparison();
        const int now = this->livePaneCount();
        if (now <= live)
            break;   // busy or no room: the status bar says which
        live = now;
    }
    if (live >= panes)
        this->setPaneCount(panes);
    else if (this->m_paneToolbar) {
        // Not changed: the toggle goes back to what is on screen, the maximised pane's 1 included.
        if (this->m_paneToolbar->maximised())
            this->m_paneToolbar->setMaximised(this->paneStacked());
        else
            this->m_paneToolbar->setLayoutState(this->m_paneCount, this->paneStacked());
    }
}

void vtkWindowCatalogue3D::refreshPaneToolbar()
{
    if (!this->m_paneToolbar)
        return;
    // The master reads the panes' own state: on only when every pane follows the group.
    int panes = 0, linked = 0, matched = 0;
    for (const QPointer<vtkWindowCatalogue3D> &w : this->m_paneWindows) {
        if (!w)
            continue;
        ++panes;
        linked += (w->m_comparisonLinked && !w->m_comparisonGroup.isEmpty()) ? 1 : 0;
        matched += w->m_comparisonRepresentationLinked ? 1 : 0;
    }
    const bool hasTargets = panes > 1;
    const bool linkedOn = hasTargets && linked == panes;
    if (QToolButton *button = this->m_paneToolbar->linkedButton()) {
        const QSignalBlocker block(button);
        button->setChecked(linkedOn);
    }
    // The render chip needs two panes that follow the group, not all of them: one pane left
    // unlinked must not lock the others' rendering.
    this->m_paneToolbar->setLinkAvailable(hasTargets, linked >= 2);
    PaneToolbar::setChipChecked(this->m_paneRenderChip, panes == 0 || matched == panes);
    this->refreshComparePresetAction();
}

void vtkWindowCatalogue3D::setPanesLinked(bool linked)
{
    // Every pane of the grid, through the same call each pane's own Linked button makes
    // (joining adopts the group's view). QPointers: a pane may close while another adopts.
    QList<QPointer<vtkWindowCatalogue3D>> panes;
    for (const QPointer<vtkWindowCatalogue3D> &w : this->m_paneWindows)
        if (w)
            panes << w;
    for (const QPointer<vtkWindowCatalogue3D> &w : panes)
        if (w)
            w->setComparisonLinked(linked);
    this->refreshPaneHeaders();
}

void vtkWindowCatalogue3D::setPanesRenderingLinked(bool linked)
{
    QList<QPointer<vtkWindowCatalogue3D>> panes;
    for (const QPointer<vtkWindowCatalogue3D> &w : this->m_paneWindows)
        if (w)
            panes << w;
    for (const QPointer<vtkWindowCatalogue3D> &w : panes)
        if (w)
            w->setComparisonRepresentationLinked(linked);
    this->refreshPaneHeaders();
}

// ── Session Data ─────────────────────────────────────────────────────────────

QString vtkWindowCatalogue3D::paneProductId(const vtkWindowCatalogue3D *window) const
{
    return window ? u"quantity@%1"_s.arg(window->m_copilotRouteKey) : QString();
}

void vtkWindowCatalogue3D::refreshPaneProducts()
{
    vtkWindowCatalogue3D *host = this->paneHostOrSelf();
    if (host != this) {
        host->refreshPaneProducts();
        return;
    }
    if (this->m_resultRefreshHeld)
        return;
    // A peer not yet in a grid has no Session Data of its own to fill.
    if (this->m_ownerScope.isEmpty() || !this->m_pointTable || this->remoteDatasetId.isEmpty()
        || (this->m_madeAsPeer && !this->m_paneHost && !this->m_paneGrid))
        return;
    ProductRegistry &registry = ProductRegistry::instance();
    const auto base = [this]() {
        AnalysisProduct p;
        p.parentKey = this->filepath;
        p.parentLabel = this->shownName();
        p.ownerId = this->m_ownerScope;
        p.sourceDatasetId = this->remoteDatasetId;
        p.sessionId = this->remoteSessionId;
        return p;
    };

    // The particle type this window draws.
    AnalysisProduct component = base();
    component.productId = this->m_componentProductId =
            u"particles@%1"_s.arg(this->m_copilotRouteKey);
    component.kind = u"component"_s;
    const QString type = this->m_componentMetadata.value(u"name"_s).toString();
    component.label = u"%1 · %L2 rows"_s.arg(type.isEmpty() ? u"particles"_s : type)
                              .arg(this->m_tableRows);
    registry.registerProduct(component);
    QStringList ids{ component.productId };

    // The layers of the components view (#394), front first as the panel lists them: a
    // row each; activating one selects it in the panel, removing one takes it out.
    if (this->m_layersPanel && this->geometryMode == GeometryMode::Components) {
        const auto &layers = this->m_layersPanel->layers().layers;
        for (int i = static_cast<int>(layers.size()) - 1; i >= 0; --i) {
            const auto &layer = layers[i];
            AnalysisProduct p = base();
            p.productId = this->layerProductId(layer.reference);
            p.kind = u"layer"_s;
            p.renderer = u"particles"_s;   // activating the row selects it in the panel
            p.label = layer.visible ? layer.name : u"%1 (hidden)"_s.arg(layer.name);
            p.params.insert(u"component"_s, layer.reference);
            registry.registerProduct(p);
            ids << p.productId;
        }
    }

    // One row per pane: the quantity it shows. A pane the tree row is activated for comes
    // to the front; the number badge on the row says which pane it is.
    QHash<QString, QList<int>> assignments;
    QList<const vtkWindowCatalogue3D *> shown;
    QList<int> shownSlots;
    QStringList quantities;
    for (int i = 0; i < kSlots; ++i) {
        const vtkWindowCatalogue3D *w = this->m_paneWindows[i];
        if (!w && i == 0)
            w = this;   // before any pane is added the window itself is the only view
        if (!w)
            continue;
        shown << w;
        shownSlots << i;
        quantities << quantityText(w->comboMapColor);
    }
    // Two panes on the same quantity are two rows: told apart by their pane number.
    const QStringList labels = visivo::panes::paneRowLabels(quantities, shownSlots);
    for (int n = 0; n < shown.size(); ++n) {
        const vtkWindowCatalogue3D *w = shown[n];
        AnalysisProduct p = base();
        p.productId = this->paneProductId(w);
        p.kind = u"quantity"_s;
        p.renderer = u"particles"_s;   // showable: activating the row focuses its pane
        p.label = labels[n];
        p.params.insert(u"column"_s, w->comboMapColor ? w->comboMapColor->currentData().toString()
                                                      : QString());
        registry.registerProduct(p);
        ids << p.productId;
        assignments.insert(p.productId, { shownSlots[n] + 1 });
    }
    if (this->m_workspaceChrome)
        this->m_workspaceChrome->setSessionProductPaneAssignments(assignments);

    // The results the tools opened in the Results row (#1005): a row each while its tab is
    // open or put away; a tab closed with its X takes its row with it.
    for (auto it = this->m_resultRowLabels.begin(); it != this->m_resultRowLabels.end();) {
        const QString key = this->m_resultTabs.keyOf(it.key());
        const bool alive = this->m_resultRow
                && (this->m_resultRow->plotForKey(key) || this->m_resultRow->isParked(key));
        if (!alive) {
            this->m_resultTabs.forget(it.key());
            it = this->m_resultRowLabels.erase(it);
            continue;
        }
        AnalysisProduct p = base();
        p.productId = it.key();
        p.kind = u"result"_s;
        p.renderer = u"particles"_s;   // activating the row shows its tab (onSessionRowActivated)
        p.label = it.value();
        registry.registerProduct(p);
        ids << p.productId;
        ++it;
    }

    // The SubFind catalogue of this backend session, when one is open: a row that
    // raises its window (the catalogue is its own table, with its own window).
    for (QWidget *top : QApplication::topLevelWidgets()) {
        auto *other = qobject_cast<vtkWindowCatalogue3D *>(top);
        if (!other || other == this || other->remoteSessionId != this->remoteSessionId
            || other->m_componentMetadata.value(u"catalogue_kind"_s).toString() != u"subfind"_s
            || !other->isVisible())
            continue;
        AnalysisProduct p = base();
        p.productId = u"subfind@%1"_s.arg(other->m_copilotRouteKey);
        p.kind = u"subfind"_s;
        p.label = other->shownName();
        p.window = other;
        registry.registerProduct(p);
        ids << p.productId;
    }
    // A pane closed (or a catalogue window gone) since the last refresh takes its row with it.
    for (const QString &old : std::as_const(this->m_paneProductIds))
        if (!ids.contains(old))
            registry.removeProduct(old);
    this->m_paneProductIds = ids;
}

// paneRemovalRefusal and removePaneProducts are the window's Session Data removal handler
// (#580), installed in setupWorkspaceDocks.
QString vtkWindowCatalogue3D::paneRemovalRefusal(const AnalysisProduct &product) const
{
    if (product.productId == this->m_componentProductId)
        return u"these are the particles of this window; close the window instead"_s;
    if (product.kind == u"subfind"_s)
        return u"the catalogue has its own window; close that window"_s;
    if (product.kind == u"layer"_s)
        return QString();   // taken out of the picture
    if (this->paneProductId(this) == product.productId)
        return u"it is this window's own pane; close the window instead"_s;
    return QString();
}

void vtkWindowCatalogue3D::removePaneProducts(const QStringList &productIds)
{
    // A quantity row is a pane: closing the pane hands its view back, shrinks the layout
    // and takes the row out of the registry (forgetPane > refreshPaneProducts).
    for (const QString &id : productIds) {
        // A result of a tool: its tab closes and what it held is freed.
        if (this->m_resultTabs.owns(id)) {
            this->releaseResultTab(id);
            continue;
        }
        const QString layer = this->layerReferenceOfProduct(id);
        if (!layer.isEmpty() && this->m_layersPanel) {
            this->m_layersPanel->removeReference(layer);
            continue;
        }
        for (int i = 0; i < kSlots; ++i) {
            const vtkWindowCatalogue3D *w = this->m_paneWindows[i];
            if (w && w != this && this->paneProductId(w) == id) {
                this->removePane(i);
                break;
            }
        }
    }
}

void vtkWindowCatalogue3D::onSessionRowActivated(const QString &, const QString &productId)
{
    // A result of a tool: its tab is shown.
    if (this->m_resultTabs.owns(productId)) {
        this->m_resultTabs.show(productId);
        return;
    }
    // A layer row: the layer is shown in the Components card.
    const QString layer = this->layerReferenceOfProduct(productId);
    if (!layer.isEmpty()) {
        if (this->m_layersPanel)
            this->m_layersPanel->selectReference(layer);
        return;
    }
    // A quantity row: its pane becomes the active one.
    for (int i = 0; i < kSlots; ++i) {
        const vtkWindowCatalogue3D *w = this->m_paneWindows[i];
        if (!w && i == 0 && !this->m_paneGrid)
            w = this;
        if (w && this->paneProductId(w) == productId) {
            if (this->m_paneGrid) {
                // A pane hidden by a smaller layout comes back with the layout it needs.
                const std::array<bool, kSlots> visible =
                        visibleSlots(this->m_paneCount, this->m_paneStacked);
                if (!visible[i])
                    this->setPaneCount(4);
                this->setActivePane(i);
            }
            return;
        }
    }
}

// ── Session ──────────────────────────────────────────────────────────────────

visivo::particlepanes::PaneSession vtkWindowCatalogue3D::paneSession() const
{
    std::array<visivo::particlepanes::PaneSlotState, kSlots> cells;
    for (int i = 0; i < kSlots; ++i) {
        const vtkWindowCatalogue3D *w = this->m_paneWindows[i];
        if (!w)
            continue;
        QString name;
        if (w->comboMapColor) {
            const QString key = w->comboMapColor->currentData().toString();
            if (key.startsWith(u"raw:"_s))
                name = w->rawHeaders.value(key.mid(4).toInt());
        }
        cells[i] = { true, name, w->m_comparisonLinked || w->m_comparisonGroup.isEmpty() };
    }
    // The host's pane first: a restore starts from the host's own window, wherever the
    // pane sat in the grid when the session was saved.
    return visivo::particlepanes::makeSession(this->m_paneCount, this->m_activePane,
                                              this->paneSlotOf(this), cells, this->m_paneStacked);
}

void vtkWindowCatalogue3D::savePaneSession() const
{
    // A restore in progress saves once, at its end: a half-built layout is not the session.
    if (this->m_paneHost || this->m_restoringPanes || !this->m_pointTable
        || this->filepath.isEmpty())
        return;
    // A window that never held a comparison (it opened on one pane, or is a timeline step's
    // new window) leaves the saved one alone: Restore Last Comparison is still wanted.
    if (!this->m_hadComparisonPanes && this->livePaneCount() < 2)
        return;
    // By table, so the next window on it opens with the same comparison.
    QSettings settings;
    settings.beginGroup(u"layout_v2/particlePanes"_s);
    const QString key = QString::fromLatin1(
            QCryptographicHash::hash(this->filepath.toUtf8(), QCryptographicHash::Sha1).toHex());
    if (!this->m_paneGrid || this->paneSession().panes.size() < 2)
        settings.remove(key);
    else
        settings.setValue(key, QString::fromUtf8(QJsonDocument(
                                  visivo::particlepanes::toJson(this->paneSession()))
                                                         .toJson(QJsonDocument::Compact)));
    settings.endGroup();
}

visivo::particlepanes::PaneSession vtkWindowCatalogue3D::savedPaneSession() const
{
    QSettings settings;
    settings.beginGroup(u"layout_v2/particlePanes"_s);
    const QString key = QString::fromLatin1(
            QCryptographicHash::hash(this->filepath.toUtf8(), QCryptographicHash::Sha1).toHex());
    const QString saved = settings.value(key).toString();
    settings.endGroup();
    if (saved.isEmpty())
        return {};
    return visivo::particlepanes::fromJson(QJsonDocument::fromJson(saved.toUtf8()).object());
}

void vtkWindowCatalogue3D::scheduleRestorePanes()
{
    if (this->m_paneHost || !this->m_pointTable || this->m_paneRestoreTimer
        || this->livePaneCount() > 1)
        return;
    const visivo::particlepanes::PaneSession session = this->savedPaneSession();
    if (session.panes.size() < 2) {
        this->statusBar()->showMessage(u"No earlier comparison is saved for this table."_s, 6000);
        return;
    }
    visivo::panedebug::mark(u"window"_s, u"click: restore last comparison"_s);
    // The rows have to be here before a pane can be made from them: wait, a minute at most.
    auto *timer = new QTimer(this);
    this->m_paneRestoreTimer = timer;
    auto waited = std::make_shared<int>(0);
    QObject::connect(timer, &QTimer::timeout, this, [this, timer, session, waited]() {
        const bool ready = !this->filterBusy && !this->m_sceneBuilding
                && !this->m_awaitingHydration && !this->entries.empty();
        if (!ready && ++*waited < kRestoreWaitPolls)
            return;
        timer->stop();
        timer->deleteLater();
        if (!ready || this->livePaneCount() > 1 || this->m_closed)
            return;
        visivo::panedebug::mark(u"window"_s, u"restore: rows ready, building panes"_s);
        visivo::panedebug::Phase total(u"window"_s, u"restore panes, rows ready to done"_s);
        // The first pane is this window's own: its quantity, then a pane for each other.
        const auto select = [](vtkWindowCatalogue3D *w, const QString &name) {
            if (!w || !w->comboMapColor || name.isEmpty())
                return;
            const int column = w->rawHeaders.indexOf(name);
            const int item = column < 0 ? -1 : w->comboMapColor->findData(u"raw:%1"_s.arg(column));
            if (item >= 0)
                w->comboMapColor->setCurrentIndex(item);
        };
        const auto paneCount = [this]() {
            int n = 0;
            for (const QPointer<vtkWindowCatalogue3D> &w : this->m_paneWindows)
                n += w ? 1 : 0;
            return std::max(n, 1);
        };
        // The panes are rebuilt one after another, and the saved layout is only complete at
        // the end: until then nothing overwrites it.
        this->m_restoringPanes = true;
        select(this, session.panes.first().quantity);
        QList<QPointer<vtkWindowCatalogue3D>> restored{ this };   // in session order
        for (int i = 1; i < session.panes.size(); ++i) {
            const int before = paneCount();
            this->openQuantityComparison();
            if (paneCount() <= before)
                break;
            restored << this->activePaneWindow();
            select(this->activePaneWindow(), session.panes[i].quantity);
        }
        const int made = static_cast<int>(restored.size()) - 1;
        if (made > 0) {
            // What the session kept besides the quantities: the layout, which pane was
            // active, and which panes were unlinked (the first one too).
            for (int i = 0; i < restored.size(); ++i)
                if (restored[i] && !session.panes[i].linked)
                    restored[i]->setComparisonLinked(false);
            // Each pane back in the slot it sat in (a session without slots keeps the order
            // the panes were made in), before the active pane is picked and the layout applied.
            this->placeRestoredPanes(restored,
                                     visivo::particlepanes::restoredSlots(
                                             session, static_cast<int>(restored.size()),
                                             this->paneStacked()));
            if (session.active >= 0 && session.active < restored.size() && restored[session.active]) {
                const int slot = this->paneSlotOf(restored[session.active]);
                if (slot >= 0)
                    this->setActivePane(slot);
            }
            // The saved layout may show fewer panes than were kept (four quantities in a
            // one-pane layout): applied once every pane exists, and after the active pane,
            // which a smaller layout keeps in view. Always applied, even when the count is
            // the one the panes were made in: it decides a pair's orientation again, from
            // the width of this window and not the one it was saved in.
            this->setPaneCount(session.count);
            this->statusBar()->showMessage(
                    u"Last comparison restored: %1 panes."_s
                            .arg(made + 1),
                    10000);
        }
        this->m_restoringPanes = false;
        this->refreshPaneProducts();
        this->refreshPaneHeaders();
        this->savePaneSession();
    });
    timer->start(kRestorePollMs);
    // The first look is now, not one poll later: rows that are here start the restore at once.
    QTimer::singleShot(0, timer, [timer]() {
        if (timer->isActive())
            QMetaObject::invokeMethod(timer, "timeout");
    });
}

visivo::particlepanes::ComparePreset vtkWindowCatalogue3D::quantityPreset(
        visivo::particlepanes::PresetKind kind) const
{
    QList<visivo::particlepanes::QuantityChoice> choices;
    if (this->comboMapColor) {
        for (int i = 0; i < this->comboMapColor->count(); ++i) {
            const QString key = this->comboMapColor->itemData(i).toString();
            choices.append({ key, key.startsWith(u"raw:"_s) ? this->rawHeaders.value(key.mid(4).toInt())
                                                           : QString() });
        }
    }
    return visivo::particlepanes::comparePreset(choices, kind);
}

void vtkWindowCatalogue3D::refreshComparePresetAction()
{
    using visivo::particlepanes::PresetKind;
    const bool table = this->m_pointTable && !this->remoteDatasetId.isEmpty();
    const visivo::particlepanes::ComparePreset preset = this->quantityPreset();
    const bool ok = table && preset.available();
    const QString tip = !table ? u"Needs a simulation table opened on the backend."_s
                        : ok   ? u"Density, temperature and sound speed of this gas in three "
                                 u"linked panes, on the camera, selection and filters now "
                                 u"shown. Panes already open are reused."_s
                               : preset.unavailableReason();
    if (this->m_paneCompareButton) {
        this->m_paneCompareButton->setEnabled(ok);
        this->m_paneCompareButton->setToolTip(tip);
    }
    if (this->m_compareQuantitiesAction)
        this->m_compareQuantitiesAction->setToolTip(tip);
    const visivo::particlepanes::ComparePreset maps = this->quantityPreset(PresetKind::ObjectMaps);
    const bool mapsOk = table && maps.available();
    const QString mapsTip = !table ? u"Needs a simulation table opened on the backend."_s
                            : mapsOk ? u"Surface density, mass-weighted temperature and "
                                       u"mass-weighted entropy of this gas as projected maps, in "
                                       u"three linked panes on one framing and depth: centred on "
                                       u"the SubFind object selected, else on the view. Save Maps "
                                       u"in the ray-traced card writes them as FITS and a figure."_s
                                     : maps.unavailableReason();
    if (this->m_paneObjectMapsButton) {
        this->m_paneObjectMapsButton->setEnabled(mapsOk);
        this->m_paneObjectMapsButton->setToolTip(mapsTip);
    }
    if (this->m_objectMapsAction)
        this->m_objectMapsAction->setToolTip(mapsTip);
    // Enabled or not is the tool gate's (CatalogueToolGate), from the same presets.
    this->refreshToolStates();
}

void vtkWindowCatalogue3D::openCompareQuantitiesPreset()
{
    this->runQuantityPreset(visivo::particlepanes::PresetKind::Quantities);
}

void vtkWindowCatalogue3D::openObjectMapsPreset()
{
    this->runQuantityPreset(visivo::particlepanes::PresetKind::ObjectMaps);
}

void vtkWindowCatalogue3D::runQuantityPreset(visivo::particlepanes::PresetKind kind)
{
    // From a pane's own menu: the window whose grid it sits in runs the preset.
    if (this->m_paneHost) {
        this->m_paneHost->runQuantityPreset(kind);
        return;
    }
    if (!this->m_pointTable || this->remoteDatasetId.isEmpty())
        return;
    visivo::panedebug::mark(u"window"_s, u"click: quantity preset"_s);
    visivo::panedebug::Phase total(u"window"_s, u"quantity preset, click to done"_s);
    const QString name = kind == visivo::particlepanes::PresetKind::ObjectMaps
            ? u"Object maps"_s : u"Compare quantities"_s;
    const visivo::particlepanes::ComparePreset preset = this->quantityPreset(kind);
    if (!preset.available()) {
        this->statusBar()->showMessage(preset.unavailableReason(), 8000);
        return;
    }
    // A restore of the last comparison is still building panes: not on top of it.
    if (this->m_restoringPanes) {
        this->statusBar()->showMessage(
                u"A comparison is being built: run %1 when it is done."_s.arg(name), 6000);
        return;
    }
    // The three columns, by the key of this window's list (a pane has the same list).
    std::array<QString, 3> keys;
    for (int i = 0; i < 3; ++i)
        keys[i] = this->comboMapColor->itemData(preset.items[i]).toString();

    // Everything that can refuse a pane is asked before anything changes: a grid with no
    // room, or a load in progress, leaves the panes, their quantities and the saved
    // comparison as they were.
    int live = this->livePaneCount();
    if (live < 3) {
        std::array<bool, visivo::panes::kSlots> taken{};
        for (int i = 0; i < visivo::panes::kSlots; ++i)
            taken[i] = this->m_paneWindows[i] != nullptr;
        if (!visivo::particlepanes::canAddPanes(this->m_paneCount, this->paneStacked(), taken,
                                                3 - live)) {
            this->statusBar()->showMessage(
                    u"%1 needs room for three panes: close one (its header menu) "
                    u"or dock a popped-out pane first."_s.arg(name),
                    8000);
            return;
        }
        const vtkWindowCatalogue3D *source = this->activePaneWindow();
        if (this->filterBusy || this->m_sceneBuilding || source->filterBusy
            || source->m_sceneBuilding || source->m_loadingMore) {
            this->statusBar()->showMessage(
                    u"Wait for the current particle load to finish, then run %1 again."_s
                            .arg(name),
                    6000);
            return;
        }
    }

    // Panes already open show the first quantities, in slot order; the missing ones are
    // added the way Compare Quantity adds them (same camera, selection and filters).
    // Nothing is saved until the layout is complete.
    this->m_restoringPanes = true;
    while (live < 3) {
        this->openQuantityComparison();
        const int now = this->livePaneCount();
        if (now <= live)
            break;
        live = now;
    }
    if (live < 3) {
        // A pane was refused after all: no quantity is changed on the panes that exist.
        this->m_restoringPanes = false;
        this->refreshPaneProducts();
        this->refreshPaneHeaders();
        this->statusBar()->showMessage(
                u"%1 stopped: wait for the load to finish and run it again."_s.arg(name),
                8000);
        return;
    }
    QList<QPointer<vtkWindowCatalogue3D>> trio;   // the first three panes, in slot order
    for (const QPointer<vtkWindowCatalogue3D> &w : this->m_paneWindows)
        if (w && w->comboMapColor && trio.size() < 3)
            trio << w;
    int set = 0;
    for (int i = 0; i < trio.size(); ++i) {
        const int item = trio[i]->comboMapColor->findData(keys[i]);
        if (item >= 0) {
            trio[i]->comboMapColor->setCurrentIndex(item);
            ++set;
        }
    }
    // A pane that was unlinked rejoins the group, and takes its camera, filters and selection
    // from a linked pane (the active one when none of the three is), so the message below
    // is true.
    // One reference for all three: a linked pane of the trio, else any linked pane of the
    // grid (a fourth one), so the trio agrees with what the group shows.
    vtkWindowCatalogue3D *reference = nullptr;
    const auto linkedMember = [](const QPointer<vtkWindowCatalogue3D> &w) {
        return w && w->m_comparisonLinked && !w->m_comparisonGroup.isEmpty();
    };
    for (const QPointer<vtkWindowCatalogue3D> &w : trio)
        if (!reference && linkedMember(w))
            reference = w;
    for (const QPointer<vtkWindowCatalogue3D> &w : this->m_paneWindows)
        if (!reference && linkedMember(w))
            reference = w;
    if (!reference && !trio.isEmpty()) {
        reference = this->activePaneWindow();
        if (!trio.contains(reference))
            reference = trio.first();
        reference->m_comparisonLinked = true;
        reference->updateComparisonUi();
    }
    for (const QPointer<vtkWindowCatalogue3D> &w : trio)
        if (w != reference && !w->m_comparisonLinked)
            w->setComparisonLinked(true, reference);
    // The four-slot layout shows all three, and applying it also leaves a maximised pane
    // (a count already four is applied too).
    this->setPaneCount(4);
    if (trio.size() == 3 && set == 3)
        this->statusBar()->showMessage(
                u"%1: density, temperature and %2, linked."_s.arg(
                        name, visivo::particlepanes::ComparePreset::quantityLabel(2, kind)),
                10000);
    this->m_restoringPanes = false;
    this->refreshPaneProducts();
    this->refreshPaneHeaders();
    this->savePaneSession();
    if (kind == visivo::particlepanes::PresetKind::ObjectMaps && trio.size() == 3 && set == 3)
        this->configureObjectMaps(trio, reference);
}

void vtkWindowCatalogue3D::placeRestoredPanes(const QList<QPointer<vtkWindowCatalogue3D>> &panes,
                                              const QList<int> &targets)
{
    if (!this->m_paneGrid || targets.size() != panes.size())
        return;
    bool moved = false;
    for (int i = 0; i < panes.size(); ++i)
        moved = moved || this->paneSlotOf(panes[i]) != targets[i];
    if (!moved)
        return;
    // Every slot is shown while the panes are moved, so none of them is parked in a hidden
    // one; the layout the session saved is applied afterwards (setPaneCount).
    this->setPaneCount(4);
    const vtkWindowCatalogue3D *active = this->m_paneWindows[this->m_activePane];
    std::array<QPointer<vtkWindowCatalogue3D>, kSlots> placed;
    for (int i = 0; i < panes.size(); ++i)
        placed[targets[i]] = panes[i];
    this->m_paneWindows = placed;
    // The active pane goes with its window (the caller picks another one afterwards when
    // the session names it).
    const int activeSlot = this->paneSlotOf(active);
    this->m_activePane = activeSlot >= 0 ? activeSlot : 0;
    for (int i = 0; i < kSlots; ++i)
        this->mountPane(i);
    this->refreshPaneProducts();
    this->setActivePane(this->m_activePane);
}

void vtkWindowCatalogue3D::rebuildPanesFor(const QList<QPointer<vtkWindowCatalogue3D>> &windows,
                                           const QList<int> &paneSlots, int count, int active)
{
    // A timeline step replaced every window of the group: this new host takes the
    // new windows into the slots their predecessors had, in the layout they had.
    this->ensurePaneGrid();
    if (!this->m_paneGrid)
        return;
    // The host sits where the old host sat; the others follow into theirs.
    int hostSlot = 0;
    for (int i = 0; i < windows.size() && i < paneSlots.size(); ++i)
        if (windows.at(i) == this && paneSlots.at(i) >= 0 && paneSlots.at(i) < kSlots)
            hostSlot = paneSlots.at(i);
    this->m_paneWindows = {};
    this->m_paneWindows[hostSlot] = this;
    for (int i = 0; i < windows.size() && i < paneSlots.size(); ++i) {
        vtkWindowCatalogue3D *w = windows.at(i);
        const int slot = paneSlots.at(i);
        if (w && w != this && slot >= 0 && slot < kSlots)
            this->addPaneWindow(w, slot);   // a step's windows start hidden: the grid shows them
    }
    this->setPaneCount(count);
    // The pane that was active, wherever the layout put it now.
    int activeSlot = std::clamp(active, 0, kSlots - 1);
    for (int i = 0; i < windows.size() && i < paneSlots.size(); ++i)
        if (paneSlots.at(i) == active && windows.at(i))
            if (const int moved = this->paneSlotOf(windows.at(i)); moved >= 0)
                activeSlot = moved;
    this->setActivePane(activeSlot);
    this->refreshPaneProducts();
}
