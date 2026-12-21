#ifndef REGION_MODEL_H
#define REGION_MODEL_H
// RegionModel.h
// The regions of one window as data (issue #341).
//
// A window used to hold one transient region in plain members: drawing a second
// replaced the first, nothing could be selected, moved or typed in, and the
// shapes were whole displayed voxels. Here a window keeps a LIST of regions the
// user owns until they delete them, one of which is selected.
//
// Coordinates. Every region is stored in the image's own 0-based pixel frame at
// FULL resolution, in double precision, with pixel centres on integers (the
// frame of FITS minus one, and the world frame the viewers draw in). That frame
// does not change when the viewer swaps a decimated overview for the full
// image, so a region drawn on one is still right on the other. Sky positions
// are never computed here: the backend converts with the dataset's full WCS
// (`POST /v1/regions/convert`). The frame a region was last typed or read in is
// remembered so the properties editor and the export can offer it again.
//
// Everything below is pure QtCore and header-only so it is unit-tested without
// a window (tests/test_region_model.cpp): hit tests on the body and on the
// handles, moves, handle drags, and the undo stack.

#include <QJsonArray>
#include <QJsonDocument>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace visivo::regions {

enum class Shape {
    Point, Circle, Ellipse, Box, Polygon, Annulus,
    // Read from region files (issue #342): no statistics for the three
    // without an area, and the two annuli of an ellipse or a box.
    Line, Vector, Text, EllipseAnnulus, BoxAnnulus
};
constexpr std::size_t kShapeCount = 11;

using Vec2 = std::array<double, 2>;

/// The canonical shape names of the backend's region model (docs/technical/backend-api/regions.md).
inline QString shapeName(Shape s)
{
    switch (s) {
    case Shape::Point:   return QStringLiteral("point");
    case Shape::Circle:  return QStringLiteral("circle");
    case Shape::Ellipse: return QStringLiteral("ellipse");
    case Shape::Box:     return QStringLiteral("box");
    case Shape::Polygon: return QStringLiteral("polygon");
    case Shape::Annulus: return QStringLiteral("annulus");
    case Shape::Line:    return QStringLiteral("line");
    case Shape::Vector:  return QStringLiteral("vector");
    case Shape::Text:    return QStringLiteral("text");
    case Shape::EllipseAnnulus: return QStringLiteral("ellipse_annulus");
    case Shape::BoxAnnulus:     return QStringLiteral("box_annulus");
    }
    return QString();
}

inline std::optional<Shape> shapeFromName(const QString &name)
{
    for (Shape s : { Shape::Point, Shape::Circle, Shape::Ellipse, Shape::Box, Shape::Polygon,
                     Shape::Annulus, Shape::Line, Shape::Vector, Shape::Text,
                     Shape::EllipseAnnulus, Shape::BoxAnnulus }) {
        if (shapeName(s) == name)
            return s;
    }
    return std::nullopt;
}

/// The vertices are the shape (a polygon, a line), not a centre and sizes.
inline bool isPointList(Shape s) { return s == Shape::Polygon || s == Shape::Line; }

/// Pixels can be inside it: statistics, spectra and masks make sense.
inline bool hasArea(Shape s) { return s != Shape::Line && s != Shape::Vector && s != Shape::Text; }

/// One of the rings ds9 makes of a multi-radius annulus.
inline bool isRing(Shape s)
{
    return s == Shape::Annulus || s == Shape::EllipseAnnulus || s == Shape::BoxAnnulus;
}

/// What a person calls it: "Box", "Annulus".
inline QString shapeLabel(Shape s)
{
    if (s == Shape::EllipseAnnulus)
        return QStringLiteral("Elliptical annulus");
    if (s == Shape::BoxAnnulus)
        return QStringLiteral("Box annulus");
    QString n = shapeName(s);
    if (!n.isEmpty())
        n[0] = n[0].toUpper();
    return n;
}

/// How a region's outline is drawn (#583). ds9 and CRTF write it as a dash
/// flag and a dash list (`dash=1 dashlist=2 4`) or a `linestyle`; see
/// lineStyleOfProps.
enum class LineStyle { Solid, Dashed, Dotted };

inline QString lineStyleName(LineStyle s)
{
    switch (s) {
    case LineStyle::Solid:  return QStringLiteral("solid");
    case LineStyle::Dashed: return QStringLiteral("dashed");
    case LineStyle::Dotted: return QStringLiteral("dotted");
    }
    return QStringLiteral("solid");
}

inline std::optional<LineStyle> lineStyleFromName(const QString &name)
{
    for (LineStyle s : { LineStyle::Solid, LineStyle::Dashed, LineStyle::Dotted })
        if (lineStyleName(s) == name)
            return s;
    return std::nullopt;
}

struct Region
{
    int id{ 0 };
    Shape shape{ Shape::Box };
    QString name;              ///< "Box 1"; written as the region's text on export
    QString color;             ///< "#rrggbb" or a ds9 name ("red"); empty = the viewer's default colour
    /// The outline's width in screen pixels (ds9 `width=`, CRTF `linewidth=`);
    /// 0 = the viewer's own width. A selected region is drawn a little wider.
    double lineWidth{ 0.0 };
    LineStyle lineStyle{ LineStyle::Solid };   ///< ds9 `dash=`/`dashlist=`, CRTF `linestyle=`
    /// Size of the label in points; 0 = the viewer's own size.
    int labelSize{ 0 };
    /// Draw the name above the region (what ds9 calls `text={...}`). A region
    /// read from a file shows its label when the file gave one.
    bool showLabel{ false };
    Vec2 center{ 0.0, 0.0 };   ///< every shape but the polygon
    double radius{ 0.0 };      ///< circle
    Vec2 semiAxes{ 0.0, 0.0 }; ///< ellipse: along the angle, then across it
    Vec2 size{ 0.0, 0.0 };     ///< box: full width along the angle, full height across it
    Vec2 radii{ 0.0, 0.0 };    ///< annulus: inner, outer
    double angleDeg{ 0.0 };    ///< ellipse, box, their annuli, vector: counter-clockwise from pixel +x
    std::vector<Vec2> points;  ///< polygon or line vertices
    double length{ 0.0 };      ///< vector: from the centre along the angle
    QString text;              ///< text region: the string shown
    Vec2 inner{ 0.0, 0.0 };    ///< elliptical annulus: inner semi-axes; box annulus: inner size
    Vec2 outer{ 0.0, 0.0 };    ///< ... and outer
    /// The file's properties (props), kept so an export writes them back:
    /// tags, include, point style, … What the fields above model (colour,
    /// width, dash, font size, label) is read into them on import and written
    /// from them on export; the rest passes through untouched.
    QJsonObject props;
    /// Line of the file it was read from (1-based); 0 when drawn. Rings read
    /// from one multi-radius annulus share it and move together.
    int sourceLine{ 0 };
    /// Which addAll() put it in the list (0: added alone): rings group only
    /// within one import, so two files with an annulus on the same line and
    /// centre stay apart. Not written to files.
    int batch{ 0 };
    /// The file an import read it from ("hcg44.reg"), shown as its group in
    /// Session Data (#388); empty when drawn or typed in. Not written to files.
    QString sourceFile;
    /// Drawn on the views (#388). A hidden region stays in the list, in its
    /// Session Data row, and is not drawn, picked, or sent to the Remote 3-D
    /// view. Not written to files.
    bool visible{ true };
    /// Frame and size unit the region was last typed or read in ("icrs",
    /// "galactic", …); empty when it was drawn on the image.
    QString sourceFrame;
    QString sourceUnit;
};

/// A background region (ds9's `# background` property, kept in the props as
/// `source: false` and written back on export): the region flux subtracts its
/// mean and takes its scatter as the noise (issue #401).
inline bool isBackground(const Region &r)
{
    const QJsonValue v = r.props.value(QStringLiteral("source"));
    return v.isBool() && !v.toBool();
}

// ── Style (#583) ─────────────────────────────────────────────────────────────

constexpr double kMaxLineWidth = 20.0;
constexpr int kMaxLabelSize = 48;

/// ds9's dash list for a dotted line. ds9's own default, "8 3", is the dashed
/// one; a list that starts with a short dash (3 or less) reads as dotted.
inline QString dottedDashlist() { return QStringLiteral("2 4"); }

