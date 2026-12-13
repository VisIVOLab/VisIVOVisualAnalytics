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

#include "MeasurementList.h"

#include <QString>

#include <vector>

namespace visivo::overlays {

enum class Kind { Catalogue, Contours, Measurement, Annotation };

/// The keys the window and the tree know a row by. A contour set is known by
/// the address of its layer: its position in the list moves when another goes.
inline QString catalogueKey() { return QStringLiteral("catalogue"); }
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

/// A set of contours: of the image itself, of one of its layers or of a file.
/// @p color is the one colour of the lines, empty when they are drawn by level.
inline OverlayRow contourRow(const QString &key, const QString &label, bool visible,
                             const QString &color)
{
    OverlayRow row;
    row.key = key;
    row.kind = Kind::Contours;
    row.text = QStringLiteral("Contours · %1").arg(label);
    row.color = color;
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
    row.color = QStringLiteral("#ffa600");   // the orange the measurement is drawn in
    row.canColour = false;
    row.visible = m.visible;
    row.tooltip = QStringLiteral("A %1 you measured on the image. Untick to hide it; right-click "
                                 "or press Delete to remove it.")
                          .arg(visivo::meas::kindName(m.kind).toLower());
    return row;
}

/// A text note or an arrow: "Arrow 2 · bright knot". A long text is cut so the row
/// stays one line; the tooltip has all of it.
inline OverlayRow annotationRow(int id, bool isArrow, int number, const QString &text, bool visible)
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
    row.color = QStringLiteral("#ffff4d");   // the yellow of notes and arrows
    row.canColour = false;
    row.visible = visible;
    row.tooltip = QStringLiteral("%1%2. Untick to hide it; right-click to move or remove it "
                                 "(Delete).")
                          .arg(isArrow ? QStringLiteral("An arrow you placed on the image")
                                       : QStringLiteral("A text you placed on the image"),
                               one.isEmpty() ? QString()
                                             : QStringLiteral(": \u201c%1\u201d").arg(one));
    return row;
}

}   // namespace visivo::overlays

#endif   // OverlayTreeRows_h
