// Panels of an image window (issue #48), partial class of vtkWindowImage.
//
// The window can be cut into 1x2, 2x1 or 2x2 panels, one layer in each, to compare
// epochs or bands side by side. Every panel is a renderer of the window's own
// render window and they all share ONE camera object: a pan or a zoom anywhere
// moves them all, and because every layer is already placed in the base image's
// plane the panels line up on the sky with nothing to link. The first renderer
// stays the panel at the top left, so everything that draws on "the" renderer
// (axes, regions, contours, catalogue, probe cursor, annotations) keeps working
// untouched; at each frame what it holds is copied onto the other panels. The
// layers' pictures are the one thing not copied: each panel draws its own layer's
// slice, and the stack that normally holds them all is hidden.
//
// The controls are the cube's and the particle window's: a PaneToolbar above the view
// (1 / 2 / 4 panels, a second click on 2 flips the split) and a header over every panel
// (ImagePanelChrome, PaneGrid's header) whose title is a dropdown of the layers. Each
// panel has its own colour bar right of its plot, inside its frame, the plot giving way.
//
// Like Step, Blink, Blend and Swipe, panels are a way to show several
// layers, so they drive the layers' visibility (what the user had is kept by layer
// and put back when the mode ends) and exclude the others. The geometry and the
// layer assignment are in ImagePanels.h and are unit-tested.

#include "vtkWindowImage.h"

#include "ImagePanelChrome.h"
#include "LayerListModel.h"   // src/, not src/gui/
#include "LutColourBar.h"
#include "ColourBarColumn.h"
#include "PaneGrid.h"
#include "PaneToolbar.h"
#include "theme/SegmentedToggle.h"
#include "app/LayerSelection.h"
#include "ui_vtkWindowImage.h"

#include <QItemSelectionModel>
#include <QStatusBar>
#include <QTimer>

#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCommand.h>
#include <vtkCoordinate.h>
#include <vtkImageSlice.h>
#include <vtkImageStack.h>
#include <vtkLookupTable.h>
#include <vtkProp.h>
#include <vtkPropCollection.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>

#include <algorithm>
#include <unordered_set>

using namespace Qt::StringLiterals;
using visivo::panels::Layout;

namespace {

/// The space left between two panels, in logical pixels of the view.
constexpr int kPanelGapPx = 3;
/// The Y axis labels keep this much of a panel's width before the bar takes the rest.
constexpr double kAxisRoomPx = 88.0;

}   // namespace

void vtkWindowImage::setupLayerPanels()
{
    if (this->m_actPanels || !this->layers)
        return;

    this->m_actPanels = new QAction(u"Compare in Panels"_s, this);
    this->m_actPanels->setCheckable(true);
    this->m_actPanels->setToolTip(
            u"Cut the window into 1x2, 2x1 or 2x2 panels, one layer in each, on one shared "
            u"camera: a pan or a zoom in any panel moves them all. Choose 1, 2 or 4 panels in "
            u"the strip above the image (a second click on 2 turns the split) and the layer of "
            u"each panel in its header. Regions, contours and annotations are drawn in every "
            u"panel. Turning it off puts back the layers you had on."_s);

    // In the View menu, after Swipe: the same family of modes.
    if (ui->menuView) {
        const QList<QAction *> viewActions = ui->menuView->actions();
        const qsizetype swipeAt = viewActions.indexOf(this->m_actSwipe.data());
        QAction *before = swipeAt >= 0 ? viewActions.value(swipeAt + 1) : nullptr;
        ui->menuView->insertAction(before, this->m_actPanels);
    }
    QObject::connect(this->m_actPanels, &QAction::toggled, this, &vtkWindowImage::setPanelsMode);

    // The list can change under the mode: a layer added, removed or dragged. The
    // arguments say which, so each panel keeps its layer across the change.
    QObject::connect(this->layers, &QAbstractItemModel::rowsInserted, this,
                     [this](const QModelIndex &, int first, int last) {
                         this->onPanelLayersInserted(first, last);
                     });
    QObject::connect(this->layers, &QAbstractItemModel::rowsRemoved, this,
                     [this](const QModelIndex &, int first, int last) {
                         this->onPanelLayersRemoved(first, last);
                     });
    QObject::connect(this->layers, &QAbstractItemModel::rowsMoved, this,
                     [this](const QModelIndex &, int start, int, const QModelIndex &, int row) {
                         this->onPanelLayersMoved(start, row);
                     });
    QObject::connect(this->layers, &QAbstractItemModel::modelReset, this, [this]() {
        if (this->panelsActive())
            this->applyPanels();
        else
            this->m_panelRows.clear();   // a new list: nothing of the old assignment is left
    });
    this->buildPanelsChrome();

    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    if (!win)
        return;
    // A press picks the active panel; it never takes the event from anything.
    if (auto *iren = win->GetInteractor()) {
        this->m_panelCommand = vtkSmartPointer<vtkCallbackCommand>::New();
        this->m_panelCommand->SetClientData(this);
        this->m_panelCommand->SetCallback(&vtkWindowImage::panelsCallback);
        // Ahead of the interactor style (priority 0): its window-level drag reads the
        // selected layer's range at the press, so the clicked panel's layer must be
        // the selected one by then.
        iren->AddObserver(vtkCommand::LeftButtonPressEvent, this->m_panelCommand, 5.0f);
    }
    win->AddObserver(vtkCommand::StartEvent, this, &vtkWindowImage::onPanelsRenderStart);
}

