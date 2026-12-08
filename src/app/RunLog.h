#ifndef RUNLOG_H
#define RUNLOG_H

// RunLog.h
// The client side of the plain-text run logs of a Gadget simulation (issue #595): the
// request the "Run Logs" window sends (a log on the backend's machine and the byte
// offset it has read up to), the answer of /v1/simulations/run_log/read, the log the
// window holds and grows as the run goes on, the choice of what is drawn against what,
// and the CSV of the drawn columns.
//
// Header-only, no widgets and no VTK, so it can be tested. Reading the file, naming the
// columns (the user's, the header's, the code's documented layout) and the units
// (scale factor -> redshift and cosmic time, code mass -> Msun) are the backend's
// (app/run_log.py): this asks for them and shows what came back. The drawing is the shared
// XyPlotWidget's (app/XyPlotData.h).

#include "XyPlotData.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <cmath>
#include <limits>
#include <optional>

namespace visivo::runlog {

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// ── What the backend is asked ────────────────────────────────────────────────

/// A column named by the user. @c kind says what unit conversion it needs: time (scale
/// factor or code time), mass and rate (code units to Msun and Msun/yr), msun_yr (already),
/// count or value (as logged).
struct UserColumn
{
    QString name;
    QString kind{ QStringLiteral("value") };
    QString unit;
    bool operator==(const UserColumn &o) const
    {
        return name == o.name && kind == o.kind && unit == o.unit;
    }
};

struct Request
{
    QString path;
    qint64 offset{ 0 };
    QString fingerprint;
    QVector<UserColumn> columns;   ///< empty: the file's header or the code's documented layout
    QString parameterFile;         ///< empty: the one beside the log
    QString timeKind{ QStringLiteral("auto") };   ///< auto, scale_factor, code_time or none
    std::optional<double> omega0, omegaLambda, hubble;
    bool physical{ true };
    int maxRows{ 100000 };
};

inline QJsonObject body(const Request &r)
{
    QJsonObject b{ { QStringLiteral("path"), r.path },
                   { QStringLiteral("offset"), static_cast<double>(r.offset) },
                   { QStringLiteral("fingerprint"), r.fingerprint },
                   { QStringLiteral("parameter_file"), r.parameterFile },
                   { QStringLiteral("time_kind"), r.timeKind },
                   { QStringLiteral("physical"), r.physical },
                   { QStringLiteral("max_rows"), r.maxRows } };
    QJsonArray columns;
    for (const UserColumn &c : r.columns)
        columns.append(QJsonObject{ { QStringLiteral("name"), c.name },
                                    { QStringLiteral("kind"), c.kind },
                                    { QStringLiteral("unit"), c.unit } });
    b.insert(QStringLiteral("columns"), columns);
    if (r.omega0)
        b.insert(QStringLiteral("omega0"), *r.omega0);
    if (r.omegaLambda)
        b.insert(QStringLiteral("omega_lambda"), *r.omegaLambda);
    if (r.hubble)
        b.insert(QStringLiteral("hubble"), *r.hubble);
    return b;
}

// ── What it answers ──────────────────────────────────────────────────────────

struct Column
{
    QString name;
    QString kind;
    QString label;
    QString unit;
    bool derived{ false };   ///< redshift and cosmic time, made from the time column
    QString axisLabel() const
    {
        return unit.isEmpty() ? label : QStringLiteral("%1 (%2)").arg(label, unit);
    }
};

struct Suggestion
{
    QString title;
    QString x;
    QStringList y;
    bool logX{ false };
    bool logY{ false };
};

struct Answer
{
    bool valid{ false };
    QString error;
    QString path;
    QHash<QString, QVector<double>> rows;   ///< the new lines, per column name
    QVector<Column> columns;
    QString layoutSource;                   ///< given, header, preset or generic
    QString preset;                         ///< sfr, blackholes or empty
    qint64 nextOffset{ 0 };
    qint64 size{ 0 };
    double mtime{ 0 };
    QString fingerprint;
    bool reset{ false };
    bool more{ false };
    int skipped{ 0 };
    qint64 waitingBytes{ 0 };
    int stride{ 1 };
    /// Where the last row starts when it was taken without its newline (-1: it was not).
    qint64 tentativeStart{ -1 };
    QString timeKind;
    QStringList notes;
    QVector<Suggestion> suggested;
};

inline QVector<double> numberList(const QJsonValue &v)
{
    const QJsonArray a = v.toArray();
    QVector<double> out;
    out.reserve(a.size());
    for (const QJsonValue &e : a)
        out.append(e.isDouble() ? e.toDouble() : kNaN);
    return out;
}

inline Answer parse(const QJsonObject &o)
{
    Answer a;
    a.valid = o.value(QStringLiteral("valid")).toBool(false);
    a.error = o.value(QStringLiteral("error")).toString();
    if (!a.valid)
        return a;
    a.path = o.value(QStringLiteral("path")).toString();
    const QJsonObject rows = o.value(QStringLiteral("rows")).toObject();
    for (auto it = rows.begin(); it != rows.end(); ++it)
        a.rows.insert(it.key(), numberList(it.value()));
    for (const QJsonValue &v : o.value(QStringLiteral("columns")).toArray()) {
        const QJsonObject c = v.toObject();
        Column col;
        col.name = c.value(QStringLiteral("name")).toString();
        col.kind = c.value(QStringLiteral("kind")).toString();
        col.label = c.value(QStringLiteral("label")).toString(col.name);
        col.unit = c.value(QStringLiteral("unit")).toString();
        col.derived = c.value(QStringLiteral("derived")).toBool(false);
        a.columns.append(col);
    }
    a.layoutSource = o.value(QStringLiteral("layout_source")).toString();
    a.preset = o.value(QStringLiteral("preset")).toString();
    a.nextOffset = static_cast<qint64>(o.value(QStringLiteral("next_offset")).toDouble());
    a.size = static_cast<qint64>(o.value(QStringLiteral("size")).toDouble());
    a.mtime = o.value(QStringLiteral("mtime")).toDouble();
    a.fingerprint = o.value(QStringLiteral("fingerprint")).toString();
    a.reset = o.value(QStringLiteral("reset")).toBool(false);
    a.more = o.value(QStringLiteral("more")).toBool(false);
    a.skipped = o.value(QStringLiteral("skipped")).toInt();
    a.waitingBytes = static_cast<qint64>(o.value(QStringLiteral("waiting_bytes")).toDouble());
    a.stride = std::max(1, o.value(QStringLiteral("stride")).toInt(1));
    a.tentativeStart = static_cast<qint64>(o.value(QStringLiteral("tentative_start")).toDouble(-1));
    a.timeKind = o.value(QStringLiteral("time_kind")).toString();
    for (const QJsonValue &n : o.value(QStringLiteral("notes")).toArray())
        a.notes << n.toString();
    for (const QJsonValue &v : o.value(QStringLiteral("suggested")).toArray()) {
        const QJsonObject s = v.toObject();
        Suggestion sg;
        sg.title = s.value(QStringLiteral("title")).toString();
        sg.x = s.value(QStringLiteral("x")).toString();
        for (const QJsonValue &y : s.value(QStringLiteral("y")).toArray())
            sg.y << y.toString();
        sg.logX = s.value(QStringLiteral("logx")).toBool(false);
        sg.logY = s.value(QStringLiteral("logy")).toBool(false);
        a.suggested.append(sg);
    }
    return a;
}

// ── A log the window holds ───────────────────────────────────────────────────

/// One run log as the window has it: the columns the backend named and the rows read so far,
/// which grow as the run goes on. Removing the log frees them (the backend keeps nothing).
struct Log
{
    quint64 id{ 0 };
    QString path;
    QString name;                           ///< what the legend and the list call it
    QVector<Column> columns;
    QHash<QString, QVector<double>> data;
    qint64 offset{ 0 };
    QString fingerprint;
    QString timeKind;                       ///< what the backend decided for "auto": kept
    QVector<UserColumn> layout;             ///< named by the user (empty: as the file says)
    QString layoutSource;
    QString preset;
    QStringList notes;
    QVector<Suggestion> suggested;
    bool loaded{ false };
    bool busy{ false };
    bool drawn{ true };
    bool failed{ false };
    QString error;
    qint64 size{ 0 };
    double mtime{ 0 };
    int skipped{ 0 };
    int stride{ 1 };
    /// Where the last row held starts when it was read without its newline (-1: none): the
    /// next read asks from there and that row is replaced (the line may have been finished).
    qint64 tentativeStart{ -1 };

