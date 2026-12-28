#include "Pane2DView.h"

#include "ChannelOverlay.h"
#include "ColorMaps.h"
#include "ColourBarColumn.h"
#include "CubeViewportGeometry.h"
#include "ViewResetKey.h"
#include "CubeWcsUtil.h"
#include "LutColourBar.h"
#include "LutWindowLevelStyle.h"
#include "WcsAxisTicks.h"

#include <QDebug>
#include <QScopedValueRollback>
#include <QTimer>
#include <QVTKInteractor.h>
#include <QVTKOpenGLNativeWidget.h>

#include <vtkActor.h>
#include <vtkAxisActor2D.h>
#include <vtkCellArray.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCommand.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageMapToColors.h>
#include <vtkImageProperty.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkInteractorStyleImage.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkProperty2D.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>
#include <vtkTextRenderer.h>
#include <vtkTrivialProducer.h>
#include <vtkObjectFactory.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace {

// Same as vtkWindowCube's WCS overlay: five evenly-spaced tick labels per axis.
constexpr int kOverlayTickCount = 5;

// A 1x1 placeholder so the display pipeline always has a valid input, exactly like
// createPlaceholderImageData() but without depending on it — keeps the class
// self-contained (no vtkWindowCube coupling).
vtkSmartPointer<vtkImageData> makePlaceholderImage()
{
    auto img = vtkSmartPointer<vtkImageData>::New();
    img->SetDimensions(1, 1, 1);
    img->AllocateScalars(VTK_DOUBLE, 1);
    img->SetScalarComponentFromDouble(0, 0, 0, 0, 0.);
    return img;
}

// The gutter of the pane: the room the colour bars shown on it need (barRoom, logical
// pixels, measured from the bars themselves, #682) scaled to device pixels, then
// CubeGeom::imageGutter() with the axes' share. Same rule as vtkWindowCube::gutter2dFor().
CubeGeom::ImageGutter computeGutter(vtkGenericOpenGLRenderWindow *win, int barRoom,
                                    bool showWcsAxes, double dpr, int bottomReserve = 0)
{
    return CubeGeom::fitGutterWithBottomReserve(
            CubeGeom::imageGutter(showWcsAxes, barRoom * dpr, dpr),
            win ? win->GetSize() : nullptr, bottomReserve * dpr);
}

}  // namespace

