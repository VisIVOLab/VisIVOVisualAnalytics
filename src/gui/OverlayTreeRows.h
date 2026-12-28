#ifndef OverlayTreeRows_h
#define OverlayTreeRows_h

// OverlayTreeRows.h
// What the Overlays node of Session Data shows for the image window (#861): one
// row for the catalogue overlay and one per set of contours, each with a check
// box (visibility), a colour swatch, and remove in its menu and on the Delete
// key, as a layer has. Like the Regions node (RegionTreeRows.h) the window's own
// state stays the one source of truth; the tree is rebuilt from this description
// after every change, and each gesture goes back to the window as a request. The
// rulers and angles that stay on the image (#884) and the notes and arrows placed
// on it (#891) are rows here too.
//
// Pure QtCore, header-only, so it is unit-tested without a window
// (tests/test_overlay_tree_rows.cpp).

#include "AnnotationStyle.h"
#include "MeasurementList.h"

#include <QString>
#include <QStringList>

#include <algorithm>
#include <set>
#include <utility>
#include <vector>

namespace visivo::overlays {

enum class Kind { Catalogue, Contours, Measurement, Annotation };

/// The keys the window and the tree know a row by. A contour set is known by
/// the address of its layer: its position in the list moves when another goes.
inline QString catalogueKey() { return QStringLiteral("catalogue"); }
/// One of several catalogue overlays (#889) is known by the id it was given when it
/// was loaded, which does not move when another is removed.
inline QString catalogueKey(int id) { return QStringLiteral("catalogue:%1").arg(id); }
/// The id inside a catalogue key, or -1 for the old single key and for any other row.
inline int catalogueIdOfKey(const QString &key)
{
    if (!key.startsWith(QStringLiteral("catalogue:")))
        return -1;
    bool ok = false;
    const int id = key.mid(10).toInt(&ok);
    return ok ? id : -1;
}
inline QString ownContoursKey() { return QStringLiteral("contours:own"); }
inline QString contourSetKey(const void *set)
{
    return QStringLiteral("contours:set:%1").arg(reinterpret_cast<quintptr>(set), 0, 16);
}
/// A note or an arrow on the image is known by an id the window gives it.
inline QString annotationKey(int id) { return QStringLiteral("annot:%1").arg(id); }
inline int annotationIdOfKey(const QString &key)
{
    if (!key.startsWith(QStringLiteral("annot:")))
        return 0;
    bool ok = false;
    const int id = key.mid(6).toInt(&ok);
    return ok && id > 0 ? id : 0;
}
inline Kind kindOfKey(const QString &key)
{
    if (key.startsWith(QStringLiteral("contours:")))
        return Kind::Contours;
    if (visivo::meas::isKey(key))
        return Kind::Measurement;
    if (key.startsWith(QStringLiteral("annot:")))
        return Kind::Annotation;
    return Kind::Catalogue;
}

struct OverlayRow
{
    QString key;
    Kind kind{ Kind::Catalogue };
    QString text;
    QString tooltip;
    QString color;          ///< the swatch; empty: no single colour (drawn by band or level)
    QStringList colors;     ///< the swatch in stripes, for lines of several colours
    bool visible{ true };
    bool canColour{ true }; ///< false when the colour is not one value (per band)
};

struct OverlayTreeView
{
    std::vector<OverlayRow> rows;

