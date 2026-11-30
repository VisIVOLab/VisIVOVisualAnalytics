#ifndef SnapshotState_h
#define SnapshotState_h

// SnapshotState.h
// Whether the snapshots of a simulation that is still running are whole
// (issue #601): what /v1/points/series answers with state:true, which of its
// members can be stepped to, when a newer one is worth offering, and the
// words for a snapshot the backend refuses to open because it is still being
// written (HTTP 409, error_code "snapshot_being_written"). The classification
// is the backend's (app/snapshot_state.py); this reads it and words it.
// Header-only and free of widgets so the unit tests reach it.

#include "DatasetName.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QString>
#include <QVector>

#include <cmath>
#include <limits>

namespace visivo::snapshot {

/// What the backend found of one snapshot of the series.
enum class Condition
{
    Unexamined,     ///< not asked (an older backend, or older than the tail examined)
    Complete,       ///< whole and quiet: opens
    BeingWritten,   ///< not whole, or a file changed lately: the run is writing it
    Broken,         ///< not whole and nothing changed for a long time
    Other,          ///< not a Gadget snapshot (another kind of file in the series)
};

struct State
{
    Condition condition{ Condition::Unexamined };
    QString reason;
    double ageSeconds{ -1.0 };   ///< since the newest file changed; <0 when unknown
    int files{ 0 };              ///< files found / announced by the header
    int filesExpected{ 0 };
    double time{ std::numeric_limits<double>::quiet_NaN() };
    double redshift{ std::numeric_limits<double>::quiet_NaN() };