Pane2DView::Pane2DView(QObject *parent)
    : QObject(parent)
{
    // --- widget + render window -------------------------------------------------
    m_window = vtkSmartPointer<vtkGenericOpenGLRenderWindow>::New();
    m_widget = new QVTKOpenGLNativeWidget();
    m_widget->setRenderWindow(m_window);
    // THE fix for the macOS trackpad phantom-click: QVTKOpenGLNativeWidget synthesizes
    // trackpad touch events into mouse button PRESSES, so merely moving over the pane
    // fired LeftButtonPress → window/level with no real click. The 2D Slice already does
    // this (vtkWindowCube_Setup.cpp) — match it exactly (§5.1).
    m_widget->setEnableTouchEventProcessing(false);
    // §5.1: activate only on click; no hover focus/interaction. The container swallows
    // the activating press and flips setInteractive() — panes start non-interactive.
    m_widget->setFocusPolicy(Qt::ClickFocus);
    visivo::addResetKeyView(m_widget, /*main=*/false);

    // --- renderer + parallel-projection camera (mirror setupMomentRenderer) -----
    m_renderer = vtkSmartPointer<vtkRenderer>::New();
    m_renderer->SetBackground(0.0, 0.0, 0.0157);   // #000004 — scientific colormaps need black
    m_renderer->GetActiveCamera()->ParallelProjectionOn();
    m_window->AddRenderer(m_renderer);

    // --- interactor: EXACTLY the 2D-Slice pattern ------------------------------
    // Use the interactor the QVTKOpenGLNativeWidget created for us in setRenderWindow()
    // (as the slice does with sliceWin->GetInteractor()). Do NOT create a SECOND
    // QVTKInteractor and SetInteractor() it — the legacy setupMomentRenderer did that,
    // and a manually-installed interactor layered over the widget's own is what made this
    // pane window/level on hover while the slice (same style) did not. With the widget's
    // own interactor + plain vtkInteractorStyleImage, LEFT-drag windows the contrast (its
    // OWN m_lut), hover does nothing — idle panes are gated by the Qt-level swallow in
    // vtkWindowCube::eventFilter (§5.1). Do NOT Disable() it (QVTK renders through it).
    // §5.2: the left-drag rewrites the LUT table range (LutWindowLevelStyle), so drag,
    // colorbar and the dock Range fields are ONE state.
    vtkNew<LutWindowLevelStyle> style;
    style->getLo = [this]() { return this->rangeMin(); };
    style->getHi = [this]() { return this->rangeMax(); };
    style->setRange = [this](double lo, double hi) { this->setRange(lo, hi); };
    style->panWithShift = [this]() { return !m_shiftPanAllowed || m_shiftPanAllowed(); };
    // Shift+R: the pane's own fit, which keeps the image clear of the axis labels (#1047).
    style->resetDisplay = [this]() { this->fit(/*force=*/true, /*byUser=*/true); };
    if (auto *iren = m_window->GetInteractor()) {
        iren->SetInteractorStyle(style);
    }
    // Issue #362: the camera frames below also redraw the axis labels once the camera settles.
    // Created before the observer, which the first fit() below already fires.
    m_overlayRedraw = new QTimer(this);
    m_overlayRedraw->setSingleShot(true);
    m_overlayRedraw->setInterval(LinkedCameraSync::kOverlayRedrawDelayMs);
    connect(m_overlayRedraw, &QTimer::timeout, this, &Pane2DView::render);
    // Linked 2D: a frame that shows the camera moved → cameraChanged, so the viewer can sync
    // same-WCS peers. The frames, not the interactor (issue #358): Shift+R resets the camera
    // without any interaction event.
    m_cameraObserver = vtkSmartPointer<vtkCallbackCommand>::New();
    m_cameraObserver->SetClientData(this);
    m_cameraObserver->SetCallback([](vtkObject *, unsigned long, void *cd, void *) {
        if (auto *self = static_cast<Pane2DView *>(cd))
            self->onCameraFrame();
    });
    m_camTagFrame = m_window->AddObserver(vtkCommand::EndEvent, m_cameraObserver);

    // --- display pipeline: source → colors(LUT) → slice mapper → slice actor ----
    m_source = vtkSmartPointer<vtkTrivialProducer>::New();
    m_source->SetOutput(makePlaceholderImage());

    m_lut = vtkSmartPointer<vtkLookupTable>::New();
    m_lut->SetTableRange(0., 0.);
    m_lut->SetNanColor(0., 0., 0., 0.);   // masked / NaN pixels read as ABSENT (transparent)
    // Seed a real colormap, NOT vtkLookupTable::Build()'s raw HSV rainbow: a pane rendered
    // before its by-kind setColorMap() lands (or with an empty name) must never flash the
    // rainbow — it reads as a broken "MinMax" default (§5.4b).
    m_colorMapName = QString::fromStdString(ColorMaps::DefaultColorMap);
    ColorMaps::SetColorMap(m_lut, ColorMaps::DefaultColorMap);
    m_lut->Build();

    m_colors = vtkSmartPointer<vtkImageMapToColors>::New();
    m_colors->SetInputConnection(m_source->GetOutputPort());
    m_colors->SetLookupTable(m_lut);

    m_mapper = vtkSmartPointer<vtkImageSliceMapper>::New();
    m_mapper->SetInputConnection(m_colors->GetOutputPort());
    m_mapper->BorderOn();

    m_actor = vtkSmartPointer<vtkImageSlice>::New();
    m_actor->SetMapper(m_mapper);
    m_actor->GetProperty()->SetInterpolationTypeToNearest();
    m_renderer->AddViewProp(m_actor);

    // --- an overlaid path (the PV cut, same colour as on the slice) -------------
    m_pathPoints = vtkSmartPointer<vtkPoints>::New();
    m_pathCells = vtkSmartPointer<vtkCellArray>::New();
    m_pathData = vtkSmartPointer<vtkPolyData>::New();
    m_pathData->SetPoints(m_pathPoints);
    m_pathData->SetLines(m_pathCells);
    {
        vtkNew<vtkPolyDataMapper> pathMapper;
        pathMapper->SetInputData(m_pathData);
        m_pathActor = vtkSmartPointer<vtkActor>::New();
        m_pathActor->SetMapper(pathMapper);
        m_pathActor->GetProperty()->SetColor(1.0, 0.4, 0.1);
        m_pathActor->GetProperty()->SetLineWidth(2.5);
        m_pathActor->VisibilityOff();
        m_renderer->AddActor(m_pathActor);
    }

    // --- colorbar (parked in the right gutter, laid out by fit()) ---------------
    // The one colour bar of every view (#682), in the gutter right of the image.
    m_bar = new LutColourBar(m_widget, this);
    // A zoomed picture stops short of the bar (#1080); before the axis labels, drawn over it.
    LutColourBar::keepDataClear(m_widget, m_window, m_renderer);
    m_bar->setLookupTable(m_lut);
    m_bar->setScale([this] { return std::make_pair(m_scale, m_gamma); });
    // A pane's variable has no known whole range here: the bar keeps the widest labels it has
    // shown, so the picture does not change scale from one channel to the next (#841).
    m_bar->setKeepWidestLabels(true);

    // --- WCS overlay actors (4 props + tick vectors) ----------------------------
    m_overlayXAxis = vtkSmartPointer<vtkAxisActor2D>::New();
    m_overlayYAxis = vtkSmartPointer<vtkAxisActor2D>::New();
    m_overlayXTitle = vtkSmartPointer<vtkTextActor>::New();
    m_overlayYTitle = vtkSmartPointer<vtkTextActor>::New();

    m_overlayXAxis->GetTitleTextProperty()->SetFontSize(16);
    m_overlayXAxis->GetTitleTextProperty()->SetBold(false);
    m_overlayYAxis->GetTitleTextProperty()->SetFontSize(16);
    m_overlayYAxis->GetTitleTextProperty()->SetOrientation(90.);
    m_overlayYAxis->GetTitleTextProperty()->SetBold(false);
    m_overlayXTitle->GetTextProperty()->SetColor(1., 1., 1.);
    m_overlayXTitle->GetTextProperty()->SetFontSize(14);
    m_overlayXTitle->GetTextProperty()->SetJustificationToCentered();
    m_overlayXTitle->GetTextProperty()->SetVerticalJustificationToCentered();
    m_overlayYTitle->GetTextProperty()->SetColor(1., 1., 1.);
    m_overlayYTitle->GetTextProperty()->SetFontSize(14);
    m_overlayYTitle->GetTextProperty()->SetOrientation(90.);
    m_overlayYTitle->GetTextProperty()->SetJustificationToCentered();
    m_overlayYTitle->GetTextProperty()->SetVerticalJustificationToCentered();
    CubeWcs::applyOverlayFont(m_overlayXTitle->GetTextProperty());
    CubeWcs::applyOverlayFont(m_overlayYTitle->GetTextProperty());
    CubeWcs::backAxisText(m_overlayXTitle, m_renderer);
    CubeWcs::backAxisText(m_overlayYTitle, m_renderer);

    m_renderer->AddViewProp(m_overlayXAxis);
    m_renderer->AddViewProp(m_overlayYAxis);
    m_renderer->AddViewProp(m_overlayXTitle);
    m_renderer->AddViewProp(m_overlayYTitle);
    this->ensureOverlayTickActors();

    m_overlayInitialized = true;
    this->setOverlayVisible(m_showWcsAxes);

    // --- EndEvent observer → updateWcsOverlay (clientData = this) ---------------
    m_endObserver = vtkSmartPointer<vtkCallbackCommand>::New();
    m_endObserver->SetClientData(this);
    m_endObserver->SetCallback([](vtkObject *, unsigned long, void *clientData, void *) {
        if (auto *self = static_cast<Pane2DView *>(clientData))
            self->updateWcsOverlay();
    });
    m_window->AddObserver(vtkCommand::EndEvent, m_endObserver);
    // Also before the frame is drawn, for the camera it is drawn with: a zoom or pan is
    // labelled on its own frame, not one frame later (the cache makes the second call free).
    m_window->AddObserver(vtkCommand::StartEvent, m_endObserver);

    m_renderer->ResetCamera();     // sane camera distance; fit() letterboxes into the gutter
    this->fit(true);
    m_cameraTracker.refit(this->cameraPose());   // also when fit() had no size yet
}

Pane2DView::~Pane2DView()
{
    if (m_window && m_endObserver)
        m_window->RemoveObserver(m_endObserver);
    if (m_window && m_camTagFrame)
        m_window->RemoveObserver(m_camTagFrame);
    // §5.2: detach the window/level style FIRST — its getLo/getHi/setRange closures
    // capture `this`, so it must not survive us and fire on a late interactor event.
    if (m_window && m_window->GetInteractor()) {
        m_window->GetInteractor()->SetInteractorStyle(nullptr);
    }
    // m_widget is owned by its Qt parent (whoever mounts it); if never mounted it
    // is parentless — delete it so the render window is released cleanly.
    if (m_widget && !m_widget->parent())
        delete m_widget;
}

QVTKOpenGLNativeWidget *Pane2DView::widget() const
{
    return m_widget;
}

double Pane2DView::dpr() const
{
    return (m_widget && m_widget->devicePixelRatioF() > 0.) ? m_widget->devicePixelRatioF() : 1.;
}