    int rowCount() const
    {
        return columns.isEmpty() ? 0 : data.value(columns.first().name).size();
    }
    bool hasColumn(const QString &column) const
    {
        for (const Column &c : columns)
            if (c.name == column)
                return true;
        return false;
    }
    const Column *find(const QString &column) const
    {
        for (const Column &c : columns)
            if (c.name == column)
                return &c;
        return nullptr;
    }
    /// The column's values; empty when this log has no such column.
    const QVector<double> &column(const QString &column) const
    {
        static const QVector<double> none;
        const auto it = data.constFind(column);
        return it == data.constEnd() ? none : it.value();
    }

    /// The byte the next read asks from: where the tentative last row starts, else the offset.
    qint64 nextRead() const { return tentativeStart >= 0 ? tentativeStart : offset; }

    /// Take what the backend sent: the lines after @p requestedOffset are appended; a read
    /// from the start (or of a file that was replaced) replaces what is held. A read made
    /// from the tentative row first drops that row: the answer holds it again, finished.
    void apply(const Answer &a, qint64 requestedOffset)
    {
        if (a.reset || requestedOffset == 0 || !loaded) {
            data.clear();
        } else if (tentativeStart >= 0 && requestedOffset == tentativeStart) {
            for (auto it = data.begin(); it != data.end(); ++it)
                if (!it.value().isEmpty())
                    it.value().removeLast();
        }
        tentativeStart = a.tentativeStart;
        columns = a.columns;
        for (const Column &c : std::as_const(columns)) {
            QVector<double> &mine = data[c.name];
            const QVector<double> more = a.rows.value(c.name);
            if (mine.isEmpty())
                mine = more;
            else
                mine += more;
        }
        offset = a.nextOffset;
        fingerprint = a.fingerprint;
        // "none" is what an empty log answers (no time column yet): not a decision to keep.
        if (!a.timeKind.isEmpty() && a.timeKind != QStringLiteral("none"))
            timeKind = a.timeKind;
        layoutSource = a.layoutSource;
        preset = a.preset;
        notes = a.notes;
        if (!a.suggested.isEmpty() || a.reset || requestedOffset == 0)
            suggested = a.suggested;
        size = a.size;
        mtime = a.mtime;
        skipped = a.skipped;
        stride = a.stride;
        loaded = true;
        failed = false;
        error.clear();
    }
};

/// The name a log is listed by: its file name, with the folder when two logs share it.
inline QString displayName(const QString &path, const QStringList &otherPaths)
{
    const QFileInfo info(path);
    bool clash = false;
    for (const QString &other : otherPaths)
        if (other != path && QFileInfo(other).fileName() == info.fileName())
            clash = true;
    return clash ? QStringLiteral("%1/%2").arg(info.dir().dirName(), info.fileName())
                 : info.fileName();
}

// ── What is drawn against what ───────────────────────────────────────────────

struct Plan
{
    QString title;
    QString x;
    QStringList y;
    bool logX{ false };
    bool logY{ false };
};

/// The plots to offer for a log: the ones the backend suggests for a log whose layout it
/// knows (star formation rate against redshift ...), else the first column that is a time
/// against the next one.
inline QVector<Plan> plansFor(const Log &log)
{
    QVector<Plan> plans;
    for (const Suggestion &s : log.suggested) {
        if (!log.hasColumn(s.x))
            continue;
        Plan p{ s.title, s.x, {}, s.logX, s.logY };
        for (const QString &y : s.y)
            if (log.hasColumn(y))
                p.y << y;
        if (!p.y.isEmpty())
            plans.append(p);
    }
    if (!plans.isEmpty() || log.columns.isEmpty())
        return plans;
    QString x = log.columns.first().name;
    for (const Column &c : log.columns) {
        if (c.kind == QStringLiteral("time")) {
            x = c.name;
            break;
        }
    }
    for (const Column &c : log.columns) {
        if (c.name != x && !c.derived) {
            plans.append(Plan{ QStringLiteral("%1 against %2").arg(c.label, log.find(x)->label),
                               x, { c.name }, false, false });
            break;
        }
    }
    return plans;
}

/// The label of the y axis: the column's own for one, the shared unit for several that
/// share one, else just "Value".
inline QString yAxisLabel(const QVector<const Log *> &logs, const QStringList &ys)
{
    QVector<const Column *> columns;
    for (const QString &y : ys) {
        for (const Log *log : logs) {
            if (const Column *c = log->find(y)) {
                columns.append(c);
                break;
            }
        }
    }
    if (columns.isEmpty())
        return QString();
    if (columns.size() == 1)
        return columns.first()->axisLabel();
    bool same = true;
    for (const Column *c : columns)
        same = same && c->unit == columns.first()->unit;
    return same && !columns.first()->unit.isEmpty()
            ? QStringLiteral("Value (%1)").arg(columns.first()->unit)
            : QStringLiteral("Value");
}

inline QString xAxisLabel(const QVector<const Log *> &logs, const QString &x)
{
    for (const Log *log : logs)
        if (const Column *c = log->find(x))
            return c->axisLabel();
    return x;
}

/// The curves of @p ys against @p x for every log that has both columns; a log without
/// them is named in @p left out. The legend names the log when there are several, the
/// column when there are several, both when there are several of each.
inline QVector<xyplot::Series> series(const QVector<const Log *> &logs, const QString &x,
                                      const QStringList &ys, bool logX, bool logY,
                                      QStringList *leftOut = nullptr)
{
    QVector<xyplot::Series> out;
    for (const Log *log : logs) {
        if (!log->hasColumn(x)) {
            if (leftOut)
                *leftOut << log->name;
            continue;
        }
        for (const QString &y : ys) {
            const Column *c = log->find(y);
            if (!c)
                continue;
            const QString name = logs.size() > 1 && ys.size() > 1
                    ? QStringLiteral("%1: %2").arg(log->name, c->label)
                    : (logs.size() > 1 ? log->name : c->label);
            out.append(xyplot::filtered(name, log->column(x), log->column(y), logX, logY));
        }
    }
    return out;
}

// ── Export ───────────────────────────────────────────────────────────────────

inline QString csvField(const QString &text)
{
    if (!text.contains(QLatin1Char(',')) && !text.contains(QLatin1Char('"')) &&
        !text.contains(QLatin1Char('\n')))
        return text;
    QString quoted = text;
    quoted.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QLatin1Char('"') + quoted + QLatin1Char('"');
}

/// The plotted columns of every log as CSV: one block of lines per log, the log's name in
/// the first column, the axis labels with their units in comment lines. A value that is
/// not finite is an empty field.
inline QString toCsv(const QVector<const Log *> &logs, const QString &x, const QStringList &ys)
{
    QString out;
    out += QStringLiteral("# x: %1\n").arg(xAxisLabel(logs, x));
    for (const QString &y : ys)
        for (const Log *log : logs)
            if (const Column *c = log->find(y)) {
                out += QStringLiteral("# %1: %2\n").arg(y, c->axisLabel());
                break;
            }
    QStringList header{ QStringLiteral("run"), x };
    header << ys;
    out += header.join(QLatin1Char(',')) + QLatin1Char('\n');
    for (const Log *log : logs) {
        if (!log->hasColumn(x))
            continue;
        const QVector<double> &xs = log->column(x);
        for (int i = 0; i < xs.size(); ++i) {
            QStringList fields{ csvField(log->name) };
            auto number = [](double v) {
                return std::isfinite(v) ? QString::number(v, 'g', 10) : QString();
            };
            fields << number(xs[i]);
            for (const QString &y : ys) {
                const QVector<double> &col = log->column(y);
                fields << (i < col.size() ? number(col[i]) : QString());
            }
            out += fields.join(QLatin1Char(',')) + QLatin1Char('\n');
        }
    }
    return out;
}

// ── What the user named, remembered by file name ─────────────────────────────

/// The key a naming is remembered under: the file name (the same on every run of a code).
inline QString rememberKey(const QString &path)
{
    return QFileInfo(path).fileName().toLower();
}

inline QString layoutToJson(const QVector<UserColumn> &columns)
{
    QJsonArray a;
    for (const UserColumn &c : columns)
        a.append(QJsonObject{ { QStringLiteral("name"), c.name },
                              { QStringLiteral("kind"), c.kind },
                              { QStringLiteral("unit"), c.unit } });
    return QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact));
}

