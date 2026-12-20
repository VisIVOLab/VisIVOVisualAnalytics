#pragma once

// PublicationFigureSpec.h
// What the Publication Figure dialog asks of the backend (issue #41), as pure
// logic with no widget and no VTK so that it can be unit-tested: the options and
// their defaults (the one-click figure the tool always made), the request body of
// POST /v1/products/publication_figure, the output formats, the colour-map choice,
// and the window's overlays (contour lines, regions, text and
// arrow annotations) in the canonical region form the backend draws
// (backend/app/figure_overlays.py), so that nothing is drawn twice by two rules.

#include "AnnotationStyle.h"
#include "ContourSettings.h"
#include "RegionModel.h"
#include "app/BackendClient.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace visivo::figure {

/// The file formats of a figure; the backend writes them with matplotlib (the 3-D
/// Save View As, renderexport::Format, draws its own with a Qt painter).
struct FormatInfo
{
    const char *key;        ///< what the backend reads from the extension
    const char *label;
};
inline const std::vector<FormatInfo> &formats()
{
    static const std::vector<FormatInfo> f{ { "png", "PNG image" },
                                            { "pdf", "PDF document" },
                                            { "svg", "SVG image" },
                                            { "eps", "Encapsulated PostScript" } };
    return f;
}

/// The colour maps a figure offers, from the names the backend can set (its answer
/// to the viewer's registry, src/vtk/ColorMaps.cpp, POST
/// /v1/products/figure_colour_maps): the perceptually uniform ones
/// first, the rest alphabetically.
inline QStringList orderedColourMaps(const QStringList &names)
{
    static const QStringList first{ "Inferno", "Viridis", "Magma", "Plasma", "Cividis", "CoolWarm",
                                    "Gray" };
    QStringList head, rest;
    for (const QString &f : first)
        for (const QString &n : names)
            if (n == f)
                head << n;
    for (const QString &n : names)
        if (!first.contains(n))
            rest << n;
    rest.sort(Qt::CaseInsensitive);
    return head + rest;
}

/// One line of the dialog's colour-map list.
struct ColourMapChoice
{
    enum class Kind
    {
        Window,     ///< the window's own table, sent as colours (exact whatever the map)
        Registry,   ///< a map of the viewer's registry, set by name on the backend
        Extra       ///< a matplotlib map the viewer has not
    };
    Kind kind{ Kind::Registry };
    QString name;       ///< what the request's `cmap` says
    QString label;      ///< what the list shows
    bool exact{ true }; ///< false: the backend draws a close matplotlib map, not the viewer's
    QString drawnAs;    ///< that matplotlib map
};

/// The dialog's colour-map list, in order: the window's own table first (when it
/// has one to send and the backend does not already draw its map exactly by name),
/// then the viewer's registry, then matplotlib's own maps. Before the backend has
/// answered (@p answer not valid) the whole registry is offered, none flagged; after,
/// only the maps it can set, each with whether it is exact.
inline QList<ColourMapChoice> colourMapChoices(const QStringList &registry,
                                               const BackendFigureColourMaps &answer,
                                               const QString &windowMap, bool windowHasTable)
{
    using Kind = ColourMapChoice::Kind;
    QList<ColourMapChoice> out;
    QStringList names = registry;
    const auto exactByName = [&](const QString &n) {
        for (const auto &m : answer.maps)
            if (m.exact && m.name.compare(n, Qt::CaseInsensitive) == 0)
                return true;
        return false;
    };
    if (answer.valid) {
        names.clear();
        for (const auto &m : answer.maps)
            names << m.name;
    }
    // A hand-made or unnamed table has no name for the backend: it is sent as
    // colours, with Inferno as the name an older backend would fall back to.
    if (windowHasTable && windowMap.isEmpty())
        out.append({ Kind::Window, QStringLiteral("Inferno"), QStringLiteral("Window colours"),
                     true, {} });
    else if (windowHasTable && !exactByName(windowMap))
        out.append({ Kind::Window, windowMap, windowMap + QStringLiteral(" (window)"), true, {} });
    for (const QString &n : orderedColourMaps(names)) {
        ColourMapChoice c{ Kind::Registry, n, n, true, {} };
        for (const auto &m : answer.maps)
            if (m.name == n) {
                c.exact = m.exact;
                c.drawnAs = m.drawnAs;
                break;
            }
        out.append(c);
    }
    if (answer.valid)
        for (const QString &n : answer.extra)
            out.append({ Kind::Extra, n, n, true, {} });
    return out;
}