void Pane2DView::ensureOverlayTickActors()
{
    if (!m_renderer)
        return;
    if (m_overlayXTicks.empty()) {
        for (int i = 0; i < kOverlayTickCount; ++i) {
            auto actor = vtkSmartPointer<vtkTextActor>::New();
            CubeWcs::configureTickLabelActor(actor, /*rightAligned=*/false);
            CubeWcs::backAxisText(actor, m_renderer);
            m_renderer->AddViewProp(actor);
            m_overlayXTicks.push_back(actor);
        }
    }
    if (m_overlayYTicks.empty()) {
        for (int i = 0; i < kOverlayTickCount; ++i) {
            auto actor = vtkSmartPointer<vtkTextActor>::New();
            CubeWcs::configureTickLabelActor(actor, /*rightAligned=*/true);
            CubeWcs::backAxisText(actor, m_renderer);
            m_renderer->AddViewProp(actor);
            m_overlayYTicks.push_back(actor);
        }
    }
}

void Pane2DView::setOverlayVisible(bool visible)
{
    if (m_overlayXAxis)
        m_overlayXAxis->SetVisibility(visible);
    if (m_overlayYAxis)
        m_overlayYAxis->SetVisibility(visible);
    if (m_overlayXTitle)
        m_overlayXTitle->SetVisibility(visible);
    if (m_overlayYTitle)
        m_overlayYTitle->SetVisibility(visible);
    for (const auto &a : m_overlayXTicks)
        if (a)
            a->SetVisibility(visible);
    for (const auto &a : m_overlayYTicks)
        if (a)
            a->SetVisibility(visible);
}

void Pane2DView::setImageData(vtkImageData *img, double lo, double hi,
                              std::optional<LutScale::Mode> destScale)
{
    // Point the pipeline at the caller's image; a null image keeps the placeholder
    // so nothing downstream ever sees a null input.
    if (img)
        m_source->SetOutput(img);
    else
        m_source->SetOutput(makePlaceholderImage());
    m_colors->SetInputConnection(m_source->GetOutputPort());
    // The range is installed here and read back by rebuildLut(), so a log
    // destination has to be resolved NOW rather than later, when the transition
    // guard may decide nothing changed.
    //
    // `destScale` also says WHICH kind of mount this is, and the two want
    // opposite things. Given (a fresh product adopting its saved stretch) the
    // floor should come from the data. Omitted, the caller is re-mounting the
    // same product — a recompute, or a layout change — and deliberately passing
    // this pane's own range back in; anchoring there would throw away a lower
    // bound the user set by hand every time the layout changed.
    const LutScale::Mode dest = destScale.value_or(m_scale);
    double floorValue = 0.;
    if (dest != LutScale::Mode::Log) {
        LutScale::setRange(m_lut, dest, lo, hi);
    } else if (!logFloor(floorValue)) {
        // Log is impossible for these pixels. Commit the demotion here: the
        // same-product path never reaches setColorMap(), so nothing downstream
        // would, and the pane would sit with m_scale saying Log over a linear
        // table — controls offering a switch that returns immediately, and the
        // next colormap edit quietly rebuilding a logarithmic one.
        //
        // And the range has to come from the NEW image, not from `lo`/`hi`: on
        // the same-product path those are the pane's existing range, which under
        // log is entirely positive. Keeping it while demoting an image that has
        // gone all-negative would put every pixel below the bottom of the table
        // — one flat colour, or nothing at all with outlier clamping on.
        double raw[2] = { lo, hi };
        if (auto *newImg = vtkImageData::SafeDownCast(m_source->GetOutputDataObject(0))) {
            double sr[2] = { 0., 0. };
            newImg->GetScalarRange(sr);
            if (std::isfinite(sr[0]) && std::isfinite(sr[1]) && sr[1] > sr[0]) {
                raw[0] = sr[0];
                raw[1] = sr[1];
            }
        }
        LutScale::setRange(m_lut, LutScale::Mode::Linear, raw[0], raw[1]);
        if (m_scale == LutScale::Mode::Log) {
            m_scale = LutScale::Mode::Linear;
            emit logScaleUnavailable();
        }
    } else if (destScale.has_value()) {
        LutScale::setRange(m_lut, dest, floorValue,
                           std::max(hi, floorValue * (1.0 + 1e-6)));
    } else {
        LutScale::setRange(m_lut, dest, lo, hi);   // the pane's own range, kept
    }
    m_lut->Modified();
    emit tableChanged();
    // Do NOT fit here — the caller calls fit() once it has set the colormap.
}

void Pane2DView::setBarTitle(const QString &title)
{
    if (m_bar)
        m_bar->setTitle(title);
}

void Pane2DView::setColorMap(const QString &name, LutScale::Mode mode, double gamma,
                             bool clampOutliersTransparent)
{
    // force: both callers are a slot adopting a product's saved state, so the
    // image is new even when the mode is not.
    if (!anchorLogFloor(mode, /*force=*/true)) {
        // Log is not viable for this image. Adopt everything else rather than
        // bailing out — returning here left the pane holding the previous
        // product's colormap over the new pixels, and (because setImageData had
        // already switched the table) a logarithmic LUT under a linear m_scale.
        mode = (m_scale == LutScale::Mode::Log) ? LutScale::Mode::Linear : m_scale;
    }
    // §5.3: remember the state on the pane (authoritative), don't discard it.
    m_colorMapName = name;
    m_scale = mode;
    m_gamma = gamma;
    m_clampOutliers = clampOutliersTransparent;
    m_lutInitialized = true;
    rebuildLut();
}

void Pane2DView::rebuildLut()
{
    double range[2] = { 0., 0. };
    m_lut->GetTableRange(range);   // build against the CURRENT table range
    // Empty name → ColorMaps::SetColorMap is a no-op → the raw rainbow would survive; fall
    // back to the default so the table is always a real colormap AND the stored name matches
    // what's drawn (so colorMapName()/the strip aren't blank) (§5.4b).
    if (m_colorMapName.isEmpty())
        m_colorMapName = QString::fromStdString(ColorMaps::DefaultColorMap);
    LutScale::build(m_lut, m_colorMapName.toStdString(), m_scale, range[0], range[1], m_gamma);
    if (m_invert) {
        // Reverse the colour ramp in place (ColorMaps has no reverse; flip the table).
        const vtkIdType n = m_lut->GetNumberOfTableValues();
        std::vector<std::array<double, 4>> tmp(static_cast<size_t>(n));
        for (vtkIdType i = 0; i < n; ++i)
            m_lut->GetTableValue(i, tmp[static_cast<size_t>(i)].data());
        for (vtkIdType i = 0; i < n; ++i)
            m_lut->SetTableValue(n - 1 - i, tmp[static_cast<size_t>(i)].data());
    }
    if (m_clampOutliers) {
        m_lut->SetUseAboveRangeColor(1);
        m_lut->SetAboveRangeColor(0., 0., 0., 0.);
        m_lut->SetUseBelowRangeColor(1);
        m_lut->SetBelowRangeColor(0., 0., 0., 0.);
    } else {
        m_lut->SetUseAboveRangeColor(0);
        m_lut->SetUseBelowRangeColor(0);
    }
    m_lut->SetNanColor(0., 0., 0., 0.);   // masked pixels stay transparent through rebuilds
    m_lut->Modified();
    emit tableChanged();
}

