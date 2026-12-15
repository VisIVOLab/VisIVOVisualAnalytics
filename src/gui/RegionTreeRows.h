#ifndef RegionTreeRows_h
#define RegionTreeRows_h

// RegionTreeRows.h
// What the Regions node of Session Data shows for a window's region list
// (issue #388). The list is the one source of truth; the tree is rebuilt from
// this description after every change, and every gesture in the tree goes
// back to the list as an edit (RegionSessionController).
//
// Regions read from one file sit under a group named after it ("hcg44.reg"),
// in the order of the list; regions drawn or typed in are rows of their own.
// A group's check box is ticked when all its regions are shown, cleared when
// none are, and partly ticked otherwise.
//
// Pure QtCore and header-only so it is unit-tested without a window
// (tests/test_region_model.cpp).

#include "RegionModel.h"

#include <QJsonObject>
#include <QString>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace visivo::regions {

enum class TreeCheck { Unchecked, Partial, Checked };

struct RegionTreeRow
{
    int id{ 0 };
    QString text;      ///< "src A · Circle", or "Box 1" when the name already says the shape
    /// "Σ 12.3 Jy  μ 0.04": what was measured on the region, shown after the text
    /// (empty when nothing was). The statistics themselves open with a double-click.
    QString summary;
    /// The region was moved or resized after it was measured: the summary is of
    /// the old shape, greyed in the tree, and a double-click measures again.
    bool stale{ false };
    QString tooltip;
    QString color;     ///< as in the region; empty: the viewer's default cyan
    bool visible{ true };
    /// A background region (#401): its row is in italics too, so the mark
    /// survives a long name that elides the " · background" at the end.
    bool background{ false };
};

/// One top-level entry under Regions: a region of its own, or the group of
/// an import (`batch` > 0).
struct RegionTreeEntry
{
    int batch{ 0 };          ///< 0: a single region (rows has one element)
    QString title;           ///< a group's title: "hcg44.reg (12)", "hcg44.reg (12, 3 hidden)"
    std::vector<RegionTreeRow> rows;
    TreeCheck check{ TreeCheck::Checked };
};

struct RegionTreeView
{
    std::vector<RegionTreeEntry> entries;
    int selectedId{ -1 };
    int total{ 0 };
    int hidden{ 0 };
    TreeCheck check{ TreeCheck::Checked };   ///< of the Regions node itself

    bool isEmpty() const { return total == 0; }
    QString title() const
    {
        return hidden > 0 ? QStringLiteral("Regions (%1, %2 hidden)").arg(total).arg(hidden)
                          : QStringLiteral("Regions (%1)").arg(total);
    }
    /// The ids and groups in order: two views with the same signature have
    /// the same rows, so the tree can be updated in place (keeping what the
    /// user expanded and scrolled to) rather than rebuilt.
    QString signature() const
    {
        QString s;
        for (const RegionTreeEntry &e : entries) {
            s += e.batch > 0 ? QStringLiteral("g%1[").arg(e.batch) : QStringLiteral("[");
            for (const RegionTreeRow &r : e.rows)
                s += QString::number(r.id) + QLatin1Char(',');
            s += QLatin1Char(']');
        }
        return s;
    }
    /// The ids of the regions in group @p batch, or of every region when
    /// @p batch is negative (the Regions node).
    std::vector<int> idsOf(int batch) const
    {
        std::vector<int> ids;
        if (batch == 0)
            return ids;   // batch 0 is never a group
        for (const RegionTreeEntry &e : entries) {
            if (batch > 0 && e.batch != batch)
                continue;
            for (const RegionTreeRow &r : e.rows)
                ids.push_back(r.id);
        }
        return ids;
    }
};

inline TreeCheck checkOf(int shown, int count)
{
    return shown == 0 ? TreeCheck::Unchecked
                      : shown == count ? TreeCheck::Checked : TreeCheck::Partial;
}

/// The words that follow a summary of numbers measured on a region that is no
/// longer the shape it was measured on.
inline QString staleNote()
{
    return QStringLiteral("(region changed)");
}

/// Whether @p now is no longer the shape of @p measured, the canonical
/// full-resolution region a measurement recorded as its origin (what
/// encodeListRegionOrigin stores). A measurement with no recorded shape cannot
/// be told apart, so it is not called stale.
inline bool geometryChangedSince(const Region &now, const QVariantMap &measured)
{
    if (measured.isEmpty())
        return false;
    Region then;
    if (!fromCanonical(QJsonObject::fromVariantMap(measured), 0.0, &then))
        return false;
    constexpr double kTol = 1e-6;
    const auto close = [](double a, double b) { return std::abs(a - b) <= kTol * (1.0 + std::abs(b)); };
    const auto close2 = [&close](const Vec2 &a, const Vec2 &b) { return close(a[0], b[0]) && close(a[1], b[1]); };
    if (now.shape != then.shape || now.points.size() != then.points.size())
        return true;
    // Only the fields the shape is made of: the others are not serialised, so a recorded shape
    // holds their defaults while the live one may hold a derived value (a polygon's centre),
    // and a moved polygon would be called changed forever (#920).
    for (size_t i = 0; i < now.points.size(); ++i)
        if (!close2(now.points[i], then.points[i]))
            return true;
    switch (now.shape) {
    case Shape::Point:
    case Shape::Text:
        return !close2(now.center, then.center);
    case Shape::Circle:
        return !(close2(now.center, then.center) && close(now.radius, then.radius));
    case Shape::Ellipse:
        return !(close2(now.center, then.center) && close2(now.semiAxes, then.semiAxes)
                 && close(now.angleDeg, then.angleDeg));
    case Shape::Box:
        return !(close2(now.center, then.center) && close2(now.size, then.size)
                 && close(now.angleDeg, then.angleDeg));
    case Shape::Annulus:
        return !(close2(now.center, then.center) && close2(now.radii, then.radii));
    case Shape::Polygon:
    case Shape::Line:
        return false;   // the points above are the whole shape
    case Shape::Vector:
        return !(close2(now.center, then.center) && close(now.length, then.length)
                 && close(now.angleDeg, then.angleDeg));
    case Shape::EllipseAnnulus:
    case Shape::BoxAnnulus:
        return !(close2(now.center, then.center) && close2(now.inner, then.inner)
                 && close2(now.outer, then.outer) && close(now.angleDeg, then.angleDeg));
    }
    return false;
}