/// Whether two lists read the same in the combo: rebuilding one that would not
/// change closed the open popup and swallowed the user's click.
inline bool sameColourMapChoices(const QList<ColourMapChoice> &a, const QList<ColourMapChoice> &b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i)
        if (a[i].kind != b[i].kind || a[i].name != b[i].name || a[i].label != b[i].label
            || a[i].exact != b[i].exact || a[i].drawnAs != b[i].drawnAs)
            return false;
    return true;
}

/// What the dialog says under the colour map for @p c: that it is drawn with a
/// close matplotlib map and not the window's own (a stand-in, not an error).
inline QString approximationNote(const ColourMapChoice &c)
{
    if (c.kind != ColourMapChoice::Kind::Registry || c.exact || c.drawnAs.isEmpty())
        return {};
    return QStringLiteral("Drawn with matplotlib's %1, close to but not the same as the "
                          "window's map.").arg(c.drawnAs);
}

/// The figure's colour map for the window's: the name in @p available (the dialog's
/// list) that spells it, in any case, else Inferno. A map of the viewer's that the
/// backend cannot set (a hand-made or unnamed table) has none.
inline QString colourMapFor(const QString &windowMap, const QStringList &available)
{
    for (const QString &m : available)
        if (m.compare(windowMap, Qt::CaseInsensitive) == 0)
            return m;
    return QStringLiteral("Inferno");
}

/// The sky frame of a figure's ticks and grid for the window's coordinate choice
/// (its Galactic and Ecliptic actions; Equatorial and the rest are native).
inline QString frameForWindow(bool galactic, bool ecliptic)
{
    return galactic ? QStringLiteral("galactic")
                    : ecliptic ? QStringLiteral("ecliptic") : QStringLiteral("native");
}

/// The scale bar's length is typed in a unit that is picked: with the unit on
/// automatic the backend reads a typed length in the unit it picks from the image's
/// width, which the user cannot tell, so the length is for an explicit unit only.
inline bool scaleBarLengthEnabled(const QString &unit)
{
    return unit != QLatin1String("auto");
}

/// Everything the dialog edits. The defaults are the one-click figure's.
struct Options
{
    // Image
    QString cmap{ QStringLiteral("Inferno") };
    /// The window's own colours (256 RGB rows in 0..1, lowest value first), when the
    /// choice is the window's map and not a name: the backend then draws exactly them.
    QJsonArray lut;
    QString stretch{ QStringLiteral("linear") };   ///< linear sqrt squared log asinh sinh power
    double gamma{ 1.0 };
    double percent{ 99.5 };
    bool useRange{ false };                        ///< vmin/vmax below, as the window shows
    double vmin{ 0.0 };
    double vmax{ 1.0 };
    /// The unit the window shows the values in, when it is not the file's (Units > Show
    /// as, issue #856): the file's value times valueScale is the value shown, vmin/vmax
    /// are in it, and the backend draws and labels the figure in it.
    double valueScale{ 1.0 };
    QString valueUnit;
    // Text
    QString title;
    QString xlabel;
    QString ylabel;
    QString fontFamily{ QStringLiteral("sans-serif") };
    double titleSize{ 12.0 };
    double labelSize{ 10.0 };
    double tickSize{ 10.0 };
    double colorbarLabelSize{ 10.0 };
    // Axes and colour bar
    bool grid{ true };
    QString frame{ QStringLiteral("native") };     ///< native fk5 icrs galactic ecliptic
    QString tickFormat{ QStringLiteral("auto") };  ///< auto sexagesimal degrees
    bool colorbar{ true };
    QString colorbarPosition{ QStringLiteral("right") };
    QString colorbarLabel;
    // Marks
    bool beam{ false };
    QString beamPosition{ QStringLiteral("bottom-left") };
    bool scaleBar{ false };
    double scaleBarLength{ 0.0 };                  ///< 0 = a round length
    QString scaleBarUnit{ QStringLiteral("auto") };   ///< auto arcsec arcmin deg
    QString scaleBarPosition{ QStringLiteral("bottom-right") };
    bool compass{ false };
    QString compassPosition{ QStringLiteral("top-right") };
    // What the window shows over the image
    bool contours{ false };
    bool regions{ false };
    bool annotations{ false };
    bool catalogues{ false };   ///< every catalogue overlay the window shows (#889)
    // Output
    double widthIn{ 8.0 };
    double heightIn{ 6.5 };
    int dpi{ 200 };
    bool crop{ true };
    QString format{ QStringLiteral("png") };
};