void Pane2DView::setComposite(vtkImageData *rgba)
{
    if (!m_renderer || !m_actor)
        return;
    const bool wasOn = m_compositeOn;
    double before[6] = { 0, 0, 0, 0, 0, 0 };
    if (vtkImageData *prev = this->frameImage())
        prev->GetBounds(before);
    if (rgba) {
        if (!m_compActor) {
            // An RGBA picture drawn over the plane's slot: nearest, as the plane is, and never
            // picked (a click on a pane is the pane's).
            vtkNew<vtkImageSliceMapper> mapper;
            mapper->SetInputData(rgba);
            m_compActor = vtkSmartPointer<vtkImageSlice>::New();
            m_compActor->SetMapper(mapper);
            m_compActor->GetProperty()->SetInterpolationTypeToNearest();
            m_compActor->PickableOff();
            m_renderer->AddViewProp(m_compActor);
        } else if (auto *mapper = vtkImageSliceMapper::SafeDownCast(m_compActor->GetMapper())) {
            mapper->SetInputData(rgba);
        }
        m_compImage = rgba;
    } else {
        m_compImage = nullptr;
        // The mapper holds its input: let the picture go with the last field.
        if (m_compActor)
            if (auto *mapper = vtkImageSliceMapper::SafeDownCast(m_compActor->GetMapper()))
                mapper->SetInputData(nullptr);
    }
    m_compositeOn = rgba != nullptr;
    m_actor->SetVisibility(m_compositeOn ? 0 : 1);
    if (m_compActor)
        m_compActor->SetVisibility(m_compositeOn ? 1 : 0);
    // The window draws the bars of the layers (VolumeColorbar, beside the picture); the pane's
    // own bar is the plane's alone and is not drawn next to them.
    if (m_bar)
        m_bar->setShown(m_colourBarWanted && !m_compositeOn);
    // The frame the pane fits is the picture's: a picture of another extent (a split or a
    // mirrored one) is framed again, one on the plane's own frame only moves the bars' gutter.
    double after[6] = { 0, 0, 0, 0, 0, 0 };
    if (vtkImageData *now = this->frameImage())
        now->GetBounds(after);
    bool same = true;
    for (int i = 0; i < 6; ++i)
        same = same && std::abs(before[i] - after[i]) < 1e-9;
    if (!same)
        this->fit(/*force=*/true);
    else if (wasOn != m_compositeOn)
        this->refitForLut();
}

vtkImageData *Pane2DView::frameImage() const
{
    if (m_compositeOn && m_compImage)
        return m_compImage;
    return m_source ? vtkImageData::SafeDownCast(m_source->GetOutputDataObject(0)) : nullptr;
}

vtkImageData *Pane2DView::imageData() const
{
    return m_source ? vtkImageData::SafeDownCast(m_source->GetOutputDataObject(0)) : nullptr;
}

double Pane2DView::rangeMin() const
{
    double r[2] = { 0., 0. };
    if (m_lut)
        m_lut->GetTableRange(r);
    return r[0];
}

double Pane2DView::rangeMax() const
{
    double r[2] = { 0., 0. };
    if (m_lut)
        m_lut->GetTableRange(r);
    return r[1];
}

void Pane2DView::setColorMapName(const QString &name)
{
    if (name.isEmpty() || name == m_colorMapName)
        return;
    m_colorMapName = name;
    m_lutInitialized = true;
    rebuildLut();
    this->refitForLut();   // range→colorbar gutter is re-measured in fit()
    emit lutChanged();
}

// Entering log: take the floor from the data rather than leaving LutScale to
// fall back on max x 1e-6, six fixed decades that spend most of the ramp below
// anything the image contains. rebuildLut() builds at the CURRENT table range,
// so the floor has to be in place before it runs.
//
// Returns false when log was asked for and the image has no positive values —
// the caller must then leave the scale alone.
//
// Called from the paths that can put the pane INTO log carrying a mode but no
// range: setScale(), applyLut() (how a linked pane adopts a stretch) and
// setColorMap() (how a slot adopts a newly mounted product). Not from
// adoptLutState(), which only records what LUTCustomizerDialog has already
// built — it derives its own positive floor, and re-anchoring would overwrite
// the range the user just chose in it.
//
// Only on the TRANSITION into log. Anchoring on every applyLut() would reset a
// lower bound the user had adjusted by hand whenever an unrelated colormap,
// gamma or invert change propagated in from a linked window.
bool Pane2DView::logFloor(double &floorOut) const
{
    auto *img = vtkImageData::SafeDownCast(m_source->GetOutputDataObject(0));
    floorOut = LutScale::sampledPositiveFloor(img);
    return floorOut > 0.0;
}

bool Pane2DView::anchorLogFloor(LutScale::Mode mode, bool force)
{
    if (mode != LutScale::Mode::Log)
        return true;
    // `force` is for the paths where the DATA changed rather than the mode: a
    // slot mounting a different product into a pane that is already logarithmic
    // needs a floor for the new image, and the transition guard alone would skip
    // it, leaving the blind fallback setImageData had to install.
    if (!force && m_scale == LutScale::Mode::Log)
        return true;
    double floorValue = 0.;
    if (!logFloor(floorValue)) {
        emit logScaleUnavailable();
        return false;
    }
    double cur[2] = { 0., 0. };
    m_lut->GetTableRange(cur);
    m_lut->SetTableRange(floorValue, std::max(cur[1], floorValue * (1.0 + 1e-6)));
    return true;
}

void Pane2DView::setScale(LutScale::Mode mode)
{
    if (mode == m_scale)
        return;
    if (!anchorLogFloor(mode))
        return;
    m_scale = mode;
    rebuildLut();
    this->refitForLut();
    emit lutChanged();
}

void Pane2DView::applyLut(const QString &name, LutScale::Mode scale, double gamma, bool invert)
{
    if (!anchorLogFloor(scale))
        return;
    if (!name.isEmpty())
        m_colorMapName = name;
    m_scale = scale;
    m_gamma = gamma;
    m_invert = invert;
    m_lutInitialized = true;
    rebuildLut();
    this->refitForLut();
    emit lutChanged();
}

void Pane2DView::resetLut(double lo, double hi, const QString &name, LutScale::Mode mode,
                          double gamma, bool clampOutliersTransparent)
{
    m_invert = false;   // before the table is built
    // The range goes in under the stretch the reset ends on, as a mount installs it
    // (setImageData): under a Log the pane was put in, a Min at or below zero is floored,
    // and the table built next would keep the floor. Into Log the stretch in force stays
    // until setColorMap, which takes the floor from the data.
    if (mode != LutScale::Mode::Log)
        m_scale = mode;
    // Range FIRST, then setColorMap — setColorMap rebuilds via LutScale::build at the
    // pane's current TableRange, so seeding the range first keeps the Log positive-
    // floor handling (a lo≤0 default would otherwise be mishandled).
    this->setRange(lo, hi);
    this->setColorMap(name, mode, gamma, clampOutliersTransparent);
    // Neither call draws a change of the map alone: setRange leaves an equal range as it
    // is and setColorMap is the silent seed setter.
    this->refitForLut();
    emit lutChanged();
}

