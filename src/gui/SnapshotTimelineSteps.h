#ifndef SNAPSHOT_TIMELINE_STEPS_H
#define SNAPSHOT_TIMELINE_STEPS_H

#include <QScopedValueRollback>
#include <QString>
#include <QStringList>
#include <QVector>

// ---------------------------------------------------------------------------
// SnapshotTimelineSteps — the rules of the particle window's snapshot timeline
// and of the comparison views it steps together (issues #429, #430, #446).
//
// A step closes every view of a comparison and opens the next output in as
// many new windows, each given back the state of the view it replaces. What
// can go wrong there is mostly order: which output is next when some cannot be
// opened, which colour column is "the same quantity" in a file whose columns
// differ, whether a rebuilt scene keeps the camera the step gave it, and
// whether a replacement window's restored controls talk to the group before
// it knows whether it is linked. Pure, so it is unit-tested
// (tests/test_snapshot_timeline_steps.cpp); the window does the rest.
// ---------------------------------------------------------------------------
namespace SnapshotTimelineSteps {

/// A window opened from several catalogue files (snap_z0_1_1_1.vbt ... _8)
/// holds pieces of one output, not a run's outputs: it has no timeline.
inline bool timelineApplies(qsizetype cataloguePaths)
{
    return cataloguePaths <= 1;
}

/// Whether output @p k of a series can be opened. The backend marks those
/// without the particle type shown (an early output with no stars yet) or
/// that do not open; an older backend sends no marks, and every output counts.
inline bool outputAvailable(const QVector<bool> &available, int k)
{
    return k >= 0 && (k >= available.size() || available.at(k));
}

/// The output a step from @p from lands on: the first that can be opened in
/// the direction of @p delta, starting @p delta away. -1 when there is none
/// before the end of the series (Play then stops).
inline int stepTarget(const QVector<bool> &available, int count, int from, int delta)
{
    if (delta == 0)
        return -1;
    const int direction = delta > 0 ? 1 : -1;
    for (int k = from + delta; k >= 0 && k < count; k += direction) {
        if (outputAvailable(available, k))
            return k;
    }
    return -1;
}

/// The output a slider dragged from @p from to @p wanted opens: @p wanted, or
/// the nearest that can be opened beyond it in the direction it moved, or
/// else the nearest back towards @p from. -1 when only @p from is left.
inline int sliderTarget(const QVector<bool> &available, int count, int from, int wanted)
{
    if (wanted < 0 || wanted >= count || wanted == from)
        return -1;
    if (outputAvailable(available, wanted))
        return wanted;
    const int direction = wanted > from ? 1 : -1;
    const int ahead = stepTarget(available, count, wanted, direction);
    if (ahead >= 0)
        return ahead;
    const int back = stepTarget(available, count, wanted, -direction);
    return back == from ? -1 : back;
}

/// The marks of a series reply @p paths / @p available, with the outputs the
/// window itself failed to open (@p failedPaths) kept marked: a reply does not
/// bring those back, because the backend's own marks cannot know what this
/// window found. Every other mark is the reply's, so an output that was only
/// unavailable while its snapshot was being written or broken (the backend
/// marked it then) comes back when a later reply says it is whole.
inline QVector<bool> mergedAvailability(const QStringList &failedPaths, const QStringList &paths,
                                        const QVector<bool> &available)
{
    QVector<bool> out(paths.size(), true);
    for (qsizetype k = 0; k < paths.size(); ++k) {
        if (k < available.size())
            out[k] = available.at(k);
        if (failedPaths.contains(paths.at(k)))
            out[k] = false;
    }
    return out;
}

/// The outputs the window failed to open that a reply still lists: the ones
/// to keep marked after it.
inline QStringList keptOpenFailures(const QStringList &failedPaths, const QStringList &paths)
{
    QStringList out;
    for (const QString &path : failedPaths)
        if (paths.contains(path))
            out.append(path);
    return out;
}

/// Whether a series reply replaces the series a window holds: a failed or
/// malformed reply never hides a timeline that works (mid-playback).
inline bool acceptsSeriesReply(bool heldValid, bool replyValid)
{
    return replyValid || !heldValid;
}

/// Whether a series reply is about the output a window holds open: the
/// window's own (@p heldPaths at @p heldIndex) against the reply's (@p paths
/// at @p index). A reply asked for before a step lands on the windows the
/// step opened with another output open, and its position would be wrong
/// for them. A window with no series yet takes any reply.
inline bool replyIsForOpenOutput(const QStringList &heldPaths, int heldIndex,
                                 const QStringList &paths, int index)
{
    if (heldIndex < 0 || heldIndex >= heldPaths.size())
        return true;
    return index >= 0 && index < paths.size() && paths.at(index) == heldPaths.at(heldIndex);
}

/// Whether the series is to be asked about new outputs now (issue #601):
/// @p lastMs the time of the last look (negative: never), @p everySeconds the
/// interval (0 or less: never on its own).
inline bool pollDue(qint64 nowMs, qint64 lastMs, int everySeconds)
{
    if (everySeconds <= 0)
        return false;
    return lastMs < 0 || nowMs - lastMs >= static_cast<qint64>(everySeconds) * 1000;
}

/// The colour key that shows, among @p headers, the quantity a view showed
/// as @p savedKey (named @p savedName). A column key ("raw:<n>") is an index
/// into the file's columns, and another output may list them in another
/// order or without one: the quantity is found by its name (exactly, else
/// ignoring case). Empty when the output has no such column. Keys that name
/// no column (morphology, speed) are kept as they are.
inline QString quantityKey(const QString &savedKey, const QString &savedName,
                           const QStringList &headers)
{
    if (!savedKey.startsWith(QStringLiteral("raw:")))
        return savedKey;
    if (savedName.isEmpty())
        return {};
    qsizetype index = headers.indexOf(savedName);
    if (index < 0) {
        for (qsizetype i = 0; i < headers.size(); ++i) {
            if (headers.at(i).compare(savedName, Qt::CaseInsensitive) == 0) {
                index = i;
                break;
            }
        }
    }
    return index < 0 ? QString() : QStringLiteral("raw:%1").arg(index);
}

/// Why the particle scene is rebuilt.
enum class Rebuild
{
    NewRows,     ///< a filter or Load more: other rows
    SameRows,    ///< the same rows with their other columns (background load)
    Placement,   ///< the same rows placed anew: frame, cosmology, distance mode
};

/// Whether rebuilding the scene keeps the camera instead of framing the data
/// again. The first build frames it. The same rows (their other columns
/// arriving after a timeline step) keep it. Other rows keep it in a view
/// linked to peers: framing one view there moved every view of the group.
/// Rows placed anew (another frame or cosmology) are framed again, in that
/// view only (the window does not send its own framing).
inline bool rebuildKeepsCamera(bool sceneFramed, Rebuild why, bool linkedWithPeers)
{
    if (!sceneFramed)
        return false;
    switch (why) {
    case Rebuild::SameRows:
        return true;
    case Rebuild::NewRows:
        return linkedWithPeers;
    case Rebuild::Placement:
        return false;
    }
    return false;
}

/// A comparison view's link state, as the representation broadcast sees it.
struct LinkFlags
{
    bool inGroup{ false };
    bool linked{ false };
    bool representationLinked{ false };
    bool applying{ false };   ///< applying a peer's (or a restored) state
};

/// Whether a change of @p sender's shape, size, budget or ray-traced light
/// is sent to its group, and whether @p receiver takes it.
inline bool representationSends(const LinkFlags &sender)
{
    return sender.inGroup && sender.linked && sender.representationLinked && !sender.applying;
}
inline bool representationReceives(const LinkFlags &receiver)
{
    return receiver.inGroup && receiver.linked && receiver.representationLinked;
}

/// How a window that replaces a view on a step takes that view's state: its
/// own link flags first, then the controls under the applying guard. A new
/// window starts with its source's flags; restoring its controls before its
/// own flags (or without the guard) sent an unlinked view's shape to the
/// linked ones, e.g. Gaussian splats in a linked view became Points.
template <typename Restore>
void restoreWithOwnFlags(bool &linked, bool &representationLinked, bool &applying,
                         bool savedLinked, bool savedRepresentationLinked, Restore &&restore)
{
    linked = savedLinked;
    representationLinked = savedRepresentationLinked;
    const QScopedValueRollback<bool> guard(applying, true);
    restore();
}

} // namespace SnapshotTimelineSteps

#endif // SNAPSHOT_TIMELINE_STEPS_H