/// The style of a dash flag and list: no dash is solid, a dash list that opens
/// with a short dash is dotted, any other is dashed.
inline LineStyle lineStyleOfProps(const QJsonObject &props)
{
    const QJsonValue dash = props.value(QStringLiteral("dash"));
    if (!dash.isBool() || !dash.toBool())
        return LineStyle::Solid;
    const QStringList list = props.value(QStringLiteral("dashlist"))
                                     .toString()
                                     .split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const double first = list.value(0).toDouble();
    return first > 0.0 && first <= 3.0 ? LineStyle::Dotted : LineStyle::Dashed;
}

/// How a region's outline is drawn: its own line style, except that a
/// background region (#883) with a solid line is dashed, so it reads as
/// "not a source" on the image and in the Remote plane without a legend.
inline LineStyle drawnLineStyle(const Region &r)
{
    return r.lineStyle == LineStyle::Solid && isBackground(r) ? LineStyle::Dashed : r.lineStyle;
}

/// The label drawn with a region: its name when it shows it, and "bg" for a
/// background region. Empty when there is nothing to write.
inline QString drawnLabel(const Region &r)
{
    const QString name = r.showLabel ? r.name : QString();
    if (!isBackground(r))
        return name;
    return name.isEmpty() ? QStringLiteral("bg") : name + QStringLiteral(" · bg");
}

/// The size a ds9 font string carries ("helvetica 10 normal roman"); 0 when
/// there is none.
inline int fontSizeOfDs9Font(const QString &font)
{
    const QStringList t = font.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    bool ok = false;
    const int size = t.value(1).toInt(&ok);
    return ok && size > 0 ? std::min(size, kMaxLabelSize) : 0;
}

/// Read what the Region models out of its props (an import, or a region that
/// went through the backend): colour, width, line style, label size and
/// whether the label is shown.
inline void readStyleFromProps(Region &r)
{
    const QJsonObject &p = r.props;
    r.color = p.value(QStringLiteral("color")).toString();
    const double w = p.value(QStringLiteral("width")).toDouble(0.0);
    r.lineWidth = std::isfinite(w) && w > 0.0 ? std::min(w, kMaxLineWidth) : 0.0;
    r.lineStyle = lineStyleOfProps(p);
    const double fs = p.value(QStringLiteral("fontsize")).toDouble(0.0);
    r.labelSize = std::isfinite(fs) && fs >= 1.0 ? std::min(int(std::lround(fs)), kMaxLabelSize)
                                                  : fontSizeOfDs9Font(p.value(QStringLiteral("font")).toString());
    // Our own key is exact; a file only has a text, which ds9 always draws.
    const QJsonValue show = p.value(QStringLiteral("show_label"));
    r.showLabel = show.isBool() ? show.toBool()
                                : !p.value(QStringLiteral("text")).toString().isEmpty();
}

/// Write the Region's style into @p props under the names the backend maps to
/// ds9 and CRTF: `color`, `width`, `dash` + `dashlist`, `fontsize` (and the
/// size inside a ds9 `font` string kept from the file), and `show_label`.
/// A default (empty colour, zero width, solid) removes the key, so the file
/// says nothing and the reader uses its own default.
inline void writeStyleToProps(const Region &r, QJsonObject &props)
{
    const auto set = [&props](const char *key, bool present, const QJsonValue &value) {
        if (present)
            props[QLatin1String(key)] = value;
        else
            props.remove(QLatin1String(key));
    };
    set("color", !r.color.isEmpty(), r.color);
    set("width", r.lineWidth > 0.0, r.lineWidth);
    set("dash", r.lineStyle != LineStyle::Solid, true);
    // A dash list the file gave stays while the style is the one it describes.
    const QJsonValue list = props.value(QStringLiteral("dashlist"));
    const LineStyle listStyle =
            lineStyleOfProps(QJsonObject{ { QStringLiteral("dash"), true },
                                          { QStringLiteral("dashlist"), list } });
    const bool keepList = r.lineStyle != LineStyle::Solid && listStyle == r.lineStyle;
    if (r.lineStyle == LineStyle::Dotted && !keepList)
        props[QStringLiteral("dashlist")] = dottedDashlist();
    else
        set("dashlist", keepList, list);
    set("fontsize", r.labelSize > 0, r.labelSize);
    const QString font = props.value(QStringLiteral("font")).toString();
    if (r.labelSize <= 0) {
        props.remove(QStringLiteral("font"));
    } else if (!font.isEmpty()) {
        QStringList t = font.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (t.size() >= 2) {
            t[1] = QString::number(r.labelSize);
            props[QStringLiteral("font")] = t.join(QLatin1Char(' '));
        }
    }
    props[QStringLiteral("show_label")] = r.showLabel;
}

/// The style a region is created with (Preferences) or edited to. A plain
/// value, so the dialogs, the list and the settings share it.
struct RegionStyle
{
    QString color;             ///< empty: the viewer's default colour
    double lineWidth{ 0.0 };   ///< 0: the viewer's default width
    LineStyle lineStyle{ LineStyle::Solid };
    int labelSize{ 0 };        ///< 0: the viewer's default size
    bool showLabel{ false };
    bool operator==(const RegionStyle &o) const
    {
        return color == o.color && lineWidth == o.lineWidth && lineStyle == o.lineStyle
                && labelSize == o.labelSize && showLabel == o.showLabel;
    }
};

inline RegionStyle styleOf(const Region &r)
{
    return { r.color, r.lineWidth, r.lineStyle, r.labelSize, r.showLabel };
}

inline void applyStyle(Region &r, const RegionStyle &s)
{
    r.color = s.color;
    r.lineWidth = std::clamp(s.lineWidth, 0.0, kMaxLineWidth);
    r.lineStyle = s.lineStyle;
    r.labelSize = std::clamp(s.labelSize, 0, kMaxLabelSize);
    r.showLabel = s.showLabel;
}

inline QJsonObject styleToJson(const RegionStyle &s)
{
    return { { QStringLiteral("color"), s.color },
             { QStringLiteral("width"), s.lineWidth },
             { QStringLiteral("style"), lineStyleName(s.lineStyle) },
             { QStringLiteral("label_size"), s.labelSize },
             { QStringLiteral("show_label"), s.showLabel } };
}

/// A style from its JSON form; every missing or malformed field keeps the
/// built-in default.
inline RegionStyle styleFromJson(const QJsonObject &o)
{
    RegionStyle s;
    s.color = o.value(QStringLiteral("color")).toString();
    const double w = o.value(QStringLiteral("width")).toDouble(0.0);
    s.lineWidth = std::isfinite(w) ? std::clamp(w, 0.0, kMaxLineWidth) : 0.0;
    s.lineStyle = lineStyleFromName(o.value(QStringLiteral("style")).toString())
                          .value_or(LineStyle::Solid);
    s.labelSize = std::clamp(o.value(QStringLiteral("label_size")).toInt(0), 0, kMaxLabelSize);
    s.showLabel = o.value(QStringLiteral("show_label")).toBool(false);
    return s;
}

/// Lengths of the visible dash and of the gap of a line style, in screen
/// pixels, for a line @p widthPx wide. {0, 0} for a solid line. VTK's OpenGL
/// backend has no line stipple, so the overlays cut the outline into dashes
/// themselves (dashPolyline); the Remote 3-D view does the same with the same
/// numbers (render_session/_regions.py).
inline std::array<double, 2> dashLengths(LineStyle style, double widthPx)
{
    const double w = std::max(widthPx, 1.0);
    switch (style) {
    case LineStyle::Solid:  return { 0.0, 0.0 };
    case LineStyle::Dashed: return { std::max(6.0, 4.0 * w), std::max(4.0, 2.5 * w) };
    case LineStyle::Dotted: return { std::max(2.0, w), std::max(3.0, 2.0 * w) };
    }
    return { 0.0, 0.0 };
}

/// The same in image pixels when one screen pixel covers @p imagePxPerPixel of them: a dashed
/// line is cut for the zoom, so it looks the same at any zoom, as in ds9 and CARTA.
inline std::array<double, 2> scaledDashLengths(LineStyle style, double widthPx, double imagePxPerPixel)
{
    const auto d = dashLengths(style, widthPx);
    return { d[0] * imagePxPerPixel, d[1] * imagePxPerPixel };
}