void Pane2DView::adoptLutState(const QString &name, LutScale::Mode scale, double gamma)
{
    if (!name.isEmpty())
        m_colorMapName = name;
    m_scale = scale;
    m_gamma = gamma;
    m_lutInitialized = true;
    rebuildLut();          // the same table, inverted when the pane is
    this->refitForLut();   // range/colorbar may have changed in the dialog
    emit lutChanged();
}

void Pane2DView::setInvert(bool on)
{
    if (on == m_invert)
        return;
    m_invert = on;
    rebuildLut();
    this->refitForLut();
    emit lutChanged();
}

void Pane2DView::setRange(double lo, double hi)
{
    if (!std::isfinite(lo) || !std::isfinite(hi) || !(hi > lo))
        return;   // ignore non-finite / degenerate / inverted input (drag can overshoot)
    // Compare — and emit — the range that will actually be installed. Under a log
    // stretch of signed data the requested low end is floored, so testing the
    // request against the table would never match: the guard would never fire and
    // two linked panes would echo the same change at each other forever.
    const std::array<double, 2> eff = LutScale::rangeFor(m_scale, lo, hi);
    double cur[2] = { 0., 0. };
    m_lut->GetTableRange(cur);
    if (LutScale::sameRange(cur, eff))
        return;
    LutScale::setRange(m_lut, m_scale, lo, hi);   // authoritative — mapper + colorbar honor THIS
    m_lut->Modified();
    this->refitForLut();
    emit tableChanged();
    emit rangeChanged(eff[0], eff[1]);
}

void Pane2DView::cameraState(double focalXY[2], double &parallelScale) const
{
    auto *cam = m_renderer->GetActiveCamera();
    double f[3] = { 0., 0., 0. };
    cam->GetFocalPoint(f);
    focalXY[0] = f[0];
    focalXY[1] = f[1];
    parallelScale = cam->GetParallelScale();
}

void Pane2DView::setCameraState(const double focalXY[2], double parallelScale)
{
    if (!std::isfinite(focalXY[0]) || !std::isfinite(focalXY[1]) || !(parallelScale > 0.))
        return;
    // E-07/M7: RAII guard — don't echo cameraChanged back out (Linked-2D loop
    // guard); a throw during Render() must not wedge the flag true and silence
    // all future camera-change signals from this pane.
    QScopedValueRollback<bool> cameraGuard(m_applyingCamera, true);
    auto *cam = m_renderer->GetActiveCamera();
    double f[3] = { 0., 0., 0. }, p[3] = { 0., 0., 0. };
    cam->GetFocalPoint(f);
    cam->GetPosition(p);
    // Parallel projection looking straight down Z: pan = move focal + position x/y together;
    // zoom = parallel scale. Preserve the z components (camera distance/direction).
    f[0] = focalXY[0];
    f[1] = focalXY[1];
    p[0] = focalXY[0];
    p[1] = focalXY[1];
    cam->SetFocalPoint(f);
    cam->SetPosition(p);
    cam->SetParallelScale(parallelScale);
    // Not this pane's move: adopted before any frame shows it, so it is never sent back.
    m_cameraTracker.adopt(this->cameraPose());
    if (m_window)
        m_window->Render();
    // cameraGuard restores m_applyingCamera on scope exit (RAII).
}

LinkedCameraSync::Pose Pane2DView::cameraPose() const
{
    LinkedCameraSync::Pose pose;
    auto *cam = m_renderer ? m_renderer->GetActiveCamera() : nullptr;
    if (!cam)
        return pose;
    cam->GetPosition(pose.position.data());
    cam->GetFocalPoint(pose.focalPoint.data());
    cam->GetViewUp(pose.viewUp.data());
    pose.viewAngle = cam->GetViewAngle();
    pose.parallelScale = cam->GetParallelScale();
    return pose;
}

void Pane2DView::onCameraFrame()
{
    // The widget's resize reaches fit() before the render window has taken the new size, so
    // the fit can read the old one and leave the image where it was while the axes follow the
    // size just drawn (issue #747). The frame knows the size it drew: fit again when it is not
    // the size of the last fit. Out of the frame, as the fit renders.
    if (m_renderer) {
        const int *drawn = m_renderer->GetSize();
        if (drawn && m_refitGate.shouldRefit({ drawn[0], drawn[1] }, m_fitSize))
            QTimer::singleShot(0, this, [this]() { this->fit(false); });
    }
    const LinkedCameraSync::Pose pose = this->cameraPose();
    // Issue #362: this frame went out with the labels of the camera before it (they are
    // recomputed after the frame). Draw it again once the camera settles; the redraw is at the
    // same camera, so it asks for no other.
    if (m_overlayFollow.frame(pose) && m_overlayRedraw)
        m_overlayRedraw->start();
    if (!m_cameraTracker.frame(pose, m_applyingCamera))
        return;
    // Sent on the next turn of the event loop: a drag's burst of frames joins one send.
    QTimer::singleShot(0, this, [this]() {
        if (m_cameraTracker.takePending())
            emit this->cameraChanged();
    });
}

bool Pane2DView::cameraStateNormalized(double dataCenterXY[2], double &worldHeight) const
{
    // STEP6-P3: express the view independently of THIS pane's gutter — as the world point at the
    // data-area centre + the world height filling the data area. Cancels the colorbar-column
    // offset so a copy between different-gutter panes frames identically.
    if (!m_window || !m_renderer || !m_source)
        return false;
    const int *size = m_renderer->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0)
        return false;
    auto *image = this->frameImage();
    const double d = dpr();
    const auto gutter = this->gutter();
    const auto data = CubeGeom::dataAreaFor(size, image, gutter);
    return CubeGeom::readNormalizedCamera(m_renderer, data, dataCenterXY, worldHeight);
}

bool Pane2DView::viewFrame(int size[2], CubeGeom::ImageRect &area) const
{
    if (!m_window || !m_renderer || !m_source)
        return false;
    const int *rs = m_renderer->GetSize();
    if (!rs || rs[0] <= 0 || rs[1] <= 0)
        return false;
    auto *image = this->frameImage();
    area = CubeGeom::dataAreaFor(rs, image,
                                 this->gutter());
    size[0] = rs[0];
    size[1] = rs[1];
    return area.valid;
}

void Pane2DView::setCameraStateNormalized(const double dataCenterXY[2], double worldHeight)
{
    // STEP6-P3: inverse of cameraStateNormalized — convert the gutter-independent (data-centre,
    // world-height) view back to THIS pane's own focal + parallel scale using its own gutter.
    if (!m_window || !m_renderer || !m_source)
        return;
    if (!std::isfinite(dataCenterXY[0]) || !std::isfinite(dataCenterXY[1]) || !(worldHeight > 0.))
        return;
    const int *size = m_renderer->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0)
        return;
    auto *image = this->frameImage();
    const double d = dpr();
    const auto gutter = this->gutter();
    const auto data = CubeGeom::dataAreaFor(size, image, gutter);
    double focalXY[2] = { 0., 0. }, parScale = 0.;
    if (!CubeGeom::normalizedToFocalScale(size, data, dataCenterXY, worldHeight, focalXY, parScale))
        return;
    this->setCameraState(focalXY, parScale);   // reuse the echo-guarded focal/scale setter
}