/// The options as a plain map, kept with the figure's Session Data row so that
/// opening the row puts the dialog back as it was left (#861). The window's own
/// colour table (`lut`, 256 rows) is not kept: it is read from the window again.
inline QVariantMap optionsToMap(const Options &o)
{
    QVariantMap m;
    m.insert(QStringLiteral("cmap"), o.cmap);
    m.insert(QStringLiteral("stretch"), o.stretch);
    m.insert(QStringLiteral("gamma"), o.gamma);
    m.insert(QStringLiteral("percent"), o.percent);
    m.insert(QStringLiteral("useRange"), o.useRange);
    m.insert(QStringLiteral("vmin"), o.vmin);
    m.insert(QStringLiteral("vmax"), o.vmax);
    m.insert(QStringLiteral("valueScale"), o.valueScale);
    m.insert(QStringLiteral("valueUnit"), o.valueUnit);
    m.insert(QStringLiteral("title"), o.title);
    m.insert(QStringLiteral("xlabel"), o.xlabel);
    m.insert(QStringLiteral("ylabel"), o.ylabel);
    m.insert(QStringLiteral("fontFamily"), o.fontFamily);
    m.insert(QStringLiteral("titleSize"), o.titleSize);
    m.insert(QStringLiteral("labelSize"), o.labelSize);
    m.insert(QStringLiteral("tickSize"), o.tickSize);
    m.insert(QStringLiteral("colorbarLabelSize"), o.colorbarLabelSize);
    m.insert(QStringLiteral("grid"), o.grid);
    m.insert(QStringLiteral("frame"), o.frame);
    m.insert(QStringLiteral("tickFormat"), o.tickFormat);
    m.insert(QStringLiteral("colorbar"), o.colorbar);
    m.insert(QStringLiteral("colorbarPosition"), o.colorbarPosition);
    m.insert(QStringLiteral("colorbarLabel"), o.colorbarLabel);
    m.insert(QStringLiteral("beam"), o.beam);
    m.insert(QStringLiteral("beamPosition"), o.beamPosition);
    m.insert(QStringLiteral("scaleBar"), o.scaleBar);
    m.insert(QStringLiteral("scaleBarLength"), o.scaleBarLength);
    m.insert(QStringLiteral("scaleBarUnit"), o.scaleBarUnit);
    m.insert(QStringLiteral("scaleBarPosition"), o.scaleBarPosition);
    m.insert(QStringLiteral("compass"), o.compass);
    m.insert(QStringLiteral("compassPosition"), o.compassPosition);
    m.insert(QStringLiteral("contours"), o.contours);
    m.insert(QStringLiteral("regions"), o.regions);
    m.insert(QStringLiteral("annotations"), o.annotations);
    m.insert(QStringLiteral("catalogues"), o.catalogues);
    m.insert(QStringLiteral("widthIn"), o.widthIn);
    m.insert(QStringLiteral("heightIn"), o.heightIn);
    m.insert(QStringLiteral("dpi"), o.dpi);
    m.insert(QStringLiteral("crop"), o.crop);
    m.insert(QStringLiteral("format"), o.format);
    return m;
}

