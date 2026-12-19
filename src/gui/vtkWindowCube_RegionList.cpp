// The cube viewer's region list (issue #341) — partial class of vtkWindowCube.
//
// What the user keeps: every region drawn, imported, restored from Session
// Data or typed in, until they delete it. Drawing still runs through the draft
// members of _Region.cpp (regionMode, regionAnchorVoxel, …); a finished draft
// joins m_regions and the draft is cleared. Everything here draws, selects,
// edits and analyses the list, on the 2-D slice and on the moment window, with
// the image viewer's model, dialog and rules (RegionModel.h,
// RegionPropertiesBlock, RegionListOverlay).
//
// Coordinates. The list is in the cube's full-resolution 0-based pixels. The
// 2-D slice and the moment window are served at full resolution (origin 0,
// spacing 1), so a region is drawn there at its own numbers; the displayed
// grid is still read from each image (regionDisplayGrid) so a reduced image
// would be measured right. The 3-D view's preview is reached through the
// display sampling (cubeToDisplay / displayToCube, CubeLodGeometry::Sampling).

#include "vtkWindowCube.h"
#include "CommandGate.h"
#include "HiMassBlock.h"
#include "ImageFitController.h"
#include "ResultPlotRow.h"
#include "ResultPlotRowModel.h"
#include "ToolResultDialog.h"
#include "ToolRowText.h"
#include <QFutureWatcher>
#include <QtConcurrent>
#include "ui_vtkWindowCube.h"

#include "Pane2DView.h"
#include <vtkLookupTable.h>
#include "PathProfileTool.h"
#include "ProductOrigin.h"
#include "ProfileWidget.h"
#include "RegionReadout.h"
#include "RegionCubeSampling.h"
#include <QVTKOpenGLNativeWidget.h>
#include "RegionFlux.h"
#include "app/DatasetBeam.h"
#include "RegionFluxUi.h"
#include "RegionFullRes.h"
#include "RegionListExport.h"
#include "RegionMeasure.h"
#include "RegionPropertiesBlock.h"
#include "RegionStyleDefaults.h"
#include "RegionTreeRows.h"
#include "RegionSessionController.h"
#include "WorkspaceChrome.h"

#include <QVTKOpenGLNativeWidget.h>
#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCommand.h>
#include <vtkCoordinate.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkTrivialProducer.h>

#include <QAction>
#include <QCursor>
#include <QDockWidget>   // WorkspaceChrome.h holds a QPointer to one
#include <QGuiApplication>
#include <QJsonObject>
#include <QKeySequence>
#include <QMenu>
#include <QPointer>
#include <QStatusBar>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

using namespace Qt::StringLiterals;
using visivo::regions::Hit;
using visivo::regions::Region;
using visivo::regions::Vec2;

namespace {

/// How far the rotation knob stands off a box or an ellipse, and how close a
/// press has to land on a handle or an outline, in screen pixels (as in the
/// image viewer).
constexpr double kKnobPx = RegionListOverlay::kKnobPx;
constexpr double kPickPx = 7.0;

struct ListRegionStatistics
{
    int totalCount{ 0 };
    int validCount{ 0 };
    int blankedCount{ 0 };
    double minValue{ 0. };
    double maxValue{ 0. };
    double sum{ 0. };
    int zeroCount{ 0 };   ///< valid pixels exactly 0 (a clipped moment map, issue #401)
    double mean{ 0. };
    double median{ 0. };
    double stddev{ 0. };
    double rmsUnweighted{ 0. };   ///< sqrt(<x^2>), as the image window's RMS row
    double madSigma{ 0. };        ///< 1.4826 x MAD, the robust sigma
    bool hasPeak{ false };
    double peakX{ 0. }, peakY{ 0. };   ///< the brightest pixel, 0-based source pixels
    bool valid{ false };
};

/// The statistics of the displayed pixels of @p image whose centres are in
/// @p region (the backend's _region_mask rules, RegionModel::contains).
ListRegionStatistics statisticsOnImage(vtkImageData *image, const visivo::DisplayGrid &grid,
                                       const Region &region)
{
    ListRegionStatistics stats;
    if (!image)
        return stats;
    int extent[6];
    image->GetExtent(extent);
    const auto b = visivo::displayedVoxelBounds(region, grid);
    std::vector<double> values;
    double sum = 0.0, sumSq = 0.0;
    stats.minValue = std::numeric_limits<double>::infinity();
    stats.maxValue = -std::numeric_limits<double>::infinity();
    for (int y = std::max(extent[2], b[2]); y <= std::min(extent[3], b[3]); ++y) {
        for (int x = std::max(extent[0], b[0]); x <= std::min(extent[1], b[1]); ++x) {
            if (!visivo::displayedVoxelIn(region, grid, x, y))
                continue;
            ++stats.totalCount;
            const double v = image->GetScalarComponentAsDouble(x, y, extent[4], 0);
            if (!std::isfinite(v)) {
                ++stats.blankedCount;
                continue;
            }
            ++stats.validCount;
            if (v == 0.0)
                ++stats.zeroCount;
            if (!stats.hasPeak || v > stats.maxValue) {
                stats.hasPeak = true;
                stats.peakX = grid.sourceX(x);
                stats.peakY = grid.sourceY(y);
            }
            stats.minValue = std::min(stats.minValue, v);
            stats.maxValue = std::max(stats.maxValue, v);
            sum += v;
            sumSq += v * v;
            values.push_back(v);
        }
    }
    if (stats.validCount <= 0)
        return stats;
    stats.sum = sum;
    stats.mean = sum / stats.validCount;
    stats.stddev = std::sqrt(std::max(0.0, sumSq / stats.validCount - stats.mean * stats.mean));
    stats.rmsUnweighted = visivo::measure::rmsFromSumSq(sumSq, stats.validCount);
    // Selection, not a sort: the statistics are read again on the GUI thread whenever the
    // channel changes, and only the middle of the values is needed.
    stats.median = visivo::flux::medianInPlace(values);
    // The robust sigma, as the image window computes it: a bright source skews the standard
    // deviation, not the median absolute deviation.
    for (double &v : values)
        v = std::abs(v - stats.median);
    stats.madSigma = 1.4826 * visivo::flux::medianInPlace(values);
    stats.valid = true;
    return stats;
}

/// The noise of a whole map: the MAD σ of its finite pixels, and whether the
/// map looks clipped (a moment-0 map with a threshold mask, issue #401).
struct PlaneNoise
{
    double sigma{ std::numeric_limits<double>::quiet_NaN() };
    bool clipped{ false };
};

/// The noise of the plane @p image shows: the error of a region flux when no
/// background region is marked (issue #401).
PlaneNoise planeNoise(vtkImageData *image)
{
    PlaneNoise out;
    if (!image)
        return out;
    int extent[6];
    image->GetExtent(extent);
    std::vector<double> values;
    values.reserve(std::size_t(extent[1] - extent[0] + 1) * std::size_t(extent[3] - extent[2] + 1));
    long zeros = 0, blanks = 0;
    for (int y = extent[2]; y <= extent[3]; ++y)
        for (int x = extent[0]; x <= extent[1]; ++x) {
            const double v = image->GetScalarComponentAsDouble(x, y, extent[4], 0);
            if (!std::isfinite(v))
                ++blanks;
            else if (v == 0.0)
                ++zeros;
            values.push_back(v);
        }
    out.clipped = visivo::flux::looksClipped(long(values.size()) - blanks, zeros, blanks);
    out.sigma = visivo::flux::madSigma(values);
    return out;
}

}   // namespace

// ── Geometry of the panes ────────────────────────────────────────────────────

int vtkWindowCube::regionPaneSlot(vtkRenderWindow *win) const
{
    if (!win)
        return -1;
    for (int i = 0; i < 4; ++i) {
        Pane2DView *pv = m_paneViews[i];
        if (pv && pv->renderer() && pv->renderer()->GetRenderWindow() == win)
            return i;
    }
    return -1;
}

std::optional<visivo::regions::MapPlacement>
vtkWindowCube::regionPlacement(vtkRenderWindow *win) const
{
    if (!win)
        return std::nullopt;
    vtkImageData *image = nullptr;
    std::optional<std::array<int, 2>> crop;
    bool skyMap = false;
    if (win == this->sliceWin.GetPointer()) {
        image = vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0));
    } else if (win == this->momentWin.GetPointer()) {
        image = vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
    } else {
        const int slot = this->regionPaneSlot(win);
        if (slot < 0 || m_slots[slot].view.kind != ViewId::Product)
            return std::nullopt;
        const auto it = m_products2d.constFind(m_slots[slot].view.productId);
        if (it == m_products2d.constEnd() || !m_paneViews[slot])
            return std::nullopt;
        // The pane's own image: the one it draws, whatever the cache holds now.
        image = m_paneViews[slot]->imageData();
        if (it->hasRegionOrigin)
            crop = std::array<int, 2>{ it->regionOrigin.x(), it->regionOrigin.y() };
        // The channels pane holds the slice's own image, on the plane's frame even when a wide
        // channel is strided (issue #381).
        skyMap = m_slots[slot].view.productId != channelMirrorId();
    }
    if (!image)
        return std::nullopt;
    double origin[3], spacing[3];
    int extent[6];
    image->GetOrigin(origin);
    image->GetSpacing(spacing);
    image->GetExtent(extent);
    // extent[2], not extent[1]: the Y index has bitten before.
    const std::array<int, 2> extent0{ extent[0], extent[2] };
    if (!skyMap)
        return visivo::regions::worldIsCube({ origin[0], origin[1] }, { spacing[0], spacing[1] },
                                            extent0);
    return visivo::regions::skyMapPlacement(
            { extent[1] - extent[0] + 1, extent[3] - extent[2] + 1 }, { origin[0], origin[1] },
            { spacing[0], spacing[1] }, extent0,
            { this->remoteDatasetWidth, this->remoteDatasetHeight }, crop);
}

bool vtkWindowCube::isRegionMapPane(int slot) const
{
    if (slot < 0 || slot > 3 || !m_paneViews[slot] || m_slots[slot].view.kind != ViewId::Product
        || !m_slots[slot].frame || !m_slots[slot].frame->isVisible()
        || m_paneProductId[slot] != m_slots[slot].view.productId)
        return false;
    auto *ren = m_paneViews[slot]->renderer();
    return ren && this->regionPlacement(ren->GetRenderWindow()).has_value();
}

bool vtkWindowCube::anyRegionMapPaneVisible() const
{
    for (int i = 0; i < 4; ++i)
        if (this->isRegionMapPane(i))
            return true;
    return false;
}

bool vtkWindowCube::anyRegionToolArmed() const
{
    const auto armed = [](const QAction *a) { return a && a->isChecked(); };
    return armed(actionBoxRegion.data()) || armed(actionCircleRegion.data())
            || armed(actionPolygonRegion.data()) || armed(actionAnnulusRegion.data())
            || armed(actionPolylineRegion.data());
}

QWidget *vtkWindowCube::regionViewWidget(vtkRenderWindow *win) const
{
    if (!win)
        return nullptr;
    if (win == this->sliceWin.GetPointer())
        return ui->vtkImage;
    if (win == this->momentWin.GetPointer())
        return m_vtkMoment.data();
    const int slot = this->regionPaneSlot(win);
    return slot >= 0 ? static_cast<QWidget *>(m_paneViews[slot]->widget()) : nullptr;
}

