#include "vtkWindowImage.h"
#include "PickTarget.h"
#include "CommandGate.h"
#include "ui_vtkWindowImage.h"

#include "CommandGate.h"
#include "HiMassBlock.h"
#include "ImageFitController.h"
#include "ImageLayerController.h"
#include "LayerListModel.h"
#include "OverlayTreeRows.h"
#include "ProductOrigin.h"
#include "ProductRegistry.h"
#include "RegionFlux.h"
#include "RegionFluxUi.h"
#include "RegionFullRes.h"
#include "RegionModel.h"
#include "RegionListExport.h"
#include "RegionMeasure.h"
#include "RegionPropertiesBlock.h"
#include "RegionStyleDefaults.h"
#include "RegionSessionController.h"
#include "RegionTreeRows.h"
#include "ToolRowText.h"
#include "WorkspaceChrome.h"

#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkCommand.h>
#include <vtkContourTriangulator.h>
#include <vtkCoordinate.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkUnsignedCharArray.h>

#include <QAction>
#include <QColor>
#include <QCursor>
#include <QDockWidget>   // WorkspaceChrome.h holds a QPointer to one
#include <QGuiApplication>
#include <QKeySequence>
#include <QMenu>
#include <QPointer>
#include <QStatusBar>
#include <QTimer>

#include <cmath>
#include <cstdlib>
#include <utility>

using namespace Qt::StringLiterals;
using visivo::regions::Hit;
using visivo::regions::Region;
using visivo::regions::Vec2;

// ── The region list (issue #341) ─────────────────────────────────────────────
// What the user keeps: every region drawn, restored from Session Data or typed
// in, until they delete it. Drawing a region still runs through the draft
// members of _Region.cpp (regionMode, regionAnchorVoxel, …); when it is
// finished it joins m_regions and the draft is cleared. Everything here draws,
// selects and edits the list.

namespace {

/// How far the rotation knob stands off a box or an ellipse, and how close a
/// press has to land on a handle or an outline, in screen pixels.
constexpr double kKnobPx = RegionListOverlay::kKnobPx;
constexpr double kPickPx = 7.0;

}   // namespace

visivo::DisplayGrid vtkWindowImage::displayGrid() const
{
    visivo::DisplayGrid grid;
    auto *imageData =
            this->layers ? this->layers->getImageData(this->layers->getMasterIndex()) : nullptr;
    if (imageData) {
        double origin[3], spacing[3];
        int extent[6];
        imageData->GetOrigin(origin);
        imageData->GetSpacing(spacing);
        imageData->GetExtent(extent);
        // extent[2], not extent[1]: the Y index has bitten before.
        grid = { origin[0], origin[1], spacing[0], spacing[1], extent[0], extent[2] };
    }
    return grid;
}

std::optional<Region> vtkWindowImage::draftRegion() const
{
    if (this->regionMode == RegionMode::None || !this->regionValid)
        return std::nullopt;
    // A point or a line is where the cursor was, in source pixels (not the
    // displayed voxel's), so that a drawing on a decimated image keeps its place.
    if (this->regionMode == RegionMode::Point)
        return visivo::measure::pointRegion(this->regionAnchorWorld[0], this->regionAnchorWorld[1]);
    if (this->regionMode == RegionMode::Line)
        return visivo::measure::lineRegion(this->regionAnchorWorld[0], this->regionAnchorWorld[1],
                                           this->regionCurrentWorld[0], this->regionCurrentWorld[1]);
    QString shape;
    switch (this->regionMode) {
    case RegionMode::Box:     shape = u"box"_s; break;
    case RegionMode::Circle:  shape = u"circle"_s; break;
    case RegionMode::Polygon: shape = u"polygon"_s; break;
    case RegionMode::Polyline: shape = u"polyline"_s; break;
    case RegionMode::Annulus: shape = u"annulus"_s; break;
    case RegionMode::Point:
    case RegionMode::Line:
    case RegionMode::None:    return std::nullopt;
    }
    auto vertices = this->regionPolygonVertices;
    // While a polygon is drawn the cursor is its next vertex, on screen and in
    // the numbers, though not in the list yet.
    if ((this->regionMode == RegionMode::Polygon || this->regionMode == RegionMode::Polyline)
        && this->regionDragging
        && (vertices.empty() || vertices.back() != this->regionCurrentVoxel))
        vertices.push_back(this->regionCurrentVoxel);
    return visivo::regionFromDisplayed(shape, this->displayGrid(), this->regionAnchorVoxel,
                                       this->regionCurrentVoxel, vertices,
                                       this->regionAnnulusInnerRadius);
}