/// The options of optionsToMap(); a key that is missing keeps @p base's value, so
/// a record written by an older build still opens.
inline Options optionsFromMap(const QVariantMap &m, const Options &base = {})
{
    Options o = base;
    const auto str = [&m](const char *k, QString &to) {
        if (m.contains(QLatin1String(k)))
            to = m.value(QLatin1String(k)).toString();
    };
    const auto num = [&m](const char *k, double &to) {
        if (m.contains(QLatin1String(k)))
            to = m.value(QLatin1String(k)).toDouble();
    };
    const auto flag = [&m](const char *k, bool &to) {
        if (m.contains(QLatin1String(k)))
            to = m.value(QLatin1String(k)).toBool();
    };
    str("cmap", o.cmap);               str("stretch", o.stretch);
    num("gamma", o.gamma);             num("percent", o.percent);
    flag("useRange", o.useRange);      num("vmin", o.vmin);        num("vmax", o.vmax);
    num("valueScale", o.valueScale);   str("valueUnit", o.valueUnit);
    str("title", o.title);             str("xlabel", o.xlabel);    str("ylabel", o.ylabel);
    str("fontFamily", o.fontFamily);
    num("titleSize", o.titleSize);     num("labelSize", o.labelSize);
    num("tickSize", o.tickSize);       num("colorbarLabelSize", o.colorbarLabelSize);
    flag("grid", o.grid);              str("frame", o.frame);      str("tickFormat", o.tickFormat);
    flag("colorbar", o.colorbar);      str("colorbarPosition", o.colorbarPosition);
    str("colorbarLabel", o.colorbarLabel);
    flag("beam", o.beam);              str("beamPosition", o.beamPosition);
    flag("scaleBar", o.scaleBar);      num("scaleBarLength", o.scaleBarLength);
    str("scaleBarUnit", o.scaleBarUnit); str("scaleBarPosition", o.scaleBarPosition);
    flag("compass", o.compass);        str("compassPosition", o.compassPosition);
    flag("contours", o.contours);      flag("regions", o.regions);
    flag("annotations", o.annotations);   flag("catalogues", o.catalogues);
    num("widthIn", o.widthIn);         num("heightIn", o.heightIn);
    if (m.contains(QStringLiteral("dpi")))
        o.dpi = m.value(QStringLiteral("dpi")).toInt();
    flag("crop", o.crop);              str("format", o.format);
    return o;
}

/// One text or arrow annotation of the image window (its world is the image's
/// 0-based pixels, as the regions'). The label is at (x, y), an arrow's tip at
/// (tipX, tipY).
struct Note
{
    bool arrow{ false };
    QString text;
    double x{ 0 }, y{ 0 };
    double tipX{ 0 }, tipY{ 0 };
    /// How the window draws it (colour, font, halo, arrow width, line, head): the figure
    /// draws the same, so it looks like the window (#949).
    visivo::annot::AnnotationStyle style;
};

/// The annotations as canonical image-frame regions (1-based pixels): an arrow a
/// `vector` from the label to the tip, the text a `text` at the label. The style travels as
/// the regions' own props (`color`, `width`, `dash`, `fontsize`) plus `bold`, `halo` and
/// `head_size`. @p pxPerScreen (image pixels per screen pixel of the window, 0: unknown) lets
/// the figure draw the text and the arrow at the share of the picture they have on screen.
inline QJsonArray noteRegions(const std::vector<Note> &notes, double pxPerScreen = 0.0,
                                double deviceRatio = 1.0)
{
    QJsonArray out;
    for (const Note &n : notes) {
        if (n.arrow) {
            const double dx = n.tipX - n.x, dy = n.tipY - n.y;
            const double len = std::hypot(dx, dy);
            if (len > 0.0 && std::isfinite(len))
                out.append(QJsonObject{
                        { "shape", "vector" }, { "frame", "image" }, { "unit", "pix" },
                        { "center", QJsonArray{ n.x + 1.0, n.y + 1.0 } },
                        { "length", len },
                        { "angle_deg", std::atan2(dy, dx) * 180.0 / M_PI },
                        { "props", visivo::annot::arrowProps(n.style, pxPerScreen, deviceRatio) } });
        }
        if (!n.text.isEmpty())
            out.append(QJsonObject{ { "shape", "text" }, { "frame", "image" }, { "unit", "pix" },
                                    { "center", QJsonArray{ n.x + 1.0, n.y + 1.0 } },
                                    { "text", n.text },
                                    { "props", visivo::annot::textProps(n.style, pxPerScreen) } });
    }
    return out;
}

/// The visible regions of the window as canonical image-frame regions (1-based).
inline QJsonArray regionRegions(const std::vector<visivo::regions::Region> &regions)
{
    QJsonArray out;
    for (const auto &r : regions)
        if (r.visible)
            out.append(visivo::regions::toCanonical(r, 1.0));
    return out;
}

