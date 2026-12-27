#pragma once

// Save View As… (issue #528): the picture of a 3-D view a user keeps.
//
// The scene is read back from the view's own render window (tiled when the
// picture is larger than the view, with or without a transparent background),
// and the colour bar, the axes box and the title are drawn over it with
// QPainter. A PNG gets them as pixels; a PDF or an SVG gets them as vectors
// over the render embedded as an image. (vtkGL2PSExporter would give vectors
// for the actors, but it cannot draw a ray-cast volume, and not every VTK build
// the application runs on has the GL2PS modules, so the render stays a raster.)
//
// No widgets here: the dialog and the windows are in src/gui.

#include "gui/RenderExportPlan.h"

#include <QColor>
#include <QImage>
#include <QPainter>
#include <QSize>
#include <QString>

#include <array>
#include <functional>
#include <vector>

class vtkCubeAxesActor;
class vtkOrientationMarkerWidget;
class vtkProp;
class vtkRenderer;
class vtkRenderWindow;

namespace visivo::renderexport {

/// The axes box of a view: its bounds, and per axis the title and the range
/// the labels read (bounds[2i]..bounds[2i+1] stand for lo..hi). A view whose
/// labels are not plain numbers (a sky axis in sexagesimal, a spectral axis in
/// GHz) gives the text of the two corner labels instead (`loText`, `hiText`).
struct AxesBox
{
    bool valid = false;
    std::array<double, 6> bounds{};
    std::array<QString, 3> title;
    std::array<double, 3> lo{};
    std::array<double, 3> hi{};
    /// [axis][side]: a sky axis reads a little differently on each side of the box (the
    /// meridians converge), so the figure gives the text of the edge it draws. The side is
    /// which end of the first of the other two axes the edge is on (axis 0: y, 1 and 2: x).
    std::array<std::array<QString, 2>, 3> loText;
    std::array<std::array<QString, 2>, 3> hiText;
    /// An axis the view looks along has its labels left out on screen (see
    /// CubeAxesEdgeOn.h); the saved figure leaves them out too.
    std::array<bool, 3> labelled{ true, true, true };
};

/// The box of `actor`, invalid when it is null or hidden.
AxesBox axesBoxOf(vtkCubeAxesActor *actor);

/// A `hideAnnotations` for renderScene: hides `props` and the orientation
/// `marker` (either may be empty or null) and puts back what was visible.
std::function<void(bool)> sceneHider(std::vector<vtkProp *> props,
                                     vtkOrientationMarkerWidget *marker = nullptr);

/// What is drawn over the render.
struct Annotations
{
    QString title;
    /// The axes box, projected through `renderer`; drawn when valid.
    AxesBox box;
    vtkRenderer *renderer = nullptr;
    /// The view in the coordinates the colour bar is laid out in (the window's
    /// logical pixels) and the same in device pixels, which is the render
    /// window's size: the projection of the box is made in the second and drawn
    /// in the first.
    QSize logicalSize;
    QSize deviceSize;
    /// Paints the colour bar for a view of that logical size; empty for none.
    /// With `columnWidth` > 0 the bar is not over the picture but in a strip of
    /// that width (logical pixels) added to its right, as on screen (#682): it is
    /// then called for a size of `columnWidth` x the view's height, with the painter
    /// moved to the strip.
    std::function<void(QPainter &, const QSize &)> colourbar;
    int columnWidth = 0;
    /// The strip's background (the view's); transparent when the picture is.
    QColor columnBackground;
};

/// Read the scene of `window` (its `renderer` is the one that draws the data)
/// back at `out` device pixels. `hideAnnotations(true)` is called before the
/// read-back and `(false)` after it, so the actors and widgets drawn in the
/// scene (axes, scalar bar, orientation marker) can be left out. The window is
/// rendered again with its own state at the end. Returns a null image and an
/// error text when the size is not allowed or the read-back is empty.
///
/// `transparent`: the background has alpha 0 (the result is ARGB32, not
/// premultiplied); else the result is opaque.
QImage renderScene(vtkRenderWindow *window, vtkRenderer *renderer, const QSize &out,
                   bool transparent, const std::function<void(bool)> &hideAnnotations,
                   QString *error);

/// One frame of a movie (issue #54): the scene of `window` as a picture of `out`
/// pixels whatever the window's size and shape, read back like renderScene (in
/// tiles, so the window is never resized) with the camera's field widened so
/// that a picture of another shape than the window's shows the same scene
/// instead of a stretched one. `prepare(true)` is called before the read-back
/// and `prepare(false)` after it (the movie's own camera pose goes on the
/// window's camera there and comes off again), and the window then draws its
/// own state once more. Returns a null image and an error text on failure.
QImage renderFrame(vtkRenderWindow *window, vtkRenderer *renderer, const QSize &out,
                   const std::function<void(bool)> &prepare, QString *error);

/// `window` as a screen denser by target/window would draw it, read back at
/// `target` pixels: for a movie frame of a 2-D view, whose axis labels and
/// titles are 2-D actors laid out in pixels, which a tiled read-back cannot
/// enlarge. The window, its DPI (text) and the widths of lines, points and axis
/// ticks grow together, so the layout is the one on screen in more pixels; what
/// the caller itself lays out in pixels it scales when `pixelScale(k)` is told,
/// and puts back at `pixelScale(1)`. `target` has the window's shape. Everything
/// is put back and drawn once more.
QImage renderMagnified(vtkRenderWindow *window, vtkRenderer *renderer, const QSize &target,
                       const std::function<void(double)> &pixelScale, QString *error);

/// Draw `annotations` on `painter`, which is scaled so that one unit is one
/// logical pixel of the view.
void paintAnnotations(QPainter &painter, const Annotations &annotations);

/// Write the picture: a PNG with the annotations in its pixels, or a PDF or an
/// SVG (page = the view's logical size) with `scene` embedded and the
/// annotations as vectors. `scene` may be at any size over the view's shape.
bool writePicture(const QString &path, Format format, const QImage &scene,
                  const Annotations &annotations, QString *error);

} // namespace visivo::renderexport
