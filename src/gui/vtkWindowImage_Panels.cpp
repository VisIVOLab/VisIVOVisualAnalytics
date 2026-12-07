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
// Like Step, Blink, Additive Blend and Swipe, panels are a way to show several
// layers, so they drive the layers' visibility (what the user had is kept by layer
// and put back when the mode ends) and exclude the others. The geometry and the
// layer assignment are in ImagePanels.h and are unit-tested.

#include "vtkWindowImage.h"

#include "LayerListModel.h"   // src/, not src/gui/
#include "LutColourBar.h"
#include "ColourBarColumn.h"
#include "app/LayerSelection.h"
#include "ui_vtkWindowImage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QStatusBar>
#include <QVBoxLayout>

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
#include <vtkTextProperty.h>

#include <algorithm>
#include <unordered_set>

using namespace Qt::StringLiterals;
using visivo::panels::Layout;

namespace {

/// The space left between two panels, in device pixels.
constexpr int kPanelGapPx = 3;
constexpr int kMaxPanels = 4;

/// How much further out the camera is to stand, so that what a window showed whole
/// is still whole in a panel that is narrower than the window is.
double zoomOutFor(Layout layout)
{
    const visivo::panels::Rect c = visivo::panels::cell(layout, 0);
    return std::max(1.0, (c.y1 - c.y0) / (c.x1 - c.x0));
}

}   // namespace

void vtkWindowImage::setupLayerPanels()
{
    if (this->m_actPanels || !this->layers)
        return;

    this->m_actPanels = new QAction(u"Compare in Panels"_s, this);
    this->m_actPanels->setCheckable(true);
    this->m_actPanels->setToolTip(
            u"Cut the window into 1x2, 2x1 or 2x2 panels, one layer in each, on one shared "
            u"camera: a pan or a zoom in any panel moves them all. Pick the layout and the "
            u"layer of each panel in the Layers section of the Inspector. Regions, contours "
            u"and annotations are drawn in every panel. Turning it off puts back the layers "
            u"you had on."_s);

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
        this->fillPanelBoxes();
    });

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