    bool isEmpty() const { return rows.empty(); }
    QString title() const { return QStringLiteral("Overlays (%1)").arg(rows.size()); }
    /// The keys in order: two views with the same signature have the same rows, so
    /// the tree is updated in place (the user's selection stays).
    QString signature() const
    {
        QString s;
        for (const OverlayRow &r : rows)
            s += r.key + QLatin1Char('|');
        return s;
    }
    const OverlayRow *find(const QString &key) const
    {
        for (const OverlayRow &r : rows)
            if (r.key == key)
                return &r;
        return nullptr;
    }
};

/// The catalogue overlay: "Catalogue · 214 sources". @p perBand says the colour
/// comes from the band of each source (VLKB), so it is not one value to set.
inline OverlayRow catalogueRow(int sources, bool visible, const QString &color, bool perBand)
{
    OverlayRow row;
    row.key = catalogueKey();
    row.kind = Kind::Catalogue;
    row.text = QStringLiteral("Catalogue · %1 source%2")
                       .arg(sources)
                       .arg(sources == 1 ? QStringLiteral("") : QStringLiteral("s"));
    row.color = perBand ? QString() : color;
    row.canColour = !perBand;
    row.visible = visible;
    row.tooltip = QStringLiteral("The catalogue overlay of this image. Untick to hide it; "
                                 "right-click to colour or remove it (Delete).");
    return row;
}

/// "12 of 788 shown" when the user kept only some of the sources (#950), else "788 sources".
/// The image window's Session Data row and the cube window's Layers row both say it.
inline QString catalogueCountText(int sources, int hiddenSources)
{
    if (hiddenSources > 0)
        return QStringLiteral("%1 of %2 shown").arg(sources - hiddenSources).arg(sources);
    return QStringLiteral("%1 source%2").arg(sources).arg(sources == 1 ? QStringLiteral("")
                                                                       : QStringLiteral("s"));
}

/// One catalogue overlay of several (#889): "VLKB filaments · 12 sources". The row
/// carries the overlay's own name, colour and visibility. @p perBand as above.
inline OverlayRow catalogueRow(int id, const QString &name, int sources, bool visible,
                               const QString &color, bool perBand, int hiddenSources = 0)
{
    OverlayRow row = catalogueRow(sources, visible, color, perBand);
    row.key = catalogueKey(id);
    const QString count = catalogueCountText(sources, hiddenSources);
    // With some sources hidden the count leads the row, so a narrow sidebar that
    // elides the end still shows how many are drawn; the name is in the tooltip too.
    const QString label = name.isEmpty() ? QStringLiteral("Catalogue") : name;
    row.text = hiddenSources > 0 ? QStringLiteral("%1 · %2").arg(count, label)
                                 : QStringLiteral("%1 · %2").arg(label, count);
    row.tooltip = QStringLiteral("%1 (%2), a catalogue overlay of this image. Untick to hide "
                                 "it; right-click to colour, label or remove it (Delete).")
                          .arg(name.isEmpty() ? QStringLiteral("This catalogue") : name, count);
    return row;
}

/// The colours a swatch shows for lines drawn in @p lineColours (one per level): each colour
/// once, in the order of the levels, and at most @p maxColours of them, evenly spaced with both
/// ends kept.
inline QStringList swatchColours(const QStringList &lineColours, int maxColours = 6)
{
    QStringList once = lineColours;
    once.removeDuplicates();
    if (maxColours < 2 || once.size() <= maxColours)
        return once;
    QStringList picked;
    for (int i = 0; i < maxColours; ++i)
        picked << once.at((i * (once.size() - 1) + (maxColours - 1) / 2) / (maxColours - 1));
    return picked;
}

/// A set of contours: of the image itself, of one of its layers or of a file.
/// @p lineColours are those of its levels (ContourLayer::lineColours()): when they are all one
/// the row has that swatch, else it shows them in stripes, so it does not read as one colour.
inline OverlayRow contourRow(const QString &key, const QString &label, bool visible,
                             const QStringList &lineColours)
{
    OverlayRow row;
    row.key = key;
    row.kind = Kind::Contours;
    row.text = QStringLiteral("Contours · %1").arg(label);
    const QStringList swatch = swatchColours(lineColours);
    if (swatch.size() > 1)
        row.colors = swatch;
    else if (!swatch.isEmpty())
        row.color = swatch.first();
    row.canColour = true;   // choosing one turns the set to a single colour
    row.visible = visible;
    row.tooltip = QStringLiteral("Contours of %1. Untick to hide them; double-click to edit "
                                 "their levels; right-click to colour or remove them (Delete).")
                          .arg(label);
    return row;
}

/// A ruler or an angle that stays on the image: "Ruler 1 · 20.5′".
inline OverlayRow measurementRow(const visivo::meas::Measurement &m)
{
    OverlayRow row;
    row.key = visivo::meas::keyOf(m.id);
    row.kind = Kind::Measurement;
    row.text = visivo::meas::rowText(m);
    row.color = visivo::meas::lineColour(m.style);   // the orange, or the colour it was given (#964)
    row.canColour = false;
    row.visible = m.visible;
    row.tooltip = QStringLiteral("A %1 you measured on the image. Untick to hide it; right-click "
                                 "or press Delete to remove it.")
                          .arg(visivo::meas::kindName(m.kind).toLower());
    return row;
}

/// A text note or an arrow: "Arrow 2 · bright knot". A long text is cut so the row
/// stays one line; the tooltip has all of it.
/// @p shown is the window's switch for all annotations: with it off no row is ticked
/// and none can be, since a tick would change nothing on the image.
inline OverlayRow annotationRow(int id, bool isArrow, int number, const QString &text, bool visible,
                                bool shown = true, const QString &colour = QString())
{
    constexpr int kMaxText = 32;
    OverlayRow row;
    row.key = annotationKey(id);
    row.kind = Kind::Annotation;
    const QString one = text.simplified();
    row.text = QStringLiteral("%1 %2").arg(isArrow ? QStringLiteral("Arrow") : QStringLiteral("Text"))
                       .arg(number);
    if (!one.isEmpty())
        row.text += QStringLiteral(" · ")
                + (one.size() > kMaxText ? one.left(kMaxText - 1) + QStringLiteral("…") : one);
    // The yellow of notes and arrows, or the colour the annotation was given (#949).
    row.color = colour.isEmpty() ? visivo::annot::kDefaultColourName : colour;
    row.canColour = false;
    row.visible = visible && shown;
    row.tooltip = QStringLiteral("%1%2. Untick to hide it; right-click for Properties, Move or "
                                 "Delete.")
                          .arg(isArrow ? QStringLiteral("An arrow you placed on the image")
                                       : QStringLiteral("A text you placed on the image"),
                               one.isEmpty() ? QString()
                                             : QStringLiteral(": \u201c%1\u201d").arg(one));
    if (!shown)
        row.tooltip += QStringLiteral(" Annotations are switched off: tick Annotations in the "
                                      "Overlays block to see them.");
    return row;
}

/// What an annotation is for the numbering: its kind, and the id and number it has (0: none yet).
struct AnnotationTag
{
    bool isArrow{ false };
    int id{ 0 };       ///< the row is known by it
    int number{ 0 };   ///< the "2" of "Arrow 2": per kind
};

/// Gives each annotation without one (or with one met twice) an id and a number. Ids come
/// from a counter that only goes up, so the id of a deleted annotation is never given to
/// another (a row, a menu or a pending move that still knew it would act on the wrong one);
/// numbers take the next after the highest of their kind. @p lastId is the highest id the
/// window ever gave; the new one is returned.
inline int numberAnnotations(std::vector<AnnotationTag> &items, int lastId)
{
    std::set<int> ids;
    std::set<std::pair<bool, int>> numbers;
    for (AnnotationTag &a : items) {
        if (a.id <= 0 || !ids.insert(a.id).second)
            a.id = 0;
        if (a.number <= 0 || !numbers.insert({ a.isArrow, a.number }).second)
            a.number = 0;
    }
    if (!ids.empty())
        lastId = std::max(lastId, *ids.rbegin());
    for (AnnotationTag &a : items)
        if (a.id == 0)
            a.id = ++lastId;
    for (AnnotationTag &a : items) {
        if (a.number != 0)
            continue;
        int top = 0;
        for (const auto &key : numbers)
            if (key.first == a.isArrow)
                top = std::max(top, key.second);
        a.number = top + 1;
        numbers.insert({ a.isArrow, a.number });
    }
    return lastId;
}

}   // namespace visivo::overlays

#endif   // OverlayTreeRows_h
