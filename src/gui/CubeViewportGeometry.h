#ifndef CubeViewportGeometry_h
#define CubeViewportGeometry_h

// Shared viewport-geometry helpers extracted verbatim from vtkWindowCube.cpp.
// Free functions (no class state) used by multiple overlays — catalogue,
// slice/moment WCS overlays, isosurface clipping — so they live in one place.

#include "CameraFraming.h"
#include "LinkedCameraSync.h"

#include <vtkSmartPointer.h>

#include <array>
#include <optional>
#include <utility>

class vtkActor2D;
class vtkCamera;
class vtkImageData;
class vtkRenderWindow;
class vtkRenderer;

namespace CubeGeom {

struct VisibleImageBounds2D
{
    bool valid{ false };
    double xmin{ 0. };
    double xmax{ 0. };
    double ymin{ 0. };
    double ymax{ 0. };
};

// Distance between two integer pixel coordinates, and the click tolerance used
// to decide a polygon ROI has been closed. Shared by the probe + region code.
inline constexpr double polygonClosureTolerance = 3.0;
double distance2d(const std::array<int, 2> &a, const std::array<int, 2> &b);

bool validBounds(const double bounds[6]);
bool displayPointToWorld(vtkRenderer *renderer, double x, double y, double z, double world[3]);
bool intersectLineWithBounds(const double p0[3], const double p1[3], const double bounds[6],
                             double entry[3], double exit[3]);
bool computeViewportIntersectionBounds(vtkRenderer *renderer, vtkRenderWindow *window,
                                       const double cubeBounds[6], double bounds[6]);
/// The part of the image the camera shows. With @p clampToImage false it is the
/// whole camera rectangle, the image or not (the WCS axes of the image viewer run
/// along the frame of the view, issue #575); every other caller keeps the clamp.
VisibleImageBounds2D computeVisibleImageBounds2D(vtkRenderer *renderer, vtkImageData *imageData,
                                                 bool clampToImage = true);
bool pointInVisibleBounds(const std::array<double, 2> &point, const VisibleImageBounds2D &visible);

// Pixel gutter reserved around the 2-D data area for WCS ticks, axis titles and
// the colorbar. `left` is the x of the y-axis line (tick labels sit to its left);
// `right` holds the colorbar + its value labels. All in DEVICE pixels once
// imageGutter() has scaled the authored (logical) numbers by the dpr.
struct ImageGutter
{
    double left{ 136. };
    double right{ 116. };   // overwritten with the measured colorbar column
    double bottom{ 58. };
    double top{ 28. };
};

/// Where the fitted image landed, in display pixels — the DATA AREA, which is
/// the gutter's inner box minus the letterbox. Everything that annotates the
/// data (colorbar, WCS axes, ticks) aligns to this, never to the inner box.
struct ImageRect
{
    bool valid{ false };
    double x{ 0. };
    double y{ 0. };
    double width{ 0. };
    double height{ 0. };
};

/// The gutter in force for the 2-D panes. Collapses to a thin inset when the WCS
/// overlay is off, but always keeps room for the colorbar. All fields are in DEVICE
/// pixels: @p dpr scales the authored (logical) margins, and @p rightGutter is the
/// caller-measured colorbar-column width (already device px), clamped so a
/// pathological unit (Moment 0 ~1e4) cannot eat the pane (§3.0b).
ImageGutter imageGutter(bool wcsAxesVisible, double rightGutter = 0., double dpr = 1.);

/// @p g shrunk for a small viewport (device px): the margins never take more than
/// half the width or 40 % of the height, scaled down together, so an image in a
/// narrow pane (a 4-pane layout) keeps room instead of a sliver between fixed
/// axis and colour-bar columns. Unchanged when the viewport has room.
ImageGutter fitGutterToViewport(ImageGutter g, const int size[2]);

/// fitGutterToViewport() for a viewport whose bottom @p reserve device pixels are
/// covered by a widget (the channel bar): the margins are fitted to the rest and
/// the reserve is added whole, so a short pane shrinks the axes, not the room
/// kept for the bar.
ImageGutter fitGutterWithBottomReserve(ImageGutter g, const int size[2], double reserve);

/// @p g moved down so that the image it frames stands at the middle of [image + bottom labels]
/// with equal margins above and below (#846). The block's edges are what is DRAWN beyond the
/// image (@p labelsBottom, @p labelsTop: device px, from visivo::axisReach), not the room the
/// gutter reserves for them; @p bottomReserve is a control along the pane's bottom, counted in
/// g.bottom and left out of the centring. Across, the image stays centred in the room between
/// the axis column and the colour bars (the bars stand at the pane's edge, #993). Same size of
/// box, moved: the zoom area does not change.
ImageGutter centredDown(ImageGutter g, double labelsBottom, double labelsTop, double bottomReserve);

/// Where an aspect-preserved image lands inside the gutter, for a GIVEN viewport
/// size. Pure — no renderer state, no caching. Both the camera fit and the WCS
/// overlays call this, so they cannot disagree about where the data is (§2.7).
ImageRect dataAreaFor(const int size[2], vtkImageData *image, const ImageGutter &g);

/// The frame the WCS axes are drawn in, for ANY camera (fitted, panned or
/// zoomed): the part of the image that is on screen, in display pixels, kept
/// inside the room the gutter leaves for labels, and the image coordinate under
/// each edge. Both 2-D viewers lay their axes along it, so a tick always reads
/// the coordinate beneath it. With the fitted camera it is dataAreaFor() and
/// the image's own bounds.
struct AxisFrame
{
    bool valid{ false };   ///< false when under @c minExtent pixels of the image are on screen
    double left{ 0. };     ///< display x of the y axis
    double right{ 0. };    ///< display x of the x axis' far end
    double bottom{ 0. };   ///< display y of the x axis
    double top{ 0. };      ///< display y of the y axis' far end
    double xmin{ 0. };     ///< image coordinate under `left`
    double xmax{ 0. };     ///< ... under `right`
    double ymin{ 0. };     ///< ... under `bottom`
    double ymax{ 0. };     ///< ... under `top`
};
/// With @p spanViewport the axes run the whole room the gutter leaves instead of
/// stopping at the image's border (visivo::fitAxisToImage); the coordinate under
/// each edge is still the camera's, so a tick past the image reads the world there.
AxisFrame axisFrameFor(const int size[2], vtkCamera *camera, vtkImageData *image,
                       const ImageGutter &g, double minExtent = 60., bool spanViewport = false);

/// The colour-bar column of a 2-D pane whose bars stand over its render widget (#1080): an
/// opaque plate in the renderer's background down its right edge, so a zoomed picture, and what
/// is drawn over it, stops short of the bars as it does beside the image window's bar column.
/// Add it before the pane's labels, which draw over it; place it with placeColumnPlate().
vtkSmartPointer<vtkActor2D> addColumnPlate(vtkRenderer *renderer);
/// The plate @p widthPx device pixels wide in @p renderer's present size and background;
/// hidden at 0 (no bar).
void placeColumnPlate(vtkActor2D *plate, vtkRenderer *renderer, double widthPx);

/// fitImageInGutter for @p bounds (world, as vtkDataSet::GetBounds): a view of several
/// images frames their union.
bool fitBoundsInGutter(vtkRenderer *renderer, const double bounds[6], const ImageGutter &g,
                       ImageRect *dataArea = nullptr);

/// Aspect-preserving parallel-projection fit of `image` into the gutter's inner
/// box. Sets ParallelScale + focal point; leaves the view direction alone. When
/// @p dataArea is non-null it reports where the image actually landed (data area).
bool fitImageInGutter(vtkRenderer *renderer, vtkImageData *image, const ImageGutter &g,
                      ImageRect *dataArea = nullptr);

/// fitImageInGutter for a gutter that changed under a pane whose size did not (a colour bar
/// label got wider): the zoom and pan the user has are put back against the new data area,
/// read with the gutter @p previous as the camera stands. What part of the image is in view
/// is kept, so stepping a channel whose colour range widens the label does not undo a zoom.
/// Same result as fitImageInGutter on a pane that was not zoomed.
bool fitImageInGutterKeepingView(vtkRenderer *renderer, vtkImageData *image,
                                 const ImageGutter &g, const ImageGutter &previous,
                                 ImageRect *dataArea = nullptr);

/// What a 2-D view remembers of the fit that framed its picture, so that a resize refits only
/// a view still there (LinkedCameraSync::stillAsFitted). forget(): the next fit frames the
/// picture whole, whatever the camera shows (the "r" key, another picture).
struct FittedView
{
    LinkedCameraSync::Pose pose;      ///< the parallel camera the fit left
    std::array<double, 6> bounds{};   ///< the picture it framed
    void forget() { *this = {}; }
};

/// fitImageInGutter for a layout the user did not ask for (a resize, a dock or the Inspector
/// opening, a pane moved): a view zoomed or panned since the last fit of this same picture is
/// left as it is (issue #1085). @p previous is set when only the gutter moved in an unchanged
/// viewport: a zoomed view then keeps what it shows (fitImageInGutterKeepingView).
/// @p dataArea is where a fit puts the picture, moved camera or not.
bool fitImageInGutterUnlessZoomed(vtkRenderer *renderer, vtkImageData *image,
                                  const ImageGutter &g, const ImageGutter *previous,
                                  FittedView &fitted, ImageRect *dataArea = nullptr);

/// The 3-D camera for a cube just loaded: centred on @p bounds from the direction on show, at
/// the distance "r" gives in a pane of @p shape (issue #1081). With @p whole false a camera
/// that already stands further out stays there.
void refitCubeCamera(vtkRenderer *renderer, const double bounds[6],
                     const visivo::framing::ViewShape &shape, bool whole);

/// STEP6-P3: gutter-INDEPENDENT 2-D parallel camera, so a pan/zoom copied between panes with
/// different gutters (different colorbar widths) frames the SAME feature at the SAME zoom.
/// readNormalizedCamera reads the renderer's camera as the world point at the DATA-AREA centre
/// (@p dataCenterXY) plus the world height that fills the data area (@p worldHeight).
/// normalizedToFocalScale is the pure inverse: given a target pane's viewport @p size + its own
/// @p dataArea, it produces the focal x/y + parallel scale to reproduce that view. Both return
/// false on degenerate geometry (invalid data area, zero height, non-positive scale/size).
bool readNormalizedCamera(vtkRenderer *renderer, const ImageRect &dataArea,
                          double dataCenterXY[2], double &worldHeight);
bool normalizedToFocalScale(const int size[2], const ImageRect &dataArea,
                            const double dataCenterXY[2], double worldHeight,
                            double focalXY[2], double &parallelScale);

/// A 3-D view whose pane changed shape (split direction, pane count, window or dock resize):
/// moves the camera so the framed box stays in view, with the framing it had relative to the
/// fitted one (visivo::framing). @p framed is the caller's memory of the shape the camera is
/// framed for (aspect 0 = unknown: taken from the render window's current size, which still
/// holds the size of the last fit, with no strip); it is updated here. @p widthPx / @p heightPx
/// are the widget's NEW size, because the render window has not adopted it yet when the resize
/// event arrives. @p bottomInsetPx is the strip at the bottom that hides the render (the
/// channel slider): the box is framed inside the rest. Returns whether the camera moved.
/// Ignores degenerate sizes.
bool reframeForPaneShape(vtkRenderer *renderer, visivo::framing::ViewShape &framed, int widthPx,
                         int heightPx, int bottomInsetPx);

/// The same for a view with no overlay strip, remembering only the aspect.
bool reframeForPaneShape(vtkRenderer *renderer, double &lastAspect, int widthPx, int heightPx);

}  // namespace CubeGeom

#endif  // CubeViewportGeometry_h
