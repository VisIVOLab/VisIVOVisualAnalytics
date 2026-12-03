#ifndef BLACKHOLEHISTORY_H
#define BLACKHOLEHISTORY_H

// BlackHoleHistory.h
// The client side of the black-hole histories of a Gadget run (issue #708): the
// requests the "Black-hole history" window sends (the logs' folder on the
// backend's machine and the snapshot that gives h and the cosmology), the
// answers of /v1/tasks/bh_history and /v1/simulations/bh_history/series, the
// choice of what is drawn against what, and the CSV of the drawn columns.
//
// Header-only, no widgets and no VTK, so it can be tested. Reading the logs,
// grouping them by black hole, the units and the merger inference are the
// backend's (app/bh_details.py): this asks for them and shows what came back.

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <cmath>
#include <limits>
#include <optional>

namespace visivo::bhhistory {

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// A number the backend sends as null when it is not finite or not known.
inline double numberOrNaN(const QJsonValue &v)
{
    return v.isDouble() ? v.toDouble() : kNaN;
}

// ── What the logs and the run say ────────────────────────────────────────────

struct Units
{
    QString massUnit{ QStringLiteral("Msun/h") };
    QString lengthUnit;
    bool comoving{ true };
    /// The cosmic time (Gyr since the Big Bang) is given.
    bool cosmicTime{ false };
    QStringList notes;
};

inline Units parseUnits(const QJsonObject &o)
{
    Units u;
    u.massUnit = o.value(QStringLiteral("mass_unit")).toString(u.massUnit);
    u.lengthUnit = o.value(QStringLiteral("length_unit")).toString();
    u.comoving = o.value(QStringLiteral("comoving")).toBool(true);
    u.cosmicTime = o.value(QStringLiteral("cosmic_time")).toBool(false);
    for (const QJsonValue &n : o.value(QStringLiteral("notes")).toArray())
        u.notes << n.toString();
    return u;
}

/// A black hole absorbed by another, as the logs say or as the backend infers it.
struct Merger
{
    double time{ kNaN };
    double redshift{ kNaN };
    double timeGyr{ kNaN };
    qint64 absorbedId{ 0 };
    qint64 absorberId{ 0 };
    double absorbedMass{ kNaN };
    double massJump{ kNaN };
    double separation{ kNaN };
    QString source;

    /// "inferred from a mass jump" or "swallow line": said wherever it is shown.
    bool inferred() const { return source.startsWith(QStringLiteral("inferred")); }
};

inline Merger parseMerger(const QJsonObject &o)
{
    Merger m;
    m.time = numberOrNaN(o.value(QStringLiteral("time")));
    m.redshift = numberOrNaN(o.value(QStringLiteral("redshift")));
    m.timeGyr = numberOrNaN(o.value(QStringLiteral("time_gyr")));
    m.absorbedId = o.value(QStringLiteral("absorbed_id")).toInteger();
    m.absorberId = o.value(QStringLiteral("absorber_id")).toInteger();
    m.absorbedMass = numberOrNaN(o.value(QStringLiteral("absorbed_mass")));
    m.massJump = numberOrNaN(o.value(QStringLiteral("mass_jump")));
    m.separation = numberOrNaN(o.value(QStringLiteral("separation")));
    m.source = o.value(QStringLiteral("source")).toString();
    return m;
}

struct BlackHole
{
    qint64 id{ 0 };
    qint64 entries{ 0 };
    double firstTime{ kNaN }, lastTime{ kNaN };
    double firstRedshift{ kNaN }, lastRedshift{ kNaN };
    double firstGyr{ kNaN }, lastGyr{ kNaN };
    double initialMass{ kNaN }, finalMass{ kNaN }, maxMass{ kNaN };
    bool seeded{ false };
    /// 0 when the black hole was not absorbed (as far as the logs and the inference say).
    qint64 absorbedBy{ 0 };
    int absorbedCount{ 0 };
};

struct Listing
{
    bool valid{ false };
    bool cancelled{ false };
    bool needsIndex{ false };
    QString error;
    /// The logs the answer is from (the folder found beside a snapshot).
    QString source;
    qint64 blackHoles{ 0 };
    QVector<BlackHole> rows;
    QVector<Merger> mergers;
    double firstTime{ kNaN }, lastTime{ kNaN };
    qint64 growthRows{ 0 };
    qint64 unparsedLines{ 0 };
    qint64 files{ 0 };
    qint64 refusedSwallows{ 0 };
    /// The files changed since the index was made (a run that goes on).
    bool stale{ false };
    Units units;