    /// Whether the member can be opened. A member that was not examined or is
    /// not a Gadget snapshot is not refused here: the open says what is wrong.
    bool openable() const
    {
        return condition != Condition::BeingWritten && condition != Condition::Broken;
    }
};

inline State parseState(const QJsonValue &value)
{
    State state;
    if (!value.isObject())
        return state;
    const QJsonObject object = value.toObject();
    const QString name = object.value(QStringLiteral("state")).toString();
    if (name == QStringLiteral("complete"))
        state.condition = Condition::Complete;
    else if (name == QStringLiteral("being_written"))
        state.condition = Condition::BeingWritten;
    else if (name == QStringLiteral("broken"))
        state.condition = Condition::Broken;
    else if (name == QStringLiteral("unknown"))
        state.condition = Condition::Other;
    else
        return state;   // a state this client does not know: not examined
    state.reason = object.value(QStringLiteral("reason")).toString();
    state.ageSeconds = object.value(QStringLiteral("age_s")).toDouble(-1.0);
    state.files = object.value(QStringLiteral("files")).toInt();
    state.filesExpected = object.value(QStringLiteral("files_expected")).toInt();
    state.time = object.value(QStringLiteral("time")).toDouble(state.time);
    state.redshift = object.value(QStringLiteral("redshift")).toDouble(state.redshift);
    return state;
}

/// The members' states, aligned with the series' @p count paths; empty when
/// the reply has none or they do not line up with the paths (then no member
/// is held back).
inline QVector<State> parseStates(const QJsonValue &value, int count)
{
    QVector<State> states;
    if (!value.isArray())
        return states;
    const QJsonArray array = value.toArray();
    if (array.size() != count)
        return states;
    states.reserve(count);
    for (const QJsonValue &entry : array)
        states.append(parseState(entry));
    return states;
}

/// Whether member @p k can be stepped to: not one the run is still writing,
/// and not a broken one.
inline bool memberOpenable(const QVector<State> &states, int k)
{
    return k < 0 || k >= states.size() || states.at(k).openable();
}

/// @p available (the backend's marks of outputs that open, with the ones the
/// window found it cannot) with the members being written or broken marked
/// false, for the step rules of the timeline. An empty @p available means
/// every output; @p count is the series' size.
inline QVector<bool> effectiveAvailability(const QVector<bool> &available,
                                           const QVector<State> &states, int count)
{
    QVector<bool> out(count, true);
    for (int k = 0; k < count; ++k) {
        if (k < available.size())
            out[k] = available.at(k);
        if (!memberOpenable(states, k))
            out[k] = false;
    }
    return out;
}

/// The member the timeline offers to go to: the newest complete one the
/// backend named, when it is newer than the one open and can be opened. -1
/// when there is none. The window never goes there by itself.
inline int newestOffer(int newestComplete, int current, const QVector<bool> &available,
                       const QVector<State> &states)
{
    if (newestComplete < 0 || newestComplete <= current)
        return -1;
    if (newestComplete < available.size() && !available.at(newestComplete))
        return -1;
    return memberOpenable(states, newestComplete) ? newestComplete : -1;
}

/// "snap_012" for the file "…/snapdir_012/snap_012.0.hdf5": what a button
/// names an output by. The output's @p number when the path gives nothing.
inline QString outputLabel(const QString &path, int number)
{
    QString name = QFileInfo(datasetFilePath(path)).fileName();
    static const QRegularExpression extension(QStringLiteral(R"(\.(hdf5|h5)$)"));
    static const QRegularExpression fileIndex(QStringLiteral(R"(\.\d+$)"));
    name.remove(extension);
    name.remove(fileIndex);
    return name.isEmpty() ? QStringLiteral("output %1").arg(number) : name;
}

/// How a state reads in the timeline's list: what it is and, for one the run
/// is still writing, how far it got.
inline QString stateText(const State &state)
{
    switch (state.condition) {
    case Condition::Complete:
        return QStringLiteral("complete");
    case Condition::BeingWritten: {
        QString text = QStringLiteral("being written");
        if (state.filesExpected > 1)
            text += QStringLiteral(" (files %1/%2)").arg(state.files).arg(state.filesExpected);
        return text;
    }
    case Condition::Broken:
        return QStringLiteral("incomplete, not written to for a long time");
    case Condition::Other:
        return QStringLiteral("not a Gadget snapshot");
    case Condition::Unexamined:
        break;
    }
    return {};
}

/// The state of a snapshot as one visible line: its text, then the backend's
/// reason (the same words as the tooltip, since a native macOS list shows
/// no tooltip on a greyed row).
inline QString stateLine(const State &state)
{
    QString line = stateText(state);
    if ((state.condition == Condition::BeingWritten || state.condition == Condition::Broken)
        && !state.reason.isEmpty())
        line += QStringLiteral(": ") + state.reason;
    return line;
}

// ── The refusal of a snapshot being written ──────────────────────────────────

/// The sentence a client shows when the backend refuses to open a snapshot
/// that a running simulation is still writing. @p reason is what the backend
/// says is missing ("12 of 16 files written; missing ..."), empty when not
/// known.
inline const QString &beingWrittenLead()
{
    static const QString lead = QStringLiteral("The snapshot is still being written");
    return lead;
}

inline QString beingWrittenMessage(const QString &reason)
{
    QString text = beingWrittenLead();
    if (!reason.trimmed().isEmpty())
        text += QStringLiteral(" (%1)").arg(reason.trimmed());
    return text + QStringLiteral(" — try again when the run has finished writing it.");
}

/// Whether @p text is that sentence (a client's error text from an open): a
/// window shows it as a notice, not as a failure, and does not mark the output
/// as one that cannot be opened.
inline bool isBeingWrittenMessage(const QString &text)
{
    return text.startsWith(beingWrittenLead());
}

/// The text of the backend's refusal in @p body (HTTP 409 with error_code
/// "snapshot_being_written", whose error reads "The snapshot is being written
/// (<reason>); open it again ..."), or empty when @p body is something else.
inline QString beingWrittenFromReply(int status, const QByteArray &body)
{
    if (status != 409)
        return {};
    const QJsonObject object = QJsonDocument::fromJson(body).object();
    if (object.value(QStringLiteral("error_code")).toString()
        != QStringLiteral("snapshot_being_written"))
        return {};
    const QString error = object.value(QStringLiteral("error")).toString();
    // The reason sits between the first "(" after "written" and its ");".
    static const QRegularExpression reason(
            QStringLiteral(R"(being written \((.+?)\)[;.])"));
    const QRegularExpressionMatch match = reason.match(error);
    return beingWrittenMessage(match.hasMatch() ? match.captured(1) : QString());
}

}   // namespace visivo::snapshot

#endif
