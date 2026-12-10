#pragma once
// FieldComposite.h
// One picture of several fields of a simulation output, and the colour bars beside it (#525,
// #825). The window's own 2-D slice and a pane that shows another variable of the output
// (Add Field on that pane) draw their fields with this code: the arithmetic of combining the
// colours is FieldOverlay.h's; here are the VTK-side steps both views share (the table a field
// is drawn through, the layers' pixels, the picture on the plane's frame) and the VolumeColorbar
// of each layer, stacked beside the picture and never over it.

#include "FieldOverlay.h"
#include "LutScale.h"
#include "SimField.h"

#include <QList>
#include <QPointer>
#include <QString>

#include <vtkSmartPointer.h>

#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <optional>
#include <vector>

class QWidget;
class VolumeColorbar;
class vtkImageData;
class vtkLookupTable;

namespace visivo::fields {

/// Space between neighbouring bars.
inline constexpr int kBarGap = 6;

/// Colour maps an added field starts with: distinct hues from black, so that
/// the sum of fields (Additive, the 3-D cast) reads as a dye on a base.
inline const char *defaultMapFor(int extraIndex)
{
    static const char *const kMaps[] = { "PureCyan", "PureMagenta", "PureGreen" };
    return kMaps[std::clamp(extraIndex, 0, 2)];
}

/// The range of @p f's opacity ramp, the same in the slice and the box: the typed Min and Max,
/// else the field's own range over the volume (autoRampRange: its median to its 99.9th
/// percentile), else @p fallbackLo..@p fallbackHi while the volume has not been read.
/// @p dataMin is the volume's minimum (infinity: no volume).
std::array<double, 2> rampBounds(const FieldLook &f, double fallbackLo, double fallbackHi,
                                 double dataMin = std::numeric_limits<double>::infinity());

/// A bar: the colours \a colourAt gives over lo..hi on \a mode's scale, five
/// ticks, the field's name, and the threshold when there is one.
void paintFieldBar(VolumeColorbar *bar, const std::function<void(double, double *)> &colourAt,
                   LutScale::Mode mode, double gamma, double lo, double hi, const QString &title,
                   std::optional<double> thresholdPosition, const QString &thresholdCaption,
                   const QString &note = QString());

/// The table of @p f for @p plane: typed Min/Max, else the plane's range (kept while
/// @p rangeLocked, when it is known), a Log floor sampled from the plane. Sets the field's
/// slice range and builds its table; returns the range.
std::array<double, 2> applyPlaneRange(FieldLook &f, vtkImageData *plane, bool rangeLocked);

/// The layer under the fields: the plane of the view's own variable, drawn through its own
/// table. @p frame is that plane (its size and spacing are the picture's).
struct BaseLayer
{
    vtkImageData *frame{ nullptr };
    vtkLookupTable *lut{ nullptr };
    bool shown{ true };
    double opacity{ 1.0 };
};

/// An added field's plane, with the look it is drawn with.
struct ExtraLayer
{
    FieldLook *look{ nullptr };
    vtkImageData *plane{ nullptr };
    /// The field's volume minimum, for the ramp's floor (infinity: no volume, as in a pane).
    double dataMin{ std::numeric_limits<double>::infinity() };
};

struct ComposeRequest
{
    BaseLayer base;
    std::vector<ExtraLayer> extras;   ///< the shown fields whose planes are here, in order
    Layout layout{ Layout::Layered };
    bool rangeLocked{ false };
    /// The column of the picture the seam (or axis) falls on, for a plane of @p width pixels
    /// whose first pixel is at @p origin, @p stride apart (Split, Mirrored).
    std::function<int(int width, double origin, double stride)> seamColumn;
};

struct ComposeResult
{
    enum class Status { Ok, SizeMismatch, NothingToMirror, NoLayers };
    Status status{ Status::NoLayers };
    vtkSmartPointer<vtkImageData> image;   ///< RGBA, on the plane's frame (Ok)
    QString message;                       ///< what to tell the user (not Ok), may be empty
};

/// The picture of the layers: each through its table (and by value where asked), combined as
/// the layout says. Every extra plane must be the base's size and spacing.
ComposeResult composeLayers(ComposeRequest &request);

/// One colour bar beside the picture: the layer's table, range, scale and name. @p bar is the
/// layer's bar (made when first wanted), @p wanted whether it is drawn now.
struct BarLayer
{
    QPointer<VolumeColorbar> *bar{ nullptr };
    vtkLookupTable *lut{ nullptr };
    LutScale::Mode mode{ LutScale::Mode::Linear };
    double gamma{ 2.0 };
    double lo{ 0.0 }, hi{ 1.0 };
    QString title;
    QString note;
    bool wanted{ false };
};

/// Makes, paints, shows or hides the layers' bars on @p host (a bar belongs to @p owner and
/// is a child of @p host) and stands the shown ones side by side from its right edge.
void showLayerBars(QWidget *owner, QWidget *host, const std::vector<BarLayer> &layers);

/// Bars side by side from the right edge: each one's offset is the widths of the bars before it.
void stackBars(const QList<QPointer<VolumeColorbar>> &bars, int firstOffset);

}   // namespace visivo::fields
