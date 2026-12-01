#pragma once

// PlutoCompanions.h
// The files a PLUTO output needs beside its data (issue #585) as pure logic:
// what the backend found (dbl.out / flt.out, grid.out, definitions.h /
// pluto.ini), how that is worded, which of them the user still has to choose,
// and the body that hands the choice back. The search, the checks against the
// data roots and the per-run-folder memory are the backend's
// (app/pluto_source.py, POST /v1/simulations/pluto/companions); the choice
// travels in the classify and open requests as well. No widgets, no network:
// tests/test_pluto_companions.cpp.

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

namespace visivo::plutocompanions {

/// One companion file: where the backend found it (empty: nowhere) and how.
struct Row
{
    QString role;      ///< "out" | "grid" | "definitions"
    QString label;     ///< "dbl.out / flt.out"...
    QString path;      ///< on the BACKEND's filesystem
    QString how;       ///< "found" | "saved" | "chosen" | ""
    QString note;      ///< why it is optional, "" when it is not
    bool required{ false };
};

/// What the backend says about the files of one data file.
struct Status
{
    bool valid{ false };   ///< the reply was an answer (not a transport or request error)
    QString error;
    QString data;          ///< the data file the files belong to
    bool complete{ false };///< the output opens as it is
    bool deduced{ false }; ///< opens from its name and size, with no dbl.out
    QString reason;        ///< what is missing or disagrees, "" when complete
    QVector<Row> rows;

    /// There is something to choose: the reply carried the rows.
    bool present() const { return !rows.isEmpty(); }
    /// The row of one role, or an empty one.
    Row row(const QString &role) const
    {
        for (const Row &r : rows)
            if (r.role == role)
                return r;
        return {};
    }
};

/// What the user chose: a path per role, empty where nothing was chosen.
/// ``cleared`` lists the roles whose kept file the user emptied (the backend
/// looks for those again); ``forget`` drops everything kept for the run folder.
struct Choice
{
    QString out;
    QString grid;
    QString definitions;
    QStringList cleared;   ///< roles: "out" | "grid" | "definitions"
    bool forget{ false };

    bool isEmpty() const
    {
        return out.isEmpty() && grid.isEmpty() && definitions.isEmpty() && cleared.isEmpty()
                && !forget;
    }
};

namespace detail {

inline Row parseRow(const QJsonObject &o)
{
    Row r;
    r.role = o.value(QStringLiteral("role")).toString();
    r.label = o.value(QStringLiteral("label")).toString();
    r.path = o.value(QStringLiteral("path")).toString();
    r.how = o.value(QStringLiteral("how")).toString();
    r.note = o.value(QStringLiteral("note")).toString();
    r.required = o.value(QStringLiteral("required")).toBool();
    return r;
}

}   // namespace detail

/// The status object of a classify reply (``pluto_companions``) or of the
/// companions route (``status``). A null or empty object gives a status
/// with no rows: nothing to ask.
inline Status parseStatus(const QJsonValue &value)
{
    Status s;
    const QJsonObject o = value.toObject();
    if (o.isEmpty())
        return s;
    s.valid = true;
    s.data = o.value(QStringLiteral("data")).toString();
    s.complete = o.value(QStringLiteral("complete")).toBool();
    s.deduced = o.value(QStringLiteral("deduced")).toBool();
    s.reason = o.value(QStringLiteral("reason")).toString();
    for (const QJsonValue &row : o.value(QStringLiteral("files")).toArray())
        s.rows.append(detail::parseRow(row.toObject()));
    return s;
}

/// The reply of POST /v1/simulations/pluto/companions.
inline Status parseReply(const QJsonObject &reply)
{
    Status s = parseStatus(reply.value(QStringLiteral("status")));
    s.error = reply.value(QStringLiteral("error")).toString();
    if (s.data.isEmpty())
        s.data = reply.value(QStringLiteral("data")).toString();
    if (!reply.value(QStringLiteral("valid")).toBool()) {
        s.valid = false;
        if (s.error.isEmpty())
            s.error = QStringLiteral("The backend did not answer.");
    }
    return s;
}

/// The ``pluto_companions`` object of a request: only what was chosen (an
/// omitted role keeps what is found or kept).
inline QJsonObject choiceBody(const Choice &choice)
{
    QJsonObject o;
    if (!choice.out.isEmpty())
        o.insert(QStringLiteral("out"), choice.out);
    if (!choice.grid.isEmpty())
        o.insert(QStringLiteral("grid"), choice.grid);
    if (!choice.definitions.isEmpty())
        o.insert(QStringLiteral("definitions"), choice.definitions);
    for (const QString &role : choice.cleared)      // "" forgets that one file
        if (!o.contains(role))
            o.insert(role, QString());
    if (choice.forget)
        o.insert(QStringLiteral("forget"), true);
    return o;
}

/// Body of POST /v1/simulations/pluto/companions: the data file (or a
/// reference, or a Cartesian view made from one) and, to keep files, the choice.
inline QJsonObject requestBody(const QString &path, const Choice &choice)
{
    QJsonObject o;
    o.insert(QStringLiteral("path"), path);
    if (!choice.isEmpty())
        o.insert(QStringLiteral("choice"), choiceBody(choice));
    return o;
}

/// A path the output is read as PLUTO's: a variable reference, or a Cartesian
/// view made from one (pluto_source.py REF_SEP, VIEW_SUFFIX).
inline bool isPlutoPath(const QString &path)
{
    return path.contains(QStringLiteral("::pluto-var="))
            || path.endsWith(QStringLiteral(".pluto-cartesian.fits"));
}

/// The rows still empty that the output cannot open without, by label.
/// ``paths`` maps a role to what the dialog shows now (an edited or found path).
inline QStringList missingRequired(const Status &status, const QVector<QPair<QString, QString>> &paths)
{
    QStringList missing;
    for (const Row &r : status.rows) {
        if (!r.required)
            continue;
        QString shown = r.path;
        for (const auto &p : paths)
            if (p.first == r.role)
                shown = p.second;
        if (shown.trimmed().isEmpty())
            missing.append(r.label);
    }
    return missing;
}

/// How a row's path got there, in words for the dialog.
inline QString howText(const Row &row)
{
    if (row.path.isEmpty())
        return row.required ? QStringLiteral("not found: choose it")
                            : (row.note.isEmpty() ? QStringLiteral("not found") : row.note);
    if (row.how == QLatin1String("saved"))
        return QStringLiteral("kept for this run folder");
    if (row.how == QLatin1String("chosen"))
        return QStringLiteral("chosen");
    return QStringLiteral("found next to the data");
}

/// What a choice changes, in one sentence for the Inspector: the grid and the
/// dbl.out are read when the output opens, the definitions at once.
inline QString needsReopen(const Choice &choice)
{
    if (choice.out.isEmpty() && choice.grid.isEmpty() && !choice.forget
        && !choice.cleared.contains(QStringLiteral("out"))
        && !choice.cleared.contains(QStringLiteral("grid")))
        return QString();
    return QStringLiteral("The grid and variables of the open dataset were read with the "
                          "earlier files; reopen it to use these.");
}

}   // namespace visivo::plutocompanions