void Pane2DView::setWcsContext(WcsContext ctx)
{
    m_wcs = std::move(ctx);
    this->invalidateOverlay(false);
}

void Pane2DView::invalidateOverlay(bool renderNow)
{
    // Force the overlay cache to recompute on the next render. The cache key is the
    // visible bounds, the viewport size and the camera; what the labels SAY (the
    // frame, the coordinate format) lives in the caller's closures and is not in the
    // key, so a change there has to come through here.
    m_overlayVisibleBounds = { std::numeric_limits<double>::quiet_NaN(),
                               std::numeric_limits<double>::quiet_NaN(),
                               std::numeric_limits<double>::quiet_NaN(),
                               std::numeric_limits<double>::quiet_NaN() };
    m_overlayViewportSize = { -1, -1 };
    // The overlay is rebuilt in the EndEvent observer, after the frame is drawn, so
    // rendering alone showed the new labels only one render later: rebuild first.
    if (renderNow && m_window) {
        this->updateWcsOverlay();
        m_window->Render();
    }
}

void Pane2DView::setColourBarShown(bool on)
{
    if (m_colourBarWanted == on)
        return;
    m_colourBarWanted = on;
    if (!m_bar)
        return;
    m_bar->setShown(on && !m_compositeOn);
    this->refitForLut();   // the gutter follows the bar; the zoom and pan stay
}

void Pane2DView::setBottomReserve(int logicalPx)
{
    if (m_bottomReserve == logicalPx)
        return;
    m_bottomReserve = logicalPx;
    // The bars stop above the channel strip too (the band every pane shares, #993).
    ColourBarColumn::setBottomReserve(m_widget, logicalPx);
    m_overlayViewportSize = { -1, -1 };
    this->fit(true);
}

void Pane2DView::setWcsAxesVisible(bool on)
{
    m_showWcsAxes = on;
    this->setOverlayVisible(on);
    m_overlayViewportSize = { -1, -1 };   // recompute (and re-decide each label) next frame
    this->fit(true);   // gutter collapses / expands with the axes, so re-fit + refresh
}

void Pane2DView::setInteractive(bool on)
{
    // §5.1: gating is done by the container swallowing non-active mouse events at the Qt
    // level — the interactor must stay ENABLED or QVTKOpenGLNativeWidget paints black.
    // Kept as a no-op hook so the container has a single call site if a future VTK build
    // lets us disable input without killing the render.
    Q_UNUSED(on);
}

int Pane2DView::barRoom() const
{
    if (!m_bar || !m_widget)
        return 0;
    m_bar->ensureCurrent();   // never a stale width: the labels follow the range
    return ColourBarColumn::roomIfFull(m_widget);
}

CubeGeom::ImageGutter Pane2DView::rawGutter() const
{
    const double d = dpr();
    CubeGeom::ImageGutter g = computeGutter(m_window, this->barRoom(), m_showWcsAxes, d, m_bottomReserve);
    // A pane too narrow for its bars: the Y axis labels keep their room, the bars
    // go slim, and only when even that does not fit do they give way (#682).
    const int *size = m_window ? m_window->GetSize() : nullptr;
    if (m_widget && size && size[0] > 0) {
        const double axisWanted = m_showWcsAxes ? CubeGeom::ImageGutter{}.left : 12.;
        const auto fit = ColourBarColumn::fitToPane(m_widget, size[0] / d, axisWanted, g.right / d);
        if (fit.override) {
            g.left = fit.left * d;
            g.right = fit.right * d;
        }
    }
    return g;
}

CubeGeom::ImageGutter Pane2DView::gutter() const
{
    const double d = dpr();
    const CubeGeom::ImageGutter g = this->rawGutter();
    // The image stands in the room left of the bars, which stay at the pane's right edge (#993);
    // down the pane, [image + bottom labels] has equal margins above and below (#846). Its edges
    // are what the overlay draws (visivo::axisReach, the numbers it places the labels and titles
    // with), not the room the gutter keeps for them; the channel bar's strip is left out.
    const bool yTitle = !this->yTitleHidden(g);
    const bool xTitle = !(m_bottomReserve > 0 && g.bottom - m_bottomReserve * d < 46. * d);
    // Measured on the overlay's actors once they have drawn; the estimate stands until then.
    const visivo::AxisReach reach = !m_showWcsAxes ? visivo::AxisReach{}
            : m_reach.bottom > 0.0 ? m_reach : visivo::axisReach(true, 0, yTitle, xTitle, d);
    // The margin to the channel slider is measured to its top edge.
    const double sliderTop = m_bottomReserve > 0
            ? std::max(0, m_bottomReserve - (ChannelOverlay::reservedHeight() - ChannelOverlay::sliderTopHeight()))
            : 0;
    return CubeGeom::centredDown(g, reach.bottom, reach.top, sliderTop * d);
}

QMargins Pane2DView::plotMargins() const
{
    const double d = dpr();
    const CubeGeom::ImageGutter g = this->gutter();
    if (m_overlayXAxis && m_overlayXAxis->GetVisibility() && m_overlayYAxis && m_window)
        return CubeWcs::axisMargins(m_overlayXAxis, m_overlayYAxis, m_window->GetSize(), g.right,
                                    d);
    return { static_cast<int>(g.left / d), static_cast<int>(g.top / d),
             static_cast<int>(g.right / d), 0 };
}

bool Pane2DView::yTitleHidden(const CubeGeom::ImageGutter &raw) const
{
    // A narrow pane squeezes the axis column (fitGutterToViewport): the numbers stay, the
    // rotated title would sit on top of them. Read from the gutter before centring moves it.
    return raw.left < 0.8 * CubeGeom::ImageGutter{}.left * dpr();
}

void Pane2DView::refitForLut()
{
    // A colour map, stretch, range or window/level change: the colour bar's label may have
    // changed width, which moves the gutter, and then only the frame moves: the zoom and pan
    // stay (fit with force would frame the whole image again). Drawn either way, for the colours.
    const auto before = std::make_tuple(m_fitSize, m_fitLeft, m_fitRight, m_fitBottom);
    this->fit(false);
    if (before == std::make_tuple(m_fitSize, m_fitLeft, m_fitRight, m_fitBottom) && m_window)
        m_window->Render();
}

