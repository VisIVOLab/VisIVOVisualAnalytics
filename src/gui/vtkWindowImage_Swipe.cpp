// Swipe between two layers of an image window (issue #48), partial class of
// vtkWindowImage.
//
// A divider across the image, with one layer on each side: drag it to uncover
// the other layer, the way a slider compares two epochs or two bands. Each of the
// two layers' mappers is cropped to its side of the divider, in the plane the
// window draws in, so the cut follows every pan and zoom by itself. Regions,
// contours and annotations are other actors and stay drawn; the colour map, range
// and opacity of each layer stay on its own card.
//
// Swipe is one of the ways to show several layers (Step, Blink, Additive are the
// others). It drives the layers' visibility like Step does: the other layers are
// hidden, what the user had is kept by layer and put back when the mode ends. The
// geometry is in LayerSwipe.h and is unit-tested.

#include "vtkWindowImage.h"

#include "LayerListModel.h"   // src/, not src/gui/
#include "app/LayerSelection.h"
#include "ui_vtkWindowImage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QStatusBar>
#include <QVBoxLayout>

#include <vtkActor2D.h>
#include <vtkCamera.h>
#include <vtkCallbackCommand.h>
#include <vtkCellArray.h>
#include <vtkCommand.h>
#include <vtkCoordinate.h>
#include <vtkImageData.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper2D.h>
#include <vtkProperty2D.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
using namespace visivo::swipe;
namespace blend = visivo::blend;

namespace {

/// How near the divider a press must land to take it, in screen pixels.
constexpr double kGrabPx = 7.0;

/// The image a layer's mapper is drawing right now (the colour-mapped display
/// image, a preview of the full one for a large layer), or null.
vtkImageData *shownImage(vtkImageSlice *actor)
{
    auto *mapper = actor ? vtkImageSliceMapper::SafeDownCast(actor->GetMapper()) : nullptr;
    return mapper ? mapper->GetInput() : nullptr;
}

/// The layer's pixels in the plane, or false when it cannot be cut by a divider
/// (no image yet, or drawn rotated).
bool placement(vtkImageSlice *actor, blend::Affine2D *m, int *width, int *height)
{
    vtkImageData *data = shownImage(actor);
    if (!data)
        return false;
    int ext[6];
    data->GetExtent(ext);
    *width = ext[1] - ext[0] + 1;
    *height = ext[3] - ext[2] + 1;
    if (*width < 1 || *height < 1)
        return false;
    *m = vtkWindowImage::layerDataToWorld(data, actor);
    return axisAligned(*m, *width, *height);
}

}   // namespace

void vtkWindowImage::setupLayerSwipe()
{
    if (this->m_actSwipe || !this->layers)
        return;

    this->m_actSwipe = new QAction(u"Swipe Layers"_s, this);
    this->m_actSwipe->setCheckable(true);
    this->m_actSwipe->setToolTip(
            u"Compare two layers with a divider: one on each side, drag the line to uncover "
            u"the other. Pick the two layers and the direction in the Layers section of the "
            u"Inspector. Regions, contours and annotations stay drawn. Turning it off puts back "
            u"the layers you had on."_s);

    // In the View menu, after Step Through Layers: the same family of modes.
    if (ui->menuView) {
        const QList<QAction *> viewActions = ui->menuView->actions();
        const qsizetype stepAt = viewActions.indexOf(this->m_actStepLayers.data());
        QAction *before = stepAt >= 0 ? viewActions.value(stepAt + 1) : nullptr;
        ui->menuView->insertAction(before, this->m_actSwipe);
    }
    QObject::connect(this->m_actSwipe, &QAction::toggled, this, &vtkWindowImage::setSwipeMode);

    // The list can change under the mode: a layer added, removed or dragged.
    const auto refresh = [this]() {
        if (this->m_swipeActive)
            this->applySwipe();
        this->fillSwipeBoxes();
    };
    QObject::connect(this->layers, &QAbstractItemModel::rowsInserted, this, refresh);
    QObject::connect(this->layers, &QAbstractItemModel::rowsRemoved, this, refresh);
    QObject::connect(this->layers, &QAbstractItemModel::rowsMoved, this, refresh);
    QObject::connect(this->layers, &QAbstractItemModel::modelReset, this, refresh);

    // The divider is dragged on the image: ahead of the region editing and the
    // camera, which it must not hand the press it takes.
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    if (!win)
        return;
    if (auto *iren = win->GetInteractor()) {
        this->m_swipeCommand = vtkSmartPointer<vtkCallbackCommand>::New();
        this->m_swipeCommand->SetClientData(this);
        this->m_swipeCommand->SetCallback(&vtkWindowImage::swipeCallback);
        for (unsigned long event : { vtkCommand::LeftButtonPressEvent, vtkCommand::MouseMoveEvent,
                                     vtkCommand::LeftButtonReleaseEvent })
            iren->AddObserver(event, this->m_swipeCommand, 11.0f);
    }
    win->AddObserver(vtkCommand::StartEvent, this, &vtkWindowImage::onSwipeRenderStart);
}