/// The contour lines of one or more layers (the image's own and the external
/// ones, already aligned to the image's pixels) as canonical lines. Joining the
/// segments is linear in their number but not free: call it off the GUI thread.
inline QJsonArray contourRegions(const std::vector<visivo::contours::LineSource> &sources)
{
    QJsonArray out;
    for (const auto &src : sources) {
        const auto lines = visivo::contours::joinLines(src);
        const QJsonArray part = visivo::contours::canonicalRegions(lines, src.lineWidth, src.sigma);
        for (const QJsonValue &v : part)
            out.append(v);
    }
    return out;
}

/// One outline of a catalogue overlay (a source's ellipse or filament, one arm of a
/// marker's cross) in the image's 0-based pixels, with the colour it is drawn in.
struct CataloguePolyline
{
    std::vector<std::array<double, 2>> pts;
    QString colour;   ///< "#rrggbb"
};

/// The visible catalogue overlays as canonical image-frame lines and polygons (1-based
/// pixels), each in its own colour, so a figure shows every overlay the window does. A
/// run that comes back to its first point is a polygon (the repeated vertex dropped).
inline QJsonArray catalogueRegions(const std::vector<CataloguePolyline> &polylines,
                                   double lineWidth = 1.2)
{
    QJsonArray out;
    for (const CataloguePolyline &pl : polylines) {
        std::vector<std::array<double, 2>> pts = pl.pts;
        const bool closed = pts.size() >= 4 && pts.front() == pts.back();
        if (closed)
            pts.pop_back();
        if (pts.size() < 2)
            continue;
        const bool whole = std::all_of(pts.begin(), pts.end(), [](const std::array<double, 2> &p) {
            return std::isfinite(p[0]) && std::isfinite(p[1]);
        });
        if (!whole)
            continue;
        QJsonArray points;
        for (const auto &p : pts)
            points.append(QJsonArray{ p[0] + 1.0, p[1] + 1.0 });
        out.append(QJsonObject{
                { "shape", closed ? "polygon" : "line" }, { "frame", "image" }, { "unit", "pix" },
                { "points", points },
                { "props", QJsonObject{ { "color", pl.colour }, { "width", lineWidth } } } });
    }
    return out;
}

/// Which outlines of each catalogue overlay a figure keeps when together they have more
/// vertices than the backend draws. @p sizes holds the vertex count of every outline of
/// every overlay. The budget is shared out so that each overlay is drawn: a small one is
/// kept whole, the larger ones split what is left equally and are thinned evenly (every
/// n-th outline, not the first ones). An overlay whose every outline is longer than its
/// share keeps its smallest outline, so it still appears.
inline std::vector<std::vector<bool>> thinForBudget(
        const std::vector<std::vector<std::size_t>> &sizes, std::size_t budget)
{
    const std::size_t layers = sizes.size();
    std::vector<std::size_t> totals(layers, 0);
    for (std::size_t l = 0; l < layers; ++l)
        for (const std::size_t n : sizes[l])
            totals[l] += n;
    std::vector<std::size_t> order(layers);
    for (std::size_t l = 0; l < layers; ++l)
        order[l] = l;
    std::sort(order.begin(), order.end(),
              [&](std::size_t a, std::size_t b) { return totals[a] < totals[b]; });
    std::vector<std::size_t> allowed(layers, 0);
    std::size_t left = budget;
    for (std::size_t k = 0; k < layers; ++k) {
        const std::size_t l = order[k];
        const std::size_t share = left / (layers - k);
        allowed[l] = std::min(totals[l], share);
        left -= allowed[l];
    }
    std::vector<std::vector<bool>> keep(layers);
    for (std::size_t l = 0; l < layers; ++l) {
        keep[l].assign(sizes[l].size(), true);
        if (allowed[l] >= totals[l])
            continue;
        const double fraction = totals[l] ? double(allowed[l]) / double(totals[l]) : 0.0;
        double credit = 0.0;   // vertices owed, in units of a kept outline's own size
        for (std::size_t p = 0; p < sizes[l].size(); ++p) {
            const double n = double(sizes[l][p]);
            credit += fraction * n;
            keep[l][p] = credit >= n;
            if (keep[l][p])
                credit -= n;
        }
    }
    // An overlay whose every outline is longer than its share would be left out of the figure
    // altogether: its smallest outline stays, so it appears, as long as what is kept in all
    // the overlays still fits the budget (the backend refuses a figure over it).
    std::size_t kept = 0;
    for (std::size_t l = 0; l < layers; ++l)
        for (std::size_t p = 0; p < sizes[l].size(); ++p)
            if (keep[l][p])
                kept += sizes[l][p];
    for (const std::size_t l : order) {
        if (allowed[l] == 0 || sizes[l].empty()
            || std::any_of(keep[l].begin(), keep[l].end(), [](bool k) { return k; }))
            continue;
        const auto smallest = std::min_element(sizes[l].begin(), sizes[l].end());
        if (kept + *smallest <= budget) {
            keep[l][std::size_t(smallest - sizes[l].begin())] = true;
            kept += *smallest;
        }
    }
    return keep;
}

