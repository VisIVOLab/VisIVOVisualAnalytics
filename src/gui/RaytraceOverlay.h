#ifndef RAYTRACEOVERLAY_H
#define RAYTRACEOVERLAY_H

// What a ray-traced picture is read by (issue #101): the data's bounding box,
// projected as the renderer projects the particles, and the colour bar of its
// colours. Drawn over the GPU view and onto the stills and movie frames the
// backend renders, so what is saved is what was shown.

#include "FrameStamp.h"

#include <QFont>
#include <QImage>
#include <QJsonObject>
#include <QString>
#include <QVector3D>

#include <array>
#include <optional>
#include <vector>

#include "VolumeColorbar.h"

class QPainter;
class QRectF;

namespace visivo {

struct RaytraceOverlay
{
    bool box = true;
    bool colourbar = true;
    /// The orientation marker in the bottom left corner, as the raster views have it. Set
    /// by the views on screen only, not by stills and movie frames (issue #1065).
    bool axes = false;
    /// The bar is not drawn on the picture: it stands in the strip beside the view
    /// (ColourBarColumn), fed from raytraceBarLook(), and a saved still gets the
    /// strip added (withBarStrip). Never over the data (#682).
    bool barOutside = false;
    /// The width of the view the strip stood beside on screen (logical pixels): the strip
    /// is fitted to it in a saved still as in the view (VolumeColorbar::stripFormFor, #733,
    /// #734). 0 when unknown: the strip is whole.
    double stripViewWidth = 0.0;
    bool hasBounds = false;
    std::array<double, 6> bounds{};   ///< xmin xmax ymin ymax zmin zmax
    /// The renderer projects without perspective (a projected map).
    bool parallel = false;
    /// Where the camera axis crosses the picture, as a share of its height from the bottom:
    /// above the middle in a view framed clear of a strip along its bottom (#1054).
    double axisFromBottom = 0.5;
    // The colour bar: colours from ``lo`` (bottom) to ``hi`` (top).
    bool hasBar = false;
    std::vector<QVector3D> lut;
    double lo = 0.0, hi = 1.0;
    bool log = false;
    QString title;
    /// Under the title: what the picture is, visual smoothing or an SPH
    /// reconstruction (#603).
    QString note;
    /// The colour column's one value when it does not vary: the bar is one
    /// colour with that value, over [lo, hi] made around it (#563).
    std::optional<double> constant;
    /// The bar's type: the view's, which the window's style sheet sets.
    QFont font;
    /// The picture's size over the view's on screen: the bar keeps its size
    /// relative to the picture.
    double scale = 1.0;
    /// A simulation movie's frame (#395): the title and the date of its output
    /// at the top left, and a scale bar in physical kpc at the bottom left. Off
    /// when empty (a still has none unless it asks for them).
    stamp::FrameStamp stamp;
};

/// Draws ``overlay`` over ``target`` (a picture of the view through
/// ``camera``, in the target's coordinates): the box's edges, and the colour
/// bar at its right as the 3-D view draws its own; and the frame's stamp.
void paintRaytraceOverlay(QPainter &painter, const QRectF &target, const QJsonObject &camera,
                          const RaytraceOverlay &overlay);

/// The colour bar of `overlay` as the one bar's look (VolumeColorbar); when the overlay
/// has no bar but a note, a caption-only look (the note, no colours); none when it has
/// neither. The same for the view's strip, a still and a frame.
std::optional<VolumeColorbar::Look> raytraceBarLook(const RaytraceOverlay &overlay);

/// `image` with the strip of the bar added on its right, for an overlay whose bar
/// is outside; `image` as it is when there is no bar. The strip is as the view's
/// (the bar's width, scaled by `overlay.scale`), over `background`.
QImage withBarStrip(const QImage &image, const RaytraceOverlay &overlay, const QColor &background);

} // namespace visivo

#endif // RAYTRACEOVERLAY_H
