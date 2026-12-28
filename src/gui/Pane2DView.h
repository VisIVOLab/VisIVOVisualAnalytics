#ifndef Pane2DView_h
#define Pane2DView_h

// Pane2DView — a DISPLAY-ONLY 2-D image view (one moment / product map) suitable
// for mounting into a workspace pane. Modelled on vtkWindowCube::setupMomentRenderer()
// and its WCS-overlay machinery, but stripped of ALL interactive overlays (probe,
// region, PV, catalogue, beam, contours, noise preview) and fully decoupled from
// vtkWindowCube: the WCS axis/label math is supplied by the caller via closures.
//
// Geometry (gutter/fit/colorbar) reuses the shared CubeGeom helpers; the overlay
// actors are configured with the shared CubeWcs helpers, so this view lays out and
// labels its data area identically to the moment pane.

#include <QMargins>
#include <QObject>
#include <QPointer>
#include <QString>

#include <array>
#include <functional>
#include <limits>
#include <vector>

#include <vtkLookupTable.h>
#include <vtkRenderer.h>
#include <vtkSmartPointer.h>

#include "CubeViewportGeometry.h"
#include "LinkedCameraSync.h"
#include "ViewportRefitGate.h"
#include "LutScale.h"
#include "WcsAxisTicks.h"

class QTimer;
class QWidget;
class QVTKOpenGLNativeWidget;
class vtkActor;
class vtkCellArray;
class vtkPoints;
class vtkPolyData;

class vtkImageData;
class vtkTextProperty;
class vtkGenericOpenGLRenderWindow;
class vtkRenderer;
class vtkTrivialProducer;
class vtkImageMapToColors;
class vtkLookupTable;
class vtkImageSliceMapper;
class vtkImageSlice;
class LutColourBar;
class vtkAxisActor2D;
class vtkTextActor;
class vtkCallbackCommand;

class Pane2DView : public QObject
{
    Q_OBJECT
public:
    // Everything the WCS axis/label math needs, captured as closures so the class is
    // fully decoupled from vtkWindowCube. All are dataset-level (channel-independent).
    struct WcsContext
    {
        std::function<double(int axis, double voxelIndex, bool *ok)> voxelToWcs;
        std::function<bool()> hasCelestial;
        std::function<QString(int axis)> axisTitle;
        // axisSpan (in the axis' WCS units, e.g. degrees) lets the formatter pick enough
        // precision that adjacent ticks never print the SAME label on a tiny field ((b)).
        std::function<QString(int axis, double value, double axisSpan)> formatCoord;
        // Pixel (x, y) → coordinates in the DISPLAY frame, both at once. A frame
        // change (FK5 ↔ Galactic, …) mixes the two axes, so the per-axis
        // voxelToWcs alone gives native values under a frame's title. When set,
        // ticks use this; when unset, the native per-axis values.
        std::function<bool(double vx, double vy, double &fx, double &fy)> voxelToFrame;
    };

    explicit Pane2DView(QObject *parent = nullptr);
    ~Pane2DView() override;

    QVTKOpenGLNativeWidget *widget() const;                 // the mountable Qt widget
    vtkRenderer *renderer() const { return m_renderer; }
    // `destScale` is the mode the pane is ABOUT to be put in, when the caller
    // follows this with setColorMap(). It matters because the range is installed
    // here and read back by rebuildLut(): installed under the pane's OLD mode, a
    // negative minimum would be floored away before the new (linear) product
    // ever saw it. Omit it when only the pixels change.
    void setImageData(vtkImageData *img, double lo, double hi,
                      std::optional<LutScale::Mode> destScale = std::nullopt);
    void setColorMap(const QString &name, LutScale::Mode mode, double gamma,
                     bool clampOutliersTransparent);
    /// Above the colour bar: the quantity and its unit (a simulation's variable, #798); empty: none.
    void setBarTitle(const QString &title);
    void setWcsContext(WcsContext ctx);
    /// Redraw the axes labels at the next render (or now): call it when the frame or
    /// the coordinate format the WcsContext closures answer with has changed.
    void invalidateOverlay(bool renderNow);
    void setWcsAxesVisible(bool on);
    /// Keep @p logicalPx free below the axes (a channel bar sits there).
    void setBottomReserve(int logicalPx);
    /// fit() for a change of the colours: a wider colour bar label moves the frame, not the view.
    void refitForLut();
    /// gutter→fit→colorbar→overlay→render. @p byUser (Shift+R): the user's move, sent to the
    /// linked views; the shared view is not put back.
    void fit(bool force = true, bool byUser = false);
    /// The pane is given another picture: the next fit frames it whole, whatever zoom or pan
    /// the last one was left with (a plain resize keeps those, issue #1085).
    void forgetFittedView() { m_fitted.forget(); }
    // §5.1: the interactor is LIVE only on the active pane, flipped in the activation
    // slot (not per-event) so no VTK observer ever sees a stray hover on an idle pane.
    void setInteractive(bool on);