vtkImageData *vtkWindowCube::regionPaneImage(vtkRenderWindow *win) const
{
    if (!this->regionPlacement(win))
        return nullptr;
    if (win == this->sliceWin.GetPointer())
        return vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0));
    if (win == this->momentWin.GetPointer())
        return vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
    const int slot = this->regionPaneSlot(win);
    return slot >= 0 ? m_paneViews[slot]->imageData() : nullptr;
}

visivo::DisplayGrid vtkWindowCube::regionDisplayGrid(vtkRenderWindow *win) const
{
    const auto placement = this->regionPlacement(win);
    return placement ? placement->displayGrid() : visivo::DisplayGrid{};
}

bool vtkWindowCube::regionDisplayToWorld(vtkRenderWindow *win, int displayX, int displayY,
                                         Vec2 *world) const
{
    auto *renderer = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!renderer)
        return false;
    vtkNew<vtkCoordinate> c;
    c->SetCoordinateSystemToDisplay();
    c->SetValue(displayX, displayY);
    const double *w = c->GetComputedWorldValue(renderer);
    if (!w)
        return false;
    *world = { w[0], w[1] };
    return true;
}

bool vtkWindowCube::regionDisplayToList(vtkRenderWindow *win, int displayX, int displayY,
                                        Vec2 *list) const
{
    const auto placement = this->regionPlacement(win);
    Vec2 w{};
    if (!placement || !this->regionDisplayToWorld(win, displayX, displayY, &w))
        return false;
    *list = placement->toCube(w[0], w[1]);
    return true;
}

double vtkWindowCube::regionWorldPerDisplayPixel(vtkRenderWindow *win) const
{
    Vec2 a{}, b{};
    if (!this->regionDisplayToWorld(win, 0, 0, &a) || !this->regionDisplayToWorld(win, 100, 0, &b))
        return 1.0;
    const double d = std::hypot(b[0] - a[0], b[1] - a[1]) / 100.0;
    return d > 0.0 && std::isfinite(d) ? d : 1.0;
}

double vtkWindowCube::regionListPerDisplayPixel(vtkRenderWindow *win) const
{
    const auto placement = this->regionPlacement(win);
    const double perWorld = placement ? placement->cubePerWorld() : 1.0;
    const double d = this->regionWorldPerDisplayPixel(win) * perWorld;
    return d > 0.0 && std::isfinite(d) ? d : 1.0;
}

vtkRenderWindow *vtkWindowCube::regionDraftWin() const
{
    // A Product pane the draft was started on, while it still shows a sky map;
    // the slice, where the drawing tools have always drawn, when the draft is
    // its own. A draft never moves to another view: its voxels are counted on
    // the grid it started on, so a pane that left the screen or changed map
    // gives null and the draft is dropped (regionDraftOrphaned).
    if (m_regionDraftWin && m_regionDraftWin != this->sliceWin.GetPointer()) {
        const int slot = this->regionPaneSlot(m_regionDraftWin);
        if (m_regionDraftWin == this->momentWin.GetPointer() || this->isRegionMapPane(slot))
            return m_regionDraftWin;
        return nullptr;
    }
    return this->active2dWin();
}

bool vtkWindowCube::regionDraftOrphaned() const
{
    return m_regionDraftWin && this->regionDraftWin() == nullptr;
}

vtkRenderWindow *vtkWindowCube::regionAnalysisWin() const
{
    const auto paneWin = [this](int slot) -> vtkRenderWindow * {
        if (slot < 0 || slot > 3)
            return nullptr;
        if (m_slots[slot].view.kind == ViewId::Slice2D && m_slots[slot].frame
            && m_slots[slot].frame->isVisible())
            return this->sliceWin.GetPointer();
        if (this->isRegionMapPane(slot))
            return m_paneViews[slot]->renderer()->GetRenderWindow();
        return nullptr;
    };
    // The pane the user is working in decides.
    if (vtkRenderWindow *w = paneWin(m_activePane))
        return w;
    // Then the view the region was last drawn or handled in, while on screen.
    if (m_regionFocusWin) {
        if (m_regionFocusWin == this->sliceWin.GetPointer() && this->slice2dVisible())
            return m_regionFocusWin;
        if (vtkRenderWindow *w = paneWin(this->regionPaneSlot(m_regionFocusWin)))
            return w;
    }
    if (this->slice2dVisible())
        return this->sliceWin.GetPointer();
    for (int i = 0; i < 4; ++i)
        if (vtkRenderWindow *w = paneWin(i))
            return w;
    return nullptr;
}

// ── Draft → list ─────────────────────────────────────────────────────────────

std::optional<Region> vtkWindowCube::draftRegion() const
{
    if (this->regionMode == RegionMode::None || !this->regionValid)
        return std::nullopt;
    QString shape;
    switch (this->regionMode) {
    case RegionMode::Box:     shape = u"box"_s; break;
    case RegionMode::Circle:  shape = u"circle"_s; break;
    case RegionMode::Polygon: shape = u"polygon"_s; break;
    case RegionMode::Polyline: shape = u"polyline"_s; break;
    case RegionMode::Annulus: shape = u"annulus"_s; break;
    case RegionMode::None:    return std::nullopt;
    }
    // Drawn in the voxels of the pane shown: those are what the anchor, the
    // current point and the vertices count.
    return visivo::regionFromDisplayed(shape, this->regionDisplayGrid(this->regionDraftWin()),
                                       this->regionAnchorVoxel, this->regionCurrentVoxel,
                                       this->regionPolygonVertices, this->regionAnnulusInnerRadius);
}

int vtkWindowCube::commitDraftRegion()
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
    return id;
}

// ── Setup ────────────────────────────────────────────────────────────────────

void vtkWindowCube::setupRegionList()
{
    for (auto *win : { this->sliceWin.GetPointer(), this->momentWin.GetPointer() }) {
        auto *renderer = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
        if (!renderer)
            continue;
        (win == this->sliceWin.GetPointer() ? this->m_sliceRegionOverlay
                                            : this->m_momentRegionOverlay)
                .attach(renderer);
        // The rotation knob stands a fixed distance off the edge ON SCREEN: a
        // zoom has to move it, and the hit test reads the distance it was drawn at.
        if (auto *camera = renderer->GetActiveCamera())
            camera->AddObserver(vtkCommand::ModifiedEvent, this, &vtkWindowCube::onRegionCameraChanged);
    }
    // The cutting plane of the 3-D view (#343): drawn, not edited there. The
    // lines are pulled towards the camera so the textured plane they lie on
    // never hides them; no fill, which would tint the slice under it.
    if (auto *cubeWin = ui->vtkCube ? ui->vtkCube->renderWindow() : nullptr) {
        auto *renderers = cubeWin->GetRenderers();
        renderers->InitTraversal();
        while (vtkRenderer *r = renderers->GetNextItem()) {
            if (r->HasViewProp(this->remoteCuttingPlaneActor)) {
                RegionListOverlay::Style style;
                style.fill = false;
                style.lineOffsetUnits = 4.0;
                this->m_planeRegionOverlay.attach(r, style);
                break;
            }
        }
    }
    // Pressing on a region selects it, dragging moves or reshapes it: such a
    // press must neither pan the slice, nor pin the probe, nor start a new
    // region under it. The callback runs ahead of the interactor style and the
    // tools' observers (higher priority) and aborts the events it uses.
    this->m_regionEditCommand = vtkSmartPointer<vtkCallbackCommand>::New();
    this->m_regionEditCommand->SetClientData(this);
    this->m_regionEditCommand->SetCallback(&vtkWindowCube::regionEditCallback);
    for (auto *win : { this->sliceWin.GetPointer(), this->momentWin.GetPointer() }) {
        if (!win || !win->GetInteractor())
            continue;
        for (unsigned long event : { vtkCommand::LeftButtonPressEvent, vtkCommand::MouseMoveEvent,
                                     vtkCommand::LeftButtonReleaseEvent,
                                     vtkCommand::LeftButtonDoubleClickEvent,
                                     vtkCommand::RightButtonPressEvent })
            win->GetInteractor()->AddObserver(event, this->m_regionEditCommand, 10.0f);
    }
    this->refreshRegionListOverlay();
}

void vtkWindowCube::setupRegionListActions()
{
    const auto make = [this](const QString &text, const QString &tip) {
        auto *a = new QAction(text, this);
        a->setToolTip(tip);
        a->setStatusTip(tip);
        a->setEnabled(false);
        return a;
    };
    m_actRegionProperties = make(u"Region Properties…"_s,
            u"Set the selected region by numbers: centre, sizes, angle or vertices, in image "
            u"pixels or a sky frame (double-clicking a region does the same)."_s);
    m_actAnalyseRegion = make(u"Analyse Region"_s,
            u"Statistics of the selected region on the slice shown (a tab of the Results row), "
            u"and its mean spectrum over the cube (the Spectra row)."_s);
    m_actDeleteRegion = make(u"Delete Region"_s,
            u"Remove the selected region, or the PV path when no region is selected "
            u"(Delete or Backspace on the slice)."_s);
    m_actUndoRegion = make(u"Undo Region Edit"_s,
            u"Undo the last change to this window's regions: draw, move, reshape, delete "
            u"(Cmd+Z on the slice)."_s);
    m_actRedoRegion = make(u"Redo Region Edit"_s,
            u"Redo the region change just undone (Shift+Cmd+Z on the slice)."_s);
    // Delete acts while a 2-D view has the focus, so it never takes the key
    // away from a text field or a table elsewhere in the window. Undo and Redo
    // have no shortcut of their own: Cmd+Z already undoes the copilot's display
    // changes window-wide, and two actions on one key would both stay silent.
    // eventFilter() gives the key to the region list while a 2-D view has the
    // focus and the list has something to undo.
    m_actDeleteRegion->setShortcuts({ QKeySequence::Delete, QKeySequence(Qt::Key_Backspace) });
    m_actDeleteRegion->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    for (QWidget *w : { static_cast<QWidget *>(ui->vtkImage), static_cast<QWidget *>(m_vtkMoment.data()) })
        if (w)
            w->addAction(m_actDeleteRegion);
    QObject::connect(m_actRegionProperties, &QAction::triggered, this,
                     [this]() { this->openRegionProperties(); });
    QObject::connect(m_actAnalyseRegion, &QAction::triggered, this, [this]() {
        // On the focused 2-D view when it shows the sky, a moment map included
        // (#355): measured where it is, never turned into the slice first.
        vtkRenderWindow *win = this->regionAnalysisWin();
        if (!win) {
            this->statusBar()->showMessage(
                    u"Show the 2D Slice or a moment map in a pane to measure the region."_s, 5000);
            return;
        }
        this->analyzeRegion(-1, win);
    });
    QObject::connect(m_actDeleteRegion, &QAction::triggered, this,
                     &vtkWindowCube::deleteSelectedRegion);
    QObject::connect(m_actUndoRegion, &QAction::triggered, this, &vtkWindowCube::undoRegionEdit);
    QObject::connect(m_actRedoRegion, &QAction::triggered, this, &vtkWindowCube::redoRegionEdit);
    // The distance of the HI mass (issues #401, #863): a panel tool, its distance in
    // Inspector > Parameters, offered while a moment map of the cube is an HI flux
    // (applyMomentToolGate).
    m_actHiDistance = new QAction(u"HI Mass"_s, this);
    m_actHiDistance->setToolTip(
            u"The distance (Mpc, or a redshift) at which Analyse gives the HI mass of a region "
            u"on a moment-0 map, M_HI = 2.356e5 D^2 S, assuming the HI 21-cm line. Set in Inspector > "
            u"Parameters."_s);
    m_actHiDistance->setStatusTip(m_actHiDistance->toolTip());
    m_actHiDistance->setCheckable(true);
    ToolRowText::markPanelTool(m_actHiDistance);
    QObject::connect(m_actHiDistance, &QAction::toggled, this,
                     [this](bool on) { this->setHiMassToolOn(on); });

    // The live region spectrum (#521): two settings, always available (they
    // act on no region in particular, like the HI distance).
    m_liveRegionSpectra = QSettings().value(u"regions/liveSpectrum"_s, true).toBool();
    m_actLiveRegionSpectra = new QAction(u"Live Region Spectrum"_s, this);
    m_actLiveRegionSpectra->setCheckable(true);
    m_actLiveRegionSpectra->setChecked(m_liveRegionSpectra);
    this->refreshLiveRegionSpectraTip();
    QObject::connect(m_actLiveRegionSpectra, &QAction::toggled, this,
                     [this](bool on) { this->setLiveRegionSpectra(on); });
    m_actOverlayRegionSpectra = new QAction(u"Overlay All Region Spectra"_s, this);
    m_actOverlayRegionSpectra->setCheckable(true);
    m_actOverlayRegionSpectra->setChecked(m_liveRegionOverlayAll);
    m_actOverlayRegionSpectra->setToolTip(
            u"Lay the spectra of all the other regions over the live one, each in its region's "
            u"colour and under its name."_s);
    m_actOverlayRegionSpectra->setStatusTip(m_actOverlayRegionSpectra->toolTip());
    QObject::connect(m_actOverlayRegionSpectra, &QAction::toggled, this,
                     [this](bool on) { this->setLiveRegionOverlayAll(on); });
    m_actKeepAllRegionSpectra = new QAction(u"Keep Spectra of All Regions"_s, this);
    m_actKeepAllRegionSpectra->setToolTip(
            u"One full-resolution spectrum product in Session Data for every region (each with "
            u"its statistics and the region in its Provenance), run in the background with a "
            u"progress dialog that can be cancelled."_s);
    m_actKeepAllRegionSpectra->setStatusTip(m_actKeepAllRegionSpectra->toolTip());
    QObject::connect(m_actKeepAllRegionSpectra, &QAction::triggered, this,
                     [this]() { this->keepAllRegionSpectra(); });

    // Link Views with an image (issue #522): regions go across to it.
    this->setupLinkImageActions();
}