void vtkWindowImage::buildPanelsChrome()
{
    if (this->m_panelToolbar || !ui->vtk || !ui->viewerVLayout)
        return;
    this->m_panelChrome = new ImagePanelChrome(ui->vtk, this);
    QObject::connect(this->m_panelChrome, &ImagePanelChrome::panelPressed, this,
                     &vtkWindowImage::selectPanel);
    QObject::connect(this->m_panelChrome, &ImagePanelChrome::layerPicked, this,
                     [this](int panel, int row) {
                         // Picking in a panel's header is working on that panel.
                         this->m_activePanel = panel;
                         this->setPanelLayer(panel, row);
                         this->selectPanel(panel);
                     });
    QObject::connect(this->m_panelChrome, &ImagePanelChrome::maximiseToggled, this,
                     &vtkWindowImage::toggleMaximisedPanel);
    QObject::connect(this->m_panelChrome, &ImagePanelChrome::detachToggled, this,
                     &vtkWindowImage::onPanelDetachToggled);

    // The strip above the view: the same PaneToolbar as the cube's and the particle window's.
    // Its Linked button is the image window's Link Views (issue #860), as in the cube window;
    // it is bound to the action once both exist (bindLinkedButton). The facet chips of the
    // cube are not added: an image links one thing, the sky position.
    auto *toolbar = new PaneToolbar(ui->viewerContainer);
    this->m_panelToolbar = toolbar;
    // The "2" glyph follows the width rule while 1 or 4 panels are shown (#991).
    toolbar->setStackedSource([this]() { return this->panelsStacked(); });
    toolbar->linkedButton()->hide();   // until bound
    // The interaction mode (Pan / Probe / Region / Ruler / Annotate) and its hint sit in the same
    // row, to the right of 1 / 2 / 4, where the cube window has its 3D / 2D switch.
    for (QWidget *w : std::initializer_list<QWidget *>{
                 this->m_modeLabel.data(), this->m_modeStrip.data(),
                 this->m_regionShapeStrip.data(), this->m_modeHint.data() })
        toolbar->addWindowWidget(w);
    ui->viewerVLayout->insertWidget(0, toolbar);
    // The same gap under the strip as the cube window leaves (its column spaces them by 8): the
    // strip no longer touches the view below it (#883).
    ui->viewerVLayout->setSpacing(8);
    QObject::connect(toolbar, &PaneToolbar::paneCountRequested, this,
                     &vtkWindowImage::requestPanelCount);
    QObject::connect(toolbar, &PaneToolbar::splitFlipRequested, this,
                     &vtkWindowImage::flipPanelSplit);
    // The same switch in the View menu, kept in step by the strip.
    ui->menuView->addAction(toolbar->stackPanesAction());
    this->syncPanelToolbar();
    this->bindLinkedButton();
}

bool vtkWindowImage::panelsStacked() const
{
    // The user's click on the toolbar's 2 is the choice over the width rule.
    if (this->m_panelStackedOverride)
        return *this->m_panelStackedOverride;
    return visivo::panes::stackedForWidth(ui->vtk ? ui->vtk->width() : 0, this->width());
}

void vtkWindowImage::syncPanelToolbar()
{
    if (!this->m_panelToolbar)
        return;
    const bool on = this->panelsActive();
    const int count = on ? visivo::panels::panelCount(this->m_panelLayout) : 1;
    // The direction on screen at two panels; the remembered one otherwise (a 2 x 2 grid
    // has none), so the "2" and the View-menu switch read the same at 1 or 4.
    const bool stacked = count == 2 ? visivo::panels::isStacked(this->m_panelLayout)
                                    : this->panelsStacked();
    // A panel filling the view is the one panel on screen: the toggle reads 1 (#993).
    if (on && this->m_panelMaximised >= 0)
        this->m_panelToolbar->setMaximised(stacked);
    else
        this->m_panelToolbar->setLayoutState(count, stacked);
}

void vtkWindowImage::requestPanelCount(int panes)
{
    panes = visivo::panes::normalisedCount(panes);
    if (panes == 1) {
        // A maximised panel's "1" keeps what it shows: the plain view comes back with that
        // panel's layer on and the others off, as the cube keeps its maximised pane (#993).
        const int keep = this->m_panelMaximised >= 0 ? this->layerRowOfPanel(this->m_panelMaximised) : -1;
        if (keep >= 0 && this->panelsActive() && this->layers) {
            QList<const vtkImageSlice *> actors;
            for (int row = 0; row < this->layers->rowCount(); ++row)
                actors.append(this->layers->getLayerActor(row));
            this->m_visibilitySaved = visivo::layersel::savedKeepingOnly(actors, keep);
        }
        // The action's toggle ends the mode, as the View menu does.
        if (this->panelsActive() && this->m_actPanels)
            this->m_actPanels->setChecked(false);
    } else {
        const Layout want = visivo::panels::layoutFor(panes, this->panelsStacked());
        // The layout the maximised panel came from: the panels come back, the layout is the same.
        if (this->m_panelMaximised >= 0 && want == this->m_panelLayout)
            this->toggleMaximisedPanel(this->m_panelMaximised);
        else
            this->setPanelLayout(want);
    }
    // A refused layout (fewer than two layers) leaves the toolbar where it was.
    this->syncPanelToolbar();
}

void vtkWindowImage::flipPanelSplit()
{
    if (!this->panelsActive() || visivo::panels::panelCount(this->m_panelLayout) != 2)
        return;
    // The same two layers, side by side or one above the other: panels 0 and 1 keep theirs.
    const bool stacked = !visivo::panels::isStacked(this->m_panelLayout);
    this->m_panelStackedOverride = stacked;
    this->setPanelLayout(visivo::panels::layoutFor(2, stacked));
    this->syncPanelToolbar();
}