    const BlackHole *find(qint64 id) const
    {
        for (const BlackHole &b : rows)
            if (b.id == id)
                return &b;
        return nullptr;
    }
};

inline Listing parseListing(const QJsonObject &o)
{
    Listing l;
    l.valid = o.value(QStringLiteral("valid")).toBool(false);
    l.error = o.value(QStringLiteral("error")).toString();
    l.needsIndex = o.value(QStringLiteral("needs_index")).toBool(false);
    l.source = o.value(QStringLiteral("source")).toString();
    if (!l.valid)
        return l;
    l.blackHoles = static_cast<qint64>(o.value(QStringLiteral("black_holes")).toDouble());
    for (const QJsonValue &v : o.value(QStringLiteral("rows")).toArray()) {
        const QJsonObject r = v.toObject();
        BlackHole b;
        b.id = r.value(QStringLiteral("id")).toInteger();
        b.entries = static_cast<qint64>(r.value(QStringLiteral("entries")).toDouble());
        b.firstTime = numberOrNaN(r.value(QStringLiteral("first_time")));
        b.lastTime = numberOrNaN(r.value(QStringLiteral("last_time")));
        b.firstRedshift = numberOrNaN(r.value(QStringLiteral("first_redshift")));
        b.lastRedshift = numberOrNaN(r.value(QStringLiteral("last_redshift")));
        b.firstGyr = numberOrNaN(r.value(QStringLiteral("first_time_gyr")));
        b.lastGyr = numberOrNaN(r.value(QStringLiteral("last_time_gyr")));
        b.initialMass = numberOrNaN(r.value(QStringLiteral("initial_mass")));
        b.finalMass = numberOrNaN(r.value(QStringLiteral("final_mass")));
        b.maxMass = numberOrNaN(r.value(QStringLiteral("max_mass")));
        b.seeded = r.value(QStringLiteral("seed")).isObject();
        const QJsonObject by = r.value(QStringLiteral("absorbed_by")).toObject();
        b.absorbedBy = by.value(QStringLiteral("id")).toInteger();
        b.absorbedCount = r.value(QStringLiteral("absorbed_count")).toInt();
        l.rows.append(b);
    }
    for (const QJsonValue &v : o.value(QStringLiteral("mergers")).toArray())
        l.mergers.append(parseMerger(v.toObject()));
    const QJsonArray range = o.value(QStringLiteral("time_range")).toArray();
    if (range.size() == 2) {
        l.firstTime = range.at(0).toDouble(kNaN);
        l.lastTime = range.at(1).toDouble(kNaN);
    }
    const QJsonObject totals = o.value(QStringLiteral("totals")).toObject();
    l.growthRows = static_cast<qint64>(totals.value(QStringLiteral("growth_rows")).toDouble());
    l.unparsedLines =
            static_cast<qint64>(totals.value(QStringLiteral("growth_lines_unparsed")).toDouble());
    l.files = static_cast<qint64>(totals.value(QStringLiteral("files")).toDouble());
    l.refusedSwallows =
            static_cast<qint64>(totals.value(QStringLiteral("swallow_refused")).toDouble());
    l.stale = o.value(QStringLiteral("stale")).toBool(false);
    l.units = parseUnits(o.value(QStringLiteral("units")).toObject());
    return l;
}

// ── The requests ─────────────────────────────────────────────────────────────

/// Which run and which units: the logs' folder (empty: the one beside the
/// snapshot), the snapshot of the same run (its header gives h and the
/// cosmology), and the merger inference's limits.
struct Request
{
    QString source;
    QString snapshot;
    double maxSeparation{ 50.0 };
    double massTolerance{ 0.2 };
};

inline QJsonObject runBody(const Request &r)
{
    QJsonObject b{ { QStringLiteral("source"), r.source },
                   { QStringLiteral("snapshot"), r.snapshot },
                   { QStringLiteral("max_separation"), r.maxSeparation },
                   { QStringLiteral("mass_tolerance"), r.massTolerance } };
    return b;
}

/// /v1/tasks/bh_history: index the logs and list the black holes.
inline QJsonObject indexBody(const Request &r)
{
    QJsonObject b = runBody(r);
    b.insert(QStringLiteral("limit"), 100000);
    b.insert(QStringLiteral("sort"), QStringLiteral("final_mass"));
    return b;
}

/// What is plotted against what.
enum class XAxis { Redshift, CosmicTime, ScaleFactor };
enum class Quantity { Mass, AccretionRate, Eddington };

inline QString xColumn(XAxis x)
{
    switch (x) {
    case XAxis::Redshift: return QStringLiteral("redshift");
    case XAxis::CosmicTime: return QStringLiteral("time_gyr");
    case XAxis::ScaleFactor: break;
    }
    return QStringLiteral("time");
}

inline QString yColumn(Quantity q)
{
    switch (q) {
    case Quantity::Mass: return QStringLiteral("mass");
    case Quantity::AccretionRate: return QStringLiteral("mdot");
    case Quantity::Eddington: break;
    }
    return QStringLiteral("eddington");
}

/// The columns a plot of @p x needs: its x column, the three quantities, and
/// the Eddington rate in Msun/yr (the one the ratio is taken against).
inline QStringList plotColumns()
{
    return { QStringLiteral("time"),   QStringLiteral("redshift"), QStringLiteral("time_gyr"),
             QStringLiteral("mass"),   QStringLiteral("mdot"),     QStringLiteral("mdot_edd"),
             QStringLiteral("eddington"), QStringLiteral("eps_tot") };
}

inline QJsonObject seriesBody(const Request &r, const QVector<qint64> &ids,
                              const QStringList &columns = plotColumns(), int maxPoints = 4000)
{
    QJsonObject b = runBody(r);
    QJsonArray list;
    for (const qint64 id : ids)
        list.append(QJsonValue(id));   // an integer: a 64-bit ID must not pass through a double
    b.insert(QStringLiteral("ids"), list);
    b.insert(QStringLiteral("columns"), QJsonArray::fromStringList(columns));
    b.insert(QStringLiteral("max_points"), maxPoints);
    return b;
}

/// The x axes the units allow: a run that is not comoving has no redshift, one
/// without a cosmology has no cosmic time (the scale factor is always there).
inline QVector<XAxis> availableXAxes(const Units &u)
{
    QVector<XAxis> axes;
    if (u.comoving) {
        axes << XAxis::Redshift;
        if (u.cosmicTime)
            axes << XAxis::CosmicTime;
        axes << XAxis::ScaleFactor;
    } else {
        // Not comoving: the time is the code's, in Gyr when the units say so.
        axes << (u.cosmicTime ? XAxis::CosmicTime : XAxis::ScaleFactor);
    }
    return axes;
}

inline QString xLabel(XAxis x, const Units &u)
{
    switch (x) {
    case XAxis::Redshift: return QStringLiteral("Redshift");
    case XAxis::CosmicTime: return QStringLiteral("Cosmic time (Gyr)");
    case XAxis::ScaleFactor: break;
    }
    return u.comoving ? QStringLiteral("Scale factor") : QStringLiteral("Time (code units)");
}

inline QString yLabel(Quantity q, const Units &u)
{
    switch (q) {
    case Quantity::Mass: return QStringLiteral("Black-hole mass (%1)").arg(u.massUnit);
    case Quantity::AccretionRate: return QStringLiteral("Accretion rate (Msun/yr)");
    case Quantity::Eddington: break;
    }
    return QStringLiteral("Eddington ratio (mdot / MdotEdd)");
}

// ── The series ───────────────────────────────────────────────────────────────

struct Series
{
    qint64 id{ 0 };
    qint64 entries{ 0 };
    int points{ 0 };
    int rowsPerPoint{ 1 };
    qint64 repeatedDropped{ 0 };
    /// Column name -> values over the steps (NaN where the run cannot say).
    QHash<QString, QVector<double>> columns;
    QVector<Merger> mergers;