QWidget *vtkWindowImage::buildSwipeRow(QWidget *parent)
{
    this->setupLayerSwipe();
    if (!this->m_actSwipe)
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
    this->m_swipeCheck = new QCheckBox(u"Swipe"_s, row);
    this->m_swipeCheck->setToolTip(this->m_actSwipe->toolTip());
    QObject::connect(this->m_swipeCheck, &QCheckBox::toggled, this->m_actSwipe,
                     &QAction::setChecked);
    QObject::connect(this->m_actSwipe, &QAction::toggled, this->m_swipeCheck,
                     [this]() { this->m_swipeCheck->setChecked(this->m_actSwipe->isChecked()); });
    top->addWidget(this->m_swipeCheck);

    this->m_swipeOrientationBox = new QComboBox(row);
    this->m_swipeOrientationBox->addItem(u"Vertical divider"_s,
                                         static_cast<int>(Orientation::Vertical));
    this->m_swipeOrientationBox->addItem(u"Horizontal divider"_s,
                                         static_cast<int>(Orientation::Horizontal));
    this->m_swipeOrientationBox->setToolTip(
            u"Vertical: the first layer is left of the line. Horizontal: it is above it."_s);
    QObject::connect(this->m_swipeOrientationBox, &QComboBox::activated, this, [this](int index) {
        this->setSwipeOrientation(static_cast<Orientation>(
                this->m_swipeOrientationBox->itemData(index).toInt()));
    });
    top->addWidget(this->m_swipeOrientationBox, 1);
    column->addLayout(top);

    // The two layers, shown while the swipe is on.
    this->m_swipePairRow = new QWidget(row);
    auto *grid = new QGridLayout(this->m_swipePairRow);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(2);
    const auto layerBox = [this]() {
        auto *box = new QComboBox(this->m_swipePairRow);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(8);
        return box;
    };
    this->m_swipeFirstLabel = new QLabel(u"Left"_s, this->m_swipePairRow);
    this->m_swipeSecondLabel = new QLabel(u"Right"_s, this->m_swipePairRow);
    this->m_swipeFirstBox = layerBox();
    this->m_swipeSecondBox = layerBox();
    grid->addWidget(this->m_swipeFirstLabel, 0, 0);
    grid->addWidget(this->m_swipeFirstBox, 0, 1);
    grid->addWidget(this->m_swipeSecondLabel, 1, 0);
    grid->addWidget(this->m_swipeSecondBox, 1, 1);
    grid->setColumnStretch(1, 1);
    // activated(): the user's pick, not our own refill of the boxes.
    QObject::connect(this->m_swipeFirstBox, &QComboBox::activated, this, [this](int index) {
        this->setSwipePair(withFirst(this->currentSwipePair(), index));
    });
    QObject::connect(this->m_swipeSecondBox, &QComboBox::activated, this, [this](int index) {
        this->setSwipePair(withSecond(this->currentSwipePair(), index));
    });
    column->addWidget(this->m_swipePairRow);

    this->fillSwipeBoxes();
    this->updateSwipeRow();
    return row;
}

Pair vtkWindowImage::currentSwipePair() const
{
    return { this->layerRowOfActor(this->m_swipeFirst), this->layerRowOfActor(this->m_swipeSecond) };
}