// ── Layout ──────────────────────────────────────────────────────────────────

void vtkWindowImage::setPanelsMode(bool on)
{
    if (!this->layers || on == this->panelsActive())
        return;
    if (!on) {
        this->setPanelLayout(Layout::OneByOne);
        return;
    }
    // The layout last used; a window with two or three layers has no use for the
    // fourth panel, so it starts side by side.
    Layout want = this->m_panelLastLayout;
    if (want == Layout::OneByOne || (want == Layout::TwoByTwo && this->layers->rowCount() < 3))
        want = Layout::OneByTwo;
    this->setPanelLayout(want);
}

void vtkWindowImage::setPanelLayout(Layout layout)
{
    if (!this->layers || layout == this->m_panelLayout)
        return;
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    if (!win)
        return;
    if (layout == Layout::OneByOne) {
        this->releasePanels();
        return;
    }
    if (this->layers->rowCount() < 2) {
        this->statusBar()->showMessage(u"Panels need at least two layers."_s, 3000);
        if (this->m_actPanels)
            this->m_actPanels->setChecked(false);
        return;
    }
    auto *first = win->GetRenderers()->GetFirstRenderer();
    if (!first)
        return;
    // Another layout numbers its panels differently: a panel's own window goes back to it.
    this->dockAllPanels();

    const bool starting = !this->panelsActive();
    if (starting) {
        // The other ways of showing several layers give way to it.
        if (this->m_stepActive && this->m_actStepLayers)
            this->m_actStepLayers->setChecked(false);
        if (this->m_actBlink && this->m_actBlink->isChecked())
            this->m_actBlink->setChecked(false);
        // Blend gives way, but the panels ending is the way back to it (#916).
        this->m_blendBeforePanels = this->m_blendOn;
        if (this->m_blendOn)
            this->setBlendOn(false);
        if (this->m_swipeActive && this->m_actSwipe)
            this->m_actSwipe->setChecked(false);
        this->rememberVisibility();
        // The assignment of the last time stays (fitted() reconciles it with the layers there
        // are now), so panels off and on again give the user's layers back.
        // What the plain view showed, to keep whole in the panels' plots (refitPanelCamera): the
        // pictures of the layers, or the part of them the view was zoomed to.
        double viewport[4];
        first->GetViewport(viewport);
        const double viewAspect = visivo::panels::aspectOf(
                { viewport[0], viewport[1], viewport[2], viewport[3] }, ui->vtk ? ui->vtk->width() : 0,
                ui->vtk ? ui->vtk->height() : 0);
        const visivo::panels::Box picture = this->layersPictureBox();
        auto *startCamera = first->GetActiveCamera();
        double focal[3];
        startCamera->GetFocalPoint(focal);
        this->m_panelStartScale = startCamera->GetParallelScale();
        this->m_panelKept = visivo::panels::keptExtent(this->m_panelStartScale, viewAspect, focal[0],
                                                       focal[1], picture);
        this->m_panelZoomOut = 1.0;
        this->m_panelShift[0] = this->m_panelShift[1] = 0.0;
        this->m_panelHomeShift[0] = this->m_panelHomeShift[1] = 0.0;
        this->m_panelFitKey.fill(-1.0);
        // The layers' own pictures are drawn by the panels from now on.
        this->stack->VisibilityOff();
        // Hooked once the list has its selection model (it has by the time the
        // user asks for panels): the active panel follows the selected layer.
        if (!this->m_panelSelectionHooked && ui->listLayer && ui->listLayer->selectionModel()) {
            this->m_panelSelectionHooked = true;
            QObject::connect(ui->listLayer->selectionModel(), &QItemSelectionModel::currentChanged,
                             this, [this]() {
                                 if (!this->panelsActive())
                                     return;
                                 this->updatePanelChrome();
                                 this->vtkRender();
                             });
        }
    }

    this->m_panelLayout = layout;
    this->m_panelLastLayout = layout;
    this->m_panelMaximised = -1;   // a layout change shows them all again
    this->m_panelRows = visivo::panels::fitted(this->m_panelRows, layout, this->layers->rowCount());

    // One renderer per panel after the first, on the one camera.
    auto *camera = first->GetActiveCamera();
    const std::size_t extras = static_cast<std::size_t>(visivo::panels::panelCount(layout) - 1);
    while (this->m_panelRenderers.size() > extras) {
        auto *gone = this->m_panelRenderers.back().Get();
        gone->RemoveAllViewProps();
        win->RemoveRenderer(gone);
        this->m_panelRenderers.pop_back();
    }
    while (this->m_panelRenderers.size() < extras) {
        auto ren = vtkSmartPointer<vtkRenderer>::New();
        double background[3];
        first->GetBackground(background);
        ren->SetBackground(background);
        ren->SetActiveCamera(camera);
        win->AddRenderer(ren);
        this->m_panelRenderers.push_back(ren);
    }
    const std::size_t panels = extras + 1;
    // Panels that went with the layout take their slices with them.
    while (this->m_panelActors.size() > panels)
        this->m_panelActors.pop_back();
    this->m_panelActors.resize(panels);
    this->m_activePanel = std::min(this->m_activePanel, static_cast<int>(panels) - 1);

    if (this->m_actPanels && !this->m_actPanels->isChecked())
        this->m_actPanels->setChecked(true);   // the layout was asked for another way
    this->applyPanels();
    this->refitPanelCamera();
    this->syncPanelToolbar();
    // The list keeps showing the layers the user has on, not the ones the panels hide.
    if (starting)
        this->showUserVisibility(true);
    this->statusBar()->showMessage(
            u"Panels: one camera for all, so a pan or a zoom in any panel moves them together."_s,
            5000);
}