void Pane2DView::fit(bool force, bool byUser)
{
    if (!m_window || !m_renderer)
        return;
    const int *size = m_renderer->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0)
        return;

    // The gutter (hence the data-area size) depends on the LUT range via the measured
    // colorbar column, so a range change must re-fit even at the same viewport (§3.0b).
    const auto gutter = this->gutter();
    const std::array<int, 2> viewport = { size[0], size[1] };
    if (!force && viewport == m_fitSize && gutter.right == m_fitRight
        && gutter.bottom == m_fitBottom && gutter.left == m_fitLeft)
        return;   // same geometry — do NOT touch the camera (the user may have zoomed)

    auto *image = this->frameImage();
    CubeGeom::ImageRect dataArea;
    // A resize or a relayout frames the whole image again only while the user has not zoomed or
    // panned (issue #1085); "r" does (byUser). With the same viewport and another gutter (a
    // colour bar label got wider) the zoom and pan stay too.
    if (byUser)
        m_fitted.forget();
    const bool gutterOnly = !force && m_fitSize[0] > 0 && viewport == m_fitSize;
    CubeGeom::ImageGutter before = gutter;
    before.left = m_fitLeft;
    before.right = m_fitRight;
    before.top = m_fitTop;
    before.bottom = m_fitBottom;
    const bool didFit = CubeGeom::fitImageInGutterUnlessZoomed(
            m_renderer, image, gutter, gutterOnly ? &before : nullptr, m_fitted, &dataArea);
    if (didFit) {
        m_fitSize = viewport;
        m_fitRight = gutter.right;
        m_fitBottom = gutter.bottom;
        m_fitLeft = gutter.left;
        m_fitTop = gutter.top;
    }

    // Invalidate the overlay cache so the next EndEvent recomputes.
    this->invalidateOverlay(false);
    // A fit is not the user's move: its frame is not sent to the linked views (issue #358).
    if (didFit && !byUser)
        m_cameraTracker.refit(this->cameraPose());
    m_window->Render();
    // STEP6-P2: a fit() re-letterboxes to this pane's own bounds, discarding any shared Linked-2D
    // zoom/pan. Tell the window so it can re-assert the shared camera on a linked receiver. Guarded
    // by m_applyingCamera so a re-assert's own fit (if any) can't recurse.
    if (didFit && !byUser && !m_applyingCamera)
        emit this->fitted();
}