QWidget *vtkWindowImage::buildPanelsRow(QWidget *parent)
{
    this->setupLayerPanels();
    if (!this->m_actPanels)
        return nullptr;

    auto *row = new QWidget(parent);
    auto *column = new QVBoxLayout(row);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(2);

    auto *top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(4);
    // The same switch as the View menu entry: one state, two views of it. The
    // action's CURRENT state is what the box takes (a refused switch-on unchecks
    // the action inside its own toggled(true)).
    this->m_panelsCheck = new QCheckBox(u"Panels"_s, row);
    this->m_panelsCheck->setToolTip(this->m_actPanels->toolTip());
    QObject::connect(this->m_panelsCheck, &QCheckBox::toggled, this->m_actPanels,
                     &QAction::setChecked);
    QObject::connect(this->m_actPanels, &QAction::toggled, this->m_panelsCheck, [this]() {
        this->m_panelsCheck->setChecked(this->m_actPanels->isChecked());
    });
    top->addWidget(this->m_panelsCheck);

    this->m_panelLayoutBox = new QComboBox(row);
    this->m_panelLayoutBox->addItem(u"1 × 2, side by side"_s,
                                    static_cast<int>(Layout::OneByTwo));
    this->m_panelLayoutBox->addItem(u"2 × 1, stacked"_s, static_cast<int>(Layout::TwoByOne));
    this->m_panelLayoutBox->addItem(u"2 × 2"_s, static_cast<int>(Layout::TwoByTwo));
    this->m_panelLayoutBox->setToolTip(u"Rows × columns of panels."_s);
    this->m_panelLayoutBox->setCurrentIndex(2);
    QObject::connect(this->m_panelLayoutBox, &QComboBox::activated, this, [this](int index) {
        const auto layout = static_cast<Layout>(this->m_panelLayoutBox->itemData(index).toInt());
        // Picking a layout is asking for panels: it switches them on, in the layout
        // asked for (not the default a bare switch-on would take).
        this->m_panelLastLayout = layout;
        this->setPanelLayout(layout);
    });
    top->addWidget(this->m_panelLayoutBox, 1);
    column->addLayout(top);

    // The layer of each panel, shown while the panels are on.
    this->m_panelPickRow = new QWidget(row);
    auto *grid = new QGridLayout(this->m_panelPickRow);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(2);
    for (int i = 0; i < kMaxPanels; ++i) {
        auto *label = new QLabel(u"Panel %1"_s.arg(i + 1), this->m_panelPickRow);
        auto *box = new QComboBox(this->m_panelPickRow);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(8);
        grid->addWidget(label, i, 0);
        grid->addWidget(box, i, 1);
        // activated(): the user's pick, not our own refill of the boxes.
        QObject::connect(box, &QComboBox::activated, this,
                         [this, i](int index) { this->setPanelLayer(i, index); });
        this->m_panelLayerLabels.push_back(label);
        this->m_panelLayerBoxes.push_back(box);
    }
    grid->setColumnStretch(1, 1);
    column->addWidget(this->m_panelPickRow);

    this->fillPanelBoxes();
    this->updatePanelsRow();
    return row;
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

    const bool starting = !this->panelsActive();
    if (starting) {
        // The other ways of showing several layers give way to it.
        if (this->m_stepActive && this->m_actStepLayers)
            this->m_actStepLayers->setChecked(false);
        if (this->m_actBlink && this->m_actBlink->isChecked())
            this->m_actBlink->setChecked(false);
        if (this->m_blendAdditive)
            this->setBlendAdditive(false);
        if (this->m_swipeActive && this->m_actSwipe)
            this->m_actSwipe->setChecked(false);
        this->rememberVisibility();
        this->m_panelRows.clear();
        // The layers' own pictures are drawn by the panels from now on.
        this->stack->VisibilityOff();
        if (this->barColumn)
            this->barColumn->setAutoStack(true);
        // Hooked once the list has its selection model (it has by the time the
        // user asks for panels): the active panel follows the selected layer.
        if (!this->m_panelSelectionHooked && ui->listLayer && ui->listLayer->selectionModel()) {
            this->m_panelSelectionHooked = true;
            QObject::connect(ui->listLayer->selectionModel(), &QItemSelectionModel::currentChanged,
                             this, [this]() {
                                 if (!this->panelsActive())
                                     return;
                                 this->updatePanelTitles();
                                 this->vtkRender();
                             });
        }
    }

    // A panel that is narrower than the window shows less of the plane: stand the
    // camera back by what the layout takes, so the image is still all there.
    auto *camera = first->GetActiveCamera();
    camera->SetParallelScale(camera->GetParallelScale() * zoomOutFor(layout)
                             / zoomOutFor(this->m_panelLayout));
    this->m_panelLayout = layout;
    this->m_panelLastLayout = layout;
    this->m_panelRows = visivo::panels::fitted(this->m_panelRows, layout, this->layers->rowCount());

    // One renderer per panel after the first, on the one camera.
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
    // Panels that went with the layout take their slices and titles with them.
    while (this->m_panelActors.size() > panels)
        this->m_panelActors.pop_back();
    while (this->m_panelTitles.size() > panels)
        this->m_panelTitles.pop_back();
    this->m_panelActors.resize(panels);
    this->m_panelTitles.resize(panels);
    this->m_activePanel = std::min(this->m_activePanel, static_cast<int>(panels) - 1);

    if (this->m_actPanels && !this->m_actPanels->isChecked())
        this->m_actPanels->setChecked(true);   // the layout was asked for another way
    if (this->m_panelLayoutBox) {
        const int at = this->m_panelLayoutBox->findData(static_cast<int>(layout));
        const QSignalBlocker block(this->m_panelLayoutBox);
        if (at >= 0)
            this->m_panelLayoutBox->setCurrentIndex(at);
    }
    this->applyPanels();
    // The list keeps showing the layers the user has on, not the ones the panels hide.
    if (starting)
        this->showUserVisibility(true);
    this->statusBar()->showMessage(
            u"Panels: one camera for all, so a pan or a zoom in any panel moves them together."_s,
            5000);
}

