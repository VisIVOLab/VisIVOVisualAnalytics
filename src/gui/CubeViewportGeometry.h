#ifndef CubeViewportGeometry_h
#define CubeViewportGeometry_h

// Shared viewport-geometry helpers extracted verbatim from vtkWindowCube.cpp.
// Free functions (no class state) used by multiple overlays — catalogue,
// slice/moment WCS overlays, isosurface clipping — so they live in one place.

#include "CameraFraming.h"

#include <array>
#include <optional>
#include <utility>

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

/// @p g moved so that the image it frames stands at the centre of the plot block: [axis labels +
/// image + bars] across and [image + bottom labels] down, with equal margins on opposite sides
/// (#846). @p barsPart is what the bars draw right of the image (the gap to their strip and
/// their stack as drawn, device px; 0 for none). The block's edges are what is DRAWN beyond the
/// image: @p labelsLeft, @p labelsBottom and @p labelsTop (device px, from visivo::axisReach), not
/// the room the gutter reserves for them; @p bottomReserve is a control along the pane's bottom,
/// counted in g.bottom and left out of the centring. Same size of box, moved: the zoom area does
/// not change.
ImageGutter centredOnBlock(ImageGutter g, double barsPart, double labelsLeft, double labelsBottom,
                           double labelsTop, double bottomReserve);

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

/// Where the colour bars standing in the right gutter sit vertically so that
/// they are level with the data area (not the letterbox bands): (top, height) in
/// the render widget's logical pixels, top-down, as VolumeColorbar::setVerticalSpan
/// takes them. None until there is a fitted data area.
std::optional<std::pair<int, int>> colourbarSpan(const int size[2], const ImageRect &dataArea,
                                                 double dpr);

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

/// The right-most x, in the pixels of a view @p widthPx x @p heightPx, of what @p renderer shows
/// now: its visible props' bounds projected through the active camera (visivo::colourbar::
/// projectedRightPx). The 3-D views' colour bars slide aside when it reaches them (#846).
/// Nothing without a renderer, with nothing visible or with a degenerate view.
/// @p dataBounds, when the window knows its data's box itself, are joined to the props' bounds:
/// a mapper that reports none (or a few small helper props that do) must not make the data look
/// as if it stopped at the middle of the view.
using Bounds6 = std::array<double, 6>;
std::optional<double> projectedDataRightPx(vtkRenderer *renderer, double widthPx, double heightPx,
                                           const std::optional<Bounds6> &dataBounds = std::nullopt);

/// projectedDataRightPx for a view asked after every frame (and after every recomposite of the
/// window, which is no new frame): the answer is kept while the camera, the renderer, the props
/// (their count, visibility and modification times) and the view's size are as they were, and
/// is made again at least once a second, so an idle window costs nothing and a data change that
/// leaves no mark on its prop is still seen.
class DataRightCache
{
public:
    std::optional<double> get(vtkRenderer *renderer, double widthPx, double heightPx,
                              const std::optional<Bounds6> &dataBounds = std::nullopt);

private:
    vtkRenderer *m_renderer{ nullptr };
    unsigned long m_cameraMTime{ 0 };
    unsigned long m_rendererMTime{ 0 };
    unsigned long long m_propsStamp{ 0 };
    double m_width{ 0.0 };
    double m_height{ 0.0 };
    long long m_madeAtMs{ -1 };
    std::optional<Bounds6> m_dataBounds;
    std::optional<double> m_result;
};

}  // namespace CubeGeom

#endif  // CubeViewportGeometry_h