void vtkWindowImage::releasePanels()
{
    this->dockAllPanels();
    const bool wasActive = this->panelsActive();
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    auto *first = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
    if (first) {
        // The camera comes back to where the plain view had it, with what was zoomed or
        // panned in the panels.
        auto *camera = first->GetActiveCamera();
        const visivo::panels::PlainView plain = visivo::panels::plainViewAfter(
                camera->GetParallelScale(), this->m_panelStartScale,
                { this->m_panelZoomOut, this->m_panelShift[0] + this->m_panelHomeShift[0],
                  this->m_panelShift[1] + this->m_panelHomeShift[1] });
        camera->SetParallelScale(plain.scale);
        double focal[3], position[3];
        camera->GetFocalPoint(focal);
        camera->GetPosition(position);
        const double move[2] = { plain.moveX, plain.moveY };
        for (int k = 0; k < 2; ++k) {
            focal[k] += move[k];
            position[k] += move[k];
        }
        camera->SetFocalPoint(focal);
        camera->SetPosition(position);
    }
    this->m_panelZoomOut = 1.0;
    this->m_panelShift[0] = this->m_panelShift[1] = 0.0;
    this->m_panelHomeShift[0] = this->m_panelHomeShift[1] = 0.0;
    this->m_panelMaximised = -1;
    this->m_panelLayout = Layout::OneByOne;
    if (win) {
        for (auto &ren : this->m_panelRenderers) {
            // Its props let go of it, and the renderer of the window.
            ren->RemoveAllViewProps();
            win->RemoveRenderer(ren);
        }
    }
    this->m_panelRenderers.clear();
    if (first) {
        // The slice of the first panel stands on the first renderer.
        if (!this->m_panelActors.empty() && this->m_panelActors.front())
            first->RemoveViewProp(this->m_panelActors.front());
        first->SetViewport(0.0, 0.0, 1.0, 1.0);
        first->SetDraw(true);
    }
    // The layers' pictures are not held by any panel now: a removed layer's slice
    // is freed with the layer, not kept alive here.
    for (auto &slice : this->m_panelActors)
        if (slice)
            slice->SetPosition(0.0, 0.0, 0.0);
    this->m_panelActors.clear();
    this->stack->VisibilityOn();
    this->updatePanelBars();
    this->restoreVisibility();
    if (wasActive)
        this->showUserVisibility(false);
    this->syncPanelToolbar();
    this->requestWcsOverlayRender();
    this->statusBar()->showMessage(u"Panels off: the layers you had on are back."_s, 4000);
    // Blend, if it was on before the panels. Not here: a mode that ends the panels to start
    // itself (Step, Swipe, Blink, Blend) sets its own switch after this returns, so the choice
    // is made once the call that ended them is over.
    if (wasActive && this->m_blendBeforePanels)
        QTimer::singleShot(0, this, [this]() { this->resumeBlendAfterPanels(); });
    this->refitImageViewIfUntouched();   // the window may have changed size meanwhile (#1068)
    this->placeViewHint();
}

void vtkWindowImage::resumeBlendAfterPanels()
{
    const bool wasOn = this->m_blendBeforePanels;
    this->m_blendBeforePanels = false;
    if (!this->layers)
        return;
    const bool blink = this->m_actBlink && this->m_actBlink->isChecked();
    if (visivo::layersel::blendReturnsAfterPanels(wasOn, this->m_stepActive, this->m_swipeActive,
                                                  blink, this->m_blendOn, this->panelsActive(),
                                                  this->layers->rowCount()))
        this->setBlendOn(true);
}

void vtkWindowImage::applyPanels()
{
    if (!this->layers || !this->panelsActive())
        return;
    const int count = this->layers->rowCount();
    if (count < 2) {
        // Nothing left to compare (layers were removed): the mode ends.
        if (this->m_actPanels)
            this->m_actPanels->setChecked(false);
        return;
    }
    this->m_panelRows = visivo::panels::fitted(this->m_panelRows, this->m_panelLayout, count);
    // A layer that joined while panels run is not one the user had on yet.
    for (int row = 0; row < count; ++row)
        if (!this->m_visibilitySaved.contains(this->layers->getLayerActor(row)))
            this->m_visibilitySaved.insert(this->layers->getLayerActor(row), true);

    // The layers on the panels are on; every other layer is out of the way.
    const std::vector<bool> shown = visivo::panels::shownRows(this->m_panelRows, count);
    this->driveVisibility(QList<bool>(shown.begin(), shown.end()));
    // The bars first: what they take of a panel's width is part of its layout.
    this->updatePanelBars();
    this->syncPanelProps();
    this->requestWcsOverlayRender();
    this->vtkRender();
}

void vtkWindowImage::onPanelsRenderStart()
{
    if (this->panelsActive())
        this->syncPanelProps();
}