// ── Drawing the list ─────────────────────────────────────────────────────────

QString vtkWindowCube::regionStatsProductId(int id) const
{
    return this->scopedProductId(u"region-%1"_s.arg(id));
}

bool vtkWindowCube::regionHasStatistics(int id) const
{
    return !ProductRegistry::instance().product(this->regionStatsProductId(id)).productId.isEmpty();
}

void vtkWindowCube::clearRegionStatistics(int id)
{
    const QString productId = this->regionStatsProductId(id);
    if (!this->regionHasStatistics(id))
        return;
    // The row, its tab and what the tab holds: the region stays.
    this->removeSessionProducts({ productId });
    this->statusBar()->showMessage(
            u"Statistics cleared. The region stays; Analyse measures it again."_s, 5000);
}

void vtkWindowCube::refreshRegionStatsTabs()
{
    if (!m_resultRow)
        return;
    for (const Region &r : this->m_regions.regions()) {
        const QString productId = this->regionStatsProductId(r.id);
        QWidget *tab = this->recordedResultTab(productId);
        if (!tab)
            continue;
        const AnalysisProduct p = ProductRegistry::instance().product(productId);
        // A measurement of an earlier shape is marked, a renamed region retitles its tab; a
        // measurement of an earlier channel says so when it is waiting for one.
        m_resultRow->setPlotTitle(tab, u"%1 stats"_s.arg(r.name));
        const bool stale = !p.productId.isEmpty()
                && visivo::regions::geometryChangedSince(r, visivo::originListRegion(p.origin));
        if (auto *dialog = qobject_cast<ToolResultDialog *>(tab))
            dialog->setStaleNote(stale ? visivo::resultrow::staleRegionNote(true)
                                       : m_regionStatsChannelNote.value(productId));
    }
}

bool vtkWindowCube::channelSurfaceAvailable(QString *why) const
{
    const auto no = [why](const QString &reason) {
        if (why)
            *why = reason;
        return false;
    };
    if (!m_sliceBackdropProductId.isEmpty())
        return no(u"a map is shown under the slice"_s);
    if (!this->slice2dVisible())
        return no(u"the slice is not on screen"_s);
    auto *image = vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0));
    if (!image || image->GetNumberOfPoints() == 0)
        return no(u"no slice is drawn yet"_s);
    return true;
}

void vtkWindowCube::refreshChannelRegionStats(const QWidget *onlyTab)
{
    // The tabs open now whose numbers are of a channel: the slice may be on another one. Only
    // the tab on show is measured again (the others are marked and refresh when they are
    // shown); a surface that cannot be measured says so rather than keep old numbers quietly.
    if (!m_resultRow || m_refreshingChannelStats || m_displayedSliceIndex < 0)
        return;
    struct Pending { int id; QString productId; bool shown; };
    QList<Pending> work;
    for (const Region &r : this->m_regions.regions()) {
        if (!visivo::regions::hasArea(r.shape))
            continue;
        const QString productId = this->regionStatsProductId(r.id);
        const AnalysisProduct p = ProductRegistry::instance().product(productId);
        QWidget *tab = p.productId.isEmpty() ? nullptr : this->recordedResultTab(productId);
        if (!tab || visivo::originSurface(p.origin) != QLatin1String("slice"))
            continue;
        if (onlyTab && tab != onlyTab)
            continue;
        work.append({ r.id, productId, m_resultRow->currentPlot() == tab || m_resultRow->isFloating(tab) });
    }
    QSet<QString> changed;
    m_refreshingChannelStats = true;
    for (const Pending &w : std::as_const(work)) {
        const AnalysisProduct p = ProductRegistry::instance().product(w.productId);
        const int measured = visivo::originChannel(p.origin) + 1;
        const int now = m_displayedSliceIndex + 1;
        if (measured == now) {
            if (m_regionStatsChannelNote.remove(w.productId))
                changed.insert(w.productId);
            continue;
        }
        QString why;
        QString note;
        if (!this->channelSurfaceAvailable(&why)) {
            note = visivo::resultrow::staleChannelNote(
                    visivo::resultrow::ChannelStale::SurfaceUnavailable, measured, now, why);
        } else if (!w.shown && !onlyTab) {
            note = visivo::resultrow::staleChannelNote(
                    visivo::resultrow::ChannelStale::RefreshesWhenShown, measured, now, {});
        } else {
            this->analyzeRegion(w.id, nullptr, nullptr, /*show=*/true, /*statsOnly=*/true);
            changed.insert(w.productId);
            continue;
        }
        if (m_regionStatsChannelNote.value(w.productId) != note) {
            m_regionStatsChannelNote.insert(w.productId, note);
            changed.insert(w.productId);
        }
    }
    m_refreshingChannelStats = false;
    if (!changed.isEmpty())
        this->refreshRegionStatsTabs();
}

void vtkWindowCube::releaseStatsOfRemovedRegions()
{
    QSet<int> now;
    for (const Region &r : this->m_regions.regions())
        now.insert(r.id);
    const QSet<int> before = std::exchange(m_regionIdsSeen, now);
    // A spectrum still on its way for a deleted region has nobody to go to.
    for (const int id : before)
        if (!now.contains(id))
            m_regionSpectrumGeneration.remove(id);
    // Undo brings the region back, not the measurement.
    bool dropped = false;
    for (const QString &productId :
         visivo::regions::rowsOfRemovedRegions(m_regionStatsProducts, before, now)) {
        if (ProductRegistry::instance().product(productId).productId.isEmpty()) {
            m_regionStatsProducts.remove(productId);   // the user removed the row first
            continue;
        }
        this->dropSessionProduct(productId);   // forgets it in m_regionStatsProducts too
        dropped = true;
    }
    // As removeSessionProducts ends: the panes drop their chrome for the row, and
    // the saved layout forgets it (quietly: the region's own message is on screen).
    if (dropped) {
        this->refreshPaneChrome();
        this->saveLayoutSettings();
    }
}

void vtkWindowCube::onRegionListChanged()
{
    this->releaseStatsOfRemovedRegions();
    this->refreshRegionStatsTabs();
    // Shown before the change: the last region deleted still needs the 3-D
    // view drawn again, to take it off.
    const bool planeWasShown = this->m_planeRegionOverlay.visible();
    this->refreshRegionListOverlay();
    this->applyMomentToolGate();   // Properties / Analyse / Delete / Undo / Export
    this->refreshLiveRegionSpectraTip();   // "draw a region" while there is none
    // The component fit says which region it would fit inside.
    if (m_imageFit)
        m_imageFit->refreshSource();

    // The properties block follows the selection, and goes when its region does
    // (the multi-selection form is about its own regions, not the selection).
    if (m_regionPropertiesBlock && !m_regionPropertiesBlock->follow(this->m_regions))
        this->closeRegionProperties();
    for (auto *win : { this->sliceWin.GetPointer(), this->momentWin.GetPointer() })
        if (win && win->GetInteractor() && win->GetInteractor()->GetInitialized())
            win->Render();
    this->renderRegionPanes();
    this->refreshPathProfile();
    // The Remote 3-D view's session draws them on its own plane (#356): sent
    // once per change too, and only when the drawing changed.
    this->pushRegionsToRemote();
    // The 3-D view too when the plane shows them: once per change, not per
    // mouse move of a drag (a volume render is not free).
    if ((planeWasShown || this->m_planeRegionOverlay.visible()) && ui->vtkCube
        && ui->vtkCube->renderWindow()
        && ui->vtkCube->isVisible())
        ui->vtkCube->renderWindow()->Render();
    this->refreshRegionSession();
    // The live spectrum follows the selection (and a typed or undone change);
    // a drag still running only previews, throttled.
    this->updateLiveRegionSpectrum(/*dragging=*/m_regionDrag.active);
}