/// Cut a polyline into its dashes: pieces of length @p on separated by gaps of
/// length @p off, the pattern running on across the vertices from the first
/// one. @p closed also dashes the segment back to the start. Every piece is an
/// open polyline. An outline that would need more than a few tens of thousands
/// of dashes, or that has no length, comes back whole, as one piece (closed
/// again when it was).
inline std::vector<std::vector<Vec2>> dashPolyline(const std::vector<Vec2> &line, bool closed,
                                                   double on, double off)
{
    std::vector<Vec2> pts = line;
    if (closed && pts.size() > 2)
        pts.push_back(pts.front());
    if (pts.size() < 2 || !(on > 0.0) || !(off >= 0.0))
        return { pts };
    double total = 0.0;
    for (std::size_t i = 1; i < pts.size(); ++i)
        total += std::hypot(pts[i][0] - pts[i - 1][0], pts[i][1] - pts[i - 1][1]);
    if (!(total > 0.0) || total / (on + off) > 20000.0)
        return { pts };
    std::vector<std::vector<Vec2>> out;
    std::vector<Vec2> piece;
    bool drawing = true;       // the pattern starts with a dash
    double left = on;          // what is left of the dash or the gap being walked
    piece.push_back(pts.front());
    for (std::size_t i = 1; i < pts.size(); ++i) {
        Vec2 from = pts[i - 1];
        const Vec2 to = pts[i];
        double seg = std::hypot(to[0] - from[0], to[1] - from[1]);
        while (seg > left) {
            const double t = left / seg;
            const Vec2 at{ from[0] + t * (to[0] - from[0]), from[1] + t * (to[1] - from[1]) };
            if (drawing) {
                piece.push_back(at);
                out.push_back(std::move(piece));
                piece.clear();
            } else {
                piece.push_back(at);
            }
            seg -= left;
            from = at;
            drawing = !drawing;
            left = drawing ? on : off;
        }
        left -= seg;
        if (drawing)
            piece.push_back(to);
    }
    if (drawing && piece.size() > 1)
        out.push_back(std::move(piece));
    return out;
}

/// The default style as the text Preferences keeps; empty text, or text that
/// is not a JSON object, is the built-in default.
inline QString styleToText(const RegionStyle &s)
{
    return QString::fromUtf8(QJsonDocument(styleToJson(s)).toJson(QJsonDocument::Compact));
}

inline RegionStyle styleFromText(const QString &text)
{
    return styleFromJson(QJsonDocument::fromJson(text.toUtf8()).object());
}

/// A style edit that touches only some fields (a multi-selection whose
/// regions differ in the others).
struct StyleChange
{
    std::optional<QString> color;
    std::optional<double> lineWidth;
    std::optional<LineStyle> lineStyle;
    std::optional<int> labelSize;
    std::optional<bool> showLabel;
    bool empty() const
    {
        return !color && !lineWidth && !lineStyle && !labelSize && !showLabel;
    }
};

inline RegionStyle applied(RegionStyle s, const StyleChange &c)
{
    if (c.color)
        s.color = *c.color;
    if (c.lineWidth)
        s.lineWidth = *c.lineWidth;
    if (c.lineStyle)
        s.lineStyle = *c.lineStyle;
    if (c.labelSize)
        s.labelSize = *c.labelSize;
    if (c.showLabel)
        s.showLabel = *c.showLabel;
    return s;
}

/// A region drawn now, with the default style of Preferences.
inline Region withStyle(Region r, const RegionStyle &s)
{
    applyStyle(r, s);
    return r;
}

inline bool sameGeometry(const Region &a, const Region &b)
{
    return a.shape == b.shape && a.center == b.center && a.radius == b.radius
            && a.semiAxes == b.semiAxes && a.size == b.size && a.radii == b.radii
            && a.angleDeg == b.angleDeg && a.points == b.points && a.length == b.length
            && a.inner == b.inner && a.outer == b.outer;
}

// ── Geometry ─────────────────────────────────────────────────────────────────

constexpr double kPi = 3.14159265358979323846;

inline Vec2 rotated(const Vec2 &v, double deg)
{
    const double t = deg * kPi / 180.0;
    const double c = std::cos(t), s = std::sin(t);
    return { c * v[0] - s * v[1], s * v[0] + c * v[1] };
}

/// `p` in the region's own axes: origin at the centre, x along its angle.
inline Vec2 toLocal(const Region &r, const Vec2 &p)
{
    return rotated({ p[0] - r.center[0], p[1] - r.center[1] }, -r.angleDeg);
}

inline Vec2 toWorld(const Region &r, const Vec2 &local)
{
    const Vec2 v = rotated(local, r.angleDeg);
    return { r.center[0] + v[0], r.center[1] + v[1] };
}

/// The four corners of a box, counter-clockwise from (-w/2, -h/2) in its own axes.
inline std::array<Vec2, 4> boxCorners(const Region &r)
{
    const double hw = r.size[0] / 2.0, hh = r.size[1] / 2.0;
    return { toWorld(r, { -hw, -hh }), toWorld(r, { hw, -hh }), toWorld(r, { hw, hh }),
             toWorld(r, { -hw, hh }) };
}

/// The far end of a vector.
inline Vec2 vectorEnd(const Region &r)
{
    return toWorld(r, { r.length, 0.0 });
}

/// The corners of a box of `size` centred on the region, in its own axes.
inline std::array<Vec2, 4> cornersOfSize(const Region &r, const Vec2 &size)
{
    const double hw = size[0] / 2.0, hh = size[1] / 2.0;
    return { toWorld(r, { -hw, -hh }), toWorld(r, { hw, -hh }), toWorld(r, { hw, hh }),
             toWorld(r, { -hw, hh }) };
}

/// Is the pixel centred at (x, y) in the region? The backend's rules for the
/// statistics (`_region_mask`): inside a circle, ellipse or rotated box, between
/// an annulus's radii with both edges included, inside a polygon by the
/// even-odd rule, or the pixel nearest a point. Edges count as inside, within
/// a hair, so a box from pixel 4 to pixel 10 holds both.
inline bool contains(const Region &r, double x, double y)
{
    constexpr double eps = 1e-9;
    const double dx = x - r.center[0], dy = y - r.center[1];
    switch (r.shape) {
    case Shape::Point:
        return std::abs(dx) <= 0.5 && std::abs(dy) <= 0.5;
    case Shape::Circle:
        return dx * dx + dy * dy <= r.radius * r.radius + eps;
    case Shape::Annulus: {
        const double d = std::sqrt(dx * dx + dy * dy);
        return d >= std::max(0.0, r.radii[0]) - eps && d <= r.radii[1] + eps;
    }
    case Shape::Ellipse: {
        if (r.semiAxes[0] <= 0.0 || r.semiAxes[1] <= 0.0)
            return false;
        const Vec2 l = toLocal(r, { x, y });
        const double u = l[0] / r.semiAxes[0], v = l[1] / r.semiAxes[1];
        return u * u + v * v <= 1.0 + eps;
    }
    case Shape::Box: {
        const Vec2 l = toLocal(r, { x, y });
        return std::abs(l[0]) <= r.size[0] / 2.0 + eps && std::abs(l[1]) <= r.size[1] / 2.0 + eps;
    }
    case Shape::EllipseAnnulus: {
        if (r.outer[0] <= 0.0 || r.outer[1] <= 0.0)
            return false;
        const Vec2 l = toLocal(r, { x, y });
        const auto in = [&l](const Vec2 &ax) {
            const double u = l[0] / ax[0], v = l[1] / ax[1];
            return u * u + v * v;
        };
        if (in(r.outer) > 1.0 + eps)
            return false;
        // Both edges included, as for the circular annulus.
        return r.inner[0] <= 0.0 || r.inner[1] <= 0.0 || in(r.inner) >= 1.0 - eps;
    }
    case Shape::BoxAnnulus: {
        const Vec2 l = toLocal(r, { x, y });
        if (std::abs(l[0]) > r.outer[0] / 2.0 + eps || std::abs(l[1]) > r.outer[1] / 2.0 + eps)
            return false;
        return !(std::abs(l[0]) < r.inner[0] / 2.0 - eps && std::abs(l[1]) < r.inner[1] / 2.0 - eps);
    }
    case Shape::Line:
    case Shape::Vector:
    case Shape::Text:
        return false;   // no area
    case Shape::Polygon: {
        const auto &v = r.points;
        if (v.size() < 3)
            return false;
        bool inside = false;
        for (std::size_t i = 0, j = v.size() - 1; i < v.size(); j = i++) {
            const double xi = v[i][0], yi = v[i][1], xj = v[j][0], yj = v[j][1];
            if ((yi > y) != (yj > y)) {
                const double xCross = (xj - xi) * (y - yi) / (yj - yi) + xi;
                if (x < xCross)
                    inside = !inside;
            }
        }
        return inside;
    }
    }
    return false;
}