void vtkWindowImage::syncPanelProps()
{
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    auto *first = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!first || !this->layers || !this->panelsActive())
        return;
    const int count = visivo::panels::panelCount(this->m_panelLayout);
    if (static_cast<int>(this->m_panelActors.size()) != count
        || static_cast<int>(this->m_panelRenderers.size()) != count - 1)
        return;   // a layout change in progress

    // Where each panel, its header and its plot sit: the view's size can change between frames.
    this->layoutPanels();

    // The slice of the layer each renderer draws: its own panel's, which is the maximised
    // one's on the first renderer while one fills the view.
    std::unordered_set<vtkProp *> own;
    for (int i = 0; i < count; ++i) {
        vtkRenderer *ren = i == 0 ? first : this->m_panelRenderers[static_cast<std::size_t>(i - 1)].Get();
        const int panel = this->m_panelMaximised >= 0 ? (i == 0 ? this->m_panelMaximised : -1) : i;
        // A panel popped out to its own window draws nothing here: its place stays empty.
        const int row = panel >= 0 && !this->panelDetached(panel) ? this->layerRowOfPanel(panel) : -1;
        vtkImageSlice *wanted = row >= 0 ? this->layers->getLayerActor(row) : nullptr;
        vtkImageSlice *held = this->m_panelActors[static_cast<std::size_t>(i)].Get();
        if (held != wanted) {
            if (held) {
                ren->RemoveViewProp(held);
                held->SetPosition(0.0, 0.0, 0.0);
            }
            if (wanted) {
                // Behind the overlays at z = 0: an opaque slice (the base layer) added after
                // them would cover the probe cursor and the catalogue markers.
                wanted->SetPosition(0.0, 0.0, visivo::panels::kSliceDepth);
                ren->AddViewProp(wanted);
            }
            this->m_panelActors[static_cast<std::size_t>(i)] = wanted;
        }
        if (wanted)
            own.insert(wanted);
    }
    // A slice that moved between renderers (a maximise, a swap) was reset to z = 0 when a
    // later renderer let go of it after an earlier one took it: every slice a panel draws
    // goes behind the overlays again (SetPosition marks nothing when it is already there).
    for (vtkProp *prop : own)
        static_cast<vtkImageSlice *>(prop)->SetPosition(0.0, 0.0, visivo::panels::kSliceDepth);
    this->updatePanelChrome();

    // What the first renderer holds that is not a layer's picture is copied onto
    // the other panels, and what it let go of is taken off them.
    std::unordered_set<vtkProp *> onFirst;
    std::vector<vtkProp *> firstProps;
    vtkCollectionSimpleIterator it;
    vtkPropCollection *props = first->GetViewProps();
    props->InitTraversal(it);
    while (vtkProp *prop = props->GetNextProp(it)) {
        onFirst.insert(prop);
        // The stack and the slices are the layers' pictures, one panel each.
        if (!vtkImageSlice::SafeDownCast(prop) && !own.count(prop))
            firstProps.push_back(prop);
    }
    for (std::size_t p = 0; p < this->m_panelRenderers.size(); ++p) {
        vtkRenderer *ren = this->m_panelRenderers[p];
        std::unordered_set<vtkProp *> there;
        std::vector<vtkProp *> stale;
        vtkPropCollection *held = ren->GetViewProps();
        held->InitTraversal(it);
        while (vtkProp *prop = held->GetNextProp(it)) {
            there.insert(prop);
            if (!own.count(prop) && !onFirst.count(prop))
                stale.push_back(prop);
        }
        for (vtkProp *prop : stale)
            ren->RemoveViewProp(prop);
        for (vtkProp *prop : firstProps)
            if (!there.count(prop))
                ren->AddViewProp(prop);
    }
    // The windows of popped-out panels follow what changed, after this frame: another window is
    // never drawn in the middle of this one.
    bool anyOut = false;
    for (const PanelPopOut &slot : this->m_panelPopOuts)
        anyOut = anyOut || slot.window;
    if (anyOut && !this->m_popSyncQueued) {
        this->m_popSyncQueued = true;
        QTimer::singleShot(0, this, [this]() {
            this->m_popSyncQueued = false;
            this->syncPoppedPanels();
        });
    }
}

// ── What the panels show ────────────────────────────────────────────────────

int vtkWindowImage::layerRowOfPanel(int panel) const
{
    if (!this->layers || panel < 0 || panel >= static_cast<int>(this->m_panelRows.size()))
        return -1;
    const int row = this->m_panelRows[static_cast<std::size_t>(panel)];
    return row >= 0 && row < this->layers->rowCount() ? row : -1;
}

void vtkWindowImage::updatePanelChrome()
{
    if (!this->m_panelChrome || !this->layers)
        return;
    QStringList names;
    for (int row = 0; row < this->layers->rowCount(); ++row)
        names << this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString();
    this->m_panelChrome->setLayerNames(names);
    // The active panel is the one that shows the selected layer; failing that, the
    // one last clicked.
    int active = visivo::panels::panelOfRow(this->m_panelRows, this->currentLayerIndex());
    if (active < 0)
        active = this->m_activePanel;
    const int count = this->panelsActive() ? visivo::panels::panelCount(this->m_panelLayout) : 0;
    for (int panel = 0; panel < count; ++panel) {
        const int row = this->layerRowOfPanel(panel);
        QString name = row >= 0 ? names.value(row) : u"No layer"_s;
        if (name.size() > 48)
            name = name.left(45) + u"..."_s;
        this->m_panelChrome->setPanel(panel, name, row >= 0 ? this->layerValueUnit(row) : QString(),
                                      row, this->m_panelMaximised == panel,
                                      this->panelDetached(panel));
    }
    this->m_panelChrome->setActive(active);
    this->placeViewHint();
}

