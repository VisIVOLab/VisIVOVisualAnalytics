#ifndef AnnotationStyle_h
#define AnnotationStyle_h

// AnnotationStyle.h
// How a text or arrow annotation looks (#949): colour, font size, bold, halo, and for
// an arrow its width, line style and head size. Colour, width, line style and size are the
// style of a region (RegionStyle: the same fields, edited by the same RegionStyleEditor,
// written to the same props the backend reads), so an annotation adds only what a region
// has no use for: bold, halo and the arrow head. Plain values with no widget and no VTK, so
// the window, the annotation file, the publication figure and the tests share them.
//
// A zero or empty field is "the window's own": yellow, 14 px, 2 px wide, a head of 8 image
// pixels. Files written before the style existed carry none and load as that.

#include "RegionModel.h"

#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace visivo::annot {

/// What a field left at "default" stands for in the window.
inline constexpr int kDefaultFontSize = 14;      ///< px
inline constexpr double kDefaultArrowWidth = 2.0; ///< px
inline constexpr double kDefaultHeadSize = 8.0;   ///< image pixels: the head scales with the zoom
inline constexpr double kMaxHeadSize = 2000.0;   ///< a big image shown whole needs a big head
inline constexpr double kHeadScreenPx = 14.0;     ///< a new arrow's head, in screen pixels
/// The yellow of an annotation left at the default colour: the window's, the Inspector row's
/// and the publication figure's (never white).
inline const QString kDefaultColourName = QStringLiteral("#ffff4d");

struct AnnotationStyle
{
    /// colour (empty: yellow), lineWidth (the arrow's; 0: default), lineStyle (the arrow's)
    /// and labelSize (the font size; 0: default). showLabel is not used.
    visivo::regions::RegionStyle look;
    bool bold{ true };         ///< today's look: bold
    bool halo{ true };         ///< today's look: text with a shadow, so it reads on any image
    double headSize{ 0.0 };    ///< the arrow head's length in image pixels; 0: default

    bool operator==(const AnnotationStyle &o) const
    {
        return look == o.look && bold == o.bold && halo == o.halo && headSize == o.headSize;
    }
};

inline QString effectiveColour(const AnnotationStyle &s)
{
    return s.look.color.isEmpty() ? kDefaultColourName : s.look.color;
}

inline int effectiveFontSize(const AnnotationStyle &s)
{
    return s.look.labelSize > 0 ? s.look.labelSize : kDefaultFontSize;
}

inline double effectiveArrowWidth(const AnnotationStyle &s)
{
    return s.look.lineWidth > 0.0 ? s.look.lineWidth : kDefaultArrowWidth;
}

inline double effectiveHeadSize(const AnnotationStyle &s)
{
    return s.headSize > 0.0 ? s.headSize : kDefaultHeadSize;
}

/// The head, in image pixels, a new arrow gets at a zoom where one screen pixel covers
/// @p imagePxPerScreen image pixels: kHeadScreenPx on screen, never less than the default
/// (an unknown zoom, 0, keeps the default).
inline double headForZoom(double imagePxPerScreen)
{
    if (!(imagePxPerScreen > 0.0) || !std::isfinite(imagePxPerScreen))
        return 0.0;
    return std::clamp(kHeadScreenPx * imagePxPerScreen, kDefaultHeadSize, kMaxHeadSize);
}

/// The style as JSON: the region style's own keys (colour, width, style, label_size), then
/// bold, halo and head_size.
inline QJsonObject toJson(const AnnotationStyle &s)
{
    QJsonObject o = visivo::regions::styleToJson(s.look);
    o.remove(QStringLiteral("show_label"));
    o[QStringLiteral("bold")] = s.bold;
    o[QStringLiteral("halo")] = s.halo;
    o[QStringLiteral("head_size")] = s.headSize;
    return o;
}

/// A style from its JSON; every missing or malformed field keeps the default, so a file
/// from before the style existed (an empty object) loads as today's look.
inline AnnotationStyle fromJson(const QJsonObject &o)
{
    AnnotationStyle s;
    s.look = visivo::regions::styleFromJson(o);
    s.look.showLabel = false;
    s.bold = o.value(QStringLiteral("bold")).toBool(true);
    s.halo = o.value(QStringLiteral("halo")).toBool(true);
    const double h = o.value(QStringLiteral("head_size")).toDouble(0.0);
    s.headSize = std::isfinite(h) && h > 0.0 ? std::min(h, kMaxHeadSize) : 0.0;
    return s;
}

/// The style the next annotation starts with after @p edited was set on a note or an arrow:
/// the colour, font size, bold and halo apply to both (an arrow has a label), but the width,
/// line and head size are an arrow's own, so editing a note leaves the ones @p last holds.
inline AnnotationStyle styleToRemember(const AnnotationStyle &last, const AnnotationStyle &edited,
                                       bool isArrow)
{
    if (isArrow)
        return edited;
    AnnotationStyle s = last;
    s.look.color = edited.look.color;
    s.look.labelSize = edited.look.labelSize;
    s.bold = edited.bold;
    s.halo = edited.halo;
    return s;
}

/// The text an edit leaves a note with: a note with no words has nothing to draw or to click,
/// so an empty edit keeps the @p previous words. An arrow's label may be empty.
inline QString acceptedText(bool isArrow, const QString &edited, const QString &previous)
{
    return !isArrow && edited.trimmed().isEmpty() ? previous : edited;
}