    // ── §5.2/§5.3: per-pane LUT state the DISPLAY dock drives ──────────────────
    vtkLookupTable *lookupTable() const { return m_lut; }  // for the LUT customizer (Edit)
    vtkImageData *imageData() const;                        // the pane's current image
    /// An RGBA picture of several fields (Add Field on a pane, FieldComposite.h) drawn in place
    /// of the plane; null puts the plane back. The picture is on the plane's frame, or on a
    /// split or mirrored one (the pane is framed again then). The pane's own colour bar is
    /// hidden while it is on: the window draws one bar per layer beside the picture.
    void setComposite(vtkImageData *rgba);
    bool hasComposite() const { return m_compositeOn; }
    /// The window's View > Colour Bars switch for this pane's own bar; the picture takes the
    /// bar's room when it is off (#1084).
    void setColourBarShown(bool on);
    /// What the pane frames and labels its axes on: the picture when one is on, else the plane.
    vtkImageData *frameImage() const;
    QString colorMapName() const { return m_colorMapName; }
    LutScale::Mode scale() const { return m_scale; }
    double gamma() const { return m_gamma; }
    bool invert() const { return m_invert; }
    bool clampOutliers() const { return m_clampOutliers; }

    /// A polyline drawn over the image, in its pixel coordinates (the PV path, shown
    /// on every map of the same field). Empty = hidden. Renders.
    void setOverlayPath(const std::vector<std::array<double, 2>> &pixels);
    /// Several polylines at once (one per PV whose path is on view). Same actor and look.
    void setOverlayPaths(const std::vector<std::vector<std::array<double, 2>>> &paths);
    void render();
    double rangeMin() const;
    double rangeMax() const;
    bool lutInitialized() const { return m_lutInitialized; }  // §5.3: don't re-seed on recompute

    void setColorMapName(const QString &name);             // rebuild m_lut at the current range
    void setScale(LutScale::Mode mode);
    // §5.2: adopt state AFTER an external editor (the LUT customizer) mutated m_lut in
    // place — store name/scale/gamma so getters + Linked propagation aren't stale. The table
    // is built again over the range the editor left, or its Apply would drop this pane's
    // Invert, which the editor knows nothing of.
    void adoptLutState(const QString &name, LutScale::Mode scale, double gamma);
    // §5.5: apply a full colormap state (name+scale+gamma+invert) in ONE rebuild — used
    // by Linked propagation so a Power-stretch gamma follows the peers too.
    void applyLut(const QString &name, LutScale::Mode scale, double gamma, bool invert);
    /// Reset (§5.4): the product's range, map and stretch, not inverted, drawn at once (#1139).
    /// @p mode may differ from the stretch in force: the pane ends as a mount would leave it.
    void resetLut(double lo, double hi, const QString &name, LutScale::Mode mode, double gamma,
                  bool clampOutliersTransparent);
    void setInvert(bool on);
    void setRange(double lo, double hi);                   // authoritative TableRange → colorbar
    /// Asked at a Shift+left press (#855): false while a tool of the owning window is armed on
    /// the pane, so the press goes to the tool and does not pan as well. Unset: Shift pans.
    void setShiftPanAllowed(std::function<bool()> allowed) { m_shiftPanAllowed = std::move(allowed); }