void vtkWindowImage::updatePanelBars()
{
    if (!this->layers)
        return;
    const int count = this->panelsActive() ? visivo::panels::panelCount(this->m_panelLayout) : 0;
    if (this->m_panelChrome)
        this->m_panelChrome->setCount(count);
    // One bar per panel, right of that panel's plot inside its frame, never over the data:
    // the plot gives way to it (layoutPanels). The layer's name is in the panel's header, so
    // the bar carries the unit only and stays narrow.
    while (static_cast<int>(this->m_panelBars.size()) < count) {
        const int panel = static_cast<int>(this->m_panelBars.size());
        QWidget *host = this->m_panelChrome ? this->m_panelChrome->barHost(panel) : nullptr;
        if (!host)
            break;
        auto *bar = new LutColourBar(host, this);
        bar->setScale([this, panel]() {
            const int row = this->layerRowOfPanel(panel);
            return row >= 0 ? std::make_pair(this->layers->scaleMode(row),
                                             this->layers->scaleGamma(row))
                            : std::make_pair(LutScale::Mode::Linear, 2.0);
        });
        this->m_panelBars.push_back(bar);
    }
    this->m_panelGutterPx.resize(this->m_panelBars.size(), 0);
    this->m_panelGutterKey.resize(this->m_panelBars.size(), { -1, -1, -1 });
    for (int i = 0; i < static_cast<int>(this->m_panelBars.size()); ++i) {
        LutColourBar *bar = this->m_panelBars[static_cast<std::size_t>(i)];
        // A popped-out panel has no picture here, so no bar (its window has its own).
        const int row = i < count && !this->panelDetached(i) ? this->layerRowOfPanel(i) : -1;
        if (row < 0) {
            bar->setShown(false);
            bar->setLookupTable(nullptr);
            continue;
        }
        bar->setLookupTable(this->layers->getLookupTable(row));
        bar->setTitle(this->layerValueUnit(row));
        bar->setShown(true);
        // The unit or the colour map may have changed its width.
        this->m_panelGutterKey[static_cast<std::size_t>(i)] = { -1, -1, -1 };
    }
    // The one bar of the window gives way to them, and comes back with the single view (but
    // not over the bars of a blend that is on again).
    if (this->colourBar) {
        const int channelBars = static_cast<int>(std::count_if(
                this->m_rgbBars.begin(), this->m_rgbBars.end(),
                [](const LutColourBar *bar) { return bar && bar->isShown(); }));
        this->colourBar->setShown(visivo::colourbar::masterBarShown(channelBars, count));
    }
}

void vtkWindowImage::layoutPanels()
{
    if (!this->panelsActive() || !this->m_panelChrome || !ui->vtk)
        return;
    const int width = ui->vtk->width();
    const int height = ui->vtk->height();
    if (width <= 0 || height <= 0)
        return;
    const int count = visivo::panels::panelCount(this->m_panelLayout);
    const int maximised = this->m_panelMaximised;
    // Where each panel's frame is, and how much of it its bar takes. The panels' plots are
    // all the same size: the overlays that are placed in pixels of the first renderer's
    // viewport (axes, ticks, titles) are copied onto the others, so a panel whose bar is
    // narrower keeps the room of the widest one, and its bar stands at its frame's edge.
    std::vector<visivo::panels::Rect> frames(static_cast<std::size_t>(count));
    std::vector<visivo::panels::PxRect> pixels(static_cast<std::size_t>(count));
    int gutter = 0;
    for (int panel = 0; panel < count; ++panel) {
        const std::size_t at = static_cast<std::size_t>(panel);
        // Not on screen while another panel fills the view.
        if (!visivo::panels::panelShown(panel, maximised)) {
            this->m_panelChrome->place(panel, {});
            continue;
        }
        frames[at] = visivo::panels::frameOf(this->m_panelLayout, panel, width, height,
                                             kPanelGapPx, maximised == panel ? panel : -1);
        pixels[at] = visivo::panels::toPixels(frames[at], width, height);
        // The host first: the bar's "left out" hint is placed in it when the bar is fitted.
        this->m_panelChrome->place(panel, pixels[at]);
        gutter = std::max(gutter, this->panelGutterPx(panel, pixels[at].w, pixels[at].h));
    }
    // Each panel's bar stands at its frame's right edge, in the band every pane shares (#993):
    // the picture is centred in the room left of it.
    for (int panel = 0; panel < count; ++panel) {
        const std::size_t at = static_cast<std::size_t>(panel);
        if (!visivo::panels::panelShown(panel, maximised))
            continue;
        const visivo::panels::Rect plot = visivo::panels::plotRect(
                frames[at], width, height, PaneGrid::kHeaderHeight, gutter);
        if (vtkRenderer *ren = this->panelRenderer(panel)) {
            ren->SetViewport(plot.x0, plot.y0, plot.x1, plot.y1);
            ren->SetDraw(true);
        }
    }
    // The picture goes where the axes are: fitted again when the plot or the axes' room changed.
    this->applyPanelFit(false);
    // The pixels no plot covers are the chrome's: painted in the renderers' background.
    std::vector<visivo::panels::PxRect> plots;
    for (int panel = 0; panel < count; ++panel) {
        if (!visivo::panels::panelShown(panel, maximised))
            continue;
        const std::size_t at = static_cast<std::size_t>(panel);
        plots.push_back(visivo::panels::toPixels(
                visivo::panels::plotRect(frames[at], width, height, PaneGrid::kHeaderHeight, gutter),
                width, height));
    }
    double background[3] = { 0.21, 0.23, 0.25 };
    if (auto *first = this->panelRenderer(maximised >= 0 ? maximised : 0))
        first->GetBackground(background);
    this->m_panelChrome->setPlots(plots, QColor::fromRgbF(background[0], background[1], background[2]));
    // The renderers of panels that are not on screen draw nothing.
    if (maximised >= 0)
        for (auto &ren : this->m_panelRenderers)
            ren->SetDraw(false);
    // The region readout stands in the active panel's plot: it follows the panels' new places.
    if (m_regionReadout && m_regionReadout->isVisible())
        this->updateRegionReadout();
    this->placeViewHint();
}