void vtkWindowImage::fillSwipeBoxes()
{
    if (!this->m_swipeFirstBox || !this->m_swipeSecondBox || !this->layers)
        return;
    const Pair pair = this->currentSwipePair();
    for (QComboBox *box : { this->m_swipeFirstBox.data(), this->m_swipeSecondBox.data() }) {
        const QSignalBlocker block(box);
        box->clear();
        for (int row = 0; row < this->layers->rowCount(); ++row)
            box->addItem(this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString());
    }
    if (this->m_swipeActive) {
        const QSignalBlocker a(this->m_swipeFirstBox), b(this->m_swipeSecondBox);
        this->m_swipeFirstBox->setCurrentIndex(pair.first);
        this->m_swipeSecondBox->setCurrentIndex(pair.second);
    }
}

void vtkWindowImage::updateSwipeRow()
{
    if (this->m_swipePairRow)
        this->m_swipePairRow->setVisible(this->m_swipeActive);
    const bool vertical = this->m_swipeOrientation == Orientation::Vertical;
    if (this->m_swipeFirstLabel)
        this->m_swipeFirstLabel->setText(vertical ? u"Left"_s : u"Top"_s);
    if (this->m_swipeSecondLabel)
        this->m_swipeSecondLabel->setText(vertical ? u"Right"_s : u"Bottom"_s);
    if (this->m_swipeOrientationBox) {
        const QSignalBlocker block(this->m_swipeOrientationBox);
        this->m_swipeOrientationBox->setCurrentIndex(vertical ? 0 : 1);
    }
}

bool vtkWindowImage::swipeSpan(double *lo, double *hi) const
{
    bool any = false;
    double from = 0.0, to = 0.0;
    for (const vtkImageSlice *shown : { this->m_swipeFirst, this->m_swipeSecond }) {
        const int row = this->layerRowOfActor(shown);
        if (row < 0)
            continue;
        blend::Affine2D m;
        int w = 0, h = 0;
        if (!placement(this->layers->getLayerActor(row), &m, &w, &h))
            continue;
        double a = 0.0, b = 0.0;
        if (this->m_swipeOrientation == Orientation::Vertical)
            axisEdges(m.e, m.a, w, &a, &b);
        else
            axisEdges(m.f, m.d, h, &a, &b);
        from = any ? std::min(from, a) : a;
        to = any ? std::max(to, b) : b;
        any = true;
    }
    *lo = from;
    *hi = to;
    return any;
}

void vtkWindowImage::setSwipeMode(bool on)
{
    if (!this->layers || on == this->m_swipeActive)
        return;
    if (on) {
        if (this->layers->rowCount() < 2) {
            this->statusBar()->showMessage(u"Swipe needs at least two layers."_s, 3000);
            if (this->m_actSwipe)
                this->m_actSwipe->setChecked(false);
            return;
        }
        // The other ways of showing several layers give way to it.
        if (this->m_stepActive && this->m_actStepLayers)
            this->m_actStepLayers->setChecked(false);
        if (this->m_actBlink && this->m_actBlink->isChecked())
            this->m_actBlink->setChecked(false);
        if (this->m_blendAdditive)
            this->setBlendAdditive(false);
        if (this->panelsActive() && this->m_actPanels)
            this->m_actPanels->setChecked(false);

        const QList<bool> visible = this->layers->visibility();
        const Pair pair = defaultPair(std::vector<bool>(visible.begin(), visible.end()),
                                      this->currentLayerIndex(), this->layers->getMasterIndex());
        blend::Affine2D m;
        int w = 0, h = 0;
        for (int row : { pair.first, pair.second }) {
            if (!placement(this->layers->getLayerActor(row), &m, &w, &h)) {
                this->statusBar()->showMessage(
                        u"Swipe cannot cut a layer that is drawn rotated or has no image yet."_s,
                        5000);
                if (this->m_actSwipe)
                    this->m_actSwipe->setChecked(false);
                return;
            }
        }
        this->rememberVisibility();
        this->m_swipeActive = true;
        this->m_swipeFirst = this->layers->getLayerActor(pair.first);
        this->m_swipeSecond = this->layers->getLayerActor(pair.second);
        this->centreSwipeDivider();
        this->m_swipeClampNext = true;
        this->updateSwipeRow();
        this->fillSwipeBoxes();
        this->applySwipe();
        // The list keeps showing the layers the user has on, not the two being cut.
        this->showUserVisibility(true);
        this->statusBar()->showMessage(
                u"Swipe: drag the line to uncover the other layer."_s, 5000);
        return;
    }
    this->m_swipeActive = false;
    this->m_swipeDragging = false;
    if (this->m_swipeCursorSet && ui->vtk) {
        ui->vtk->unsetCursor();
        this->m_swipeCursorSet = false;
    }
    this->releaseSwipeCrop();
    if (this->m_swipeLine)
        this->m_swipeLine->VisibilityOff();
    this->restoreVisibility();
    this->showUserVisibility(false);
    this->updateSwipeRow();
    this->vtkRender();
    this->statusBar()->showMessage(u"Swipe off: the layers you had on are back."_s, 4000);
}