/// The props the figure's backend reads for a text annotation: its colour, size, weight and
/// halo. The colour is always the effective one, so a note left at the default is the window's
/// yellow in the figure too. @p pxPerScreen is how many image pixels one screen pixel of the
/// window covers (its zoom): with it the size is the window's own, in screen pixels, and the
/// figure keeps the share of the picture the text has on screen. Without it (0) only a size
/// that was set is sent, in points, as before the figure knew the zoom.
inline QJsonObject textProps(const AnnotationStyle &s, double pxPerScreen = 0.0)
{
    QJsonObject p;
    p[QStringLiteral("color")] = effectiveColour(s);
    if (pxPerScreen > 0.0) {
        p[QStringLiteral("fontsize")] = effectiveFontSize(s);
        p[QStringLiteral("px_per_screen")] = pxPerScreen;
    } else if (s.look.labelSize > 0) {
        p[QStringLiteral("fontsize")] = s.look.labelSize;
    }
    p[QStringLiteral("bold")] = s.bold;
    p[QStringLiteral("halo")] = s.halo;
    return p;
}

/// The props for an arrow's shaft and head: colour, width, line style and head size, under
/// the names regions use (`color`, `width`, `dash` + `dashlist`); the width in screen pixels
/// with @p pxPerScreen, as for the text. VTK draws a line @p deviceRatio (the screen's device
/// pixel ratio) times thinner on screen than its width says, since the width is in device
/// pixels while the text grows with the ratio: the width sent is in the screen pixels the
/// text is in, so the figure keeps the line's real share of the picture.
inline QJsonObject arrowProps(const AnnotationStyle &s, double pxPerScreen = 0.0,
                              double deviceRatio = 1.0)
{
    using visivo::regions::LineStyle;
    QJsonObject p;
    p[QStringLiteral("color")] = effectiveColour(s);
    if (pxPerScreen > 0.0) {
        p[QStringLiteral("width")] = effectiveArrowWidth(s) / (deviceRatio > 0.0 ? deviceRatio : 1.0);
        p[QStringLiteral("px_per_screen")] = pxPerScreen;
        p[QStringLiteral("head_size")] = effectiveHeadSize(s);
    } else {
        if (s.look.lineWidth > 0.0)
            p[QStringLiteral("width")] = s.look.lineWidth;
        // In image pixels, as in the window: the figure draws the head in the image's own
        // coordinates, so it is the same share of the picture.
        if (s.headSize > 0.0)
            p[QStringLiteral("head_size")] = s.headSize;
    }
    if (s.look.lineStyle != LineStyle::Solid) {
        p[QStringLiteral("dash")] = true;
        if (s.look.lineStyle == LineStyle::Dotted)
            p[QStringLiteral("dashlist")] = visivo::regions::dottedDashlist();
    }
    return p;
}

/// The dash and gap of an arrow's shaft in image pixels, for the line style and width it has,
/// when one screen pixel covers @p imagePxPerPixel of them; {0, 0} for a solid one. The
/// dashes keep their length on the screen, as a measurement's and a region's do, so the shaft
/// is cut again when the zoom changes (its head, in image pixels, follows the zoom).
inline std::array<double, 2> shaftDashes(const AnnotationStyle &s, double imagePxPerPixel)
{
    return visivo::regions::scaledDashLengths(s.look.lineStyle, effectiveArrowWidth(s),
                                              imagePxPerPixel);
}

/// The squared distance from (px, py) to the segment a-b.
inline double segmentDistance2(double px, double py, double ax, double ay, double bx, double by)
{
    const double dx = bx - ax, dy = by - ay;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? ((px - ax) * dx + (py - ay) * dy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    const double cx = ax + t * dx - px, cy = ay + t * dy - py;
    return cx * cx + cy * cy;
}

/// About how big a text of @p fontSize pixels is when drawn, for a click test that must not
/// depend on the actor having been measured yet: its widest line times a letter's average
/// width, and its lines times a line's height. Slightly generous on purpose.
inline std::array<double, 2> estimatedTextSize(const QString &text, int fontSize, bool bold)
{
    int widest = 0;
    int lines = 0;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        widest = std::max(widest, static_cast<int>(line.size()));
        ++lines;
    }
    if (text.isEmpty())
        return { 0.0, 0.0 };
    return { widest * fontSize * (bold ? 0.65 : 0.6), lines * fontSize * 1.3 };
}

/// How far a click at (px, py) is from a note or an arrow, all in display pixels: 0 inside the
/// text's rectangle (its lower left corner at (tx, ty), @p w by @p h), else the distance to it,
/// or to an arrow's shaft (from the label corner to the tip at (ex, ey)) when that is nearer.
/// A text with no size (empty) is only its anchor.
inline double annotationDistance(double px, double py, double tx, double ty, double w, double h,
                                 bool arrow, double ex, double ey)
{
    const double dx = std::max({ tx - px, 0.0, px - (tx + w) });
    const double dy = std::max({ ty - py, 0.0, py - (ty + h) });
    double d = std::hypot(dx, dy);
    if (arrow)
        d = std::min(d, std::sqrt(segmentDistance2(px, py, tx, ty, ex, ey)));
    return d;
}

/// Whether a click is on a note or an arrow: within @p tolerance of it (annotationDistance).
inline bool hitsAnnotation(double px, double py, double tx, double ty, double w, double h,
                           bool arrow, double ex, double ey, double tolerance)
{
    return annotationDistance(px, py, tx, ty, w, h, arrow, ex, ey) <= tolerance;
}

}   // namespace visivo::annot

#endif   // AnnotationStyle_h