void vtkWindowImage::releasePanels()
{
    const bool wasActive = this->panelsActive();
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    auto *first = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
    if (first) {
        auto *camera = first->GetActiveCamera();
        camera->SetParallelScale(camera->GetParallelScale() / zoomOutFor(this->m_panelLayout));
    }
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
        // The slice and title of the first panel stand on the first renderer.
        if (!this->m_panelActors.empty() && this->m_panelActors.front())
            first->RemoveViewProp(this->m_panelActors.front());
        if (!this->m_panelTitles.empty() && this->m_panelTitles.front())
            first->RemoveViewProp(this->m_panelTitles.front());
        first->SetViewport(0.0, 0.0, 1.0, 1.0);
    }
    // The layers' pictures are not held by any panel now: a removed layer's slice
    // is freed with the layer, not kept alive here.
    this->m_panelActors.clear();
    this->m_panelTitles.clear();
    this->m_panelRows.clear();
    this->stack->VisibilityOn();
    this->updatePanelBars();
    this->restoreVisibility();
    if (wasActive)
        this->showUserVisibility(false);
    this->updatePanelsRow();
    this->requestWcsOverlayRender();
    this->statusBar()->showMessage(u"Panels off: the layers you had on are back."_s, 4000);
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
    this->syncPanelProps();
    this->updatePanelBars();
    this->fillPanelBoxes();
    this->updatePanelsRow();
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

    // Where each panel sits: the window's size can change between frames.
    const int *size = win->GetSize();
    std::unordered_set<vtkProp *> own;
    for (int i = 0; i < count; ++i) {
        vtkRenderer *ren = this->panelRenderer(i);
        if (!ren)
            return;
        const visivo::panels::Rect r = visivo::panels::viewport(
                this->m_panelLayout, i, size ? size[0] : 0, size ? size[1] : 0, kPanelGapPx);
        ren->SetViewport(r.x0, r.y0, r.x1, r.y1);

        // The slice of the layer this panel shows.
        const int row = this->layerRowOfPanel(i);
        vtkImageSlice *wanted = row >= 0 ? this->layers->getLayerActor(row) : nullptr;
        vtkImageSlice *held = this->m_panelActors[static_cast<std::size_t>(i)].Get();
        if (held != wanted) {
            if (held)
                ren->RemoveViewProp(held);
            if (wanted)
                ren->AddViewProp(wanted);
            this->m_panelActors[static_cast<std::size_t>(i)] = wanted;
        }
        // And its title, made when the panel is.
        auto &title = this->m_panelTitles[static_cast<std::size_t>(i)];
        if (!title) {
            title = vtkSmartPointer<vtkTextActor>::New();
            title->GetPositionCoordinate()->SetCoordinateSystemToNormalizedViewport();
            title->SetPosition(0.012, 0.985);
            auto *property = title->GetTextProperty();
            property->SetFontSize(13);
            property->SetVerticalJustificationToTop();
            property->SetBackgroundColor(0.0, 0.0, 0.0);
            property->SetBackgroundOpacity(0.5);
            title->PickableOff();
            ren->AddViewProp(title);
        }
        own.insert(title);
        if (wanted)
            own.insert(wanted);
    }
    this->updatePanelTitles();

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
}

// ── What the panels show ────────────────────────────────────────────────────

int vtkWindowImage::layerRowOfPanel(int panel) const
{
    if (!this->layers || panel < 0 || panel >= static_cast<int>(this->m_panelRows.size()))
        return -1;
    const int row = this->m_panelRows[static_cast<std::size_t>(panel)];
    return row >= 0 && row < this->layers->rowCount() ? row : -1;
}

void vtkWindowImage::updatePanelTitles()
{
    if (!this->layers)
        return;
    // The active panel is the one that shows the selected layer; failing that, the
    // one last clicked.
    int active = visivo::panels::panelOfRow(this->m_panelRows, this->currentLayerIndex());
    if (active < 0)
        active = this->m_activePanel;
    for (std::size_t i = 0; i < this->m_panelTitles.size(); ++i) {
        auto &title = this->m_panelTitles[i];
        if (!title)
            continue;
        const int row = this->layerRowOfPanel(static_cast<int>(i));
        QString name = row >= 0
                ? this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString()
                : QString();
        if (name.size() > 48)
            name = name.left(45) + u"..."_s;
        title->SetInput(name.toStdString().c_str());
        title->SetVisibility(row >= 0 ? 1 : 0);
        if (static_cast<int>(i) == active)
            title->GetTextProperty()->SetColor(1.0, 0.85, 0.2);
        else
            title->GetTextProperty()->SetColor(1.0, 1.0, 1.0);
    }
}

void vtkWindowImage::updatePanelBars()
{
    if (!this->barColumn || !this->layers)
        return;
    const int count = this->panelsActive() ? visivo::panels::panelCount(this->m_panelLayout) : 0;
    // One bar per panel, beside the data in the strip, never over it. They stand
    // side by side from the right edge in the order they were made, which is the
    // order of the panels.
    while (static_cast<int>(this->m_panelBars.size()) < count) {
        const int panel = static_cast<int>(this->m_panelBars.size());
        auto *bar = new LutColourBar(this->barColumn, this);
        bar->setScale([this, panel]() {
            const int row = this->layerRowOfPanel(panel);
            return row >= 0 ? std::make_pair(this->layers->scaleMode(row),
                                             this->layers->scaleGamma(row))
                            : std::make_pair(LutScale::Mode::Linear, 2.0);
        });
        this->m_panelBars.push_back(bar);
    }
    for (int i = 0; i < static_cast<int>(this->m_panelBars.size()); ++i) {
        LutColourBar *bar = this->m_panelBars[static_cast<std::size_t>(i)];
        const int row = i < count ? this->layerRowOfPanel(i) : -1;
        if (row < 0) {
            bar->setShown(false);
            bar->setLookupTable(nullptr);
            continue;
        }
        bar->setLookupTable(this->layers->getLookupTable(row));
        bar->setTitle(this->layerValueUnit(row));
        bar->setNote(this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString());
        bar->setShown(true);
    }
    // The one bar of the window gives way to them, and comes back with the single view.
    if (this->colourBar)
        this->colourBar->setShown(count == 0);
}