void vtkWindowCube::refreshRegionSession()
{
    if (!m_regionSession && m_workspaceChrome && m_workspaceChrome->sessionTree()) {
        RegionSessionController::Hooks hooks;
        hooks.editable = [this]() { return !this->regionDragRunning(); };
        hooks.changed = [this]() { this->onRegionListChanged(); };
        hooks.properties = [this](int id) { this->openRegionProperties(id); };
        hooks.style = [this](const std::vector<int> &ids) { this->openRegionStyles(ids); };
        hooks.analyse = [this](int) {
            // Through the action, as the region's own menu does: its gate and
            // its "show the slice first" step. The region is selected already.
            if (m_actAnalyseRegion && m_actAnalyseRegion->isEnabled())
                m_actAnalyseRegion->trigger();
            else
                this->statusBar()->showMessage(
                        u"Show the 2D Slice or a moment map in a pane to measure the region."_s, 5000);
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

void vtkWindowCube::refreshRegionListOverlay()
{
    // The list is in full-resolution pixels, which is the world frame of both
    // 2-D renderers (origin 0, spacing 1): no transform. The knob distance the
    // hit test will use is the one drawn now, per pane (each has its own zoom).
    this->m_regionKnobOffset[0] = kKnobPx * this->regionWorldPerDisplayPixel(this->sliceWin);
    this->m_regionKnobOffset[1] = kKnobPx * this->regionWorldPerDisplayPixel(this->momentWin);
    this->m_sliceRegionOverlay.update(this->m_regions, this->m_regionKnobOffset[0]);
    this->m_momentRegionOverlay.update(this->m_regions, this->m_regionKnobOffset[1]);
    this->refreshPaneRegionOverlays();
    this->refreshPlaneRegionOverlay();
}

void vtkWindowCube::refreshPaneRegionOverlays()
{
    for (int i = 0; i < 4; ++i) {
        Pane2DView *pv = m_paneViews[i];
        if (!pv || !pv->renderer())
            continue;
        // Hooked once the edit callback and the Delete action exist: a pane
        // seen earlier would be left with neither.
        if (m_paneRegionHooked[i] != pv && m_regionEditCommand && m_actDeleteRegion) {
            // First time this view is seen: the overlays go on its renderer and
            // the edit callback on its interactor, ahead of its interactor
            // style, whose LEFT drag is window/level: a press the regions use
            // is aborted so the contrast does not move with it.
            m_paneRegionOverlays[i].detach();
            m_paneDraftOverlays[i].detach();
            m_paneRegionOverlays[i].attach(pv->renderer());
            RegionListOverlay::Style draft;
            draft.lineWidth = 2.0;
            draft.selectedLineWidth = 2.0;
            m_paneDraftOverlays[i].attach(pv->renderer(), draft);
            vtkRenderWindow *win = pv->renderer()->GetRenderWindow();
            if (win && win->GetInteractor())
                for (unsigned long event :
                     { vtkCommand::LeftButtonPressEvent, vtkCommand::MouseMoveEvent,
                       vtkCommand::LeftButtonReleaseEvent, vtkCommand::LeftButtonDoubleClickEvent,
                       vtkCommand::RightButtonPressEvent })
                    win->GetInteractor()->AddObserver(event, m_regionEditCommand, 10.0f);
            if (auto *camera = pv->renderer()->GetActiveCamera())
                camera->AddObserver(vtkCommand::ModifiedEvent, this,
                                    &vtkWindowCube::onRegionCameraChanged);
            // Delete while the pane has the focus, as on the slice.
            if (pv->widget())
                pv->widget()->addAction(m_actDeleteRegion);
            m_paneRegionHooked[i] = pv;
        }
        vtkRenderWindow *win = pv->renderer()->GetRenderWindow();
        const auto placement = this->regionPlacement(win);
        // Not tied to the frame being visible: a layout pass mounts a pane
        // before it shows its frame, and nothing redraws the list after that.
        const bool shown = placement && m_slots[i].view.kind == ViewId::Product
                && m_paneProductId[i] == m_slots[i].view.productId;
        m_paneRegionOverlays[i].setVisible(shown && !this->m_regions.isEmpty());
        if (!shown) {
            m_paneDraftOverlays[i].setVisible(false);
            continue;
        }
        const visivo::regions::MapPlacement place = *placement;
        const auto toWorld = [place](const Vec2 &p) { return place.toWorld(p); };
        m_paneKnobOffset[i] = kKnobPx * this->regionListPerDisplayPixel(win);
        m_paneRegionOverlays[i].update(this->m_regions, m_paneKnobOffset[i], toWorld);
    }
    if (this->regionDraftOrphaned())
        this->clearRegion();   // its pane left the screen or shows another map
    this->refreshRegionOverlay();   // the draft, wherever it is drawn
}

void vtkWindowCube::renderRegionPanes()
{
    for (int i = 0; i < 4; ++i)
        if (m_paneViews[i] && m_paneRegionHooked[i] == m_paneViews[i] && m_slots[i].frame
            && m_slots[i].frame->isVisible() && m_slots[i].view.kind == ViewId::Product)
            m_paneViews[i]->render();
}

void vtkWindowCube::refreshPlaneRegionOverlay()
{
    if (!this->m_planeRegionOverlay.attached())
        return;
    // With the plane: hidden with it, and before it has a channel.
    const bool shown = this->m_planeChannel >= 0 && this->remoteCuttingPlaneActor
            && this->remoteCuttingPlaneActor->GetVisibility();
    this->m_planeRegionOverlay.setVisible(shown && !this->m_regions.isEmpty());
    if (!shown)
        return;
    const int channel = this->m_planeChannel;
    const CubeLodGeometry::Sampling sampling = this->m_displaySampling;
    this->m_planeRegionOverlay.update(
            this->m_regions, 0.0,
            [channel, sampling](const Vec2 &p) {
                return visivo::regions::planePoint(p, channel, sampling);
            },
            /*withHandles=*/false);
}

void vtkWindowCube::onRegionCameraChanged(vtkObject *, unsigned long, void *)
{
    if (this->m_regions.selected() == nullptr || m_regionDrag.active)
        return;
    // Pans and clipping-range updates also modify the camera; only a change of
    // scale moves the knob.
    const double slice = kKnobPx * this->regionWorldPerDisplayPixel(this->sliceWin);
    const double moment = kKnobPx * this->regionWorldPerDisplayPixel(this->momentWin);
    const auto moved = [](double now, double drawn) {
        return std::abs(now - drawn) > 1e-3 * std::max(now, 1e-12);
    };
    bool paneMoved = false;
    for (int i = 0; i < 4 && !paneMoved; ++i)
        if (this->isRegionMapPane(i))
            paneMoved = moved(kKnobPx
                                      * this->regionListPerDisplayPixel(
                                              m_paneViews[i]->renderer()->GetRenderWindow()),
                              m_paneKnobOffset[i]);
    if (moved(slice, m_regionKnobOffset[0]) || moved(moment, m_regionKnobOffset[1]) || paneMoved)
        this->refreshRegionListOverlay();
}

// ── Editing ──────────────────────────────────────────────────────────────────

bool vtkWindowCube::regionEditingAllowed(vtkRenderWindow *win) const
{
    // Every armed tool that owns the next click keeps it: the probe (live or
    // pinned), a PV path, the lasso's 2-D mask edit, and a polygon being drawn
    // (its clicks are vertices). A region drawing tool does not: a press on a
    // region edits it, a press on empty slice draws a new one.
    return !this->m_regions.isEmpty() && !this->isBusy() && !this->probeModeActive
            && !this->pvModeActive && !this->m_lassoEditActive
            && !(this->regionMode != RegionMode::None && this->regionDragging)
            && this->regionPaneImage(win) != nullptr;
}

void vtkWindowCube::regionEditCallback(vtkObject *caller, unsigned long eventId, void *clientData,
                                       void *)
{
    auto *self = static_cast<vtkWindowCube *>(clientData);
    if (!self)
        return;
    vtkRenderWindow *win = nullptr;
    for (auto *w : { self->sliceWin.GetPointer(), self->momentWin.GetPointer() })
        if (w && w->GetInteractor() == caller)
            win = w;
    int paneSlot = -1;
    if (!win) {
        for (int i = 0; i < 4; ++i) {
            Pane2DView *pv = self->m_paneViews[i];
            auto *w = pv && pv->renderer() ? pv->renderer()->GetRenderWindow() : nullptr;
            if (w && w->GetInteractor() == caller) {
                win = w;
                paneSlot = i;
            }
        }
    }
    if (!win)
        return;
    if (self->handleRegionEditEvent(win, eventId)) {
        self->m_regionEditCommand->SetAbortFlag(1);   // nobody after us sees this event
        return;
    }
    // A Product pane has no tool observers of its own: the drawing tools take
    // their presses, moves and releases here (the slice's come through
    // toggleProbeFreeze / mouseCallback / finishRegionInteraction).
    if (paneSlot < 0 || self->regionMode == RegionMode::None || !self->isRegionMapPane(paneSlot))
        return;
    auto *iren = win->GetInteractor();
    const int *pos = iren ? iren->GetEventPosition() : nullptr;
    if (!pos)
        return;
    if (eventId == vtkCommand::LeftButtonPressEvent) {
        self->regionDraftPress(win, pos[0], pos[1]);
        self->m_regionEditCommand->SetAbortFlag(1);
    } else if (eventId == vtkCommand::MouseMoveEvent) {
        self->regionDraftMove(win, pos[0], pos[1]);
    } else if (eventId == vtkCommand::LeftButtonReleaseEvent) {
        if (self->regionDraftWin() == win && !self->isBusy() && !self->m_lassoEditActive)
            self->finishRegionDraft();
        self->m_regionEditCommand->SetAbortFlag(1);
    }
}

bool vtkWindowCube::handleRegionEditEvent(vtkRenderWindow *win, unsigned long eventId)
{
    // The release ends a drag wherever it lands, even where no world
    // position can be read: a drag left running would block Delete and Undo.
    if (eventId == vtkCommand::LeftButtonReleaseEvent) {
        if (!m_regionDrag.active)
            return false;
        m_regionDrag.active = false;
        this->m_regions.endGesture();
        this->onRegionListChanged();
        return true;
    }
    auto *iren = win->GetInteractor();
    const int *pos = iren ? iren->GetEventPosition() : nullptr;
    Vec2 p{};
    if (!pos || !this->regionDisplayToList(win, pos[0], pos[1], &p))
        return false;

    if (eventId == vtkCommand::MouseMoveEvent) {
        if (!m_regionDrag.active || m_regionDrag.window != win)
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
        this->refreshRegionListOverlay();
        if (m_regionPropertiesBlock)
            m_regionPropertiesBlock->setRegion(next);
        win->Render();
        this->updateLiveRegionSpectrum(/*dragging=*/true);
        return true;
    }
    if (!this->regionEditingAllowed(win))
        return false;
    // The knob distance each view drew the selection with, in list pixels.
    const int paneSlot = this->regionPaneSlot(win);
    const double knobOffset = paneSlot >= 0 ? m_paneKnobOffset[paneSlot]
            : this->m_regionKnobOffset[win == this->sliceWin.GetPointer() ? 0 : 1];
    const double tolerance = kPickPx * this->regionListPerDisplayPixel(win);
    Hit hit;
    const int id = this->m_regions.regionAt(p, tolerance, knobOffset, &hit);
    // A catalogue source under the cursor keeps its click: it is selected by
    // clicking on it, and a region drawn around it must not swallow that.
    if (id >= 0 && hit.kind == Hit::Body && this->catalogueOverlayLoaded
        && paneSlot < 0
        && this->catalogueSourceIndexNearDisplayPosition(pos[0], pos[1],
                                                         win->GetRenderers()->GetFirstRenderer())
                   >= 0)
        return false;

    if (eventId == vtkCommand::LeftButtonPressEvent) {
        if (id < 0) {
            // Empty slice: let go of the selection, and let the click do what it
            // does (pan, or start a new region with a drawing tool armed).
            if (this->m_regions.selectedId() != -1) {
                this->m_regions.select(-1);
                this->onRegionListChanged();
            }
            return false;
        }
        this->m_regions.select(id);
        m_regionFocusWin = win;
        m_regionDrag.active = true;
        m_regionDrag.window = win;
        m_regionDrag.hit = hit;
        m_regionDrag.start = p;
        m_regionDrag.original = *this->m_regions.find(id);
        m_regionDrag.companions.clear();
        for (int ring : this->m_regions.ringGroup(id))
            if (ring != id)
                m_regionDrag.companions.push_back(*this->m_regions.find(ring));
        this->m_regions.beginGesture();
        this->onRegionListChanged();
        // So Delete and Undo reach the view the region was picked in.
        if (QWidget *w = this->regionViewWidget(win))
            w->setFocus(Qt::MouseFocusReason);
        return true;
    }
    if (eventId == vtkCommand::LeftButtonDoubleClickEvent) {
        if (id < 0)
            return false;
        this->m_regions.select(id);
        m_regionFocusWin = win;
        this->onRegionListChanged();
        this->openRegionProperties(id);
        return true;
    }
    if (eventId == vtkCommand::RightButtonPressEvent) {
        if (id < 0)
            return false;
        this->m_regions.select(id);
        m_regionFocusWin = win;
        this->onRegionListChanged();
        // Out of the VTK callback: a menu runs its own event loop.
        QPointer<vtkWindowCube> self(this);
        QTimer::singleShot(0, this, [self, id, p, tolerance]() {
            if (self)
                self->showRegionContextMenu(id, p, tolerance);
        });
        return true;
    }
    return false;
}

void vtkWindowCube::showRegionContextMenu(int id, const visivo::regions::Vec2 &at, double reach)
{
    const Region *r = this->m_regions.find(id);
    if (!r)
        return;
    // No parent: a stack menu owned by the window would be deleted twice if the
    // window went away while the menu runs its loop.
    QMenu menu;
    QAction *props = menu.addAction(u"Properties…"_s);
    QAction *analyse = menu.addAction(u"Analyse"_s);
    analyse->setEnabled(m_actAnalyseRegion && m_actAnalyseRegion->isEnabled());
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
    menu.setToolTipsVisible(true);
    // A path is bent where the cut has to turn: a vertex added on the segment
    // under the click, or the one under it removed (as in the image viewer).
    QAction *addVertex = nullptr;
    QAction *removeVertex = nullptr;
    int nearVertex = -1;
    if (r->shape == visivo::regions::Shape::Line) {
        menu.addSeparator();
        addVertex = menu.addAction(u"Add Vertex Here"_s);
        removeVertex = menu.addAction(u"Remove This Vertex"_s);
        nearVertex = visivo::regions::nearestVertex(*r, at, reach);
        // On a vertex the click is for that vertex; elsewhere it is for the line.
        addVertex->setEnabled(nearVertex < 0);
        removeVertex->setEnabled(nearVertex >= 0 && r->points.size() > 2);
    }
    menu.addSeparator();
    QAction *remove = menu.addAction(u"Delete"_s);
    menu.setTitle(r->name);
    QPointer<vtkWindowCube> self(this);
    QAction *chosen = menu.exec(QCursor::pos());
    if (!self || !chosen || !this->m_regions.find(id))
        return;
    this->m_regions.select(id);
    if (chosen == background) {
        if (!this->regionDragRunning()
            && this->m_regions.setBackground(id, background->isChecked()))
            this->onRegionListChanged();
    } else if (chosen == props) {
        this->openRegionProperties(id);
    } else if (clearStats && chosen == clearStats) {
        this->clearRegionStatistics(id);
    } else if (chosen == analyse) {
        this->onRegionListChanged();
        // Through the action: its gate and its "show the slice first" step.
        if (m_actAnalyseRegion)
            m_actAnalyseRegion->trigger();
    } else if (addVertex && chosen == addVertex) {
        if (!this->regionDragRunning()) {
            this->m_regions.replace(visivo::regions::withVertexInserted(*this->m_regions.find(id), at));
            this->onRegionListChanged();
        }
    } else if (removeVertex && chosen == removeVertex) {
        if (!this->regionDragRunning() && nearVertex >= 0) {
            this->m_regions.replace(
                    visivo::regions::withVertexRemoved(*this->m_regions.find(id), nearVertex));
            this->onRegionListChanged();
        }
    } else if (chosen == remove) {
        this->deleteSelectedRegion();
    }
}

void vtkWindowCube::setupPathProfile()
{
    m_pathProfile = new PathProfileTool(/*cube=*/true, this);
    // A deleted path takes the rows kept from it: the same removal the Session Data menu runs.
    m_pathProfile->setRowRemover([this](const QStringList &ids) { this->removeSessionProducts(ids); });
    // The profile opens as a tab of the Results row, as in the image window (#1005).
    m_pathProfile->setPlotHost([this](QWidget *plot, const QString &title, const QString &key) {
        this->addResultPlot(plot, title, key);
    });
    m_actPathProfile = ui->menuTools->addAction(u"Profile Along Path"_s);
    m_actPathProfile->setCheckable(true);
    m_actPathProfile->setToolTip(
            u"The values of the channel on screen along the selected line or polyline region "
            u"against the distance along it, averaged across a sampling width. Settings in "
            u"Inspector ▸ Parameters."_s);
    QObject::connect(m_actPathProfile, &QAction::toggled, this, [this](bool on) {
        if (on) {
            this->refreshPathProfile();
            this->claimToolSettings(u"Profile along path"_s, m_pathProfile->settings());
        } else {
            this->releaseToolSettings(u"Profile along path"_s);
            this->refreshToolSettingsPanel(/*reveal=*/false);
        }
    });
    QObject::connect(m_pathProfile->settings(), &PathProfileSettings::measureRequested, this, [this]() {
        if (const Region *r = this->m_regions.selected(); r && visivo::measure::isProfilePath(*r))
            this->measurePathProfile(*r);
    });
    // The same path feeds the PV tool, which has its own editable path.
    QObject::connect(m_pathProfile->settings(), &PathProfileSettings::pvRequested, this,
                     &vtkWindowCube::usePathFromSelectedRegion);
    this->refreshPathProfile();
}

void vtkWindowCube::refreshPathProfile()
{
    if (!m_pathProfile)
        return;
    PathProfileSettings *page = m_pathProfile->settings();
    const Region *r = this->m_regions.selected();
    const bool path = r && visivo::measure::isProfilePath(*r);
    page->setPathText(path ? visivo::measure::pathSummary(*r)
                           : u"Select a line or polyline region. Draw one on the 2D Slice with Polyline "
                             u"Region (Inspector ▸ Analysis ▸ Regions, or Tools ▸ Regions)."_s);
    const int shown = this->m_displayedSliceIndex >= 0
            ? this->m_displayedSliceIndex
            : this->clampRemoteSliceIndex(ui->spinSlice->value() - 1);
    // Channels as the channel bar numbers them: 1-based.
    page->setChannelText(u"channel %1 (the one on screen)"_s.arg(shown + 1));
    // The backend reads the cube's sky planes (channels): not a slice along x or y.
    page->setAvailable(path && !this->remoteDatasetId.isEmpty() && this->sliceAlongZ(),
                       !path ? u"Select a line or polyline region first."_s
                       : !this->sliceAlongZ() ? u"The profile is taken in a channel: show the slice "
                                                u"along the spectral axis."_s
                                              : u"This cube is not open on a backend: the profile "
                                                u"is read from the file there."_s);
    page->setPvAvailable(path && m_pvBaselineEnabled,
                         path ? u"The PV tool is not available for this cube now."_s
                              : u"Select a line or polyline region first."_s);
    // A path that is gone takes its plot with it.
    std::set<int> live;
    for (const Region &region : this->m_regions.regions())
        live.insert(region.id);
    m_pathProfile->closePlotsExcept(live);
    // A path edited while its plot is open is read again, once the drag ends.
    if (!m_regionDrag.active)
        m_pathProfile->remeasureMoved(
                [this](int id) { return this->m_regions.find(id); });
}

void vtkWindowCube::measurePathProfile(const Region &path)
{
    if (!m_pathProfile)
        return;
    if (!this->sliceAlongZ()) {
        this->statusBar()->showMessage(
                u"The profile is taken in a channel: show the slice along the spectral axis."_s, 5000);
        return;
    }
    // The channel on screen, not the one the spin box is moving to.
    const int channel = this->m_displayedSliceIndex >= 0
            ? this->m_displayedSliceIndex
            : this->clampRemoteSliceIndex(ui->spinSlice->value() - 1);
    PathProfileTool::Request request;
    request.backend = { this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId,
                        this->remoteDatasetId };
    request.path = path;
    request.channel = channel;
    request.channelText = u"channel %1"_s.arg(channel + 1);
    request.stillCurrent = [this](const Region &r) {
        const Region *now = this->m_regions.find(r.id);
        return now && visivo::regions::sameGeometry(*now, r);
    };
    request.keep = [this, pathId = path.id](const QString &label, const QVariantMap &params,
                                            const QVariantMap &, const QVariantMap &origin) {
        // A statistics-like product of its own: its rows are in Provenance and
        // the path is put back in the list from the row. No result window (the
        // row would raise the cube window instead of replaying the numbers).
        const int n = ++this->m_regionStatsCount;
        const QString id = this->registerAnalysisProduct(
                u"region"_s, label, params, /*window=*/nullptr,
                this->scopedProductId(u"pathprofile%1"_s.arg(n)), QString(),
                origin);
        // Goes with the path when it is deleted (releaseStatsOfRemovedRegions).
        m_regionStatsProducts.insert(id, pathId);
        return id;
    };
    this->statusBar()->showMessage(u"%1: reading the profile along the path…"_s.arg(path.name), 4000);
    m_pathProfile->measure(request);
}

RegionPropertiesBlock *vtkWindowCube::ensureRegionPropertiesBlock()
{
    if (!m_regionPropertiesBlock) {
        // The cube's own WCS: the backend converts with the celestial part of it.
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

void vtkWindowCube::openRegionProperties(int id)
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

void vtkWindowCube::openRegionStyles(const std::vector<int> &ids)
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

bool vtkWindowCube::haveHiFluxMap(bool *beamMissing) const
{
    if (beamMissing)
        *beamMissing = false;
    const bool haveBeam = std::isfinite(m_beamMajorDeg) && std::isfinite(m_beamMinorDeg)
            && m_beamMajorDeg > 0.0 && m_beamMinorDeg > 0.0;
    // The test Analyse Region applies to the map it measures, on every moment map held.
    for (auto it = m_products2d.cbegin(); it != m_products2d.cend(); ++it) {
        if (!it.key().startsWith(u"moment"_s) || it->unit == u"-"_s)
            continue;
        const visivo::flux::FluxUnit unit = visivo::flux::withRestFrequency(
                visivo::flux::parseFluxUnit(it->unit), this->m_restFreqHz);
        if (!visivo::flux::hiMassApplies(unit, this->m_restFreqHz))
            continue;
        // A per-beam flux needs the beam to have a scale (#863).
        if (unit.perBeam && !haveBeam) {
            if (beamMissing)
                *beamMissing = true;
            continue;
        }
        if (beamMissing)
            *beamMissing = false;
        return true;
    }
    return false;
}

void vtkWindowCube::setHiMassToolOn(bool on)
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
    bool beamMissing = false;
    const bool have = this->haveHiFluxMap(&beamMissing);
    m_hiMassBlock->setMapState(
            have, CommandGate::hiMass(false, QString(), beamMissing).reason);
    this->mountToolBlock(kTool, m_hiMassBlock);
}

void vtkWindowCube::showRegionPropertiesBlock()
{
    if (!m_regionPropertiesBlock)
        return;
    this->mountToolBlock(u"Region Properties"_s, m_regionPropertiesBlock);
    m_regionPropertiesBlock->activateWindow();   // a tool window; harmless in the Inspector
}

void vtkWindowCube::closeRegionProperties()
{
    if (!m_regionPropertiesBlock)
        return;
    this->unmountToolBlock(u"Region Properties"_s, m_regionPropertiesBlock);
    // Deleted, not kept hidden: a block that stayed would go on asking the
    // backend to convert every region that moves on screen.
    m_regionPropertiesBlock->deleteLater();
    m_regionPropertiesBlock = nullptr;
}

bool vtkWindowCube::regionDragRunning()
{
    // A drag whose release never arrived (a modal box took it, or it landed
    // off every view) is over once no button is down.
    if (m_regionDrag.active && !(QGuiApplication::mouseButtons() & Qt::LeftButton)) {
        m_regionDrag.active = false;
        this->m_regions.endGesture();
        // The gate last ran with the drag on (Undo greyed): run it again, and
        // redraw the end of the drag.
        this->onRegionListChanged();
    }
    return m_regionDrag.active;
}

void vtkWindowCube::deleteSelectedRegion()
{
    if (this->regionDragRunning())
        return;
    // The image side never deletes what it does not show (#388): a hidden
    // region goes from its Session Data row.
    const Region *r = this->m_regions.selectedVisible();
    if (!r) {
        // No region selected: the key takes the PV path, as it takes a region.
        this->deletePvPath();
        return;
    }
    const QString name = r->name;
    this->m_regions.remove(r->id);
    this->onRegionListChanged();
    this->statusBar()->showMessage(u"%1 deleted (Undo brings it back)."_s.arg(name), 5000);
}

void vtkWindowCube::undoRegionEdit()
{
    if (!this->regionDragRunning() && this->m_regions.undo())
        this->onRegionListChanged();
}

void vtkWindowCube::redoRegionEdit()
{
    if (!this->regionDragRunning() && this->m_regions.redo())
        this->onRegionListChanged();
}

std::optional<std::array<int, 4>> vtkWindowCube::selectedRegionPixelBox() const
{
    const Region *r = this->m_regions.selected();
    const int maxX = std::max(0, this->remoteDatasetWidth - 1);
    const int maxY = std::max(0, this->remoteDatasetHeight - 1);
    // A line, a vector or a text has no pixels to seed a box with.
    if (!r || !visivo::regions::hasArea(r->shape) || this->remoteDatasetWidth <= 0
        || this->remoteDatasetHeight <= 0)
        return std::nullopt;
    // The pixels whose centres the region's bounds hold (a box from pixel 4 to
    // pixel 10 gives 4..10), clamped to the cube.
    const auto b = visivo::displayedVoxelBounds(*r, visivo::DisplayGrid{});
    if (b[1] < 0 || b[3] < 0 || b[0] > maxX || b[2] > maxY || b[0] > b[1] || b[2] > b[3])
        return std::nullopt;   // entirely off the cube, or narrower than a pixel
    const int x0 = std::clamp(b[0], 0, maxX);
    const int y0 = std::clamp(b[2], 0, maxY);
    return std::array<int, 4>{ x0, std::clamp(b[1], x0, maxX), y0, std::clamp(b[3], y0, maxY) };
}

// ── Analysis ─────────────────────────────────────────────────────────────────

QString vtkWindowCube::analyzeRegion(int id, vtkRenderWindow *win,
                                    const QVector<double> *fullResSpectrum, bool show,
                                    bool statsOnly, bool asKeptCopy)
{
    if (id < 0)
        id = this->m_regions.selectedId();
    const Region *found = this->m_regions.find(id);
    if (!found)
        return QString();
    const Region region = *found;   // a copy: the list may change below
    if (region.shape == visivo::regions::Shape::Line) {
        // A line or polyline has no pixels inside: what it measures is the
        // values along it (Profile Along Path, issue #494).
        this->measurePathProfile(region);
        return QString();
    }
    if (!visivo::regions::hasArea(region.shape)) {
        this->statusBar()->showMessage(
                u"%1 is a %2: it has no pixels to measure."_s.arg(region.name,
                                                                    visivo::regions::shapeName(region.shape)),
                5000);
        return QString();
    }
    if (!win)
        win = this->regionAnalysisWin();
    if (!win)
        win = this->active2dWin();
    // A tab measured on a channel is measured again on the channel the slice shows, wherever
    // the user is working now: its own surface, not the active pane's.
    if (statsOnly)
        win = this->sliceWin.GetPointer();
    vtkImageData *imageData = this->regionPaneImage(win);
    const visivo::DisplayGrid grid = this->regionDisplayGrid(win);
    const ListRegionStatistics stats = statisticsOnImage(imageData, grid, region);
    const QString label = region.name;
    // A Product pane measures its own map: named, so the numbers say which.
    const int paneSlot = this->regionPaneSlot(win);
    const QString paneProduct = paneSlot >= 0 ? m_slots[paneSlot].view.productId : QString();
    const bool onChannels = !paneProduct.isEmpty() && paneProduct == channelMirrorId();
    // A channel change re-measures only what is of the channel: a moment map in a pane, or a
    // map under the slice, does not move with it.
    if (statsOnly
        && !visivo::regionSurfaceProductId(paneProduct, onChannels, this->viewingSlice(),
                                           m_sliceBackdropProductId, m_momentPipelineProductId,
                                           m_lastComputedMomentProductId)
                    .isEmpty())
        return QString();
    const RegionSurface surface = this->regionSurface(paneProduct, onChannels);
    // The map or channel the numbers are of, said where they are read (#970); a pane adds its
    // own name to it.
    QString statsScope = surface.text;
    if (onChannels)
        statsScope += u" (Channels pane)"_s;
    else if (!paneProduct.isEmpty())
        statsScope += u" (pane %1)"_s.arg(paneSlot + 1);
    // The measured region goes into the product, so opening its Session Data
    // row puts it back in the list (restoreProductOrigin).
    QVariantMap origin = visivo::encodeListRegionOrigin(
            visivo::regions::toCanonical(region, 0.0).toVariantMap());
    if (paneProduct.isEmpty()) {
        origin = this->stampRegionSurface(std::move(origin));
    } else if (onChannels) {
        // The Channels pane shows the channel the slice would (the slice
        // itself shows a map as its background then).
        origin = visivo::withMeasuredSurface(std::move(origin), u"slice"_s,
                                             this->m_displayedSliceIndex);
    } else {
        // Which map, and which version of it: the id survives a recompute.
        origin = visivo::withMeasuredSurface(std::move(origin), u"moment"_s, -1);
        origin.insert(u"momentProduct"_s, paneProduct);
        origin.insert(u"momentGeneration"_s, this->m_momentProductGeneration.value(paneProduct, 0));
    }

    // ── Mean spectrum over the cube shown in 3-D ───────────────────────────
    // The 3-D view's cube is the full cube, a region of it, or a preview that
    // samples it (RegionCubeSampling.h). Each sample whose cube position is in
    // the region counts once: with a preview the spectrum is the mean of the
    // samples the preview has inside the region, not of every pixel of it.
    QVector<double> spectral, meanValues;
    int samples = 0;
    // A spectrum the caller already has at full resolution (an export, Keep
    // all) is the product's: it is never made from the 3-D preview.
    const bool haveFullRes = fullResSpectrum && !fullResSpectrum->isEmpty();
    if (haveFullRes) {
        meanValues = *fullResSpectrum;
        spectral = this->fullResolutionSpectralAxis(meanValues.size());
    }
    // (A statistics refresh leaves the spectrum alone: sampling the 3-D view is the costly part.)
    const bool haveSpectrum = stats.valid && !statsOnly
            && (haveFullRes
                || this->regionPreviewSpectrum(region, &spectral, &meanValues, &samples));

    QVariantMap params;
    params.insert(u"Region"_s, label);
    params.insert(u"2D stats from"_s, statsScope);
    params.insert(u"Valid pixels"_s, u"%1 / %2"_s.arg(stats.validCount).arg(stats.totalCount));
    if (stats.valid) {
        params.insert(u"Blanked / NaN"_s, QString::number(stats.blankedCount));
        // Every figure with the unit it is in, as the image window does (#970).
        const auto withUnit = [&surface](double v) {
            return visivo::measure::withUnit(v, surface.unit);
        };
        params.insert(u"Min"_s, withUnit(stats.minValue));
        params.insert(u"Max"_s, withUnit(stats.maxValue));
        params.insert(u"Mean"_s, withUnit(stats.mean));
        params.insert(u"Median"_s, withUnit(stats.median));
        params.insert(visivo::measure::stdLabel(), withUnit(stats.stddev));
        this->insertRegionFluxParams(params, imageData, grid, region, stats.sum,
                                     stats.validCount, paneProduct, onChannels);
    }
    params.insert(u"Measured on"_s, visivo::describeOrigin(origin));

    // On a reduced map a displayed pixel stands for a block of the file's: Σ and the counts
    // are scaled on one basis, and marked as an estimate.
    const visivo::RegionBlockScaled scaled = visivo::regionScaledByBlock(
            stats.sum, stats.validCount, stats.totalCount, grid.spacingX, grid.spacingY,
            grid.reduced());
    // The numbers as the image window gives them: a "<region> stats" tab of the Results row,
    // the compact grid of the same ToolResultDialog, one product per region replaced by the
    // next measurement and removed with the region. The spectrum goes on to its own row.
    // Statistics only for what is on screen: a batch (Keep all) opens no tab per region.
    visivo::measure::Numbers statsNumbers;
    statsNumbers.validCount = scaled.validCount;
    statsNumbers.totalCount = scaled.totalCount;
    statsNumbers.blankedCount = std::max<long long>(0, scaled.totalCount - scaled.validCount);
    statsNumbers.minValue = stats.minValue;
    statsNumbers.maxValue = stats.maxValue;
    statsNumbers.sum = scaled.sum;
    statsNumbers.mean = stats.mean;
    statsNumbers.median = stats.median;
    statsNumbers.stddev = stats.stddev;
    statsNumbers.rmsUnweighted = stats.rmsUnweighted;
    statsNumbers.madSigma = stats.madSigma;
    statsNumbers.hasPeak = stats.hasPeak;
    statsNumbers.peakX = stats.peakX;
    statsNumbers.peakY = stats.peakY;
    const QString peakWorld = stats.hasPeak ? this->worldLabelAtPixel(stats.peakX, stats.peakY)
                                            : QString();
    const auto publishStatsTab = [&](bool selectProduct) {
        if (!show)
            return;
        const QString statsPid = this->regionStatsProductId(region.id);
        const QVariantMap record = ToolResultDialog::makeRecord(
                u"Region Analysis"_s, u"%1  ·  %2"_s.arg(label, statsScope),
                visivo::measure::regionStatsSections(stats.valid, statsNumbers, surface.unit, params,
                                                     grid.reduced(), peakWorld));
        m_regionStatsChannelNote.remove(statsPid);   // measured on the channel on screen now
        if (statsOnly && this->regionHasStatistics(region.id)) {
            // The same row, its numbers and where they were taken replaced in one step: the
            // rail, the selection and the boxes of the other rows have nothing to redo.
            ProductRegistry::instance().setMeasurement(statsPid, params, origin, record);
        } else {
            this->registerAnalysisProduct(u"region"_s, u"%1 stats"_s.arg(label), params, nullptr,
                                          statsPid, QString(), origin,
                                          /*selectInSession=*/selectProduct);
            ProductRegistry::instance().setResultView(statsPid, record);
        }
        m_recordedProducts.insert(statsPid);   // its row keeps a box once the tab is closed
        m_regionStatsProducts.insert(statsPid, region.id);   // and leaves with the region
        // A refresh of what is open leaves the tab the user is reading on top.
        QWidget *reading = statsOnly && m_resultRow ? m_resultRow->currentPlot() : nullptr;
        QWidget *replaced = m_resultRow
                ? m_resultRow->plotForKey(visivo::resultrow::resultKey(statsPid)) : nullptr;
        auto *dlg = new ToolResultDialog(this);
        dlg->applyRecord(record);
        this->addResultPlot(dlg, u"%1 stats"_s.arg(label), visivo::resultrow::resultKey(statsPid));
        if (reading && reading != replaced)
            m_resultRow->raisePlot(reading);
        // A refresh of several tabs marks them once, at its end (refreshChannelRegionStats).
        if (!statsOnly)
            this->refreshRegionStatsTabs();
    };

    if (!stats.valid) {
        publishStatsTab(/*selectProduct=*/!statsOnly);
        this->statusBar()->showMessage(
                u"%1: no valid pixels in the region on the %2 (all blanked / NaN, or outside "
                u"the image)."_s.arg(label, statsScope),
                6000);
        return QString();
    }
    // The readout's own text (shape, what it was measured on, Σ and μ with their unit), the
    // one the image window writes (#970); the median, the pixel count and the flux follow.
    const QString readout = visivo::regionReadoutText(
            label, scaled.sum, stats.mean, scaled.validCount, scaled.estimate, surface.text,
            surface.unit);
    // The flux in the status line too: on a moment-0 map it is the number asked for.
    const QString fluxNote = params.contains(u"Integrated flux"_s)
            ? u" · flux %1"_s.arg(params.value(u"Integrated flux"_s).toString())
            : QString();
    const QString statusHead = u"%1 · median %2 · %3/%4 px%5"_s
                                       .arg(readout,
                                            visivo::measure::withUnit(stats.median, surface.unit, 5))
                                       .arg(scaled.validCount)
                                       .arg(scaled.totalCount)
                                       .arg(fluxNote);

    // The statistics tab first: the spectrum product registered after it is the one the
    // Session Data row selects, and the tab stays as it was opened.
    publishStatsTab(/*selectProduct=*/!haveSpectrum && !statsOnly);
    if (statsOnly)
        return QString();

    if (haveSpectrum) {
        const QString plotTitle = u"Mean per channel, %1"_s.arg(label);
        // The 3-D view's sampling, said where the numbers are read: a preview
        // spectrum is not the mean of every pixel of the region.
        const double scale = this->m_displaySampling.scale;
        const QString spectrumScope =
                haveFullRes ? u"spectrum: full resolution (from the file)"_s :
                scale > 1.0 ? u"spectrum: 3-D preview, 1 pixel in %1 per axis (%2 samples)"_s
                                      .arg(scale, 0, 'g', 3)
                                      .arg(samples)
                            : u"spectrum: full resolution (%1 pixels)"_s.arg(samples);
        // The region spectrum is a first-class 1-D product (SPEC in Session
        // Data, openable in any pane); the 2-D statistics are in its Provenance.
        // One spectrum per region, replaced by the next measurement as its statistics tab is,
        // and removed with the region (releaseStatsOfRemovedRegions).
        // Keep means keep: a kept copy of a region that has its spectrum already is a product of
        // its own and the earlier one stays; Analyse replaces the region's one.
        const auto idOf = [this, &region](int n) {
            return this->scopedProductId(n <= 1 ? u"regionspectrum%1"_s.arg(region.id)
                                                : u"regionspectrum%1k%2"_s.arg(region.id).arg(n));
        };
        const int copyNumber = asKeptCopy
                ? visivo::liveregion::keptCopyNumber(
                          idOf, [this](const QString &p) { return m_products1d.contains(p); })
                : 1;
        const QString pid = idOf(copyNumber);
        const QString productLabel = copyNumber > 1 ? u"%1 spectrum (%2)"_s.arg(label).arg(copyNumber)
                                                    : u"%1 spectrum"_s.arg(label);
        const bool replacing = this->m_products1d.contains(pid);
        const quint64 generation = ++m_regionSpectrumSerial;
        // A copy answers to its own generation, so a later one does not make an earlier copy's
        // full-resolution answer stale (a synthetic key no region has).
        const int generationKey = copyNumber > 1 ? -int(generation) : region.id;
        m_regionSpectrumGeneration.insert(generationKey, generation);
        Spectrum1D sp;
        sp.key = spectral;
        sp.values = meanValues;
        sp.xLabel = this->spectralAxisTitle().isEmpty() ? u"Spectral axis"_s
                                                        : this->spectralAxisTitle();
        sp.yLabel = visivo::beam::meanValueAxisLabel(this->intensityAxisLabel());
        sp.unit = visivo::spectrumrow::unitOfAxisTitle(this->intensityAxisLabel());
        sp.label = productLabel;
        this->m_products1d.insert(pid, sp);
        params.insert(u"Spectrum from"_s, spectrumScope.mid(QStringLiteral("spectrum: ").size()));
        this->registerAnalysisProduct(u"spectrum"_s, productLabel, params, this, pid,
                                      u"spectrum1d"_s, origin,
                                      /*selectInSession=*/show);
        m_regionStatsProducts.insert(pid, region.id);
        if (replacing) {
            // The row and a pane that show the earlier curve draw the new one.
            this->refreshSpectrumRowCurve(pid);
            for (int i = 0; i < 4; ++i)
                if (m_slots[i].frame && m_slots[i].frame->isVisible()
                    && m_slots[i].view == PaneView{ ViewId::Product, pid })
                    this->mountView(i);
        }
        // SHOW it, in the spectrum row (#843) next to the live region spectrum and the other
        // kept ones; no pane of the grid is added. A batch (Keep all) shows none: a plot per
        // region would take the row.
        const int pane = (show && this->addSpectrumToRow(pid)) ? kSpectrumRowSlot : -1;
        if (show) {
            if (pane >= 0)
                this->selectSpectrumInRow(pid);
            this->refreshPaneChrome();
        }
        // The shared region plot (the Spectrum view's widget) follows every
        // region analysis, as it always has. With no pane free the spectrum
        // would only be a row in Session Data: then, and only then, the plot
        // goes to the Results row (#1005), never a window of its own; with a pane it is
        // shown there.
        if (show && (pane < 0 || this->probePlotWidget)) {
            const bool freshWidget = !this->probePlotWidget;
            if (freshWidget) {
                this->probePlotWidget = new ProfileWidget(this);
                this->probePlotWidget->setBackend(this->remoteBackendUrl, this->remoteBackendToken);
                this->probePlotWidget->setUsageMode(ProfileWidget::UsageMode::RegionStatic, plotTitle);
                this->probePlotWidget->setupSpectrumPlot(
                        this->spectralAxisTitle(),
                        visivo::beam::meanValueAxisLabel(this->intensityAxisLabel()));
                this->probePlotWidget->applyPlotTheme(this->m_darkPlots);
                this->pushSpectralAxisContext(this->probePlotWidget);
                // QPointer is not nulled before destroyed() fires.
                QObject::connect(this->probePlotWidget, &QObject::destroyed, this,
                                 [this]() { this->probePlotWidget = nullptr; });
            } else {
                this->probePlotWidget->setUsageMode(ProfileWidget::UsageMode::RegionStatic, plotTitle);
            }
            this->probePlotWidget->setRegionContext(
                    label, stats.validCount, stats.totalCount,
                    u"2D stats: %1  ·  "_s.arg(statsScope) + spectrumScope);
            this->probePlotWidget->updateSpectrumPlot(spectral, meanValues, plotTitle, /*live=*/false);
            this->m_probePlotProductId = pid;
            if (pane < 0) {
                if (m_resultRow && m_resultRow->contains(this->probePlotWidget))
                    m_resultRow->raisePlot(this->probePlotWidget);
                else
                    this->addResultPlot(this->probePlotWidget, u"Region spectrum"_s,
                                        u"region-spectrum"_s);
            }
        }
        // A spectrum from the 3-D view's samples (a preview, or a box of the
        // cube that does not hold the whole region) is a first answer: the
        // backend's mean over every pixel of the region replaces it.
        const bool wholeCubeShown = this->previewIsFullResolution();
        if (!wholeCubeShown && !haveFullRes && !this->remoteDatasetId.isEmpty())
            this->requestFullResolutionRegionSpectrum(pid, region, plotTitle, label, params,
                                                      origin, stats.validCount,
                                                      stats.totalCount, statsScope, generation,
                                                      generationKey);
        this->statusBar()->showMessage(
                !show ? u"%1 - spectrum kept in Session Data."_s.arg(statusHead)
                : (pane >= 0 ? u"%1 - spectrum in the Spectra row, numbers in the Results row."_s
                                       .arg(statusHead)
                             : u"%1 - spectrum and numbers in the Results row."_s.arg(statusHead)),
                6000);
        return pid;
    }

    // Valid statistics but no cube spectrum to hang them on (a region on a
    // moment map outside the loaded block). The statistics product the tab made already
    // reopens the row and puts the region back; a batch makes none, so it gets one here.
    if (show) {
        this->statusBar()->showMessage(
                u"%1 (no cube spectrum; numbers in the Results row)."_s.arg(statusHead), 6000);
        return QString();
    }
    const int rn = ++this->m_regionStatsCount;
    const QString pid = this->scopedProductId(QStringLiteral("regionstats%1").arg(rn));
    params.insert(u"Status"_s, u"No cube spectrum for this region."_s);
    // No result WINDOW: passing `this` would make the Session Data row raise
    // the cube window instead of replaying the recorded numbers.
    this->registerAnalysisProduct(u"region"_s, u"%1 stats"_s.arg(label), params,
                                  /*window=*/nullptr, pid, QString(),
                                  origin);
    m_regionStatsProducts.insert(pid, region.id);
    this->statusBar()->showMessage(
            u"%1 (no cube spectrum; stats saved in Session Data)."_s.arg(statusHead), 6000);
    return QString();
}

vtkWindowCube::RegionSurface vtkWindowCube::regionSurface(const QString &paneProduct,
                                                           bool onChannels) const
{
    // One resolution of the surface for the readout, the statistics and the flux; the same
    // choice stampRegionSurface() records in the origin.
    const QString productId = visivo::regionSurfaceProductId(
            paneProduct, onChannels, this->viewingSlice(), m_sliceBackdropProductId,
            m_momentPipelineProductId, m_lastComputedMomentProductId);
    RegionSurface surface;
    surface.unit = visivo::regionSurfaceUnit(productId, m_products2d.value(productId).unit,
                                             this->m_brightnessUnit);
    if (!productId.isEmpty()) {
        const QString name = m_products2d.value(productId).label;
        surface.text = name.isEmpty() ? u"current moment map"_s
                                      : visivo::regionSurfaceLabel(-1, {}, name);
    } else if (onChannels || this->viewingSlice()) {
        // A channel of the cube: the one on screen, not the one the spin box is moving to.
        const int channel = this->m_displayedSliceIndex >= 0
                ? this->m_displayedSliceIndex
                : this->clampRemoteSliceIndex(ui->spinSlice->value() - 1);
        const bool alongZ = onChannels || this->sliceAlongZ();
        // The spectral value only when the axis is physical: a channel-number axis has none.
        const auto axis = this->spectralAxisDescriptor();
        const bool physical = axis.kind != SpectralAxisKind::Channel && axis.physical;
        surface.text = visivo::regionSurfaceLabel(
                channel, alongZ && physical ? this->formatSpectralAxisValue(channel, 8) : QString(),
                {}, alongZ ? QString() : visivo::simvol::axisLetter(m_sliceAxis));
    } else {
        surface.text = u"current moment map"_s;
    }
    return surface;
}

void vtkWindowCube::insertRegionFluxParams(QVariantMap &params, vtkImageData *image,
                                           const visivo::DisplayGrid &grid, const Region &region,
                                           double sum, long validCount,
                                           const QString &paneProduct, bool onChannels) const
{
    // The map measured: a channel (in the cube's BUNIT) or a product (a moment in its own
    // unit, Jy/beam m/s for a moment 0). The same resolution as the readout's (regionSurface):
    // a slice wearing a map is that map, not a channel (#970).
    const QString productId = visivo::regionSurfaceProductId(
            paneProduct, onChannels, this->viewingSlice(), m_sliceBackdropProductId,
            m_momentPipelineProductId, m_lastComputedMomentProductId);
    const bool onChannel = productId.isEmpty() && (onChannels || this->viewingSlice());
    const Product2D product = this->m_products2d.value(productId);
    const bool isMoment = productId.startsWith(u"moment"_s);
    const QString mapUnit = visivo::regionSurfaceUnit(productId, product.unit,
                                                      this->m_brightnessUnit);
    // The unit decides what the sum of a region is (issues #401, #416): a flux
    // in Jy for Jy/beam, Jy/pixel or MJy/sr, Σ W ΔΩ for K, nothing for a unit
    // that is unknown. The cube's unit is BUNIT or the one the backend
    // inferred from TEMPSCAL/BTYPE/LABEL; it is never assumed to be Jy/beam.
    visivo::flux::FluxUnit unit = visivo::flux::parseFluxUnit(mapUnit);
    // A frequency-integrated map in km/s through the rest frequency, as the
    // backend's HI products do; without one it stays Jy Hz.
    unit = visivo::flux::withRestFrequency(unit, this->m_restFreqHz);
    // A map that is neither a channel nor a moment 0 (a peak or mean map) has
    // no flux: its sum over a region is nothing physical.
    const bool integrated = isMoment ? product.order == 0 : !unit.spectral.isEmpty();
    if (!onChannel && !integrated)
        return;
    const double omega = visivo::flux::beamAreaPixels(
            this->m_beamMajorDeg, this->m_beamMinorDeg, this->remoteDatasetCdelt[0],
            this->remoteDatasetCdelt[1]);
    const double pixelAreaDeg2 =
            std::abs(this->remoteDatasetCdelt[0] * this->remoteDatasetCdelt[1]);
    const QString refusal = visivo::flux::fluxRefusal(unit, mapUnit, omega, pixelAreaDeg2);
    if (!refusal.isEmpty()) {
        params.insert(u"Flux"_s, refusal);
        return;
    }
    const bool temperature = unit.kind == visivo::flux::UnitKind::Temperature;

    // The noise: the nearest background region, measured on the same map,
    // its mean subtracted; without one, the MAD σ of the whole map.
    const auto fmt = [](double v) { return QString::number(v, 'g', 5); };
    const QString shownUnit = mapUnit.isEmpty() ? QString() : u" "_s + mapUnit;
    visivo::flux::Noise noise;
    QString noiseFrom;
    bool clipped = false;
    if (const Region *bg = visivo::flux::nearestBackground(this->m_regions.regions(), region)) {
        const ListRegionStatistics b = statisticsOnImage(image, grid, *bg);
        clipped = visivo::flux::looksClipped(b.validCount, b.zeroCount, b.blankedCount);
        if (b.valid) {
            noise.mean = b.mean;
            noise.sigma = b.validCount >= 2 ? b.stddev : std::numeric_limits<double>::quiet_NaN();
            noise.count = b.validCount;
            noise.subtract = true;
            noiseFrom = u"background %1 (%2 px, mean %3, σ %4%5), mean subtracted"_s
                                .arg(bg->name)
                                .arg(b.validCount)
                                .arg(fmt(b.mean), fmt(b.stddev), shownUnit);
        } else {
            noiseFrom = u"background %1 has no valid pixels on this map; "_s.arg(bg->name);
        }
    }
    if (!noise.subtract) {
        const PlaneNoise pn = planeNoise(image);
        clipped = clipped || pn.clipped;
        noise.sigma = pn.sigma;
        noiseFrom += u"map noise (σ_MAD %1%2 over the whole map), no background subtracted"_s
                             .arg(fmt(noise.sigma), shownUnit);
    }
    const double perSample = std::max(1.0, grid.spacingX) * std::max(1.0, grid.spacingY);
    const visivo::flux::RegionFlux f = visivo::flux::regionFlux(
            sum, validCount, omega, unit, noise, perSample, pixelAreaDeg2);
    if (!f.valid)
        return;
    if (!std::isfinite(f.error))
        noiseFrom += u"; σ cannot be measured (zero, or fewer than two pixels): no error"_s;
    if (temperature && validCount > 0) {
        const double meanW =
                (sum / double(validCount) - (noise.subtract ? noise.mean : 0.0)) * unit.scale;
        params.insert(unit.velocity ? u"Mean W"_s : u"Mean T"_s,
                      u"%1 %2"_s.arg(meanW, 0, 'g', 5).arg(unit.label));
        params.insert(unit.velocity ? u"Σ W ΔΩ"_s : u"Σ T ΔΩ"_s, visivo::flux::formatFlux(f));
    } else {
        params.insert(u"Integrated flux"_s, visivo::flux::formatFlux(f));
    }
    params.insert(u"Flux error from"_s, noiseFrom);
    if (omega > 0.0)
        params.insert(u"Beam area"_s,
                      u"%1 pixels (%2)"_s.arg(omega, 0, 'f', 2)
                              .arg(visivo::beam::formatBeamSize(this->m_beamMajorDeg,
                                                                this->m_beamMinorDeg)));
    QStringList notes;
    const QString caveat = visivo::flux::fluxCaveat(unit, omega > 0.0);
    if (!caveat.isEmpty())
        notes << caveat;
    if (temperature && !this->m_intensityUnitNote.isEmpty())
        notes << this->m_intensityUnitNote;
    if (unit.fromFrequency)
        notes << u"integrated over frequency, converted with the rest frequency %1 Hz"_s.arg(
                this->m_restFreqHz, 0, 'g', 10);
    if (this->m_beamPerChannel && omega > 0.0)
        notes << (onChannel ? u"the cube has one beam per channel: the header beam is used"_s
                            : u"the cube has one beam per channel: the flux uses the header beam, "
                              u"not the beam of each channel"_s);
    if (grid.reduced())
        notes << u"from the displayed map, each pixel %1 of the cube's: approximate"_s.arg(
                perSample, 0, 'g', 3);
    if (!notes.isEmpty())
        params.insert(u"Flux note"_s, notes.join(u"; "_s));
    // A moment computed with a threshold mask clips the faint emission and
    // the noise: the result is biased (faint emission lost) and σ too small.
    const bool maskedMoment = isMoment && product.maskEnabled;
    if (maskedMoment || clipped)
        params.insert(u"Flux warning"_s,
                      u"the map looks masked or thresholded (%1): the result is biased (faint "
                      u"emission below the threshold is lost) and the error too small; compute "
                      u"the moment with the mask off"_s
                              .arg(maskedMoment
                                           ? u"computed with a threshold mask"_s
                                           : u"more than a fifth of the noise pixels are 0 or blank"_s));
    // The HI mass, for a velocity-integrated Jy map of the 21-cm line.
    QString lineNote;
    if (!visivo::flux::hiMassApplies(unit, this->m_restFreqHz, &lineNote))
        return;
    const visivo::flux::TypedDistance d = visivo::flux::storedHiDistance();
    if (!d.ok) {
        params.insert(u"HI mass"_s, u"set a distance: Tools ▸ Regions ▸ HI Mass, then "
                                    u"Inspector ▸ Parameters"_s);
        return;
    }
    const double massError = std::isfinite(f.error) ? d.hiMass(f.error)
                                                    : std::numeric_limits<double>::quiet_NaN();
    QString mass = u"%1 at %2"_s.arg(visivo::flux::formatHiMass(d.hiMass(f.flux), massError),
                                     d.describe());
    if (!lineNote.isEmpty())
        mass += u"; "_s + lineNote;
    params.insert(u"HI mass"_s, mass);
}

void vtkWindowCube::requestFullResolutionRegionSpectrum(
        const QString &productId, const visivo::regions::Region &region,
        const QString &plotTitle, const QString &regionLabel, QVariantMap params,
        const QVariantMap &origin, int validCount, int totalCount, const QString &statsScope,
        quint64 generation, int generationKey)
{
    const QJsonObject canonical = visivo::regions::toCanonical(region, 0.0);
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString session = this->remoteSessionId, dataset = this->remoteDatasetId;
    auto *watcher = new QFutureWatcher<BackendSpectrumResult>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this, [=]() mutable {
        watcher->deleteLater();
        // The product may have been closed, or the cube's spectral axis changed.
        if (!this->m_products1d.contains(productId))
            return;
        // A later Analyse of this region, or its deletion, has made this answer stale.
        if (!visivo::regions::spectrumAnswerIsCurrent(this->m_regionSpectrumGeneration, generationKey,
                                                      generation))
            return;
        const BackendSpectrumResult r = watcher->result();
        if (!r.valid || r.values.isEmpty()) {
            const QString why = r.valid ? u"no channels"_s : r.error;
            this->statusBar()->showMessage(
                    u"%1: the full-resolution spectrum failed (%2); the spectrum shown is the "
                    u"3-D preview's."_s.arg(regionLabel, why),
                    8000);
            return;
        }
        Spectrum1D &sp = this->m_products1d[productId];
        // Every channel of the file: a preview may show fewer (its sampling is
        // along z too), so the axis is rebuilt, in the viewer's own spectral
        // convention and unit, from the file's channel indices.
        sp.key = this->fullResolutionSpectralAxis(r.values.size());
        sp.values = r.values;
        const QString scope = u"full resolution, %1 pixels (from the file)"_s.arg(r.nPix);
        params.insert(u"Spectrum from"_s, scope);
        this->registerAnalysisProduct(u"spectrum"_s, sp.label, params, this, productId,
                                      u"spectrum1d"_s, origin);
        for (int i = 0; i < 4; ++i)
            if (m_slots[i].frame && m_slots[i].frame->isVisible()
                && m_slots[i].view == PaneView{ ViewId::Product, productId })
                this->mountView(i);
        // The row draws its own copy of the curve: a fit or an export from it reads these
        // samples, not the preview's.
        this->refreshSpectrumRowCurve(productId);
        if (this->probePlotWidget && this->m_probePlotProductId == productId) {
            this->probePlotWidget->setRegionContext(
                    regionLabel, validCount, totalCount,
                    u"2D stats: %1  ·  spectrum: "_s.arg(statsScope) + scope);
            this->probePlotWidget->updateSpectrumPlot(sp.key, sp.values, plotTitle,
                                                      /*live=*/false);
        }
        this->statusBar()->showMessage(
                u"%1: spectrum recomputed at full resolution over %2 pixels."_s.arg(regionLabel)
                        .arg(r.nPix),
                6000);
    });
    watcher->setFuture(QtConcurrent::run([url, token, session, dataset, canonical]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        return client.spectralRegion(dataset, canonical);
    }));
}