void vtkWindowImage::setSwipeOrientation(Orientation orientation)
{
    if (orientation == this->m_swipeOrientation)
        return;
    this->m_swipeOrientation = orientation;
    this->updateSwipeRow();
    if (!this->m_swipeActive)
        return;
    this->centreSwipeDivider();
    this->m_swipeClampNext = true;
    this->applySwipe();
}

bool vtkWindowImage::regionToolHoldsClicks() const
{
    // The divider is grabbed in Pan mode only: Probe, Region, Ruler and Annotate
    // own their clicks, as do a region in hand and a VLKB rectangle selection.
    return this->currentViewerMode() != ViewerMode::Pan || this->regionMode != RegionMode::None
            || this->m_regionDrag.active || this->m_vlkbSelectActive;
}

void vtkWindowImage::centreSwipeDivider()
{
    // Where the eye is: the middle of what is on screen, along the divider's axis.
    auto *ren = ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer();
    if (!ren)
        return;
    const double *focal = ren->GetActiveCamera()->GetFocalPoint();
    this->m_swipeDivider = this->m_swipeOrientation == Orientation::Vertical ? focal[0] : focal[1];
}

void vtkWindowImage::setSwipePair(Pair pair)
{
    if (!this->m_swipeActive || !this->layers || !pair.valid()
        || pair.first >= this->layers->rowCount() || pair.second >= this->layers->rowCount())
        return;
    blend::Affine2D m;
    int w = 0, h = 0;
    for (int row : { pair.first, pair.second }) {
        if (!placement(this->layers->getLayerActor(row), &m, &w, &h)) {
            this->statusBar()->showMessage(
                    u"Swipe cannot cut a layer that is drawn rotated or has no image yet."_s, 5000);
            this->fillSwipeBoxes();   // back to the pair that stands
            return;
        }
    }
    // The layer that leaves the pair is whole again.
    this->releaseSwipeCrop();
    this->m_swipeFirst = this->layers->getLayerActor(pair.first);
    this->m_swipeSecond = this->layers->getLayerActor(pair.second);
    this->m_swipeClampNext = true;
    this->fillSwipeBoxes();
    this->applySwipe();
}

bool vtkWindowImage::cropLayerToSide(vtkImageSlice *actor, bool keepLow)
{
    auto *mapper = actor ? vtkImageSliceMapper::SafeDownCast(actor->GetMapper()) : nullptr;
    blend::Affine2D m;
    int w = 0, h = 0;
    if (!mapper || !placement(actor, &m, &w, &h)) {
        if (mapper)
            mapper->CroppingOff();   // cannot be cut: it is shown whole, or not at all
        return mapper != nullptr;
    }
    const Crop crop = cropFor(m, w, h, this->m_swipeOrientation, this->m_swipeDivider, keepLow);
    if (crop.empty())
        return false;
    int ext[6];
    shownImage(actor)->GetExtent(ext);
    // The slice axis is left whole; only the two image axes are cut. Each setter
    // does nothing when the value is the one it has, so a frame costs nothing.
    mapper->SetCroppingRegion(ext[0] + crop.x.lo, ext[0] + crop.x.hi, ext[2] + crop.y.lo,
                              ext[2] + crop.y.hi, ext[4], ext[5]);
    mapper->CroppingOn();
    return true;
}

void vtkWindowImage::onSwipeRenderStart()
{
    if (!this->m_swipeActive || !this->layers)
        return;
    const int a = this->layerRowOfActor(this->m_swipeFirst);
    const int b = this->layerRowOfActor(this->m_swipeSecond);
    if (a >= 0)
        this->cropLayerToSide(this->layers->getLayerActor(a),
                              keepsLowSide(this->m_swipeOrientation, true));
    if (b >= 0)
        this->cropLayerToSide(this->layers->getLayerActor(b),
                              keepsLowSide(this->m_swipeOrientation, false));
}