int vtkWindowImage::panelGutterPx(int panel, int bodyWidthPx, int panelHeightPx)
{
    const std::size_t at = static_cast<std::size_t>(panel);
    if (at >= this->m_panelBars.size() || !this->m_panelChrome)
        return 0;
    LutColourBar *bar = this->m_panelBars[at];
    QWidget *host = this->m_panelChrome->barHost(panel);
    if (!bar || !host || !bar->isShown())
        return 0;
    bar->ensureCurrent();   // never a stale width: the labels follow the range
    const int room = ColourBarColumn::roomIfFull(host);
    const std::array<int, 3> key{ bodyWidthPx, room, panelHeightPx };
    if (this->m_panelGutterKey[at] == key)
        return this->m_panelGutterPx[at];
    // A panel too narrow for its bar: the Y axis labels keep their room, the bar goes slim,
    // and only when even that does not fit does it give way (the cube's panes decide the
    // same, ColourBarColumn::fitToPane). A standard gutter of 0 asks for the plan.
    const auto fit = ColourBarColumn::fitToPane(host, bodyWidthPx, kAxisRoomPx, 0.0);
    const int gutter = room > 0 ? static_cast<int>(std::lround(fit.right)) : 0;
    this->m_panelGutterPx[at] = gutter;
    this->m_panelGutterKey[at] = key;
    return gutter;
}

void vtkWindowImage::refitPanelCamera()
{
    this->applyPanelFit(true);
    this->vtkRender();
}

visivo::panels::Box vtkWindowImage::layersPictureBox() const
{
    visivo::panels::Box picture;
    for (int row = 0; this->layers && row < this->layers->rowCount(); ++row) {
        vtkImageSlice *slice = this->layers->getLayerActor(row);
        const double *b = slice ? slice->GetBounds() : nullptr;
        if (!b || !(b[1] > b[0]) || !(b[3] > b[2]))
            continue;
        if (picture.empty())
            picture = { b[0], b[1], b[2], b[3] };
        else
            picture = { std::min(picture.x0, b[0]), std::max(picture.x1, b[1]),
                        std::min(picture.y0, b[2]), std::max(picture.y1, b[3]) };
    }
    if (!picture.empty()) {
        double bounds[6] = { picture.x0, picture.x1, picture.y0, picture.y1, 0.0, 0.0 };
        this->coverWholeImage(bounds);
        picture = { bounds[0], bounds[1], bounds[2], bounds[3] };
    }
    return picture;
}

void vtkWindowImage::refitPanelsToPictures()
{
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    auto *first = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
    const visivo::panels::Box picture = this->layersPictureBox();
    if (!first || picture.empty())
        return;
    auto *camera = first->GetActiveCamera();
    // As the panels entered on the whole pictures, centred, at the plain view's scale.
    const bool fitted = this->m_fittedPose.parallelScale > 0.0;
    this->m_panelStartScale = fitted ? this->m_fittedPose.parallelScale : camera->GetParallelScale();
    this->m_panelKept = { picture.x1 - picture.x0, picture.y1 - picture.y0 };
    this->m_panelZoomOut = 1.0;
    this->m_panelShift[0] = this->m_panelShift[1] = 0.0;
    const double centre[2] = { 0.5 * (picture.x0 + picture.x1), 0.5 * (picture.y0 + picture.y1) };
    // Leaving the panels takes this back too: an untouched view is then the plain fit again.
    for (int k = 0; k < 2; ++k)
        this->m_panelHomeShift[k] = fitted ? centre[k] - this->m_fittedPose.focalPoint[k] : 0.0;
    double focal[3], position[3];
    camera->GetFocalPoint(focal);
    camera->GetPosition(position);
    for (int k = 0; k < 2; ++k) {
        position[k] += centre[k] - focal[k];
        focal[k] = centre[k];
    }
    camera->SetFocalPoint(focal);
    camera->SetPosition(position);
    camera->SetParallelScale(this->m_panelStartScale);
    this->applyPanelFit(true);
}

void vtkWindowImage::applyPanelFit(bool force)
{
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    auto *first = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!first || !this->panelsActive())
        return;
    // The plot the first renderer draws now, from the viewport just set, in the pixels the
    // WCS axes are laid in.
    const int *size = first->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0)
        return;
    const CubeGeom::ImageGutter room = this->wcsGutter(size);
    const std::array<double, 6> key{ static_cast<double>(size[0]), static_cast<double>(size[1]),
                                     room.left, room.right, room.bottom, room.top };
    if (!force && key == this->m_panelFitKey)
        return;
    this->m_panelFitKey = key;
    const visivo::panels::Fit fit = visivo::panels::fitInFrame(
            this->m_panelKept, size[0], size[1], { room.left, room.right, room.bottom, room.top },
            this->m_panelStartScale);
    auto *camera = first->GetActiveCamera();
    camera->SetParallelScale(camera->GetParallelScale() * fit.zoomOut / this->m_panelZoomOut);
    this->m_panelZoomOut = fit.zoomOut;
    // The focal point moves with the frame's centre: by the change since the last fit.
    double focal[3], position[3];
    camera->GetFocalPoint(focal);
    camera->GetPosition(position);
    const double move[2] = { fit.shiftX - this->m_panelShift[0], fit.shiftY - this->m_panelShift[1] };
    for (int k = 0; k < 2; ++k) {
        focal[k] += move[k];
        position[k] += move[k];
    }
    camera->SetFocalPoint(focal);
    camera->SetPosition(position);
    this->m_panelShift[0] = fit.shiftX;
    this->m_panelShift[1] = fit.shiftY;
}