    // Linked 2D: read/write the pan+zoom of the parallel camera (world focal x/y + parallel
    // scale). setCameraState adopts the camera it sets, so cameraChanged is not emitted for it.
    void cameraState(double focalXY[2], double &parallelScale) const;
    void setCameraState(const double focalXY[2], double parallelScale);

    // STEP6-P3: gutter-INDEPENDENT view state — the world point shown at the DATA-AREA centre
    // and the world height that fills the data area. Unlike the raw focal/scale above, this
    // cancels each pane's own colorbar gutter, so copying it between panes with different LUT
    // ranges (hence different gutters) frames the SAME feature at the SAME zoom. Returns false
    // if the geometry isn't ready (no image / zero data area). setCameraStateNormalized is
    // echo-guarded like setCameraState.
    bool cameraStateNormalized(double dataCenterXY[2], double &worldHeight) const;
    /// The viewport size and the data area inside it (device px), for converting the normalized
    /// view to the viewport's (LinkedViewFrame.h). False before the pane has an image.
    bool viewFrame(int size[2], CubeGeom::ImageRect &area) const;
    void setCameraStateNormalized(const double dataCenterXY[2], double worldHeight);

    /// The room left and right of the image (axis labels, colour bar), logical px: what a
    /// label laid over the pane stays clear of.
    QMargins plotMargins() const;

signals:
    void rangeChanged(double lo, double hi);

    /// Emitted instead of switching when a log stretch was asked for on an image
    /// with no positive values. The pane keeps its current scale; the window
    /// decides how to tell the user.
    void logScaleUnavailable();   // pane's range changed (drag or dock) → dock syncs
    void lutChanged();                          // colormap / scale / invert changed → strip + Linked
    /// The table, or the pixels it colours, were rewritten, by any path (the silent seed
    /// setters too): an editor open on the pane binds again (#1130). Not for Linked.
    void tableChanged();
    void cameraChanged();                       // camera moved, not by a fit → Linked-2D propagate
    void fitted();                              // fit() re-letterboxed → Linked-2D may re-assert
    void axesLaidOut();                         // the WCS axes moved (plotMargins)

private:
    int barRoom() const;                                    // logical px the colour bars need (#682)
    CubeGeom::ImageGutter rawGutter() const;                // the room the bars and axes keep, narrow panes fitted
    CubeGeom::ImageGutter gutter() const;                   // rawGutter() moved to centre the plot block (#846)
    bool yTitleHidden(const CubeGeom::ImageGutter &raw) const;
    void updateWcsOverlay();                             // EndEvent target; uses m_wcs
    void onCameraFrame();                                   // EndEvent target; Linked-2D send
    LinkedCameraSync::Pose cameraPose() const;
    void rebuildLut();                                      // §5.2: apply name+scale+invert at range
    void ensureOverlayTickActors();
    void setOverlayVisible(bool visible);
    double dpr() const;

    // QPointer so it auto-nulls if the mounting pane deletes the widget before us.
    QPointer<QVTKOpenGLNativeWidget> m_widget;              // owned by Qt parent once mounted
    vtkSmartPointer<vtkGenericOpenGLRenderWindow> m_window;
    vtkSmartPointer<vtkRenderer> m_renderer;

    vtkSmartPointer<vtkTrivialProducer> m_source;
    vtkSmartPointer<vtkImageMapToColors> m_colors;
    vtkSmartPointer<vtkLookupTable> m_lut;
    vtkSmartPointer<vtkImageSliceMapper> m_mapper;
    vtkSmartPointer<vtkImageSlice> m_actor;
    vtkSmartPointer<vtkImageSlice> m_compActor;   ///< the fields' picture (setComposite)
    vtkSmartPointer<vtkImageData> m_compImage;
    bool m_compositeOn{ false };
    bool m_colourBarWanted{ true };   ///< setColourBarShown
    LutColourBar *m_bar{ nullptr };   ///< the colour bar in the right gutter (#682)
    vtkSmartPointer<vtkPoints> m_pathPoints;
    vtkSmartPointer<vtkCellArray> m_pathCells;
    vtkSmartPointer<vtkPolyData> m_pathData;
    vtkSmartPointer<vtkActor> m_pathActor;
    std::vector<std::vector<std::array<double, 2>>> m_pathShown;   ///< skip re-renders of the same paths