/// What a request body may draw over the image. The contour lines are made on
/// first use and kept, so a preview after each edit does not join them again.
class Overlays
{
public:
    std::vector<visivo::contours::LineSource> contourSources;
    QJsonArray regions;
    QJsonArray annotations;
    QJsonArray catalogues;   ///< see catalogueRegions()
    /// Which catalogue overlays a figure thinned to stay within what the backend draws;
    /// empty when none was. The dialog says so beside the option.
    QString cataloguesNote;

    QJsonArray contours() const
    {
        std::call_once(m_once, [this] { m_contours = contourRegions(contourSources); });
        return m_contours;
    }
    bool hasContours() const { return !contourSources.empty(); }

private:
    mutable std::once_flag m_once;
    mutable QJsonArray m_contours;
};

/// One channel of an RGB composite, as the figure's legend shows it: the layer's
/// name and the colours of its table (lowest value, highest value) over the range
/// the window maps (in the unit the window shows).
struct RgbChannel
{
    QString name;
    QString lowColour{ QStringLiteral("#000000") };    ///< "#rrggbb" at the range's start
    QString highColour{ QStringLiteral("#ffffff") };   ///< "#rrggbb" at its end
    double lo{ 0.0 };
    double hi{ 1.0 };
    QString unit;
    /// How the layer maps its values onto the colours between lo and hi, so the bar is drawn
    /// like the window's own (linear, sqrt, squared, log, power; #922).
    QString stretch{ QStringLiteral("linear") };
    double gamma{ 1.0 };   ///< the exponent of the power stretch
};

/// The composite the window shows when its layers are blended (Blend mode, with
/// Colour by wavelength): the figure draws that picture instead of one image's colour map, and
/// one small bar per channel beside it instead of the single colour bar. The picture
/// is made when first asked for, off the GUI thread, once per size.
struct RgbComposite
{
    std::vector<RgbChannel> channels;
    /// The composite as PNG bytes, its longest side at most @p maxSide pixels
    /// (0: full size); empty when it cannot be made.
    std::function<QByteArray(int maxSide)> makePng;

    QByteArray pngBase64(int maxSide) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_cache.find(maxSide);
        if (it != m_cache.end())
            return it->second;
        const QByteArray png = makePng ? makePng(maxSide).toBase64() : QByteArray();
        if (!png.isEmpty())   // a failure is not kept: the next ask tries again
            m_cache.emplace(maxSide, png);
        return png;
    }

private:
    mutable std::mutex m_mutex;
    mutable std::map<int, QByteArray> m_cache;
};

/// Tells the figure to draw in the unit the window shows the layer in (Units > Show as,
/// issues #856 and #915), when it is not the file's: @p scale is what the file's values are
/// multiplied by, @p unit its name. The colour range already in @p o is in that unit, so
/// pixels, range and bar label must all be taken from it. A scale that is no scale
/// (1, zero, negative, not finite) leaves the file's own unit.
inline void drawInShownUnit(Options &o, double scale, const QString &unit)
{
    if (scale == 1.0 || !(scale > 0.0) || !std::isfinite(scale))
        return;
    o.valueScale = scale;
    o.valueUnit = unit;
}

/// The factor from the values of the dataset the backend draws to the values the window
/// shows for the layer the figure is of: the base image follows the dataset's display
/// scale; any other layer is a dataset opened for the figure (its file's own values) and
/// keeps the scale of its own unit choice.
inline double shownScaleOfFigureLayer(bool baseImage, double datasetScale, double layerScale)
{
    return baseImage ? datasetScale : layerScale;
}