int vtkWindowImage::commitDraftRegion()
{
    const auto draft = this->draftRegion();
    this->clearRegion();
    if (!draft) {
        this->statusBar()->showMessage(
                u"The region has no area (drag to give it a size); nothing was added."_s, 4000);
        this->onRegionListChanged();
        return -1;
    }
    // A new region takes the default style of Preferences (#583).
    const int id = this->m_regions.add(
            visivo::regions::withStyle(*draft, visivo::regions::loadDefaultRegionStyle()));
    this->onRegionListChanged();
    this->statusBar()->showMessage(
            u"%1 added. Click a region to select it, drag it to move it, drag its handles to "
            u"reshape it; right-click for Properties, Analyse and Delete."_s
                    .arg(this->m_regions.find(id)->name),
            8000);
    return id;
}

void vtkWindowImage::setupRegionList(vtkRenderer *renderer)
{
    this->m_regionOverlay.attach(renderer);

    // The rotation knob stands a fixed distance off the edge ON SCREEN: a zoom
    // has to move it, and the hit test reads the distance it was drawn at.
    if (auto *camera = renderer->GetActiveCamera())
        camera->AddObserver(vtkCommand::ModifiedEvent, this, &vtkWindowImage::onRegionCameraChanged);
}

void vtkWindowImage::onRegionCameraChanged()
{
    this->refreshDashedOverlays();   // dashes keep their length on the screen (#964)
    if (this->m_regions.selected() == nullptr || m_regionDrag.active)
        return;
    const double knob = kKnobPx * this->worldPerDisplayPixel();
    // Pans and clipping-range updates also modify the camera; only a change of
    // scale moves the knob.
    if (std::abs(knob - this->m_regionKnobOffset) > 1e-3 * std::max(knob, 1e-12))
        this->refreshRegionListOverlay();
}

void vtkWindowImage::setupRegionListActions()
{
    const auto make = [this](const QString &text, const QString &tip) {
        auto *a = new QAction(text, this);
        a->setToolTip(tip);
        a->setStatusTip(tip);
        return a;
    };
    m_actRegionProperties = make(u"Region Properties…"_s,
            u"Set the selected region by numbers: centre, sizes, angle or vertices, in image "
            u"pixels or a sky frame (double-click a region does the same)."_s);
    m_actAnalyseRegion = make(u"Analyse Region"_s,
            u"Statistics of the selected region."_s);
    m_actDeleteRegion = make(u"Delete Region"_s,
            u"Remove the selected region, or the ruler or angle being placed or selected in Session "
            u"Data when no region is selected (Delete or Backspace on the image)."_s);
    m_actUndoRegion = make(u"Undo Region Edit"_s,
            u"Undo the last change to this window's regions (draw, move, reshape, delete)."_s);
    m_actRedoRegion = make(u"Redo Region Edit"_s, u"Redo the region change just undone."_s);
    // The keys act while the image has the focus, so they never take Delete or
    // Undo away from a text field or a table elsewhere in the window.
    m_actDeleteRegion->setShortcuts({ QKeySequence::Delete, QKeySequence(Qt::Key_Backspace) });
    m_actUndoRegion->setShortcut(QKeySequence::Undo);
    m_actRedoRegion->setShortcut(QKeySequence::Redo);
    for (QAction *a : { m_actDeleteRegion, m_actUndoRegion, m_actRedoRegion }) {
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        ui->vtk->addAction(a);
    }
    QObject::connect(m_actRegionProperties, &QAction::triggered, this,
                     [this]() { this->openRegionProperties(); });
    QObject::connect(m_actAnalyseRegion, &QAction::triggered, this,
                     [this]() { this->analyzeRegion(); });
    QObject::connect(m_actDeleteRegion, &QAction::triggered, this,
                     &vtkWindowImage::deleteSelectedRegion);
    QObject::connect(m_actUndoRegion, &QAction::triggered, this, &vtkWindowImage::undoRegionEdit);
    QObject::connect(m_actRedoRegion, &QAction::triggered, this, &vtkWindowImage::redoRegionEdit);
    for (QAction *a : { m_actRegionProperties, m_actAnalyseRegion, m_actDeleteRegion,
                        m_actUndoRegion, m_actRedoRegion })
        a->setEnabled(false);
    // The reasons they are grey now; onRegionListChanged() keeps them true.
    for (QAction *a : { m_actRegionProperties, m_actAnalyseRegion, m_actDeleteRegion })
        CommandGate::applyGate(a, CommandGate::deny(u"Select a region first (click it on the image)."_s));
    CommandGate::applyGate(m_actUndoRegion,
                           CommandGate::deny(u"Nothing to undo: no region has been drawn, moved or "
                                             u"deleted yet."_s));
    CommandGate::applyGate(m_actRedoRegion,
                           CommandGate::deny(u"Nothing to redo: no region change has been undone."_s));
    // The Edit menu (issue #860): what changes the regions of the window. The commands used to
    // be four buttons among the analysis tools; the keys act when the image has the focus.
    if (ui->menuEdit) {
        ui->menuEdit->setToolTipsVisible(true);
        ui->menuEdit->addAction(m_actUndoRegion);
        ui->menuEdit->addAction(m_actRedoRegion);
        ui->menuEdit->addSeparator();
        ui->menuEdit->addAction(m_actDeleteRegion);
        ui->menuEdit->addAction(m_actRegionProperties);
    }
    // The distance of the HI mass (issues #401, #863): a panel tool, its distance in
    // Inspector > Parameters, offered only while the map shown is an HI flux.
    m_actHiDistance = make(u"HI Mass"_s,
            u"The distance (Mpc, or a redshift) at which Analyse gives the HI mass of a region "
            u"on a moment-0 map, M_HI = 2.356e5 D^2 S, assuming the HI 21-cm line. Set in Inspector > "
            u"Parameters."_s);
    m_actHiDistance->setCheckable(true);
    ToolRowText::markPanelTool(m_actHiDistance);
    QObject::connect(m_actHiDistance, &QAction::toggled, this,
                     [this](bool on) { this->setHiMassToolOn(on); });
    this->refreshHiMassGate();
    // Link Views with a cube (issue #522): regions and paths drawn here, used there.
    this->setupLinkCubeActions();
}