inline QVector<UserColumn> layoutFromJson(const QString &text)
{
    QVector<UserColumn> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(text.toUtf8()).array()) {
        const QJsonObject o = v.toObject();
        UserColumn c;
        c.name = o.value(QStringLiteral("name")).toString();
        c.kind = o.value(QStringLiteral("kind")).toString(QStringLiteral("value"));
        c.unit = o.value(QStringLiteral("unit")).toString();
        if (!c.name.isEmpty())
            out.append(c);
    }
    return out;
}

/// The kinds a column can be named as, in the order the editor offers them, with their
/// words.
inline QVector<std::pair<QString, QString>> kindChoices()
{
    return { { QStringLiteral("value"), QStringLiteral("Value (as logged)") },
             { QStringLiteral("time"), QStringLiteral("Time (scale factor or code time)") },
             { QStringLiteral("mass"), QStringLiteral("Mass (code units to Msun)") },
             { QStringLiteral("rate"), QStringLiteral("Mass rate (code units to Msun/yr)") },
             { QStringLiteral("msun_yr"), QStringLiteral("Mass rate (already Msun/yr)") },
             { QStringLiteral("count"), QStringLiteral("Count") } };
}

/// How a log is summed up under the list: its lines, and how far the run has got.
inline QString latestSummary(const Log &log)
{
    if (!log.loaded)
        return log.failed ? log.error : QStringLiteral("reading...");
    const int n = log.rowCount();
    QString text = QStringLiteral("%1 lines").arg(n);
    if (n == 0)
        return text + QStringLiteral(" (nothing written yet)");
    auto last = [&](const QString &name) {
        const QVector<double> &v = log.column(name);
        for (int i = v.size() - 1; i >= 0; --i)
            if (std::isfinite(v[i]))
                return v[i];
        return kNaN;
    };
    QStringList parts;
    for (const Column &c : log.columns) {
        if (c.kind == QStringLiteral("time")) {
            const double t = last(c.name);
            if (std::isfinite(t))
                parts << QStringLiteral("%1 = %2").arg(c.name).arg(t, 0, 'g', 5);
            break;
        }
    }
    const double z = last(QStringLiteral("redshift"));
    if (std::isfinite(z))
        parts << QStringLiteral("z = %1").arg(z, 0, 'g', 4);
    const double gyr = last(QStringLiteral("time_gyr"));
    if (std::isfinite(gyr))
        parts << QStringLiteral("%1 Gyr").arg(gyr, 0, 'g', 4);
    return parts.isEmpty() ? text : text + QStringLiteral(", latest ") + parts.join(QStringLiteral(", "));
}

}   // namespace visivo::runlog

#endif   // RUNLOG_H