/// The output name for @p stem in @p format ("field" + "pdf" = "field.pdf").
inline QString outputName(const QString &stem, const QString &format)
{
    const QString ext = format.isEmpty() ? QStringLiteral("png") : format;
    return (stem.isEmpty() ? QStringLiteral("figure") : stem) + QLatin1Char('.') + ext;
}

/// The request body. Every field is sent, so that the body documents the figure it
/// asks for; the backend's defaults are the options' defaults.
inline QJsonObject requestBody(const QString &datasetId, const Options &o, const Overlays &ov,
                               bool preview, const QString &outputStem = QString(),
                               int previewPx = 800, const RgbComposite *rgb = nullptr)
{
    QJsonObject b{
        { "dataset_id", datasetId },
        { "cmap", o.cmap }, { "stretch", o.stretch }, { "gamma", o.gamma },
        { "percent", o.percent },
        { "title", o.title }, { "xlabel", o.xlabel }, { "ylabel", o.ylabel },
        { "add_grid", o.grid }, { "frame", o.frame }, { "tick_format", o.tickFormat },
        { "add_colorbar", o.colorbar }, { "colorbar_position", o.colorbarPosition },
        { "colorbar_label", o.colorbarLabel },
        { "font_family", o.fontFamily }, { "title_size", o.titleSize },
        { "label_size", o.labelSize }, { "tick_size", o.tickSize },
        { "colorbar_label_size", o.colorbarLabelSize },
        { "width_in", o.widthIn }, { "height_in", o.heightIn }, { "dpi", o.dpi },
        { "crop", o.crop },
        { "beam", o.beam }, { "beam_position", o.beamPosition },
        { "scale_bar", o.scaleBar },
        { "scale_bar_length", scaleBarLengthEnabled(o.scaleBarUnit) ? o.scaleBarLength : 0.0 },
        { "scale_bar_unit", o.scaleBarUnit }, { "scale_bar_position", o.scaleBarPosition },
        { "compass", o.compass }, { "compass_position", o.compassPosition },
        { "preview", preview }, { "preview_px", previewPx },
    };
    if (!o.lut.isEmpty())
        b["lut"] = o.lut;
    if (o.useRange && o.vmin < o.vmax) {
        b["vmin"] = o.vmin;
        b["vmax"] = o.vmax;
    }
    if (o.valueScale != 1.0 && o.valueScale > 0.0 && std::isfinite(o.valueScale)) {
        b["value_scale"] = o.valueScale;
        b["value_unit"] = o.valueUnit;
    }
    QJsonArray regions;
    const auto add = [&regions](const QJsonArray &a) {
        for (const QJsonValue &v : a)
            regions.append(v);
    };
    if (o.contours)
        add(ov.contours());
    if (o.regions)
        add(ov.regions);
    if (o.annotations)
        add(ov.annotations);
    if (o.catalogues)
        add(ov.catalogues);
    b["regions"] = regions;
    if (rgb && rgb->makePng && !rgb->channels.empty()) {
        // A preview needs no more pixels than it draws, and a file no more than the
        // figure's size at its resolution (twice that for a vector format's picture
        // is of no use): the whole composite is never sent for a small figure.
        constexpr int kMaxSide = 12000;
        const int figureSide = static_cast<int>(
                std::lround(std::max(o.widthIn, o.heightIn) * std::max(o.dpi, 72)));
        const QByteArray png = rgb->pngBase64(
                preview ? 2 * previewPx : std::clamp(figureSide, 800, kMaxSide));
        if (!png.isEmpty()) {
            b["rgb_png_base64"] = QString::fromLatin1(png);
            QJsonArray channels;
            for (const RgbChannel &c : rgb->channels)
                channels.append(QJsonObject{ { "name", c.name }, { "low_color", c.lowColour },
                                             { "high_color", c.highColour }, { "vmin", c.lo },
                                             { "vmax", c.hi }, { "unit", c.unit },
                                             { "stretch", c.stretch }, { "gamma", c.gamma } });
            b["rgb_channels"] = channels;
        }
    }
    if (!preview)
        b["output_basename"] = outputName(outputStem, o.format);
    return b;
}

}   // namespace visivo::figure