void vtkWindowImage::fillPanelBoxes()
{
    if (this->m_panelLayerBoxes.empty() || !this->layers)
        return;
    const int count = this->panelsActive() ? visivo::panels::panelCount(this->m_panelLayout) : 0;
    for (int i = 0; i < static_cast<int>(this->m_panelLayerBoxes.size()); ++i) {
        QComboBox *box = this->m_panelLayerBoxes[static_cast<std::size_t>(i)];
        if (!box)
            continue;
        const QSignalBlocker block(box);
        box->clear();
        for (int row = 0; row < this->layers->rowCount(); ++row)
            box->addItem(this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString());
        box->setCurrentIndex(i < count ? this->layerRowOfPanel(i) : -1);
    }
}

void vtkWindowImage::updatePanelsRow()
{
    const bool on = this->panelsActive();
    if (this->m_panelPickRow)
        this->m_panelPickRow->setVisible(on);
    const int count = on ? visivo::panels::panelCount(this->m_panelLayout) : 0;
    for (int i = 0; i < static_cast<int>(this->m_panelLayerBoxes.size()); ++i) {
        const bool shown = i < count;
        if (this->m_panelLayerBoxes[static_cast<std::size_t>(i)])
            this->m_panelLayerBoxes[static_cast<std::size_t>(i)]->setVisible(shown);
        if (this->m_panelLayerLabels[static_cast<std::size_t>(i)])
            this->m_panelLayerLabels[static_cast<std::size_t>(i)]->setVisible(shown);
    }
}

void vtkWindowImage::setPanelLayer(int panel, int row)
{
    if (!this->panelsActive() || !this->layers || row < 0 || row >= this->layers->rowCount())
        return;
    this->m_panelRows = visivo::panels::withPanel(this->m_panelRows, panel, row);
    this->applyPanels();
}

void vtkWindowImage::onPanelLayersInserted(int first, int last)
{
    if (this->panelsActive()) {
        for (int row = first; row <= last; ++row)
            this->m_panelRows = visivo::panels::afterInsert(this->m_panelRows, row);
        this->applyPanels();
    }
    this->fillPanelBoxes();
}

void vtkWindowImage::onPanelLayersRemoved(int first, int last)
{
    if (this->panelsActive()) {
        // From the last row down, so the rows still to do have not moved.
        for (int row = last; row >= first; --row)
            this->m_panelRows = visivo::panels::afterRemoval(
                    this->m_panelRows, row, this->layers->rowCount() + (row - first));
        this->applyPanels();
    }
    this->fillPanelBoxes();
}

void vtkWindowImage::onPanelLayersMoved(int start, int destinationRow)
{
    if (this->panelsActive()) {
        // A drop is announced with the row it goes BEFORE; the layer's own new row
        // is the one it has once taken out and put back.
        const int insertIndex = start < destinationRow ? destinationRow - 1 : destinationRow;
        this->m_panelRows = visivo::panels::afterMove(this->m_panelRows, start, insertIndex);
        this->applyPanels();
    }
    this->fillPanelBoxes();
}

// ── The mouse ───────────────────────────────────────────────────────────────

vtkRenderer *vtkWindowImage::panelRenderer(int panel) const
{
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    if (!win)
        return nullptr;
    if (panel <= 0)
        return win->GetRenderers()->GetFirstRenderer();
    const std::size_t at = static_cast<std::size_t>(panel - 1);
    return at < this->m_panelRenderers.size() ? this->m_panelRenderers[at].Get() : nullptr;
}

vtkRenderer *vtkWindowImage::rendererAt(int displayX, int displayY) const
{
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    if (!win)
        return nullptr;
    auto *first = win->GetRenderers()->GetFirstRenderer();
    if (!this->panelsActive())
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
    const int panel = visivo::panels::panelAt(this->m_panelLayout,
                                              static_cast<double>(displayX) / size[0],
                                              static_cast<double>(displayY) / size[1]);
    if (panel < 0)
        return;
    this->m_activePanel = panel;
    // The Inspector's display settings (colour map, range, scale) act on the
    // selected layer: the one of the panel that was clicked.
    const int row = this->layerRowOfPanel(panel);
    if (row >= 0 && ui->listLayer && ui->listLayer->currentIndex().row() != row)
        ui->listLayer->setCurrentIndex(this->layers->index(row, 0));
    this->updatePanelTitles();
    this->vtkRender();
}