/// {xmin, xmax, ymin, ymax} of the region.
inline std::array<double, 4> bounds(const Region &r)
{
    const auto square = [&](double rad) {
        return std::array<double, 4>{ r.center[0] - rad, r.center[0] + rad, r.center[1] - rad,
                                      r.center[1] + rad };
    };
    const auto fromPoints = [](const std::vector<Vec2> &pts) {
        if (pts.empty())
            return std::array<double, 4>{ 0, 0, 0, 0 };
        std::array<double, 4> b{ pts[0][0], pts[0][0], pts[0][1], pts[0][1] };
        for (const Vec2 &p : pts) {
            b[0] = std::min(b[0], p[0]);
            b[1] = std::max(b[1], p[0]);
            b[2] = std::min(b[2], p[1]);
            b[3] = std::max(b[3], p[1]);
        }
        return b;
    };
    switch (r.shape) {
    case Shape::Point:
    case Shape::Text:    return square(0.5);
    case Shape::Circle:  return square(r.radius);
    case Shape::Annulus: return square(r.radii[1]);
    case Shape::Line:    return fromPoints(r.points);
    case Shape::Vector:  return fromPoints({ r.center, vectorEnd(r) });
    case Shape::BoxAnnulus: {
        const auto c = cornersOfSize(r, r.outer);
        return fromPoints({ c.begin(), c.end() });
    }
    case Shape::Ellipse:
    case Shape::EllipseAnnulus: {
        // Exact extent of a rotated ellipse.
        const double t = r.angleDeg * kPi / 180.0;
        const Vec2 ax = r.shape == Shape::Ellipse ? r.semiAxes : r.outer;
        const double a = ax[0], b = ax[1];
        const double ex = std::sqrt(a * a * std::cos(t) * std::cos(t) + b * b * std::sin(t) * std::sin(t));
        const double ey = std::sqrt(a * a * std::sin(t) * std::sin(t) + b * b * std::cos(t) * std::cos(t));
        return { r.center[0] - ex, r.center[0] + ex, r.center[1] - ey, r.center[1] + ey };
    }
    case Shape::Box:
    case Shape::Polygon: {
        std::vector<Vec2> pts;
        if (r.shape == Shape::Box) {
            const auto c = boxCorners(r);
            pts.assign(c.begin(), c.end());
        } else {
            pts = r.points;
        }
        if (pts.empty())
            return { 0, 0, 0, 0 };
        std::array<double, 4> b{ pts[0][0], pts[0][0], pts[0][1], pts[0][1] };
        for (const Vec2 &p : pts) {
            b[0] = std::min(b[0], p[0]);
            b[1] = std::max(b[1], p[0]);
            b[2] = std::min(b[2], p[1]);
            b[3] = std::max(b[3], p[1]);
        }
        return b;
    }
    }
    return { 0, 0, 0, 0 };
}

/// Where the label of a region is written (list pixels): above the middle of its
/// bounds, as ds9 does. A background region's tag goes to the top-left corner
/// instead: a selected region's rotation handle stands on the middle of the top
/// edge and would be drawn over it.
inline Vec2 drawnLabelAt(const Region &r)
{
    const auto b = bounds(r);
    return isBackground(r) ? Vec2{ b[0], b[3] } : Vec2{ (b[0] + b[1]) / 2.0, b[3] };
}

/// The closed outlines to draw: one loop for most shapes, two for an annulus
/// (outer, then inner; the inner one is empty at radius 0), none for a point,
/// which the viewer marks itself. A loop does not repeat its first vertex.
inline std::vector<std::vector<Vec2>> outlines(const Region &r, int segments = 96)
{
    const auto ellipse = [&](double a, double b) {
        std::vector<Vec2> loop;
        loop.reserve(static_cast<std::size_t>(segments));
        for (int i = 0; i < segments; ++i) {
            const double t = 2.0 * kPi * i / segments;
            loop.push_back(toWorld(r, { a * std::cos(t), b * std::sin(t) }));
        }
        return loop;
    };
    switch (r.shape) {
    case Shape::Point:   return {};
    case Shape::Circle:  return { ellipse(r.radius, r.radius) };
    case Shape::Ellipse: return { ellipse(r.semiAxes[0], r.semiAxes[1]) };
    case Shape::Annulus: {
        std::vector<std::vector<Vec2>> loops{ ellipse(r.radii[1], r.radii[1]) };
        loops.push_back(r.radii[0] > 0.0 ? ellipse(r.radii[0], r.radii[0]) : std::vector<Vec2>{});
        return loops;
    }
    case Shape::EllipseAnnulus: {
        std::vector<std::vector<Vec2>> loops{ ellipse(r.outer[0], r.outer[1]) };
        loops.push_back(r.inner[0] > 0.0 && r.inner[1] > 0.0 ? ellipse(r.inner[0], r.inner[1])
                                                             : std::vector<Vec2>{});
        return loops;
    }
    case Shape::BoxAnnulus: {
        const auto o = cornersOfSize(r, r.outer);
        const auto i = cornersOfSize(r, r.inner);
        std::vector<std::vector<Vec2>> loops{ std::vector<Vec2>(o.begin(), o.end()) };
        loops.push_back(r.inner[0] > 0.0 && r.inner[1] > 0.0 ? std::vector<Vec2>(i.begin(), i.end())
                                                             : std::vector<Vec2>{});
        return loops;
    }
    case Shape::Line:
    case Shape::Vector:
    case Shape::Text:
        return {};   // open paths, below
    case Shape::Box: {
        const auto c = boxCorners(r);
        return { std::vector<Vec2>(c.begin(), c.end()) };
    }
    case Shape::Polygon: return { r.points };
    }
    return {};
}

/// The open polylines to draw: a line's vertices, a vector's shaft and arrow
/// head. Every other shape is a closed outline (outlines).
inline std::vector<std::vector<Vec2>> openPaths(const Region &r)
{
    if (r.shape == Shape::Line)
        return { r.points };
    if (r.shape != Shape::Vector)
        return {};
    const Vec2 end = vectorEnd(r);
    const double head = std::min(0.25 * r.length, 8.0);
    const auto barb = [&](double turnDeg) {
        return toWorld(r, { r.length - head * std::cos(turnDeg * kPi / 180.0),
                            head * std::sin(turnDeg * kPi / 180.0) });
    };
    return { { r.center, end }, { barb(25.0), end, barb(-25.0) } };
}