    const QVector<double> &column(const QString &name) const
    {
        static const QVector<double> none;
        const auto it = columns.constFind(name);
        return it == columns.constEnd() ? none : it.value();
    }
};

struct SeriesResult
{
    bool valid{ false };
    bool cancelled{ false };
    bool needsIndex{ false };
    QString error;
    QString source;
    QVector<Series> series;
    QVector<qint64> missing;
    Units units;
};

inline SeriesResult parseSeries(const QJsonObject &o)
{
    SeriesResult r;
    r.valid = o.value(QStringLiteral("valid")).toBool(false);
    r.error = o.value(QStringLiteral("error")).toString();
    r.needsIndex = o.value(QStringLiteral("needs_index")).toBool(false);
    r.source = o.value(QStringLiteral("source")).toString();
    if (!r.valid)
        return r;
    r.units = parseUnits(o.value(QStringLiteral("units")).toObject());
    for (const QJsonValue &m : o.value(QStringLiteral("missing")).toArray())
        r.missing.append(m.toInteger());
    for (const QJsonValue &v : o.value(QStringLiteral("series")).toArray()) {
        const QJsonObject s = v.toObject();
        Series one;
        one.id = s.value(QStringLiteral("id")).toInteger();
        one.entries = static_cast<qint64>(s.value(QStringLiteral("entries")).toDouble());
        one.points = s.value(QStringLiteral("points")).toInt();
        one.rowsPerPoint = s.value(QStringLiteral("rows_per_point")).toInt(1);
        one.repeatedDropped =
                static_cast<qint64>(s.value(QStringLiteral("repeated_rows_dropped")).toDouble());
        const QJsonObject cols = s.value(QStringLiteral("columns")).toObject();
        for (auto it = cols.constBegin(); it != cols.constEnd(); ++it) {
            QVector<double> values;
            const QJsonArray a = it.value().toArray();
            values.reserve(a.size());
            for (const QJsonValue &x : a)
                values.append(numberOrNaN(x));
            one.columns.insert(it.key(), values);   // a null column (no redshift) stays empty
        }
        for (const QJsonValue &m : s.value(QStringLiteral("mergers")).toArray())
            one.mergers.append(parseMerger(m.toObject()));
        r.series.append(one);
    }
    return r;
}

/// A merger's x coordinate on the axis shown; NaN when the run has none there.
inline double mergerX(const Merger &m, XAxis x)
{
    switch (x) {
    case XAxis::Redshift: return m.redshift;
    case XAxis::CosmicTime: return m.timeGyr;
    case XAxis::ScaleFactor: break;
    }
    return m.time;
}

/// A value that can sit on a log axis.
inline bool plottableOnLog(double v)
{
    return std::isfinite(v) && v > 0.0;
}

/// The drawn columns as CSV, one block of rows per black hole, with the units in the header
/// and the mergers the history took part in as comment lines.
inline QString toCsv(const SeriesResult &r)
{
    QString out;
    out += QStringLiteral("# Black-hole histories from the blackhole_details logs; mass in %1, "
                          "rates in Msun/yr\n").arg(r.units.massUnit);
    for (const Series &s : r.series) {
        if (s.rowsPerPoint > 1)
            out += QStringLiteral("# id %1: %2 steps binned %3 to a point (last mass, mean rate)\n")
                           .arg(s.id).arg(s.entries).arg(s.rowsPerPoint);
        for (const Merger &m : s.mergers)
            out += QStringLiteral("# merger (%1): %2 absorbed by %3 at a=%4\n")
                           .arg(m.source).arg(m.absorbedId).arg(m.absorberId).arg(m.time, 0, 'g', 8);
    }
    const QStringList cols = plotColumns();
    out += QStringLiteral("id,") + cols.join(QLatin1Char(',')) + QLatin1Char('\n');
    for (const Series &s : r.series) {
        for (int i = 0; i < s.points; ++i) {
            out += QString::number(s.id);
            for (const QString &c : cols) {
                const QVector<double> &v = s.column(c);
                out += QLatin1Char(',');
                if (i < v.size() && std::isfinite(v[i]))
                    out += QString::number(v[i], 'g', 10);
            }
            out += QLatin1Char('\n');
        }
    }
    return out;
}

/// Where a snapshot's logs folder is remembered (QSettings): by the snapshot's
/// folder, so the next black hole of the same run is not asked about again.
inline QString logsSettingsKey(const QString &snapshotPath)
{
    QString folder = snapshotPath;
    const int part = folder.indexOf(QStringLiteral("::"));
    if (part >= 0)
        folder.truncate(part);
    const int slash = folder.lastIndexOf(QLatin1Char('/'));
    if (slash > 0)
        folder.truncate(slash);
    return QStringLiteral("blackHoleLogs/") + QString::fromLatin1(folder.toUtf8().toBase64(
                   QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

/// Which logs the window reads, said when it was opened from one file of the folder
/// (issue #729): the index belongs to the folder, so every task file in it is read, not
/// only that one. @p folder is the `source` the backend answered (its rule decides whether
/// a file stands for its folder: a lone file stays itself). @p files is the count the backend
/// reported (0: not known yet). Empty when the window was opened on the folder itself or when
/// the backend read one file only (a file maps to its folder only with two or more task
/// files, so a count of one means the file stood for itself, whatever path came back).
inline QString scopeNote(const QString &openedFrom, const QString &folder, qint64 files)
{
    if (openedFrom.isEmpty() || openedFrom == folder)
        return QString();
    const QString name = openedFrom.mid(openedFrom.lastIndexOf(QLatin1Char('/')) + 1);
    if (files == 1)
        return QString();
    const QString which = files > 0 ? QStringLiteral("all %1 task files").arg(files)
                                    : QStringLiteral("all the task files");
    return QStringLiteral("Opened from %1: the index is that of its folder, so %2 in %3 are read "
                          "together.").arg(name, which, folder);
}

}   // namespace visivo::bhhistory

#endif   // BLACKHOLEHISTORY_H