    // WCS overlay actors (x/y axis lines, x/y titles, per-tick label vectors).
    vtkSmartPointer<vtkAxisActor2D> m_overlayXAxis;
    vtkSmartPointer<vtkAxisActor2D> m_overlayYAxis;
    vtkSmartPointer<vtkTextActor> m_overlayXTitle;
    vtkSmartPointer<vtkTextActor> m_overlayYTitle;
    std::vector<vtkSmartPointer<vtkTextActor>> m_overlayXTicks;
    std::vector<vtkSmartPointer<vtkTextActor>> m_overlayYTicks;

    std::function<bool()> m_shiftPanAllowed;
    vtkSmartPointer<vtkCallbackCommand> m_endObserver;
    // Issue #358: the camera is sent to the linked views when a drawn frame shows it moved,
    // whatever moved it (wheel, drag, Shift+R). fit() and setCameraState() adopt the camera they
    // set, so a refit or a camera taken from a linked view is never sent.
    vtkSmartPointer<vtkCallbackCommand> m_cameraObserver;   // render window EndEvent
    unsigned long m_camTagFrame{ 0 };                       // observer tag (removed in dtor)
    LinkedCameraSync::Tracker m_cameraTracker;
    bool m_applyingCamera{ false };                          // Linked-2D echo guard
    // Issue #362: the axis labels are recomputed after a frame is drawn, so a frame that moved the
    // camera is drawn once more when the camera settles (onCameraFrame), whatever moved it.
    LinkedCameraSync::OverlayFollow m_overlayFollow;
    QTimer *m_overlayRedraw{ nullptr };                      // child of this (Qt-owned)

    WcsContext m_wcs;
    bool m_showWcsAxes{ true };
    bool m_overlayInitialized{ false };

    // §5.2/§5.3: per-pane LUT state (authoritative on the pane, not re-read from the
    // shared product cache on every mount — so two panes on the same product can differ).
    QString m_colorMapName;
    /// Anchors the log floor from the data before a switch to Mode::Log; false
    /// when the image has no positive values, in which case the caller must
    /// leave the scale as it is. See the definition for why every path that
    /// assigns m_scale goes through it.
    bool anchorLogFloor(LutScale::Mode mode, bool force = false);

    /// The sampled log floor for the image currently in the pipeline; false when
    /// the image has no positive values and a log stretch is meaningless.
    bool logFloor(double &floorOut) const;

    LutScale::Mode m_scale{ LutScale::Mode::Linear };
    double m_gamma{ 2.0 };
    bool m_clampOutliers{ false };
    bool m_invert{ false };
    bool m_lutInitialized{ false };

    // fit cache (see vtkWindowCube::layout2dPaneFor)
    std::array<int, 2> m_fitSize{ -1, -1 };
    CubeGeom::FittedView m_fitted;
    visivo::ViewportRefitGate m_refitGate;   ///< asks for a fit when a frame draws at a new size
    double m_fitRight{ -1. };
    double m_fitBottom{ -1. };
    double m_fitLeft{ -1. };   ///< left and top of the last fit's gutter (to read the zoom back)
    double m_fitTop{ -1. };
    visivo::AxisReach m_reach;   ///< what the axes draw beyond the picture, measured (device px; bottom 0: not yet)
    int m_bottomReserve{ 0 };   ///< logical px kept free at the bottom (channel bar)

    // overlay cache (see vtkWindowCube::updateMomentWcsOverlay)
    std::array<double, 4> m_overlayVisibleBounds{ std::numeric_limits<double>::quiet_NaN(),
                                                  std::numeric_limits<double>::quiet_NaN(),
                                                  std::numeric_limits<double>::quiet_NaN(),
                                                  std::numeric_limits<double>::quiet_NaN() };
    std::array<int, 2> m_overlayViewportSize{ -1, -1 };
    unsigned long m_overlayCameraMTime{ 0 };
};

#endif  // Pane2DView_h