inline double distanceToSegment(const Vec2 &p, const Vec2 &a, const Vec2 &b)
{
    const double vx = b[0] - a[0], vy = b[1] - a[1];
    const double len2 = vx * vx + vy * vy;
    double t = len2 > 0.0 ? ((p[0] - a[0]) * vx + (p[1] - a[1]) * vy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(p[0] - (a[0] + t * vx), p[1] - (a[1] + t * vy));
}

/// Shortest distance from `p` to the region's drawn outline (to the centre for a point).
inline double distanceToOutline(const Region &r, const Vec2 &p)
{
    if (r.shape == Shape::Point || r.shape == Shape::Text)
        return std::hypot(p[0] - r.center[0], p[1] - r.center[1]);
    double best = std::numeric_limits<double>::infinity();
    for (const auto &loop : outlines(r)) {
        for (std::size_t i = 0; i < loop.size(); ++i)
            best = std::min(best, distanceToSegment(p, loop[i], loop[(i + 1) % loop.size()]));
    }
    for (const auto &path : openPaths(r)) {
        for (std::size_t i = 0; i + 1 < path.size(); ++i)
            best = std::min(best, distanceToSegment(p, path[i], path[i + 1]));
    }
    return best;
}

// ── Handles ──────────────────────────────────────────────────────────────────
// What the selected region offers to drag: a box's four corners, a polygon's
// vertices, a circle's rim, an annulus's two radii, an ellipse's two semi-axes,
// and a rotation knob standing off the top edge of a box or an ellipse.

enum class HandleKind { Vertex, Corner, Radius, InnerRadius, MajorAxis, MinorAxis, Rotate, VectorEnd };

/// How far from the centre, along the shape's +y axis, the edge the rotation
/// knob hangs from lies.
inline double knobEdge(const Region &r)
{
    switch (r.shape) {
    case Shape::Box:            return r.size[1] / 2.0;
    case Shape::Ellipse:        return r.semiAxes[1];
    case Shape::EllipseAnnulus: return r.outer[1];
    case Shape::BoxAnnulus:     return r.outer[1] / 2.0;
    default:                    return 0.0;
    }
}

struct Handle
{
    HandleKind kind{ HandleKind::Vertex };
    int index{ 0 };   ///< polygon vertex / box corner
    Vec2 pos{ 0.0, 0.0 };
};

/// The handles of a region. `knobOffset` is how far the rotation knob stands
/// off the edge, in pixels of the image (the viewer passes a fixed distance on
/// screen converted at the current zoom).
inline std::vector<Handle> handles(const Region &r, double knobOffset)
{
    std::vector<Handle> out;
    switch (r.shape) {
    case Shape::Point:
        break;
    case Shape::Circle:
        out.push_back({ HandleKind::Radius, 0, { r.center[0] + r.radius, r.center[1] } });
        break;
    case Shape::Annulus:
        out.push_back({ HandleKind::Radius, 0, { r.center[0] + r.radii[1], r.center[1] } });
        // On the other side, so the two never sit on top of each other.
        out.push_back({ HandleKind::InnerRadius, 0, { r.center[0] - r.radii[0], r.center[1] } });
        break;
    case Shape::Ellipse:
        out.push_back({ HandleKind::MajorAxis, 0, toWorld(r, { r.semiAxes[0], 0.0 }) });
        out.push_back({ HandleKind::MinorAxis, 0, toWorld(r, { 0.0, r.semiAxes[1] }) });
        out.push_back({ HandleKind::Rotate, 0, toWorld(r, { 0.0, r.semiAxes[1] + knobOffset }) });
        break;
    case Shape::Box: {
        const auto c = boxCorners(r);
        for (int i = 0; i < 4; ++i)
            out.push_back({ HandleKind::Corner, i, c[static_cast<std::size_t>(i)] });
        out.push_back({ HandleKind::Rotate, 0, toWorld(r, { 0.0, r.size[1] / 2.0 + knobOffset }) });
        break;
    }
    case Shape::Polygon:
    case Shape::Line:
        for (std::size_t i = 0; i < r.points.size(); ++i)
            out.push_back({ HandleKind::Vertex, static_cast<int>(i), r.points[i] });
        break;
    case Shape::Vector:
        out.push_back({ HandleKind::VectorEnd, 0, vectorEnd(r) });
        break;
    case Shape::EllipseAnnulus:
    case Shape::BoxAnnulus: {
        // The outer edge's two axes, and the knob; the inner one is typed.
        const double f = r.shape == Shape::EllipseAnnulus ? 1.0 : 0.5;
        out.push_back({ HandleKind::MajorAxis, 0, toWorld(r, { f * r.outer[0], 0.0 }) });
        out.push_back({ HandleKind::MinorAxis, 0, toWorld(r, { 0.0, f * r.outer[1] }) });
        out.push_back({ HandleKind::Rotate, 0, toWorld(r, { 0.0, knobEdge(r) + knobOffset }) });
        break;
    }
    case Shape::Text:
        break;
    }
    return out;
}

struct Hit
{
    enum Kind { None, Body, OnHandle } kind{ None };
    Handle handle;
    /// A Body hit that is only inside the region, not on its outline within the tolerance.
    /// The Point tool lets such a click through to place a point there (#947); an outline
    /// still grabs the region.
    bool interior{ false };
};

/// What a press at `p` lands on. Handles are tried first (only meaningful on
/// the selected region), then the body: inside it, or within `tolerance` of
/// its outline, so a thin box or the ring of an annulus can still be picked.
inline Hit hitTest(const Region &r, const Vec2 &p, double tolerance, double knobOffset,
                   bool withHandles)
{
    if (withHandles) {
        double best = tolerance;
        std::optional<Handle> found;
        for (const Handle &h : handles(r, knobOffset)) {
            const double d = std::hypot(p[0] - h.pos[0], p[1] - h.pos[1]);
            if (d <= best) {
                best = d;
                found = h;
            }
        }
        if (found)
            return { Hit::OnHandle, *found };
    }
    const bool onOutline = distanceToOutline(r, p) <= tolerance;
    if (onOutline || contains(r, p[0], p[1]))
        return { Hit::Body, {}, !onOutline };
    return {};
}

/// How far `p` is from what `hit` grabbed: the handle itself, or the region's outline. A handle
/// is picked within a tolerance, so it is not at distance 0; a ruler that is closer to the
/// pointer than the handle must still win the pick (#1016).
inline double hitDistance(const Region &r, const Hit &hit, const Vec2 &p)
{
    if (hit.kind == Hit::OnHandle)
        return std::hypot(p[0] - hit.handle.pos[0], p[1] - hit.handle.pos[1]);
    return distanceToOutline(r, p);
}

inline Region moved(Region r, double dx, double dy)
{
    r.center = { r.center[0] + dx, r.center[1] + dy };
    for (Vec2 &v : r.points)
        v = { v[0] + dx, v[1] + dy };
    return r;
}

/// A line or polygon with a new vertex on the segment nearest to `p`, at the
/// point of that segment closest to `p` (a polygon's closing segment included).
/// How a path gets more than its two ends: drawn as a segment, then given
/// vertices where it has to bend. Other shapes come back unchanged.
inline Region withVertexInserted(Region r, const Vec2 &p)
{
    if (!isPointList(r.shape) || r.points.size() < 2)
        return r;
    const std::size_t n = r.points.size();
    const std::size_t segments = r.shape == Shape::Polygon ? n : n - 1;
    double best = std::numeric_limits<double>::infinity();
    std::size_t at = 0;
    Vec2 foot = p;
    for (std::size_t i = 0; i < segments; ++i) {
        const Vec2 &a = r.points[i], &b = r.points[(i + 1) % n];
        const double dx = b[0] - a[0], dy = b[1] - a[1];
        const double len2 = dx * dx + dy * dy;
        const double t = len2 > 0.0
                ? std::clamp(((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / len2, 0.0, 1.0)
                : 0.0;
        const Vec2 q{ a[0] + t * dx, a[1] + t * dy };
        const double d = std::hypot(p[0] - q[0], p[1] - q[1]);
        if (d < best) {
            best = d;
            at = i;
            foot = q;
        }
    }
    r.points.insert(r.points.begin() + static_cast<std::ptrdiff_t>(at) + 1, foot);
    return r;
}

/// A line or polygon without vertex `index`; a line keeps two, a polygon
/// three, so what is left is still the shape.
inline Region withVertexRemoved(Region r, int index)
{
    const std::size_t minimum = r.shape == Shape::Polygon ? 3 : 2;
    if (!isPointList(r.shape) || index < 0 || index >= static_cast<int>(r.points.size())
        || r.points.size() <= minimum)
        return r;
    r.points.erase(r.points.begin() + index);
    return r;
}

/// Index of the vertex of a line or polygon nearest to `p` within `reach` (the
/// same unit as the vertices), or -1. What a right-click on a path means: on a
/// vertex it is for that vertex (remove it), elsewhere for the segment under it
/// (add one there).
inline int nearestVertex(const Region &r, const Vec2 &p, double reach)
{
    if (!isPointList(r.shape))
        return -1;
    int found = -1;
    double best = reach;
    for (std::size_t i = 0; i < r.points.size(); ++i) {
        const double d = std::hypot(r.points[i][0] - p[0], r.points[i][1] - p[1]);
        if (d <= best) {
            best = d;
            found = static_cast<int>(i);
        }
    }
    return found;
}

/// The region with handle `h` dragged to `p`. A box corner moves while the
/// opposite corner stays put (in the box's own axes, so a rotated box stays
/// rotated); radii and semi-axes follow the distance from the centre along
/// their own direction; the rotation knob turns the shape about its centre.
/// Sizes never drop below `minSize` pixels, so a drag cannot make a region
/// vanish under the cursor.
inline Region withHandleAt(Region r, const Handle &h, const Vec2 &p, double minSize = 0.5)
{
    const double dx = p[0] - r.center[0], dy = p[1] - r.center[1];
    const double dist = std::hypot(dx, dy);
    switch (h.kind) {
    case HandleKind::Vertex:
        if (h.index >= 0 && h.index < static_cast<int>(r.points.size()))
            r.points[static_cast<std::size_t>(h.index)] = p;
        break;
    case HandleKind::Corner: {
        if (r.shape != Shape::Box || h.index < 0 || h.index > 3)
            break;
        const Vec2 opposite = boxCorners(r)[static_cast<std::size_t>((h.index + 2) % 4)];
        const Vec2 span = rotated({ p[0] - opposite[0], p[1] - opposite[1] }, -r.angleDeg);
        const double w = std::max(minSize, std::abs(span[0]));
        const double hgt = std::max(minSize, std::abs(span[1]));
        // Keep the side the corner was dragged to, even when clamped.
        const Vec2 local{ std::copysign(w, span[0] == 0.0 ? 1.0 : span[0]),
                          std::copysign(hgt, span[1] == 0.0 ? 1.0 : span[1]) };
        const Vec2 half = rotated({ local[0] / 2.0, local[1] / 2.0 }, r.angleDeg);
        r.center = { opposite[0] + half[0], opposite[1] + half[1] };
        r.size = { w, hgt };
        break;
    }
    case HandleKind::Radius:
        if (r.shape == Shape::Circle)
            r.radius = std::max(minSize, dist);
        else if (r.shape == Shape::Annulus)
            r.radii[1] = std::max(r.radii[0] + minSize, dist);
        break;
    case HandleKind::InnerRadius:
        if (r.shape == Shape::Annulus)
            r.radii[0] = std::clamp(dist, 0.0, std::max(0.0, r.radii[1] - minSize));
        break;
    case HandleKind::MajorAxis:
    case HandleKind::MinorAxis: {
        const Vec2 l = toLocal(r, p);
        const int k = h.kind == HandleKind::MajorAxis ? 0 : 1;
        const double along = std::abs(l[static_cast<std::size_t>(k)]);
        if (r.shape == Shape::Ellipse) {
            r.semiAxes[static_cast<std::size_t>(k)] = std::max(minSize, along);
        } else if (r.shape == Shape::EllipseAnnulus || r.shape == Shape::BoxAnnulus) {
            // The outer edge follows; it never closes on the inner one.
            const double f = r.shape == Shape::EllipseAnnulus ? 1.0 : 2.0;
            const std::size_t i = static_cast<std::size_t>(k);
            r.outer[i] = std::max(r.inner[i] + minSize, f * along);
        }
        break;
    }
    case HandleKind::VectorEnd:
        if (r.shape == Shape::Vector && dist > 0.0) {
            r.length = std::max(minSize, dist);
            r.angleDeg = std::fmod(std::atan2(dy, dx) * 180.0 / kPi + 360.0, 360.0);
        }
        break;
    case HandleKind::Rotate: {
        if (dist <= 0.0)
            break;
        // The knob sits on the shape's +y axis: that axis now points at the cursor.
        double a = std::atan2(dy, dx) * 180.0 / kPi - 90.0;
        a = std::fmod(a, 360.0);
        if (a < 0.0)
            a += 360.0;
        r.angleDeg = a;
        break;
    }
    }
    return r;
}

/// A region whose numbers can be drawn and measured.
inline bool isUsable(const Region &r)
{
    const auto finite = [](const Vec2 &v) { return std::isfinite(v[0]) && std::isfinite(v[1]); };
    if (!isPointList(r.shape) && !finite(r.center))
        return false;
    switch (r.shape) {
    case Shape::Point:   return true;
    case Shape::Circle:  return std::isfinite(r.radius) && r.radius > 0.0;
    case Shape::Ellipse: return finite(r.semiAxes) && r.semiAxes[0] > 0.0 && r.semiAxes[1] > 0.0
                                && std::isfinite(r.angleDeg);
    case Shape::Box:     return finite(r.size) && r.size[0] > 0.0 && r.size[1] > 0.0
                                && std::isfinite(r.angleDeg);
    case Shape::Annulus: return finite(r.radii) && r.radii[0] >= 0.0 && r.radii[1] > r.radii[0];
    case Shape::Polygon:
        return r.points.size() >= 3
                && std::all_of(r.points.begin(), r.points.end(), finite);
    case Shape::Line:
        return r.points.size() >= 2
                && std::all_of(r.points.begin(), r.points.end(), finite);
    case Shape::Vector:  return std::isfinite(r.length) && r.length > 0.0 && std::isfinite(r.angleDeg);
    case Shape::Text:    return true;
    case Shape::EllipseAnnulus:
    case Shape::BoxAnnulus:
        return finite(r.inner) && finite(r.outer) && std::isfinite(r.angleDeg)
                && r.inner[0] >= 0.0 && r.inner[1] >= 0.0 && r.outer[0] > r.inner[0]
                && r.outer[1] > r.inner[1];
    }
    return false;
}

// ── Canonical JSON (the backend's region model) ──────────────────────────────

/// The region as a canonical `image`-frame region in pixels. `originOffset` is
/// added to every position: 0 for the backend's statistics (0-based), 1 for a
/// region file or a conversion run with `origin: 1`.
inline QJsonObject toCanonical(const Region &r, double originOffset)
{
    const auto pos = [originOffset](const Vec2 &v) {
        return QJsonArray{ v[0] + originOffset, v[1] + originOffset };
    };
    QJsonObject o{ { QStringLiteral("shape"), shapeName(r.shape) },
                   { QStringLiteral("frame"), QStringLiteral("image") },
                   { QStringLiteral("unit"), QStringLiteral("pix") } };
    switch (r.shape) {
    case Shape::Point:
        o[QStringLiteral("center")] = pos(r.center);
        break;
    case Shape::Circle:
        o[QStringLiteral("center")] = pos(r.center);
        o[QStringLiteral("radius")] = r.radius;
        break;
    case Shape::Ellipse:
        o[QStringLiteral("center")] = pos(r.center);
        o[QStringLiteral("semi_axes")] = QJsonArray{ r.semiAxes[0], r.semiAxes[1] };
        o[QStringLiteral("angle_deg")] = r.angleDeg;
        break;
    case Shape::Box:
        o[QStringLiteral("center")] = pos(r.center);
        o[QStringLiteral("size")] = QJsonArray{ r.size[0], r.size[1] };
        o[QStringLiteral("angle_deg")] = r.angleDeg;
        break;
    case Shape::Annulus:
        o[QStringLiteral("center")] = pos(r.center);
        o[QStringLiteral("radii")] = QJsonArray{ r.radii[0], r.radii[1] };
        break;
    case Shape::Polygon:
    case Shape::Line: {
        QJsonArray pts;
        for (const Vec2 &v : r.points)
            pts.append(pos(v));
        o[QStringLiteral("points")] = pts;
        break;
    }
    case Shape::Vector:
        o[QStringLiteral("center")] = pos(r.center);
        o[QStringLiteral("length")] = r.length;
        o[QStringLiteral("angle_deg")] = r.angleDeg;
        break;
    case Shape::Text:
        o[QStringLiteral("center")] = pos(r.center);
        o[QStringLiteral("text")] = r.text;
        break;
    case Shape::EllipseAnnulus:
    case Shape::BoxAnnulus:
        o[QStringLiteral("center")] = pos(r.center);
        o[QStringLiteral("inner")] = QJsonArray{ r.inner[0], r.inner[1] };
        o[QStringLiteral("outer")] = QJsonArray{ r.outer[0], r.outer[1] };
        o[QStringLiteral("angle_deg")] = r.angleDeg;
        break;
    }
    if (r.sourceLine > 0)
        o[QStringLiteral("source_line")] = r.sourceLine;
    QJsonObject props = r.props;
    if (!r.name.isEmpty())
        props[QStringLiteral("text")] = r.name;
    writeStyleToProps(r, props);
    if (!props.isEmpty())
        o[QStringLiteral("props")] = props;
    return o;
}

namespace detail {
inline bool readPair(const QJsonObject &o, const QString &key, Vec2 *out)
{
    const QJsonArray a = o.value(key).toArray();
    if (a.size() != 2 || !a.at(0).isDouble() || !a.at(1).isDouble())
        return false;
    *out = { a.at(0).toDouble(), a.at(1).toDouble() };
    return std::isfinite((*out)[0]) && std::isfinite((*out)[1]);
}
}   // namespace detail

/// Read a canonical `image`-frame region in pixels (sizes in `pix`) into a
/// Region, subtracting `originOffset` from the positions. Fails, with a reason,
/// on anything else: a sky region must be converted by the backend first.
inline bool fromCanonical(const QJsonObject &o, double originOffset, Region *out,
                          QString *error = nullptr)
{
    const auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    const QString frame = o.value(QStringLiteral("frame")).toString(QStringLiteral("image"));
    const QString unit = o.value(QStringLiteral("unit")).toString(QStringLiteral("pix"));
    if (frame != QStringLiteral("image") || unit != QStringLiteral("pix"))
        return fail(QStringLiteral("the region is in %1 (%2), not in pixels").arg(frame, unit));
    const auto shape = shapeFromName(o.value(QStringLiteral("shape")).toString());
    if (!shape)
        return fail(QStringLiteral("unknown shape '%1'")
                            .arg(o.value(QStringLiteral("shape")).toString()));
    Region r;
    r.shape = *shape;
    const auto shift = [originOffset](Vec2 v) { return Vec2{ v[0] - originOffset, v[1] - originOffset }; };
    if (isPointList(r.shape)) {
        for (const QJsonValue &pv : o.value(QStringLiteral("points")).toArray()) {
            const QJsonArray p = pv.toArray();
            if (p.size() != 2 || !p.at(0).isDouble() || !p.at(1).isDouble())
                return fail(QStringLiteral("a %1 vertex is not a pair of numbers").arg(shapeName(r.shape)));
            r.points.push_back(shift({ p.at(0).toDouble(), p.at(1).toDouble() }));
        }
    } else {
        Vec2 c;
        if (!detail::readPair(o, QStringLiteral("center"), &c))
            return fail(QStringLiteral("the region has no centre"));
        r.center = shift(c);
    }
    const double angle = o.value(QStringLiteral("angle_deg")).toDouble(0.0);
    switch (r.shape) {
    case Shape::Circle:
        r.radius = o.value(QStringLiteral("radius")).toDouble(-1.0);
        break;
    case Shape::Ellipse:
        if (!detail::readPair(o, QStringLiteral("semi_axes"), &r.semiAxes))
            return fail(QStringLiteral("the ellipse has no semi-axes"));
        r.angleDeg = angle;
        break;
    case Shape::Box:
        if (!detail::readPair(o, QStringLiteral("size"), &r.size))
            return fail(QStringLiteral("the box has no size"));
        r.angleDeg = angle;
        break;
    case Shape::Annulus:
        if (!detail::readPair(o, QStringLiteral("radii"), &r.radii))
            return fail(QStringLiteral("the annulus has no radii"));
        break;
    case Shape::Vector:
        r.length = o.value(QStringLiteral("length")).toDouble(-1.0);
        r.angleDeg = angle;
        break;
    case Shape::Text:
        r.text = o.value(QStringLiteral("text")).toString();
        break;
    case Shape::EllipseAnnulus:
    case Shape::BoxAnnulus:
        if (!detail::readPair(o, QStringLiteral("inner"), &r.inner)
            || !detail::readPair(o, QStringLiteral("outer"), &r.outer))
            return fail(QStringLiteral("the %1 has no inner and outer size").arg(shapeName(r.shape)));
        r.angleDeg = angle;
        break;
    case Shape::Point:
    case Shape::Polygon:
    case Shape::Line:
        break;
    }
    if (!isUsable(r))
        return fail(r.shape == Shape::Line
                            ? QStringLiteral("the line has fewer than two vertices")
                            : QStringLiteral("the %1 has no size (a size is zero, negative, "
                                             "missing, or an inner edge reaches the outer one)")
                                      .arg(shapeName(r.shape)));
    const QJsonObject props = o.value(QStringLiteral("props")).toObject();
    r.props = props;
    r.name = props.value(QStringLiteral("text")).toString();
    readStyleFromProps(r);
    r.sourceLine = o.value(QStringLiteral("source_line")).toInt(0);
    *out = r;
    return true;
}

// ── The list ─────────────────────────────────────────────────────────────────

/// The rows (statistics, path profiles) measured on regions that were in the
/// list before and are not now; \a rowRegion maps each row to its region. A
/// region that is back (Undo) takes no row: its rows went when it was deleted.
inline QStringList rowsOfRemovedRegions(const QHash<QString, int> &rowRegion,
                                        const QSet<int> &before, const QSet<int> &now)
{
    QStringList rows;
    for (auto it = rowRegion.cbegin(); it != rowRegion.cend(); ++it)
        if (before.contains(it.value()) && !now.contains(it.value()))
            rows << it.key();
    rows.sort();
    return rows;
}

/// Whether an answer tagged \a tagged (the generation of the Analyse that asked) is still the
/// one wanted for its region: \a latest holds the newest generation per region id and loses the
/// entry when the region is deleted. A later Analyse, or a deleted region, makes it stale.
inline bool spectrumAnswerIsCurrent(const QHash<int, quint64> &latest, int regionId, quint64 tagged)
{
    const auto it = latest.constFind(regionId);
    return it != latest.cend() && it.value() == tagged;
}

/// The regions of one window, the selected one, and an undo stack. Every
/// change pushes the state before it; a drag is one change however many mouse
/// moves it takes (beginGesture / endGesture).
class RegionList
{
public:
    const std::vector<Region> &regions() const { return m_regions; }
    int count() const { return static_cast<int>(m_regions.size()); }
    bool isEmpty() const { return m_regions.empty(); }

    const Region *find(int id) const
    {
        for (const Region &r : m_regions) {
            if (r.id == id)
                return &r;
        }
        return nullptr;
    }

    int selectedId() const { return m_selected; }
    const Region *selected() const { return find(m_selected); }
    /// The selected region when it is drawn; null when none is selected or it
    /// is hidden in Session Data (#388). What the image side may delete or
    /// edit: a hidden region is acted on from its Session Data row only.
    const Region *selectedVisible() const
    {
        const Region *r = selected();
        return r && r->visible ? r : nullptr;
    }

    /// Select `id` (-1 for none). Selection alone is not an undoable change.
    bool select(int id)
    {
        if (id != -1 && !find(id))
            return false;
        m_selected = id;
        return true;
    }

    /// Add a region, give it an id and, when it has none, a name ("Box 3"),
    /// and select it. Returns the id.
    int add(Region r)
    {
        pushUndo();
        r.id = m_nextId++;
        if (r.name.isEmpty())
            r.name = nextName(r);
        m_regions.push_back(r);
        m_selected = r.id;
        return r.id;
    }

    /// Add several regions as ONE change (a region file read whole): one undo
    /// step takes them all back, and a file of hundreds does not push hundreds
    /// of snapshots. The first one added is selected. Returns their ids.
    /// @p sourceFile names the file they came from: Session Data groups them
    /// under it.
    std::vector<int> addAll(const std::vector<Region> &regions, const QString &sourceFile = QString())
    {
        std::vector<int> ids;
        if (regions.empty())
            return ids;
        pushUndo();
        const int batch = ++m_batches;
        for (Region r : regions) {
            r.id = m_nextId++;
            r.batch = batch;
            if (!sourceFile.isEmpty())
                r.sourceFile = sourceFile;
            if (r.name.isEmpty())
                r.name = nextName(r);
            m_regions.push_back(r);
            ids.push_back(r.id);
        }
        m_selected = ids.front();
        return ids;
    }

    /// Replace the geometry/properties of the region with `r.id`.
    bool replace(const Region &r)
    {
        for (Region &mine : m_regions) {
            if (mine.id != r.id)
                continue;
            if (!m_inGesture)
                pushUndo();
            else
                m_gestureChanged = true;
            mine = r;
            return true;
        }
        return false;
    }

    bool remove(int id)
    {
        const auto it = std::find_if(m_regions.begin(), m_regions.end(),
                                     [id](const Region &r) { return r.id == id; });
        if (it == m_regions.end())
            return false;
        pushUndo();
        m_regions.erase(it);
        if (m_selected == id)
            m_selected = -1;
        return true;
    }

    /// Remove the regions in @p ids as ONE change (a whole import deleted from
    /// Session Data). Returns how many went; no undo step when none did.
    int removeAll(const std::vector<int> &ids)
    {
        const auto listed = [&ids](const Region &r) {
            return std::find(ids.begin(), ids.end(), r.id) != ids.end();
        };
        const auto n = std::count_if(m_regions.begin(), m_regions.end(), listed);
        if (n == 0)
            return 0;
        pushUndo();
        m_regions.erase(std::remove_if(m_regions.begin(), m_regions.end(), listed), m_regions.end());
        if (!find(m_selected))
            m_selected = -1;
        return static_cast<int>(n);
    }

    /// Show or hide the regions in @p ids as ONE change (#388). A hidden
    /// region that was selected is let go: nothing on the views would say
    /// what the next Delete or drag acts on. Returns how many changed; no
    /// undo step when none did.
    int setVisible(const std::vector<int> &ids, bool visible)
    {
        const auto changes = [&ids, visible](const Region &r) {
            return r.visible != visible && std::find(ids.begin(), ids.end(), r.id) != ids.end();
        };
        const auto n = std::count_if(m_regions.begin(), m_regions.end(), changes);
        if (n == 0)
            return 0;
        pushUndo();
        for (Region &r : m_regions) {
            if (!changes(r))
                continue;
            r.visible = visible;
            if (!visible && r.id == m_selected)
                m_selected = -1;
        }
        return static_cast<int>(n);
    }
    bool setVisible(int id, bool visible) { return setVisible(std::vector<int>{ id }, visible) > 0; }

    /// Give region @p id a new name (one undo step). A label the region file
    /// drew next to it is the name too, so it follows. False on an empty name,
    /// an unknown id, or the name it already has.
    bool rename(int id, const QString &name)
    {
        const QString n = name.trimmed();
        for (Region &r : m_regions) {
            if (r.id != id)
                continue;
            if (n.isEmpty() || n == r.name)
                return false;
            pushUndo();
            r.name = n;
            if (r.props.contains(QStringLiteral("text")))
                r.props[QStringLiteral("text")] = n;
            return true;
        }
        return false;
    }

    /// Mark region @p id as a background region or as a source (one undo
    /// step; issue #401). A region without an area cannot be a background.
    /// False when nothing changes.
    bool setBackground(int id, bool background)
    {
        for (Region &r : m_regions) {
            if (r.id != id)
                continue;
            if (isBackground(r) == background || (background && !hasArea(r.shape)))
                return false;
            pushUndo();
            if (background)
                r.props[QStringLiteral("source")] = false;
            else
                r.props.remove(QStringLiteral("source"));
            return true;
        }
        return false;
    }

    /// Change the style of the regions in @p ids as ONE undo step (#583): only
    /// the fields @p change sets, so a multi-selection keeps what differs
    /// between its regions. Returns how many changed; no undo step when none.
    int setStyle(const std::vector<int> &ids, const StyleChange &change)
    {
        const auto wanted = [&](const Region &r) {
            return std::find(ids.begin(), ids.end(), r.id) != ids.end()
                    && !(styleOf(r) == applied(styleOf(r), change));
        };
        const auto n = std::count_if(m_regions.begin(), m_regions.end(), wanted);
        if (n == 0)
            return 0;
        pushUndo();
        for (Region &r : m_regions)
            if (wanted(r))
                applyStyle(r, applied(styleOf(r), change));
        return static_cast<int>(n);
    }

    /// How many regions are hidden.
    int hiddenCount() const
    {
        return static_cast<int>(std::count_if(m_regions.begin(), m_regions.end(),
                                              [](const Region &r) { return !r.visible; }));
    }

    void clear()
    {
        if (m_regions.empty())
            return;
        pushUndo();
        m_regions.clear();
        m_selected = -1;
    }

    /// A drag starts: the state before it is what Undo goes back to.
    void beginGesture()
    {
        if (m_inGesture)
            return;
        m_gestureSnapshot = snapshot();
        m_inGesture = true;
        m_gestureChanged = false;
    }

    /// The drag ends. Returns whether it changed anything (nothing to undo otherwise).
    bool endGesture()
    {
        if (!m_inGesture)
            return false;
        m_inGesture = false;
        if (!m_gestureChanged)
            return false;
        m_undo.push_back(m_gestureSnapshot);
        trimUndo();
        m_redo.clear();
        return true;
    }

    bool inGesture() const { return m_inGesture; }
    bool canUndo() const { return !m_undo.empty(); }
    bool canRedo() const { return !m_redo.empty(); }

    bool undo()
    {
        if (m_inGesture || m_undo.empty())
            return false;
        m_redo.push_back(snapshot());
        restore(m_undo.back());
        m_undo.pop_back();
        return true;
    }

    bool redo()
    {
        if (m_inGesture || m_redo.empty())
            return false;
        m_undo.push_back(snapshot());
        restore(m_redo.back());
        m_redo.pop_back();
        return true;
    }

    /// The region a press at `p` lands on: the selected region's handles
    /// first; then an outline within `tolerance`, topmost (last drawn) first;
    /// then the smallest region the press is inside. Smallest, not topmost: a
    /// small region drawn before a large one around it must stay reachable.
    /// -1 when none. Hidden regions are not there to be pressed on.
    int regionAt(const Vec2 &p, double tolerance, double knobOffset, Hit *hit) const
    {
        if (hit)
            *hit = {};
        const Region *sel = selected();
        if (sel && sel->visible) {
            const Hit h = hitTest(*sel, p, tolerance, knobOffset, /*withHandles=*/true);
            if (h.kind == Hit::OnHandle) {
                if (hit)
                    *hit = h;
                return sel->id;
            }
        }
        for (auto it = m_regions.rbegin(); it != m_regions.rend(); ++it) {
            if (it->visible && distanceToOutline(*it, p) <= tolerance) {
                if (hit)
                    hit->kind = Hit::Body;
                return it->id;
            }
        }
        int best = -1;
        double bestArea = std::numeric_limits<double>::infinity();
        for (auto it = m_regions.rbegin(); it != m_regions.rend(); ++it) {
            if (!it->visible || !contains(*it, p[0], p[1]))
                continue;
            const auto b = bounds(*it);
            const double area = (b[1] - b[0]) * (b[3] - b[2]);
            if (area < bestArea) {
                bestArea = area;
                best = it->id;
            }
        }
        if (best >= 0 && hit) {
            hit->kind = Hit::Body;
            hit->interior = true;
        }
        return best;
    }

    /// The rings read from the same multi-radius annulus as region `id`
    /// (same file line, same centre), `id` included: they move together.
    std::vector<int> ringGroup(int id) const
    {
        std::vector<int> out;
        const Region *r = find(id);
        if (!r)
            return out;
        if (r->sourceLine <= 0 || !isRing(r->shape)) {
            out.push_back(id);
            return out;
        }
        for (const Region &o : m_regions) {
            if (o.sourceLine == r->sourceLine && o.batch == r->batch && o.shape == r->shape
                && std::abs(o.center[0] - r->center[0]) < 1e-9
                && std::abs(o.center[1] - r->center[1]) < 1e-9)
                out.push_back(o.id);
        }
        return out;
    }

    static constexpr int kUndoDepth = 100;

private:
    struct Snapshot
    {
        std::vector<Region> regions;
        int selected{ -1 };
    };

    Snapshot snapshot() const { return { m_regions, m_selected }; }
    void restore(const Snapshot &s)
    {
        m_regions = s.regions;
        m_selected = find(s.selected) ? s.selected : -1;
    }
    void pushUndo()
    {
        m_undo.push_back(snapshot());
        trimUndo();
        m_redo.clear();
    }
    void trimUndo()
    {
        if (static_cast<int>(m_undo.size()) > kUndoDepth)
            m_undo.erase(m_undo.begin());
    }

    std::vector<Region> m_regions;
    int m_selected{ -1 };
    int m_nextId{ 1 };
    int m_batches{ 0 };
    std::array<int, kShapeCount> m_named{};   ///< per shape, so names read "Box 1", "Circle 1", "Box 2"
    int m_polylines{ 0 };                     ///< a line of three vertices or more counts apart from "Line n"

    /// "Box 3". A line with a bend in it is a path, and reads "Polyline 1".
    QString nextName(const Region &r)
    {
        const bool path = r.shape == Shape::Line && r.points.size() > 2;
        return QStringLiteral("%1 %2")
                .arg(path ? QStringLiteral("Polyline") : shapeLabel(r.shape))
                .arg(path ? ++m_polylines : ++m_named[static_cast<std::size_t>(r.shape)]);
    }
    std::vector<Snapshot> m_undo, m_redo;
    Snapshot m_gestureSnapshot;
    bool m_inGesture{ false };
    bool m_gestureChanged{ false };
};

}   // namespace visivo::regions

#endif   // REGION_MODEL_H