void vtkWindowImage::releaseSwipeCrop()
{
    if (!this->layers)
        return;
    for (int row = 0; row < this->layers->rowCount(); ++row)
        if (auto *mapper = vtkImageSliceMapper::SafeDownCast(
                    this->layers->getLayerActor(row)->GetMapper()))
            mapper->CroppingOff();
}

void vtkWindowImage::applySwipe()
{
    if (!this->layers || !this->m_swipeActive)
        return;
    const int count = this->layers->rowCount();
    if (count < 2) {
        // Nothing left to compare (layers were removed): the mode ends.
        if (this->m_actSwipe)
            this->m_actSwipe->setChecked(false);
        return;
    }
    // A layer of the pair that is gone: start again from the usual pair.
    Pair pair = this->currentSwipePair();
    if (!pair.valid()) {
        const QList<bool> visible = this->layers->visibility();
        pair = defaultPair(std::vector<bool>(visible.begin(), visible.end()),
                           this->currentLayerIndex(), this->layers->getMasterIndex());
        this->releaseSwipeCrop();
        this->m_swipeClampNext = true;   // a new pair: the divider inside its images
    }
    // The pair that took its place may be a layer a divider cannot cut.
    blend::Affine2D placed;
    int w = 0, h = 0;
    for (int row : { pair.first, pair.second }) {
        if (!placement(this->layers->getLayerActor(row), &placed, &w, &h)) {
            this->statusBar()->showMessage(
                    u"Swipe ended: the layers left cannot be cut by a divider (one is drawn "
                    u"rotated)."_s,
                    5000);
            if (this->m_actSwipe)
                this->m_actSwipe->setChecked(false);
            return;
        }
    }
    this->m_swipeFirst = this->layers->getLayerActor(pair.first);
    this->m_swipeSecond = this->layers->getLayerActor(pair.second);
    // A layer that joined while swiping is not one the user had on yet.
    for (int r = 0; r < count; ++r)
        if (!this->m_visibilitySaved.contains(this->layers->getLayerActor(r)))
            this->m_visibilitySaved.insert(this->layers->getLayerActor(r), true);

    // The divider stays where the user put it: a viewport reload (LOD) changes the
    // footprint loaded, not the split. It is put inside the images when the swipe
    // starts, turns or takes a new pair, and kept inside them while dragged.
    if (this->m_swipeClampNext) {
        this->m_swipeClampNext = false;
        double lo = 0.0, hi = 0.0;
        if (this->swipeSpan(&lo, &hi))
            this->m_swipeDivider = clampedDivider(this->m_swipeDivider, lo, hi);
    }

    // A side with nothing of its layer left (the divider is past the layer's
    // edge) is not drawn, rather than a sliver of it.
    const bool firstShows = this->cropLayerToSide(this->layers->getLayerActor(pair.first),
                                                  keepsLowSide(this->m_swipeOrientation, true));
    const bool secondShows = this->cropLayerToSide(this->layers->getLayerActor(pair.second),
                                                   keepsLowSide(this->m_swipeOrientation, false));
    QList<bool> visible(count, false);
    visible[pair.first] = firstShows;
    visible[pair.second] = secondShows;
    this->driveVisibility(visible);
    this->updateSwipeLine();
    this->vtkRender();
}