bool vtkWindowImage::measurementDeletable() const
{
    // One in hand, or some on the image: Delete clears the one in hand, the one selected in
    // Session Data, or the only one (clearMeasurement() says which when it cannot choose).
    return !this->m_measPoints.empty() || !this->m_measurements.empty();
}

void vtkWindowImage::updateDeleteAction()
{
    if (m_actDeleteRegion)
        CommandGate::applyGate(
                m_actDeleteRegion,
                this->m_regions.selectedVisible() != nullptr || this->measurementDeletable()
                        ? CommandGate::allow()
                        : CommandGate::deny(u"Select a region first (click it on the image), or "
                                            u"a measurement in Session Data."_s));
}

void vtkWindowImage::releaseStatsOfRemovedRegions()
{
    QSet<int> now;
    for (const Region &r : this->m_regions.regions())
        now.insert(r.id);
    const QSet<int> before = std::exchange(m_regionIdsSeen, now);
    // Undo brings the region back, not the measurement: it was of the region as
    // it stood, and is measured again from the list.
    for (const int id : before) {
        if (now.contains(id))
            continue;
        const QString productId = this->scopedProductId(u"region-%1"_s.arg(id));
        if (!ProductRegistry::instance().product(productId).productId.isEmpty())
            this->forgetResultProduct(productId);
    }
}

bool vtkWindowImage::regionHasStatistics(int id) const
{
    return !ProductRegistry::instance()
                    .product(this->scopedProductId(u"region-%1"_s.arg(id)))
                    .productId.isEmpty();
}

void vtkWindowImage::clearRegionStatistics(int id)
{
    this->forgetResultProduct(this->scopedProductId(u"region-%1"_s.arg(id)));
    // The corner box of the selected region is computed live: hide it too.
    if (const Region *r = this->m_regions.find(id))
        m_readoutDismissed = *r;
    this->updateRegionReadout();
}