void vtkWindowImage::setPanelLayer(int panel, int row)
{
    if (!this->panelsActive() || !this->layers || row < 0 || row >= this->layers->rowCount())
        return;
    this->m_panelRows = visivo::panels::withPanel(this->m_panelRows, panel, row);
    // A pick in a popped-out panel's header sends its window to that layer. A panel that swapped
    // layers with it (picking one another panel shows) no longer shows what its window does:
    // the sync after the frame docks it.
    if (this->panelDetached(panel))
        this->m_panelPopOuts[static_cast<std::size_t>(panel)].layer = this->layerIdentityOfPanel(panel);
    this->applyPanels();
}

// The assignment follows the list while the mode is off too, so it is still the user's when
// the panels come back.
void vtkWindowImage::onPanelLayersInserted(int first, int last)
{
    for (int row = first; row <= last; ++row)
        this->m_panelRows = visivo::panels::afterInsert(this->m_panelRows, row);
    if (this->panelsActive())
        this->applyPanels();
}

void vtkWindowImage::onPanelLayersRemoved(int first, int last)
{
    // From the last row down, so the rows still to do have not moved.
    for (int row = last; row >= first; --row)
        this->m_panelRows = visivo::panels::afterRemoval(
                this->m_panelRows, row, this->layers->rowCount() + (row - first));
    // A panel popped out for the removed layer goes back to the grid before it can be re-pointed.
    this->syncPoppedPanels();
    if (this->panelsActive())
        this->applyPanels();
}

void vtkWindowImage::onPanelLayersMoved(int start, int destinationRow)
{
    // A drop is announced with the row it goes BEFORE; the layer's own new row
    // is the one it has once taken out and put back.
    const int insertIndex = start < destinationRow ? destinationRow - 1 : destinationRow;
    this->m_panelRows = visivo::panels::afterMove(this->m_panelRows, start, insertIndex);
    if (this->panelsActive())
        this->applyPanels();
}

// ── The mouse ───────────────────────────────────────────────────────────────

vtkRenderer *vtkWindowImage::panelRenderer(int panel) const
{
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    if (!win)
        return nullptr;
    auto *first = win->GetRenderers()->GetFirstRenderer();
    // While one panel fills the view the first renderer draws it, and the others nothing.
    if (this->m_panelMaximised >= 0 && this->panelsActive())
        return panel == this->m_panelMaximised ? first : nullptr;
    if (panel <= 0)
        return first;
    const std::size_t at = static_cast<std::size_t>(panel - 1);
    return at < this->m_panelRenderers.size() ? this->m_panelRenderers[at].Get() : nullptr;
}

vtkRenderer *vtkWindowImage::rendererAt(int displayX, int displayY) const
{
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    if (!win)
        return nullptr;
    auto *first = win->GetRenderers()->GetFirstRenderer();
    if (!this->panelsActive() || this->m_panelMaximised >= 0)
        return first;
    const int *size = win->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0)
        return first;
    const int panel = visivo::panels::panelAt(this->m_panelLayout,
                                              static_cast<double>(displayX) / size[0],
                                              static_cast<double>(displayY) / size[1]);
    auto *ren = panel >= 0 ? this->panelRenderer(panel) : nullptr;
    return ren ? ren : first;
}

void vtkWindowImage::panelsCallback(vtkObject *, unsigned long, void *clientData, void *)
{
    auto *self = static_cast<vtkWindowImage *>(clientData);
    if (!self || !self->panelsActive() || !self->ui->vtk || !self->ui->vtk->renderWindow())
        return;
    auto *iren = self->ui->vtk->renderWindow()->GetInteractor();
    const int *pos = iren ? iren->GetEventPosition() : nullptr;
    if (pos)
        self->activatePanelAt(pos[0], pos[1]);
}

void vtkWindowImage::activatePanelAt(int displayX, int displayY)
{
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    const int *size = win ? win->GetSize() : nullptr;
    if (!size || size[0] <= 0 || size[1] <= 0 || !this->layers)
        return;
    const int panel = this->m_panelMaximised >= 0
            ? this->m_panelMaximised
            : visivo::panels::panelAt(this->m_panelLayout, static_cast<double>(displayX) / size[0],
                                      static_cast<double>(displayY) / size[1]);
    if (panel >= 0)
        this->selectPanel(panel);
}

void vtkWindowImage::selectPanel(int panel)
{
    if (!this->layers || !this->panelsActive()
        || panel < 0 || panel >= visivo::panels::panelCount(this->m_panelLayout))
        return;
    this->m_activePanel = panel;
    // The Inspector's display settings (colour map, range, scale) act on the
    // selected layer: the one of the panel that was clicked.
    const int row = this->layerRowOfPanel(panel);
    if (row >= 0 && ui->listLayer && ui->listLayer->currentIndex().row() != row)
        ui->listLayer->setCurrentIndex(this->layers->index(row, 0));
    this->updatePanelChrome();
    this->vtkRender();
}

void vtkWindowImage::toggleMaximisedPanel(int panel)
{
    if (!this->panelsActive() || panel < 0 || panel >= visivo::panels::panelCount(this->m_panelLayout))
        return;
    // A panel in a window of its own is back in the grid before it fills the view.
    this->dockPanel(panel);
    this->m_panelMaximised = this->m_panelMaximised == panel ? -1 : panel;
    this->m_activePanel = panel;
    this->applyPanels();
    this->refitPanelCamera();
    this->selectPanel(panel);
    this->syncPanelToolbar();   // the toggle reads 1 while a panel fills the view
}