void Pane2DView::updateWcsOverlay()
{
    if (!m_overlayInitialized || !m_window || !m_renderer)
        return;
    if (!m_overlayXAxis || !m_overlayYAxis || !m_overlayXTitle || !m_overlayYTitle)
        return;

    auto *imageData = this->frameImage();

    // Visibility is decided below, per actor (the leftmost x label, crowded labels,
    // a title with no room): switching everything on here and then returning on an
    // unchanged camera undid those choices on every frame.
    if (!m_showWcsAxes || !imageData) {
        this->setOverlayVisible(false);
        return;
    }
    // If the caller never supplied WCS closures, skip the overlay gracefully — but
    // hide the actors first so no stale axes/ticks linger from a previous context.
    if (!m_wcs.voxelToWcs || !m_wcs.axisTitle || !m_wcs.formatCoord) {
        this->setOverlayVisible(false);
        return;
    }

    this->ensureOverlayTickActors();
    if (m_overlayXTicks.size() < static_cast<std::size_t>(kOverlayTickCount)
        || m_overlayYTicks.size() < static_cast<std::size_t>(kOverlayTickCount))
        return;

    const auto visible = CubeGeom::computeVisibleImageBounds2D(m_renderer, imageData);
    if (!visible.valid) {
        // Nothing of the image is on screen: hide every overlay actor (axes, titles
        // AND ticks) so none linger from the last valid frame.
        this->setOverlayVisible(false);
        return;
    }

    const int *size = m_renderer->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0)
        return;

    const std::array<double, 4> visibleBounds = { visible.xmin, visible.xmax, visible.ymin,
                                                  visible.ymax };
    const std::array<int, 2> viewportSize = { size[0], size[1] };
    // Camera MTime is part of the key: a pan/zoom that keeps the full image visible
    // leaves visibleBounds unchanged but moves the projected axis rect.
    const unsigned long camMTime = m_renderer->GetActiveCamera()->GetMTime();
    if (visibleBounds == m_overlayVisibleBounds && viewportSize == m_overlayViewportSize
        && camMTime == m_overlayCameraMTime)
        return;
    m_overlayVisibleBounds = visibleBounds;
    m_overlayViewportSize = viewportSize;
    m_overlayCameraMTime = camMTime;
    emit this->axesLaidOut();   // connected queued: after the lines below have placed them

    const double d = dpr();
    const auto gutter = this->gutter();
    // The axes run along the image as it is on screen, the same frame as the cube
    // and image viewers (CubeGeom::axisFrameFor), at the CURRENT viewport size (§2.7).
    const auto frame = CubeGeom::axisFrameFor(size, m_renderer->GetActiveCamera(), imageData,
                                              gutter, 16.);
    if (!frame.valid) {
        this->setOverlayVisible(false);
        return;
    }
    const double axisX = frame.left;
    const double xRight = frame.right;
    const double yTop = frame.top;
    const double bottomMargin = frame.bottom;

    CubeWcs::configureAxisActor(m_overlayXAxis, axisX, bottomMargin, xRight, bottomMargin);
    CubeWcs::configureAxisActor(m_overlayYAxis, axisX, yTop, axisX, bottomMargin);
    m_overlayXAxis->SetTitle("");
    m_overlayXTitle->SetInput(m_wcs.axisTitle(0).toStdString().c_str());
    // Titles travel with their axis (§2.7).
    m_overlayXTitle->SetDisplayPosition(
            static_cast<int>((axisX + xRight) / 2.),
            static_cast<int>(std::max(bottomMargin - visivo::kXTitleOffset * d, 10. * d)));
    m_overlayYAxis->SetTitle("");
    m_overlayYTitle->SetInput(m_wcs.axisTitle(1).toStdString().c_str());
    m_overlayYTitle->SetDisplayPosition(static_cast<int>(std::max(axisX - visivo::kYTitleOffset * d, 12. * d)),
                                        static_cast<int>((bottomMargin + yTop) / 2.));

    // The frame's ends carry the image coordinates under them, panned, zoomed or fitted.
    const double rxMin = frame.xmin;
    const double rxMax = frame.xmax;
    const double ryMin = frame.ymin;
    const double ryMax = frame.ymax;
    bool xOk = false;
    bool yOk = false;
    const double xMin = m_wcs.voxelToWcs(0, rxMin, &xOk);
    const double xMax = m_wcs.voxelToWcs(0, rxMax, &xOk);
    const double yMin = m_wcs.voxelToWcs(1, ryMin, &yOk);
    const double yMax = m_wcs.voxelToWcs(1, ryMax, &yOk);
    m_overlayXAxis->SetRange(xOk ? xMin : rxMin, xOk ? xMax : rxMax);
    m_overlayYAxis->SetRange(yOk ? yMax : ryMax, yOk ? yMin : ryMin);
    m_overlayXAxis->LabelVisibilityOff();
    m_overlayYAxis->LabelVisibilityOff();
    m_overlayXAxis->VisibilityOn();
    m_overlayYAxis->VisibilityOn();
    // A narrow pane squeezes the axis column (fitGutterToViewport): the numbers
    // stay, the rotated title would sit on top of them.
    const bool narrowAxis = this->yTitleHidden(this->rawGutter());
    // A short pane above a channel bar: the title would land on the bar.
    const bool shortAxis = m_bottomReserve > 0 && bottomMargin - m_bottomReserve * d < 46. * d;
    m_overlayXTitle->SetVisibility(!shortAxis);
    m_overlayYTitle->SetVisibility(!narrowAxis);

    const bool hasCelestial = m_wcs.hasCelestial && m_wcs.hasCelestial();
    // Ticks in the display frame: paired conversion when the caller provides it.
    const auto frameAt = [&](double vx, double vy, double &fx, double &fy, bool &okX, bool &okY) {
        fx = m_wcs.voxelToWcs(0, vx, &okX);
        fy = m_wcs.voxelToWcs(1, vy, &okY);
        if (okX && okY && hasCelestial && m_wcs.voxelToFrame) {
            double gx = fx, gy = fy;
            if (m_wcs.voxelToFrame(vx, vy, gx, gy)) {
                fx = gx;
                fy = gy;
            }
        }
    };
    double spanX = visivo::axisTickSpan(xMin, xMax, hasCelestial);
    double spanY = std::fabs(yMax - yMin);
    if (m_wcs.voxelToFrame && hasCelestial) {
        double fx0 = 0., fy0 = 0., fx1 = 0., fy1 = 0.;
        bool a = false, b = false, c = false, e = false;
        // Each axis along its own edge, as its ticks are read below.
        double fxTop = 0., fyRight = 0.;
        bool f = false, g = false;
        frameAt(rxMin, ryMin, fx0, fy0, a, b);
        frameAt(rxMax, ryMin, fx1, fyRight, c, e);
        frameAt(rxMin, ryMax, fxTop, fy1, f, g);
        if (a && b && c && e && f && g) {
            spanX = visivo::axisTickSpan(fx0, fx1, true);
            spanY = std::fabs(fy1 - fy0);
        }
    }
    int yLabelChars = 0;
    for (int i = 0; i < kOverlayTickCount; ++i) {
        const double t = kOverlayTickCount == 1
                ? 0.0
                : static_cast<double>(i) / static_cast<double>(kOverlayTickCount - 1);
        // The x axis is read along the bottom edge and the y axis along the
        // left one, where they are drawn; read on the diagonal, a Galactic
        // latitude axis over an equatorial cube printed the latitude of points
        // far from it (WcsAxisTicks.h).
        const visivo::AxisVoxel atX = visivo::xAxisTickVoxel(t, rxMin, rxMax, ryMin);
        const visivo::AxisVoxel atY = visivo::yAxisTickVoxel(t, ryMin, ryMax, rxMin);
        bool tickXOk = false;
        bool tickYOk = false;
        double frameX = 0.0;
        double frameY = 0.0;
        double unusedX = 0.0;
        double unusedY = 0.0;
        frameAt(atX.x, atX.y, frameX, unusedY, tickXOk, tickYOk);
        frameAt(atY.x, atY.y, unusedX, frameY, tickXOk, tickYOk);
        // NOTE on frames: the original moment overlay does a PAIRED celestial
        // conversion (convertRemoteCelestialCoordinates(x,y,...)) because e.g.
        // FK5<->Galactic mixes both axes. This class's required API is per-axis
        // (voxelToWcs/formatCoord take one axis), so the caller MUST supply closures
        // that already return values in the final display frame — this view cannot
        // re-project across axes. hasCelestial is exposed for callers/formatters that
        // want to branch on it; the tick loop itself needs no cross-axis mixing.
        (void)hasCelestial;
        const auto x = static_cast<std::size_t>(i);
        // The axis' WCS span (in the display frame, above) lets the formatter use enough
        // decimals for THIS zoom (a 0.007° moment field must not print "47.21" on every
        // tick) (b).
        m_overlayXTicks[x]->SetInput(m_wcs.formatCoord(0, frameX, spanX).toStdString().c_str());
        m_overlayXTicks[x]->SetDisplayPosition(static_cast<int>(axisX + t * (xRight - axisX)),
                                               static_cast<int>(bottomMargin - visivo::kXTickOffset * d));
        const QString yLabel = m_wcs.formatCoord(1, frameY, spanY);
        yLabelChars = std::max(yLabelChars, int(yLabel.size()));
        m_overlayYTicks[x]->SetInput(yLabel.toStdString().c_str());
        m_overlayYTicks[x]->SetDisplayPosition(
                static_cast<int>(axisX - visivo::kYTickGap * d),
                static_cast<int>(bottomMargin + t * (yTop - bottomMargin)));
        m_overlayYTicks[x]->VisibilityOn();
    }
    // Drop the leftmost x label (corner collision with the bottom y label) and keep
    // only as many of the others as fit side by side (#544).
    CubeWcs::thinXTickLabels(m_renderer, m_overlayXTicks, xRight - axisX, d, /*skipFirst=*/true);
    // Zoomed out, the picture is short: only the y labels that do not overlap (#1079).
    CubeWcs::thinYTickLabels(m_renderer, m_overlayYTicks, yTop - bottomMargin, d);
    // The y title clears the tick labels, whatever their precision.
    m_overlayYTitle->SetDisplayPosition(
            static_cast<int>(visivo::yAxisTitleX(axisX, axisX - visivo::kYTitleOffset * d, 12. * d, yLabelChars,
                                                 visivo::kYLabelCharWidth * d, visivo::kYTickGap * d)),
            static_cast<int>((bottomMargin + yTop) / 2.));
    // What the axes now draw beyond the picture, read from the actors: the plot block is
    // centred on it (#846). The layout follows once it changed, not from inside this render.
    const visivo::AxisReach reach = CubeWcs::measureAxesReach(
            m_renderer, m_overlayXTicks, m_overlayYTicks, m_overlayXTitle, m_overlayYTitle, axisX,
            bottomMargin, yTop);
    if (visivo::axisReachMoved(m_reach, reach)) {
        m_reach = reach;
        QMetaObject::invokeMethod(this, &Pane2DView::refitForLut, Qt::QueuedConnection);
    }
}

void Pane2DView::setOverlayPath(const std::vector<std::array<double, 2>> &pixels)
{
    setOverlayPaths(pixels.size() >= 2 ? std::vector<std::vector<std::array<double, 2>>>{ pixels }
                                       : std::vector<std::vector<std::array<double, 2>>>{});
}

void Pane2DView::setOverlayPaths(const std::vector<std::vector<std::array<double, 2>>> &paths)
{
    if (!m_pathActor || paths == m_pathShown)
        return;
    m_pathShown = paths;
    m_pathPoints->Reset();
    m_pathCells->Reset();
    vtkIdType next = 0;
    bool any = false;
    for (const auto &pixels : paths) {
        if (pixels.size() < 2)
            continue;
        any = true;
        m_pathCells->InsertNextCell(static_cast<vtkIdType>(pixels.size()));
        for (const auto &p : pixels) {
            m_pathPoints->InsertNextPoint(p[0], p[1], 0.0);
            m_pathCells->InsertCellPoint(next++);
        }
    }
    m_pathPoints->Modified();
    m_pathCells->Modified();
    m_pathData->Modified();
    m_pathActor->SetVisibility(any);
    render();
}

void Pane2DView::render()
{
    if (m_window)
        m_window->Render();
}