void vtkWindowImage::onRegionListChanged()
{
    this->releaseStatsOfRemovedRegions();
    this->refreshRegionStatisticsTabs();
    this->refreshRegionListOverlay();
    this->updateRegionReadout();
    // The component fit says which region it would fit inside.
    if (m_imageFit)
        m_imageFit->refreshSource();

    const bool haveSelected = this->m_regions.selected() != nullptr;
    // A hidden region (#388) is edited and deleted from its Session Data row
    // only; it can still be measured.
    const bool shownSelected = this->m_regions.selectedVisible() != nullptr;
    if (m_actRegionProperties) {
        const CommandGate::Gate pick =
                CommandGate::deny(u"Select a region first (click it on the image)."_s);
        CommandGate::applyGate(m_actRegionProperties, shownSelected ? CommandGate::allow() : pick);
        CommandGate::applyGate(m_actAnalyseRegion, haveSelected ? CommandGate::allow() : pick);
        this->updateDeleteAction();
        CommandGate::applyGate(m_actUndoRegion,
                               this->m_regions.canUndo()
                                       ? CommandGate::allow()
                                       : CommandGate::deny(u"Nothing to undo: no region has been "
                                                           u"drawn, moved or deleted yet."_s));
        CommandGate::applyGate(m_actRedoRegion,
                               this->m_regions.canRedo()
                                       ? CommandGate::allow()
                                       : CommandGate::deny(u"Nothing to redo: no region change has "
                                                           u"been undone."_s));
    }
    this->refreshLinkCubeActions();
    this->refreshPathProfile();

    // The properties block follows the selection, and goes when its region does
    // (the multi-selection form is about its own regions, not the selection).
    if (m_regionPropertiesBlock && !m_regionPropertiesBlock->follow(this->m_regions))
        this->closeRegionProperties();
    if (ui->vtk && ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
    this->refreshRegionSession();
}

void vtkWindowImage::refreshRegionSession()
{
    if (!m_regionSession && m_workspaceChrome && m_workspaceChrome->sessionTree()) {
        RegionSessionController::Hooks hooks;
        hooks.editable = [this]() { return !m_regionDrag.active; };
        hooks.changed = [this]() { this->onRegionListChanged(); };
        hooks.properties = [this](int id) { this->openRegionProperties(id); };
        hooks.style = [this](const std::vector<int> &ids) { this->openRegionStyles(ids); };
        hooks.analyse = [this](int id) { this->analyzeRegion(id); };
        // A line is read from the file: its profile.
        hooks.canAnalyse = [](const Region &r) {
            return visivo::regions::hasArea(r.shape) || r.shape == visivo::regions::Shape::Line;
        };
        // One row per region (#861): what was measured on it is the summary of its row,
        // and a double-click opens it. The measurement is the product "region-<id>".
        hooks.summary = [this](int id) {
            const AnalysisProduct p = ProductRegistry::instance().product(
                    this->scopedProductId(u"region-%1"_s.arg(id)));
            return visivo::measure::regionSummary(p.params);
        };
        // A moved or resized region keeps the numbers it was measured with, marked.
        hooks.measurementStale = [this](int id) {
            const Region *now = this->m_regions.find(id);
            const AnalysisProduct p = ProductRegistry::instance().product(
                    this->scopedProductId(u"region-%1"_s.arg(id)));
            return now && !p.productId.isEmpty()
                    && visivo::regions::geometryChangedSince(*now, visivo::originListRegion(p.origin));
        };
        hooks.hasMeasurement = [this](int id) { return this->regionHasStatistics(id); };
        hooks.clearMeasurement = [this](int id) { this->clearRegionStatistics(id); };
        hooks.openMeasurement = [this](int id) {
            const QString productId = this->scopedProductId(u"region-%1"_s.arg(id));
            const AnalysisProduct p = ProductRegistry::instance().product(productId);
            // The numbers only: openProduct() would put the geometry they were
            // measured on back into the list, which for a region edited since is a
            // second region.
            if (p.productId.isEmpty() || p.resultView.isEmpty())
                return false;
            // The statistics of a region are a tab of the result row (#883).
            if (visivo::measure::isRegionAnalysisRecord(p.resultView))
                this->showRegionStatistics(id, p.label, p.resultView);
            else
                this->showRecordedResult(productId, p.resultView);
            return true;
        };
        hooks.exportRegions = [this](const std::vector<int> &ids) {
            visivo::regions::exportRegionList(
                    this, this->m_regions,
                    { this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId,
                      this->remoteDatasetId, this->filepath },
                    ids);
        };
        m_regionSession = new RegionSessionController(this, m_workspaceChrome->sessionTree(),
                                                      &this->m_regions, std::move(hooks));
    }
    if (m_regionSession)
        m_regionSession->refresh();
}

void vtkWindowImage::refreshRegionListOverlay()
{
    // Positions are full-resolution pixels, which is the world frame of this
    // renderer at every level of detail (world = origin + (voxel - extent0) *
    // spacing): no per-actor transform, unlike the draft's actors.
    // The knob distance the hit test will use is the one drawn now.
    this->m_regionKnobOffset = kKnobPx * this->worldPerDisplayPixel();
    this->m_regionOverlay.update(this->m_regions, this->m_regionKnobOffset);
}

bool vtkWindowImage::displayToWorldIn(vtkRenderer *renderer, double displayX, double displayY,
                                      double world[3])
{
    if (!renderer)
        return false;
    // A coordinate of its own, with no viewport: vtkCoordinate prefers its own
    // viewport over the one passed to GetComputedWorldValue(), so one shared
    // coordinate tied to panel 1 would convert every panel through panel 1.
    vtkNew<vtkCoordinate> c;
    c->SetCoordinateSystemToDisplay();
    c->SetValue(displayX, displayY);
    const double *w = c->GetComputedWorldValue(renderer);
    if (!w)
        return false;
    world[0] = w[0];
    world[1] = w[1];
    world[2] = w[2];
    return true;
}

bool vtkWindowImage::displayToWorld(int displayX, int displayY, Vec2 *world) const
{
    // The panel the point is in (the first renderer when the window has none).
    double w[3];
    if (!displayToWorldIn(this->rendererAt(displayX, displayY), displayX, displayY, w))
        return false;
    *world = { w[0], w[1] };
    return true;
}

double vtkWindowImage::worldPerDisplayPixelOr(double fallback) const
{
    Vec2 a{}, b{};
    if (!this->displayToWorld(0, 0, &a) || !this->displayToWorld(100, 0, &b))
        return fallback;
    const double d = std::hypot(b[0] - a[0], b[1] - a[1]) / 100.0;
    return d > 0.0 && std::isfinite(d) ? d : fallback;
}

double vtkWindowImage::worldPerDisplayPixel() const
{
    return this->worldPerDisplayPixelOr(1.0);
}

bool vtkWindowImage::annotationOwnsPointer() const
{
    // The probe takes no click (it only reads under the pointer), so a note can still be
    // opened with it on. The ruler/angle and the placement of a note are not in
    // armedPointerTool.
    visivo::PointerTool armed{};
    if (this->armedPointerTool(&armed) && armed != visivo::PointerTool::Probe)
        return true;
    return this->m_measMode != MeasurementMode::None
            || this->m_annotPlaceMode != AnnotPlaceMode::None;
}

bool vtkWindowImage::drawingStartsInside(const Hit &hit) const
{
    visivo::PointerTool armed{};
    return hit.kind == Hit::Body && hit.interior && this->armedPointerTool(&armed)
            && visivo::pointerToolStartsInsideRegions(armed);
}

bool vtkWindowImage::regionEditingAllowed() const
{
    // Every armed tool that owns the next click keeps it: a ruler, an
    // annotation waiting to be placed, the VLKB box, the frozen-or-live probe,
    // and a polygon being drawn (its clicks are vertices).
    return !this->m_regions.isEmpty() && !this->isBusy() && !this->m_vlkbSelectActive
            && this->m_annotPlaceMode == AnnotPlaceMode::None
            && this->m_measMode == MeasurementMode::None && !this->probeModeActive
            && !(this->regionMode != RegionMode::None && this->regionDragging)
            && this->layers && this->layers->getImageData(this->layers->getMasterIndex());
}

void vtkWindowImage::regionEditCallback(vtkObject *, unsigned long eventId, void *clientData,
                                        void *)
{
    auto *self = static_cast<vtkWindowImage *>(clientData);
    if (self && self->handleRegionEditEvent(eventId))
        self->m_regionEditCommand->SetAbortFlag(1);   // nobody after us sees this event
}

bool vtkWindowImage::handleRegionEditEvent(unsigned long eventId)
{
    auto *win = ui->vtk ? ui->vtk->renderWindow() : nullptr;
    auto *iren = win ? win->GetInteractor() : nullptr;
    if (!iren)
        return false;
    const int *pos = iren->GetEventPosition();
    Vec2 p{};
    if (!pos || !this->displayToWorld(pos[0], pos[1], &p))
        return false;

    if (eventId == vtkCommand::MouseMoveEvent) {
        if (!m_regionDrag.active)
            return false;
        // The release can be lost (a modal box raised mid-drag takes it): with
        // no button down the drag is over, or hovering would carry the region.
        if (!(QGuiApplication::mouseButtons() & Qt::LeftButton)) {
            m_regionDrag.active = false;
            this->m_regions.endGesture();
            this->onRegionListChanged();
            return false;
        }
        const double dx = p[0] - m_regionDrag.start[0], dy = p[1] - m_regionDrag.start[1];
        const Region next =
                m_regionDrag.hit.kind == Hit::Body
                        ? visivo::regions::moved(m_regionDrag.original, dx, dy)
                        : visivo::regions::withHandleAt(m_regionDrag.original,
                                                        m_regionDrag.hit.handle, p);
        this->m_regions.replace(next);
        if (m_regionDrag.hit.kind == Hit::Body)
            for (const Region &ring : m_regionDrag.companions)
                this->m_regions.replace(visivo::regions::moved(ring, dx, dy));
        this->onRegionListChanged();
        return true;
    }
    if (eventId == vtkCommand::LeftButtonReleaseEvent) {
        if (!m_regionDrag.active)
            return false;
        m_regionDrag.active = false;
        this->m_regions.endGesture();
        this->onRegionListChanged();
        return true;
    }

    // A double-click or a right click lands on the nearest of a note or an arrow, a ruler or
    // an angle, and a region (on a tie the smaller target first: PickTarget.h), the same way for
    // both gestures. A double-click opens its properties, a right click its menu, on the press
    // (a press the menu takes starts no zoom). Never while a tool owns the pointer (a drawing
    // tool, a ruler being placed, a note being placed, the VLKB box) or the window is busy;
    // the probe takes no click. A region that wins is left to the region logic below.
    if ((eventId == vtkCommand::LeftButtonDoubleClickEvent
         || eventId == vtkCommand::RightButtonPressEvent)
        && !this->isBusy() && !this->m_vlkbSelectActive && !this->annotationOwnsPointer()) {
        namespace vp = visivo::pick;
        const double perPixel = this->worldPerDisplayPixel();   // image pixels per screen pixel
        vp::Candidate note, ruler, region;
        if (!this->m_annotations.empty()) {
            double distance = 0.0;
            const int id = this->annotationAt(pos[0], pos[1], this->rendererAt(pos[0], pos[1]),
                                              &distance);
            if (id > 0)
                note = { vp::Target::Annotation, id, distance };
        }
        if (!m_measurements.empty()) {
            const auto near = m_measurements.nearest({ p[0], p[1] }, kPickPx * perPixel);
            if (near.id > 0)
                ruler = { vp::Target::Measurement, near.id, near.distance / perPixel };
        }
        if (this->regionEditingAllowed()) {
            Hit hit;
            const int id = this->m_regions.regionAt(p, kPickPx * perPixel,
                                                    this->m_regionKnobOffset, &hit);
            if (const Region *r = id >= 0 ? this->m_regions.find(id) : nullptr)
                region = { vp::Target::Region, id,
                           hit.kind == Hit::OnHandle
                                   ? 0.0
                                   : visivo::regions::distanceToOutline(*r, p) / perPixel };
        }
        const vp::Candidate won = vp::pickTarget({ note, ruler, region });
        const bool doubleClick = eventId == vtkCommand::LeftButtonDoubleClickEvent;
        if (won.kind == vp::Target::Annotation && doubleClick) {
            this->openAnnotationProperties(won.id);
            return true;
        }
        if (won.kind == vp::Target::Measurement && doubleClick) {
            this->openMeasurementProperties(won.id);
            return true;
        }
        if (won.kind == vp::Target::Annotation || won.kind == vp::Target::Measurement) {
            // Out of the VTK callback: a menu runs its own event loop.
            QPointer<vtkWindowImage> self(this);
            const int id = won.id;
            const bool isNote = won.kind == vp::Target::Annotation;
            QTimer::singleShot(0, this, [self, id, isNote]() {
                if (!self)
                    return;
                if (isNote)
                    self->showMarkMenu(visivo::overlays::annotationKey(id),
                                       { visivo::overlays::annotationKey(id) }, QCursor::pos());
                else
                    self->showMeasurementMenu(id, QCursor::pos());
            });
            return true;
        }
    }

    if (!this->regionEditingAllowed())
        return false;
    const double tolerance = kPickPx * this->worldPerDisplayPixel();
    Hit hit;
    const int id = this->m_regions.regionAt(p, tolerance, this->m_regionKnobOffset, &hit);
    // A catalogue source under the cursor keeps its click: it is selected by
    // clicking on it, and a region drawn around it must not swallow that.
    if (id >= 0 && hit.kind == Hit::Body && this->hasCatalogueOverlays()
        && this->pickCatalogueSource(pos[0], pos[1], this->rendererAt(pos[0], pos[1])).layer)
        return false;

    if (eventId == vtkCommand::LeftButtonPressEvent) {
        // A point, a line or a path starts where the press is, so inside a region (where a point
        // or a cut is most wanted) it draws instead of moving the region. The region's edge
        // and handles still take the press.
        if (id >= 0 && this->drawingStartsInside(hit))
            return false;
        if (id < 0) {
            // Empty image: let go of the selection, and let the click do what it
            // does (pan, or start a new region with a drawing tool armed).
            if (this->m_regions.selectedId() != -1) {
                this->m_regions.select(-1);
                this->onRegionListChanged();
            }
            return false;
        }
        this->m_regions.select(id);
        m_regionDrag.active = true;
        m_regionDrag.id = id;
        m_regionDrag.hit = hit;
        m_regionDrag.start = p;
        m_regionDrag.original = *this->m_regions.find(id);
        m_regionDrag.companions.clear();
        for (int ring : this->m_regions.ringGroup(id))
            if (ring != id)
                m_regionDrag.companions.push_back(*this->m_regions.find(ring));
        this->m_regions.beginGesture();
        this->onRegionListChanged();
        if (ui->vtk)
            ui->vtk->setFocus(Qt::MouseFocusReason);   // so Delete and Undo reach the image
        return true;
    }
    if (eventId == vtkCommand::LeftButtonDoubleClickEvent) {
        // The second click of a quick pair with the Point tool inside a region is a point too.
        if (id < 0 || this->drawingStartsInside(hit))
            return false;
        this->m_regions.select(id);
        this->onRegionListChanged();
        this->openRegionProperties(id);
        return true;
    }
    if (eventId == vtkCommand::RightButtonPressEvent) {
        if (id < 0)
            return false;
        this->m_regions.select(id);
        this->onRegionListChanged();
        // Out of the VTK callback: a menu runs its own event loop.
        QPointer<vtkWindowImage> self(this);
        const Vec2 at = p;
        QTimer::singleShot(0, this, [self, id, at]() {
            if (self)
                self->showRegionContextMenu(id, at);
        });
        return true;
    }
    return false;
}

void vtkWindowImage::showRegionContextMenu(int id, const Vec2 &at)
{
    const Region *r = this->m_regions.find(id);
    if (!r)
        return;
    // No parent: a stack menu owned by the window would be deleted twice if the
    // window went away while the menu runs its loop.
    QMenu menu;
    menu.setToolTipsVisible(true);
    QAction *props = menu.addAction(u"Properties…"_s);
    QAction *analyse = menu.addAction(u"Analyse"_s);
    QAction *clearStats = nullptr;
    if (this->regionHasStatistics(id)) {
        clearStats = menu.addAction(u"Clear Statistics"_s);
        clearStats->setToolTip(u"Forget the numbers measured on this region. The region stays; "
                               u"Analyse, or a double-click on its Session Data row, measures it again."_s);
    }
    QAction *background = menu.addAction(u"Background Region"_s);
    background->setCheckable(true);
    background->setChecked(visivo::regions::isBackground(*r));
    background->setEnabled(visivo::regions::hasArea(r->shape));
    background->setToolTip(u"Analyse subtracts the mean of the nearest background region from a "
                           u"region's flux and takes its scatter as the noise."_s);
    // A path is drawn as a segment and bent here, where the cut has to turn: the
    // PV along it in a linked cube follows every vertex.
    QAction *addVertex = nullptr;
    QAction *removeVertex = nullptr;
    int nearVertex = -1;
    if (r->shape == visivo::regions::Shape::Line) {
        menu.addSeparator();
        addVertex = menu.addAction(u"Add Vertex Here"_s);
        removeVertex = menu.addAction(u"Remove This Vertex"_s);
        nearVertex = visivo::regions::nearestVertex(*r, at, kPickPx * this->worldPerDisplayPixel());
        // On a vertex the click is for that vertex; elsewhere it is for the line.
        addVertex->setEnabled(nearVertex < 0);
        removeVertex->setEnabled(nearVertex >= 0 && r->points.size() > 2);
    }
    menu.addSeparator();
    QAction *remove = menu.addAction(u"Delete"_s);
    menu.setTitle(r->name);
    QPointer<vtkWindowImage> self(this);
    QAction *chosen = menu.exec(QCursor::pos());
    if (!self || !chosen || !this->m_regions.find(id))
        return;
    this->m_regions.select(id);
    if (chosen == background) {
        if (!m_regionDrag.active && this->m_regions.setBackground(id, background->isChecked()))
            this->onRegionListChanged();
    } else if (chosen == props) {
        this->openRegionProperties(id);
    } else if (chosen == analyse) {
        this->onRegionListChanged();
        this->analyzeRegion(id);
    } else if (clearStats && chosen == clearStats) {
        this->clearRegionStatistics(id);
    } else if (addVertex && chosen == addVertex) {
        if (!m_regionDrag.active) {
            this->m_regions.replace(visivo::regions::withVertexInserted(*this->m_regions.find(id), at));
            this->onRegionListChanged();
        }
    } else if (removeVertex && chosen == removeVertex) {
        if (!m_regionDrag.active && nearVertex >= 0) {
            this->m_regions.replace(
                    visivo::regions::withVertexRemoved(*this->m_regions.find(id), nearVertex));
            this->onRegionListChanged();
        }
    } else if (chosen == remove) {
        this->deleteSelectedRegion();
    }
}

RegionPropertiesBlock *vtkWindowImage::ensureRegionPropertiesBlock()
{
    if (!m_regionPropertiesBlock) {
        RegionPropertiesBlock::Backend backend{ this->remoteBackendUrl, this->remoteBackendToken,
                                                 this->remoteSessionId, this->remoteDatasetId };
        m_regionPropertiesBlock = new RegionPropertiesBlock(backend, this);
        m_regionPropertiesBlock->hide();   // mounted by showRegionPropertiesBlock()
        QObject::connect(m_regionPropertiesBlock, &RegionPropertiesBlock::closeRequested, this,
                         [this]() { this->closeRegionProperties(); });
        QObject::connect(m_regionPropertiesBlock, &RegionPropertiesBlock::regionEdited, this,
                         [this](const Region &edited) {
                             if (!this->m_regions.find(edited.id))
                                 return;   // deleted while the block was open
                             // Typed numbers win over a drag still running: it
                             // ends here, or its next move would undo them.
                             if (m_regionDrag.active) {
                                 m_regionDrag.active = false;
                                 this->m_regions.endGesture();
                             }
                             this->m_regions.replace(edited);   // one undo step
                             this->m_regions.select(edited.id);
                             this->onRegionListChanged();
                         });
        QObject::connect(m_regionPropertiesBlock, &RegionPropertiesBlock::stylesEdited, this,
                         [this](const std::vector<int> &ids, const visivo::regions::StyleChange &change) {
                             if (this->m_regions.setStyle(ids, change) > 0)   // one undo step
                                 this->onRegionListChanged();
                         });
    }
    return m_regionPropertiesBlock;
}

void vtkWindowImage::openRegionProperties(int id)
{
    if (id < 0)
        id = this->m_regions.selectedId();
    const Region *r = this->m_regions.find(id);
    if (!r)
        return;
    RegionPropertiesBlock *block = this->ensureRegionPropertiesBlock();
    this->m_regions.select(id);
    block->showRegion(*r);
    this->showRegionPropertiesBlock();
    this->onRegionListChanged();
}

void vtkWindowImage::openRegionStyles(const std::vector<int> &ids)
{
    std::vector<Region> regions;
    for (int id : ids)
        if (const Region *r = this->m_regions.find(id))
            regions.push_back(*r);
    if (regions.empty())
        return;
    if (regions.size() == 1) {
        this->openRegionProperties(regions.front().id);
        return;
    }
    RegionPropertiesBlock *block = this->ensureRegionPropertiesBlock();
    block->setRegions(regions);
    this->showRegionPropertiesBlock();
}

void vtkWindowImage::setHiMassToolOn(bool on)
{
    static const QString kTool = u"HI Mass"_s;
    if (!on) {
        if (m_hiMassBlock)
            this->unmountToolBlock(kTool, m_hiMassBlock);
        return;
    }
    if (!m_hiMassBlock) {
        m_hiMassBlock = new HiMassBlock(this);
        m_hiMassBlock->hide();   // mounted below
    }
    this->refreshHiMassGate();
    this->mountToolBlock(kTool, m_hiMassBlock);
}

void vtkWindowImage::refreshHiMassGate()
{
    if (!m_actHiDistance)
        return;
    // The unit of the map shown, as Analyse reads it (a display scale such as mJy included).
    const QString unit = this->shownBunit();
    const visivo::flux::FluxUnit parsed = visivo::flux::parseFluxUnit(unit);
    const bool applies = visivo::flux::hiMassApplies(parsed, 0.0);
    // A per-beam flux has no scale without the beam (#863).
    const CommandGate::Gate gate =
            CommandGate::hiMass(applies, unit, parsed.perBeam && !this->hasBeamInfo());
    CommandGate::applyGate(m_actHiDistance, gate, /*keepOn=*/true);
    if (m_hiMassBlock)
        m_hiMassBlock->setMapState(gate.enabled, gate.reason);
}

void vtkWindowImage::showRegionPropertiesBlock()
{
    if (!m_regionPropertiesBlock)
        return;
    this->mountToolBlock(u"Region Properties"_s, m_regionPropertiesBlock);
    m_regionPropertiesBlock->activateWindow();   // a tool window; harmless in the Inspector
}

void vtkWindowImage::closeRegionProperties()
{
    if (!m_regionPropertiesBlock)
        return;
    this->unmountToolBlock(u"Region Properties"_s, m_regionPropertiesBlock);
    // Deleted, not kept hidden: a block that stayed would go on asking the
    // backend to convert every region that moves on screen.
    m_regionPropertiesBlock->deleteLater();
    m_regionPropertiesBlock = nullptr;
}

void vtkWindowImage::deleteSelectedRegion()
{
    if (m_regionDrag.active)
        return;
    // The image side never deletes what it does not show (#388): a hidden
    // region goes from its Session Data row.
    const Region *r = this->m_regions.selectedVisible();
    if (!r) {
        // No region selected: the key takes the ruler or angle measurement.
        if (this->measurementDeletable())
            this->clearMeasurement();   // says what it cleared, or why it could not choose
        return;
    }
    const QString name = r->name;
    this->m_regions.remove(r->id);
    this->onRegionListChanged();
    this->statusBar()->showMessage(u"%1 deleted (Undo brings it back)."_s.arg(name), 5000);
}

void vtkWindowImage::undoRegionEdit()
{
    if (!m_regionDrag.active && this->m_regions.undo())
        this->onRegionListChanged();
}

void vtkWindowImage::redoRegionEdit()
{
    if (!m_regionDrag.active && this->m_regions.redo())
        this->onRegionListChanged();
}