/// The row of one region: its name, its shape when the name does not say it
/// already, and a tooltip with where it came from. @p measures: the window
/// measures a region on a double-click (the image viewer); without it a
/// double-click opens the properties, as the tooltip then says.
inline RegionTreeRow regionTreeRow(const Region &r, const QString &summary = {},
                                   bool stale = false, bool measures = false)
{
    RegionTreeRow row;
    row.id = r.id;
    row.color = r.color;
    row.visible = r.visible;
    row.background = isBackground(r);
    const QString shape = shapeLabel(r.shape);
    const QString name = r.name.isEmpty() ? shape : r.name;
    row.text = name.startsWith(shape, Qt::CaseInsensitive) ? name
                                                           : QStringLiteral("%1 · %2").arg(name, shape);
    QString tip = QStringLiteral("%1, %2").arg(name, shape.toLower());
    // A background region (issue #401) says so: Analyse takes the flux
    // background from it.
    if (isBackground(r)) {
        row.text += QStringLiteral(" · background");
        tip += QStringLiteral(", background region (Analyse subtracts its mean from the flux of "
                              "the regions nearest to it and takes its scatter as the noise)");
    }
    if (!r.sourceFile.isEmpty())
        tip += r.sourceLine > 0 ? QStringLiteral(", %1 line %2").arg(r.sourceFile).arg(r.sourceLine)
                                : QStringLiteral(", from %1").arg(r.sourceFile);
    if (!r.visible)
        tip += QStringLiteral(" (hidden)");
    row.stale = stale && !summary.isEmpty();
    row.summary = row.stale ? summary + QLatin1Char(' ') + staleNote() : summary;
    if (row.stale) {
        row.tooltip = tip + QStringLiteral(". Measured before it changed: %1. Double-click to "
                                           "measure it again, right-click for more.").arg(summary);
    } else if (!summary.isEmpty()) {
        row.tooltip = tip + QStringLiteral(". Measured: %1. Double-click for its statistics, "
                                           "right-click for more.").arg(summary);
    } else if (measures) {
        row.tooltip = tip + QStringLiteral(". Double-click to measure it (or for its properties "
                                           "when it has no area), right-click for more.");
    } else {
        row.tooltip = tip + QStringLiteral(". Double-click for its properties, right-click for more.");
    }
    return row;
}

/// The Regions node of Session Data for @p list.
///
/// @p summaryOf: what was measured on a region (empty: nothing), given by the
/// viewers that measure on a double-click; absent in the cube viewer.
/// @p staleOf: whether that measurement is of a shape the region no longer has.
inline RegionTreeView buildRegionTree(const RegionList &list,
                                      const std::function<QString(int regionId)> &summaryOf = {},
                                      const std::function<bool(int regionId)> &staleOf = {})
{
    RegionTreeView view;
    view.selectedId = list.selectedId();
    const auto rowOf = [&](const Region &r) {
        return regionTreeRow(r, summaryOf ? summaryOf(r.id) : QString(),
                             staleOf && staleOf(r.id), /*measures=*/bool(summaryOf));
    };
    for (const Region &r : list.regions()) {
        ++view.total;
        if (!r.visible)
            ++view.hidden;
        // An import's regions join its group wherever they stand in the list;
        // the group stands where its first region does.
        if (r.batch > 0 && !r.sourceFile.isEmpty()) {
            auto it = std::find_if(view.entries.begin(), view.entries.end(),
                                   [&r](const RegionTreeEntry &e) { return e.batch == r.batch; });
            if (it == view.entries.end()) {
                RegionTreeEntry group;
                group.batch = r.batch;
                group.title = r.sourceFile;
                view.entries.push_back(group);
                it = view.entries.end() - 1;
            }
            it->rows.push_back(rowOf(r));
            continue;
        }
        RegionTreeEntry single;
        single.rows.push_back(rowOf(r));
        single.check = r.visible ? TreeCheck::Checked : TreeCheck::Unchecked;
        view.entries.push_back(single);
    }
    for (RegionTreeEntry &e : view.entries) {
        if (e.batch == 0)
            continue;
        const int shown = static_cast<int>(std::count_if(e.rows.begin(), e.rows.end(),
                                                         [](const RegionTreeRow &r) { return r.visible; }));
        e.check = checkOf(shown, static_cast<int>(e.rows.size()));
        const int hiddenHere = static_cast<int>(e.rows.size()) - shown;
        e.title = hiddenHere > 0
                ? QStringLiteral("%1 (%2, %3 hidden)").arg(e.title).arg(e.rows.size()).arg(hiddenHere)
                : QStringLiteral("%1 (%2)").arg(e.title).arg(e.rows.size());
    }
    view.check = checkOf(view.total - view.hidden, view.total);
    return view;
}

}   // namespace visivo::regions

#endif   // RegionTreeRows_h