void vtkWindowImage::updateSwipeLine()
{
    auto *ren = ui->vtk ? ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!ren)
        return;
    if (!this->m_swipeLine) {
        this->m_swipeLine = vtkSmartPointer<vtkActor2D>::New();
        auto mapper = vtkSmartPointer<vtkPolyDataMapper2D>::New();
        // In the plane's units: the line is carried by the camera, not redrawn.
        auto coord = vtkSmartPointer<vtkCoordinate>::New();
        coord->SetCoordinateSystemToWorld();
        mapper->SetTransformCoordinate(coord);
        this->m_swipeLine->SetMapper(mapper);
        this->m_swipeLine->GetProperty()->SetColor(1.0, 0.85, 0.2);
        this->m_swipeLine->GetProperty()->SetLineWidth(2.0);
        this->m_swipeLine->PickableOff();
        ren->AddActor2D(this->m_swipeLine);
    }
    // The line runs far past the image on both ends (the viewport clips it).
    double lo = 0.0, hi = 0.0;
    const bool vertical = this->m_swipeOrientation == Orientation::Vertical;
    // The other axis' extent, taken from the pair's own footprint.
    double along0 = 0.0, along1 = 1.0;
    bool any = false;
    for (const vtkImageSlice *shown : { this->m_swipeFirst, this->m_swipeSecond }) {
        const int row = this->layerRowOfActor(shown);
        blend::Affine2D m;
        int w = 0, h = 0;
        if (row < 0 || !placement(this->layers->getLayerActor(row), &m, &w, &h))
            continue;
        axisEdges(vertical ? m.f : m.e, vertical ? m.d : m.a, vertical ? h : w, &lo, &hi);
        along0 = any ? std::min(along0, lo) : lo;
        along1 = any ? std::max(along1, hi) : hi;
        any = true;
    }
    const double reach = 20.0 * std::max(1.0, along1 - along0);
    auto points = vtkSmartPointer<vtkPoints>::New();
    const double d = this->m_swipeDivider;
    if (vertical) {
        points->InsertNextPoint(d, along0 - reach, 0.0);
        points->InsertNextPoint(d, along1 + reach, 0.0);
    } else {
        points->InsertNextPoint(along0 - reach, d, 0.0);
        points->InsertNextPoint(along1 + reach, d, 0.0);
    }
    auto cells = vtkSmartPointer<vtkCellArray>::New();
    cells->InsertNextCell(2);
    cells->InsertCellPoint(0);
    cells->InsertCellPoint(1);
    auto poly = vtkSmartPointer<vtkPolyData>::New();
    poly->SetPoints(points);
    poly->SetLines(cells);
    vtkPolyDataMapper2D::SafeDownCast(this->m_swipeLine->GetMapper())->SetInputData(poly);
    this->m_swipeLine->VisibilityOn();
}

void vtkWindowImage::swipeCallback(vtkObject *, unsigned long eventId, void *clientData, void *)
{
    auto *self = static_cast<vtkWindowImage *>(clientData);
    if (self && self->handleSwipeEvent(eventId))
        self->m_swipeCommand->SetAbortFlag(1);   // the camera and the tools never see it
}

bool vtkWindowImage::handleSwipeEvent(unsigned long eventId)
{
    if (!this->m_swipeActive || !ui->vtk)
        return false;
    auto *iren = ui->vtk->renderWindow() ? ui->vtk->renderWindow()->GetInteractor() : nullptr;
    const int *pos = iren ? iren->GetEventPosition() : nullptr;
    visivo::regions::Vec2 p{};
    if (!pos || !this->displayToWorld(pos[0], pos[1], &p))
        return false;
    const bool vertical = this->m_swipeOrientation == Orientation::Vertical;
    const double at = vertical ? p[0] : p[1];

    if (eventId == vtkCommand::MouseMoveEvent) {
        if (this->m_swipeDragging) {
            // The release can be lost (a modal box raised mid-drag takes it).
            if (!(QGuiApplication::mouseButtons() & Qt::LeftButton)) {
                this->m_swipeDragging = false;
                return false;
            }
            double lo = 0.0, hi = 0.0;
            this->m_swipeDivider = this->swipeSpan(&lo, &hi) ? clampedDivider(at, lo, hi) : at;
            this->applySwipe();
            return true;
        }
        const bool near = !this->regionToolHoldsClicks()
                && nearDivider(at, this->m_swipeDivider, kGrabPx * this->worldPerDisplayPixel());
        if (near != this->m_swipeCursorSet) {
            if (near)
                ui->vtk->setCursor(vertical ? Qt::SplitHCursor : Qt::SplitVCursor);
            else
                ui->vtk->unsetCursor();
            this->m_swipeCursorSet = near;
        }
        return false;
    }
    if (eventId == vtkCommand::LeftButtonPressEvent) {
        // An armed region tool, or a region being drawn or moved, owns the click,
        // also on the divider (a polygon vertex or its closing click can land there).
        if (this->regionToolHoldsClicks()
            || !nearDivider(at, this->m_swipeDivider, kGrabPx * this->worldPerDisplayPixel()))
            return false;
        this->m_swipeDragging = true;
        ui->vtk->setFocus(Qt::MouseFocusReason);
        return true;
    }
    if (eventId == vtkCommand::LeftButtonReleaseEvent && this->m_swipeDragging) {
        this->m_swipeDragging = false;
        return true;
    }
    return false;
}
