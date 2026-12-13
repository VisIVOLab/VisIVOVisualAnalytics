#ifndef OverlayTreeRows_h
#define OverlayTreeRows_h

// OverlayTreeRows.h
// What the Overlays node of Session Data shows for the image window (#861): one
// row for the catalogue overlay and one per set of contours, each with a check
// box (visibility), a colour swatch, and remove in its menu and on the Delete
// key, as a layer has. Like the Regions node (RegionTreeRows.h) the window's own
// state stays the one source of truth; the tree is rebuilt from this description
// after every change, and each gesture goes back to the window as a request.
//
// Pure QtCore, header-only, so it is unit-tested without a window
// (tests/test_overlay_tree_rows.cpp).

#include <QString>

#include <vector>

namespace visivo::overlays {

enum class Kind { Catalogue, Contours };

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
inline Kind kindOfKey(const QString &key)
{
    return key.startsWith(QStringLiteral("contours:")) ? Kind::Contours : Kind::Catalogue;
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

/// One catalogue overlay of several (#889): "VLKB filaments · 12 sources". The row
/// carries the overlay's own name, colour and visibility. @p perBand as above.
inline OverlayRow catalogueRow(int id, const QString &name, int sources, bool visible,
                               const QString &color, bool perBand)
{
    OverlayRow row = catalogueRow(sources, visible, color, perBand);
    row.key = catalogueKey(id);
    row.text = QStringLiteral("%1 · %2 source%3")
                       .arg(name.isEmpty() ? QStringLiteral("Catalogue") : name)
                       .arg(sources)
                       .arg(sources == 1 ? QStringLiteral("") : QStringLiteral("s"));
    row.tooltip = QStringLiteral("%1, a catalogue overlay of this image. Untick to hide it; "
                                 "right-click to colour, label or remove it (Delete).")
                          .arg(name.isEmpty() ? QStringLiteral("This catalogue") : name);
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

}   // namespace visivo::overlays

#endif   // OverlayTreeRows_h
