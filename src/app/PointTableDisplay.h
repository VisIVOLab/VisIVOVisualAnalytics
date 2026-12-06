#ifndef POINT_TABLE_DISPLAY_H
#define POINT_TABLE_DISPLAY_H
// PointTableDisplay.h
// What the 3-D points window says about a table of positions (issue #563):
// the unit its axes are in, which column it opens coloured by, and the range
// of a colour bar over a column that does not vary. The window drew "X (Mpc)"
// over a RAMSES output whose ticks ran over the box (0..1), coloured by a mass
// every dark-matter particle shares, with a bar from -0.5 to 0.5.
//
// The positions are drawn as stored: this window has no physical-units switch
// (the cube's Inspector has), so an axis names the unit the file's column is
// stored in, as the backend's `component.units` says it. No widgets, no VTK:
// tests/test_point_table_display.cpp.

#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QString>
#include <QtGlobal>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <optional>

namespace visivo::pointtable {

/// A stored unit as it reads on an axis: the note after it left out, so the
/// RAMSES "box units (fraction of the box)" is "box units" and a Gadget
/// "kpc/h comoving" stays whole.
inline QString shortUnit(const QString &stored)
{
    QString unit = stored.trimmed();
    const qsizetype note = unit.indexOf(QStringLiteral(" ("));
    if (note > 0 && unit.endsWith(u')'))
        unit.truncate(note);
    return unit.trimmed();
}

/// The title of an axis: "X (kpc/h comoving)" over a column whose unit the
/// table states; the table's own unit always wins. A position the window
/// computes (a sky catalogue's distance, a table that states nothing, a VBT)
/// is in Mpc, as it always was: @p undeclared. A column mapped onto an axis
/// that states no unit has none to name: a bare letter.
inline QString axisTitle(const QString &letter, const QString &storedUnit,
                         const QString &undeclared)
{
    const QString unit = shortUnit(storedUnit);
    if (!unit.isEmpty())
        return QStringLiteral("%1 (%2)").arg(letter, unit);
    return undeclared.isEmpty() ? letter : QStringLiteral("%1 (%2)").arg(letter, undeclared);
}

/// The title of a colour bar over a column: "temperature (K)". The unit is the one the
/// table states, as an axis names it, left out when it says nothing about the numbers:
/// none, "dimensionless", or the backend's "code units (physical conversion not
/// declared)" for a column it could not convert. A trailing "physical" ("km/s
/// physical", a velocity that is not comoving) is a note on the convention, not part
/// of the unit. The phase diagram names its units; the bar over the same column
/// printed none (#642).
inline QString colourBarTitle(const QString &name, const QString &storedUnit)
{
    QString unit = shortUnit(storedUnit);
    static const QString physical = QStringLiteral(" physical");
    if (unit.endsWith(physical))
        unit.chop(physical.size());
    unit = unit.trimmed();
    const bool silent = unit.isEmpty()
            || unit.compare(QStringLiteral("dimensionless"), Qt::CaseInsensitive) == 0
            || unit.startsWith(QStringLiteral("code units"), Qt::CaseInsensitive);
    return silent ? name : QStringLiteral("%1 (%2)").arg(name, unit);
}

// ── The default colour column ────────────────────────────────────────────────

/// What the rows loaded say of a column: no value yet (a table's other columns
/// arrive after the first paint), one value throughout, or more than one.
enum class Spread { Unknown, Constant, Varies };

/// Identifiers and flags: a colour by them says nothing, so a default is never
/// one of them (the user can still choose them).
inline bool isLabelColumn(const QString &name)
{
    static const QStringList labels{ QStringLiteral("id"), QStringLiteral("tag"),
                                     QStringLiteral("family") };
    return labels.contains(name.trimmed(), Qt::CaseInsensitive);
}

struct ColourChoice
{
    int index{ -1 };         ///< into the candidates; -1: colour by nothing
    bool pending{ false };   ///< nothing known to vary yet: ask again when the other columns arrive
};

/// The column a table of points opens coloured by. @p candidates are the
/// column names it may use (positions and velocity components left out), in
/// table order; @p preferred names the quantities worth showing first, best
/// first; @p spread answers a candidate's Spread by its index, and is asked
/// only when needed. The first of those, or the table's first column, is kept
/// as it always was; only when it is constant (a mass every dark-matter
/// particle shares) is the next quantity that varies taken, else none, which
/// is asked again once the other columns are loaded when some are unknown.
template <typename SpreadOf>
inline ColourChoice chooseDefaultColour(const QStringList &candidates,
                                        const QStringList &preferred, SpreadOf spread)
{
    int first = -1, rank = static_cast<int>(preferred.size());
    for (int i = 0; i < candidates.size(); ++i) {
        for (int p = 0; p < rank; ++p) {
            if (candidates.at(i).compare(preferred.at(p), Qt::CaseInsensitive) == 0) {
                first = i;
                rank = p;
                break;
            }
        }
    }
    if (first < 0 && !candidates.isEmpty())
        first = 0;
    if (first < 0)
        return {};
    if (spread(first) != Spread::Constant)
        return { first, false };

    // The kept one does not vary: the preferred quantities that remain, then
    // the others in table order.
    QList<int> order;
    for (const QString &name : preferred)
        for (int i = 0; i < candidates.size(); ++i)
            if (candidates.at(i).compare(name, Qt::CaseInsensitive) == 0 && !order.contains(i))
                order << i;
    for (int i = 0; i < candidates.size(); ++i)
        if (!order.contains(i))
            order << i;
    ColourChoice choice;
    for (const int i : order) {
        if (i == first || isLabelColumn(candidates.at(i)))
            continue;
        const Spread s = spread(i);
        if (s == Spread::Varies)
            return { i, false };
        choice.pending = choice.pending || s == Spread::Unknown;
    }
    return choice;
}

// ── A colour range over a column that does not vary ──────────────────────────

/// The range a colour scale is drawn over, and whether it is a made-up one.
struct ColourSpan
{
    double lo{ 0.0 };
    double hi{ 1.0 };
    std::optional<double> constant;   ///< the one value of a column that does not vary
};

/// The span of a column from its smallest and largest value. One that does not
/// vary has a range made around its value so a colour scale exists (the value
/// takes the middle colour, and a Log scale stays positive for a positive
/// one), but it is reported as constant: the bar shows the one value, not the
/// made-up ends.
inline ColourSpan colourSpan(double lo, double hi)
{
    if (lo < hi)
        return { lo, hi, std::nullopt };
    const double pad = lo != 0.0 ? std::abs(lo) * 0.5 : 0.5;
    return { lo - pad, hi + pad, lo };
}

/// The title of a bar over a column that does not vary, in the 3-D view and
/// over a ray-traced picture alike.
inline QString constantBarTitle(const QString &column)
{
    return column + QStringLiteral(" (constant)");
}

/// Where along a colour table over [lo, hi] a value falls (0..1), on a log
/// scale when @p log and the range is positive: the colour a constant column's
/// points have, which the bar of such a column shows alone.
inline double fractionAlong(double value, double lo, double hi, bool log)
{
    if (!(hi > lo))
        return 0.5;
    const double f = log && lo > 0.0 && value > 0.0
            ? std::log(value / lo) / std::log(hi / lo)
            : (value - lo) / (hi - lo);
    return std::clamp(f, 0.0, 1.0);
}

// ── Where the points are drawn (issue #570) ──────────────────────────────────
// The rendering mode chooses where the points are drawn and never moves data:
// loading rows is a step of its own (View ▸ Rendering ▸ Load all rows here…).

/// View ▸ Rendering.
enum class RenderChoice { Auto, Local, Remote };

struct RenderFacts
{
    RenderChoice choice{ RenderChoice::Auto };
    bool backendRenders{ false };     ///< the open said it can draw points server-side
    bool backendIsLocal{ false };     ///< this machine's own backend: its GPU is this one
    qint64 tableRows{ 0 };            ///< rows of the table, filters applied
    qint64 loadedRows{ 0 };           ///< rows this window holds
};

struct RenderPlan
{
    bool remote{ false };             ///< streamed from the backend
    QString note;                     ///< why the choice was not followed, "" when it was
};

/// Auto streams from a remote backend that renders while the window holds
/// fewer rows than the table; Local never does; Remote always does when it
/// can. This machine's own backend is drawn here, never mixed.
inline RenderPlan planRender(const RenderFacts &f)
{
    RenderPlan plan;
    const bool canRemote = f.backendRenders && !f.backendIsLocal;
    switch (f.choice) {
    case RenderChoice::Remote:
        plan.remote = canRemote;
        if (!canRemote)
            plan.note = !f.backendRenders
                    ? QStringLiteral("Only a backend that renders server-side (EGL) can draw "
                                     "the points: showing the loaded rows.")
                    : QStringLiteral("This is the local backend: its points are drawn on this "
                                     "machine.");
        break;
    case RenderChoice::Auto:
        plan.remote = canRemote && f.tableRows > f.loadedRows;
        break;
    case RenderChoice::Local:
        break;
    }
    return plan;
}

/// A full local copy, in cells (rows x columns): fifty million values are a
/// sizeable desktop allocation, and still allow the 2.3 M x 9 catalogue of the
/// progressive-loading workflow.
constexpr qint64 kLocalCellBudget = 50000000;

/// The most rows a table of @p columns columns may have to be loaded whole.
inline qint64 localRowLimit(qint64 columns)
{
    return kLocalCellBudget / std::max<qint64>(1, columns);
}

inline bool fitsLocally(qint64 rows, qint64 columns)
{
    return rows <= localRowLimit(columns);
}

/// What a row costs here, measured: loading all 2,097,152 rows of an 11-column
/// RAMSES table raised the app's memory by 4.3 GB in one run and 6.9 GB in
/// another (2026-11-25), up to about 3.3 KB a row: each value costs far more
/// than its QVariant once parsed, kept for the table and drawn. The larger
/// figure, so the question does not promise less than it takes: about 150
/// bytes a row and 280 a column.
inline double estimatedBytes(qint64 rows, qint64 columns)
{
    return static_cast<double>(rows) * (150.0 + 280.0 * static_cast<double>(columns));
}

/// A row count with thousands separators, the English UI's: "%L1" follows the
/// application's default locale, which may be C (no separators).
inline QString groupedCount(qint64 n)
{
    return QLocale(QLocale::English, QLocale::UnitedStates).toString(n);
}

inline QString memoryText(double bytes)
{
    return bytes >= 1.0e9
            ? QStringLiteral("%1 GB").arg(bytes / 1.0e9, 0, 'f', 1)
            : QStringLiteral("%1 MB").arg(std::max(1.0, std::round(bytes / 1.0e6)), 0, 'f', 0);
}

inline QString loadAllQuestion(qint64 rows, qint64 columns)
{
    return QStringLiteral("Load all %1 rows into this window? About %2 of memory, more while "
                          "loading.")
            .arg(groupedCount(rows), memoryText(estimatedBytes(rows, columns)));
}

/// The tooltip of "Load all rows here…" when the table is above the limit.
inline QString tooManyRowsTip(qint64 columns)
{
    const qint64 limit = localRowLimit(columns);
    const QString text = limit >= 1000000
            ? QStringLiteral("%1M").arg(std::llround(static_cast<double>(limit) / 1.0e6))
            : QStringLiteral("%1k").arg(std::max<qint64>(1, std::llround(limit / 1000.0)));
    return QStringLiteral("Too many rows to draw here (limit ≈%1); Remote rendering draws "
                          "all rows.")
            .arg(text);
}

/// What the badge needs to say where the points are drawn and how many of the rows
/// (issue #723): the badge states what IS drawn, never what is on the backend.
struct RenderBadge
{
    bool remote{ false };        ///< a view of the backend is live (or paused on its page)
    bool starting{ false };      ///< the backend is making the view: nothing drawn there yet
    qint64 loaded{ 0 };          ///< rows held in this window
    qint64 total{ 0 };           ///< rows of the table (filtered)
    /// Rows the backend's session says it draws, -1 until it has said (and for
    /// a backend that predates the report). It samples the table above its
    /// budget (100 M points by default), so a table of 224 M rows is drawn as 100 M.
    qint64 remoteDrawn{ -1 };
};

/// The status-bar badge: where the points are drawn and how many of the rows.
inline QString renderBadgeText(const RenderBadge &b)
{
    if (b.remote) {
        if (b.remoteDrawn < 0)
            return QStringLiteral("Remote · %1 rows in the table").arg(groupedCount(b.total));
        return b.remoteDrawn >= b.total
                ? QStringLiteral("Remote · all %1 rows").arg(groupedCount(b.total))
                : QStringLiteral("Remote · sample %1 of %2 rows")
                          .arg(groupedCount(b.remoteDrawn), groupedCount(b.total));
    }
    if (b.starting)
        return QStringLiteral("Remote · preparing the view of %1 rows…")
                .arg(groupedCount(b.total));
    // Nothing loaded here (the first rows could not be read, or have not come yet):
    // "sample 0 of N" claimed a sample that is not there.
    if (b.loaded <= 0 && b.total > 0)
        return QStringLiteral("Local · no rows loaded here (%1 in the table)")
                .arg(groupedCount(b.total));
    return b.loaded >= b.total
            ? QStringLiteral("Local · all %1 rows").arg(groupedCount(b.total))
            : QStringLiteral("Local · sample %1 of %2 rows")
                      .arg(groupedCount(b.loaded), groupedCount(b.total));
}

/// The badge's tip for a remote view that draws a sample.
inline QString remoteSampleBadgeTip(qint64 drawn, qint64 total)
{
    return QStringLiteral("The backend draws an even sample of %1 of the table's %2 rows (its "
                          "point budget). Picking and statistics still use every row.")
            .arg(groupedCount(drawn), groupedCount(total));
}

inline QString sampleBadgeTip()
{
    return QStringLiteral("Drawn on this computer from a random sample of the table. Use View "
                          "▸ Rendering ▸ Load all rows here… or Remote rendering "
                          "to see every row.");
}

/// The colour "Speed |v|" the window offers beside the table's columns: not a column but
/// √(vx² + vy² + vz²), so a request that colours a ray-traced view by it names it, with the
/// table's three velocity columns, and the backend derives it (particle_raytrace.SPEED_FIELD).
inline QString speedColourField()
{
    return QStringLiteral("Speed |v|");
}

/// `request` (a ray-traced view's state: its "colour" command) coloured by the speed: the
/// colour's field becomes speedColourField() and "velocity" lists `velocity` (vx, vy, vz). A
/// colour with no ramp (the morphology's solid colour) or a table without the three columns is
/// returned as it is.
inline QJsonObject withSpeedColour(QJsonObject request, const QStringList &velocity)
{
    QJsonObject colour = request.value(QStringLiteral("colour")).toObject();
    const bool named = velocity.size() == 3
            && std::none_of(velocity.begin(), velocity.end(),
                            [](const QString &name) { return name.trimmed().isEmpty(); });
    if (!named || !colour.value(QStringLiteral("points")).isArray())
        return request;
    colour.insert(QStringLiteral("field"), speedColourField());
    request.insert(QStringLiteral("colour"), colour);
    request.insert(QStringLiteral("velocity"), QJsonArray::fromStringList(velocity));
    return request;
}

/// The title of a colour bar over `field` as the window's own bar states it: a column with the
/// unit the table gives it, the speed with the unit of its velocity columns (it is √(vx² + vy² +
/// vz²), so the unit of vx; "km/s", physical or comoving as that column says). `units` is the
/// table's `component.units`; `velocity` the three velocity columns (a missing one: no unit).
inline QString colourBarFieldTitle(const QString &field, const QStringList &velocity,
                                   const QJsonObject &units)
{
    const QString unitColumn = field == speedColourField() ? velocity.value(0).trimmed() : field;
    return colourBarTitle(field, unitColumn.isEmpty() ? QString()
                                                      : units.value(unitColumn).toString());
}

}   // namespace visivo::pointtable

#endif   // POINT_TABLE_DISPLAY_H
