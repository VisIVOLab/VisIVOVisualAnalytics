#ifndef SESSIONREMOVAL_H
#define SESSIONREMOVAL_H

// Removing items from Session Data (issue #580), the part that does not depend
// on any widget: what a removal covers, what it has to ask, and which file is a
// temporary one to delete. SessionDataTree asks the user and calls the window's
// handler; the handler (one per viewer window) decides what removing an item
// means for what that window holds (a pane, a layer, a cache entry).

#include "ProductRegistry.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <functional>

namespace visivo::removal {

/// What a viewer window tells the Session Data tree about removal. The tree
/// owns the gesture (Delete key, context menu, multi-selection) and the
/// confirmation; the window owns the meaning.
struct Handler
{
    /// Why this window cannot remove the product (the master image of a
    /// layered window, say); empty when it can. Optional.
    std::function<QString(const AnalysisProduct &)> refuse;
    /// Remove these products: free what the window holds for them, then drop
    /// them from the registry. Called after the user confirmed.
    std::function<void(const QStringList &)> remove;
};

/// What a request to remove some products comes to.
struct Plan
{
    QStringList ids;         ///< to be removed, in the order asked, without repeats
    QStringList refused;     ///< "label: why" for each one that cannot go now
    QStringList dependants;  ///< other products made from them, not in @c ids
    QStringList unsaved;     ///< the ones of @c ids that are not saved permanently
    /// Asked first when something would be lost, or others were made from it.
    bool needsConfirmation() const { return !unsaved.isEmpty() || !dependants.isEmpty(); }
};

inline QString displayName(const AnalysisProduct &p)
{
    return p.label.isEmpty() ? p.kind : p.label;
}

/// True when the product has a permanent home on disk (a Workspace Export): a
/// removal then costs nothing. A product held only in memory, or in a
/// temporary file, is not. A whitelist: any other wording of "Storage" is not
/// known to be safe, so it is asked about.
inline bool savedPermanently(const AnalysisProduct &p)
{
    const QString storage = p.params.value(QStringLiteral("Storage")).toString();
    return storage.startsWith(QStringLiteral("Workspace Exports"), Qt::CaseInsensitive);
}

/// Row of the layer whose identity is @p identity among @p rowIdentities (one
/// per row, in row order), or -1 when it is null or no row has it. Layers are
/// found by what they are, never by name or by a row number kept from before:
/// two runs of one tool give two layers with one name, and a row moves when a
/// layer above it goes or the list is reordered.
inline int rowOfIdentity(const QList<const void *> &rowIdentities, const void *identity)
{
    if (!identity)
        return -1;
    return static_cast<int>(rowIdentities.indexOf(identity));
}

/// State a window keeps by layer ROW once layer @p row is gone: its own entry
/// is dropped and the rows below move up, so the state still belongs to the
/// layer it described (Stokes roles, display names, ...).
template <class T>
QHash<int, T> shiftedAfterRemoval(const QHash<int, T> &byRow, int row)
{
    QHash<int, T> out;
    for (auto it = byRow.cbegin(); it != byRow.cend(); ++it) {
        if (it.key() < row)
            out.insert(it.key(), it.value());
        else if (it.key() > row)
            out.insert(it.key() - 1, it.value());
    }
    return out;
}

/// The layer that takes the place of the master image when it is removed: the
/// first row after it that @p usable accepts, else the nearest one before it;
/// -1 when no other layer can (a window with one layer, or only derived maps
/// that exist only as part of the image going away).
inline int replacementMasterRow(int masterRow, int rowCount,
                                const std::function<bool(int)> &usable)
{
    for (int row = masterRow + 1; row < rowCount; ++row)
        if (usable(row))
            return row;
    for (int row = std::min(masterRow, rowCount) - 1; row >= 0; --row)
        if (usable(row))
            return row;
    return -1;
}

/// What the user set on a layer, kept across the rebuild of the window on another
/// base image (#861): its name, colour map, stretch, range, opacity and whether
/// it is shown. @c mode is a LutScale::Mode as an int, so that this stays free of
/// the VTK library.
struct LayerDisplay
{
    bool valid{ false };
    QString name;
    QString colourMap;
    int mode{ 0 };
    double gamma{ 2.0 };
    double lo{ 0.0 };
    double hi{ 1.0 };
    double opacity{ 1.0 };
    bool visible{ true };
    /// The brightness unit it was shown in (#882) and the scale that goes with it, as the
    /// colour range above is held; empty for the file's own.
    QString unit;
    QString fits;
    double unitScale{ 1.0 };
};

/// One layer of an image window, as the rebuild sees it.
struct LayerEntry
{
    QString path;
    QString label;
    bool isFile{ false };   ///< a file that can be loaded again; false for a derived map
    /// Opened as a cube: it can come back as a layer (a plane of it), but a window
    /// opened on it would be a cube window, so it never becomes the new base.
    bool isCube{ false };
    LayerDisplay display;
};

/// What rebuilding a window on another image (the master was removed, #577)
/// puts back on it.
struct RebuildPlan
{
    QStringList paths;    ///< the layers loaded again, in order
    QStringList labels;   ///< their names, same length as @c paths
    QList<LayerDisplay> displays;   ///< what each had, same length as @c paths
    LayerDisplay base;    ///< what the layer that becomes the base had
    int derived{ 0 };     ///< derived maps, which exist only in the old window
    int duplicates{ 0 };  ///< copies of the new image itself, not repeated
};

/// The layers to load again on the window rebuilt on layer @p next, once layer
/// @p master is gone. A copy of the new image's own file is not loaded a second
/// time (the same pixels twice on top of each other show nothing new), and it
/// is counted so the confirmation says so. Each layer carries its display
/// settings with it, the new base's included.
inline RebuildPlan rebuildPlan(const QList<LayerEntry> &layers, int master, int next)
{
    RebuildPlan plan;
    if (next < 0 || next >= layers.size())
        return plan;
    const auto same = [](const QString &a, const QString &b) {
        if (a == b)
            return true;
        const QString ca = QFileInfo(a).canonicalFilePath();
        return !ca.isEmpty() && ca == QFileInfo(b).canonicalFilePath();
    };
    const QString newBase = layers.at(next).path;
    plan.base = layers.at(next).display;
    for (int row = 0; row < layers.size(); ++row) {
        if (row == master || row == next)
            continue;
        const LayerEntry &layer = layers.at(row);
        if (!layer.isFile) {
            ++plan.derived;
        } else if (same(layer.path, newBase)) {
            ++plan.duplicates;
        } else {
            plan.paths << layer.path;
            plan.labels << layer.label;
            plan.displays << layer.display;
        }
    }
    return plan;
}

/// Where the move of a window's layers and regions to its replacement stands
/// (#577). The old window is closed only when everything was moved; a part that
/// failed keeps it open, because it still holds what was not moved.
class Handover
{
public:
    enum class State { Waiting, Complete, Failed };

    /// @p regions / @p layers: whether that part has anything to wait for.
    Handover(bool regions, bool layers) : m_regionsPending(regions), m_layersPending(layers) {}

    void regionsDone(bool ok) { m_regionsPending = false; m_failed = m_failed || !ok; }
    void layersDone(bool ok) { m_layersPending = false; m_failed = m_failed || !ok; }

    State state() const
    {
        if (m_failed)
            return State::Failed;
        return (m_regionsPending || m_layersPending) ? State::Waiting : State::Complete;
    }
    bool regionsPending() const { return m_regionsPending; }

private:
    bool m_regionsPending;
    bool m_layersPending;
    bool m_failed{ false };
};

/// Why a product cannot be removed right now, regardless of the window: a
/// running tool owns its row until it finishes, a live preview until it ends.
inline QString busyReason(const AnalysisProduct &p)
{
    if (p.status == QStringLiteral("running"))
        return QStringLiteral("it is still running");
    // A tool that registers its row when it starts says so in its parameters
    // and only sets the status when it is done (the baseline).
    if (p.params.value(QStringLiteral("Status")).toString().startsWith(QStringLiteral("running")))
        return QStringLiteral("it is still running");
    if (p.status == QStringLiteral("live"))
        return QStringLiteral("it is a live preview; end the tool that shows it");
    return {};
}

/// The products to remove for @p requested, from the registry's @p all.
/// Ids that are not there, and repeats, are dropped. @p windowRefusal is the
/// window's own refusal (Handler::refuse). Products made from the ones asked
/// for, directly or through others, are listed as dependants unless they
/// cannot be removed either.
inline Plan planRemoval(const QList<AnalysisProduct> &all, const QStringList &requested,
                        const std::function<QString(const AnalysisProduct &)> &windowRefusal = {})
{
    Plan plan;
    QHash<QString, const AnalysisProduct *> byId;
    for (const AnalysisProduct &p : all)
        byId.insert(p.productId, &p);

    const auto refusal = [&](const AnalysisProduct &p) {
        QString why = busyReason(p);
        if (why.isEmpty() && windowRefusal)
            why = windowRefusal(p);
        return why;
    };

    QSet<QString> asked;
    for (const QString &id : requested) {
        const auto it = byId.constFind(id);
        if (it == byId.constEnd() || asked.contains(id))
            continue;
        asked.insert(id);
        const QString why = refusal(**it);
        if (!why.isEmpty()) {
            plan.refused << QStringLiteral("%1: %2").arg(displayName(**it), why);
            continue;
        }
        plan.ids << id;
        if (!savedPermanently(**it))
            plan.unsaved << id;
    }

    // Everything made from what goes, however far down. A product asked for
    // but refused stays: what was made from it is not touched either.
    QSet<QString> going(plan.ids.begin(), plan.ids.end());
    bool grew = true;
    while (grew) {
        grew = false;
        for (const AnalysisProduct &p : all) {
            if (going.contains(p.productId) || asked.contains(p.productId))
                continue;
            for (const QString &source : p.dependsOn) {
                if (!going.contains(source))
                    continue;
                if (!refusal(p).isEmpty())
                    break;
                going.insert(p.productId);
                plan.dependants << p.productId;
                grew = true;
                break;
            }
        }
    }
    return plan;
}

/// What a product was when the user was asked about it. The question runs an
/// event loop in which job updates arrive: an entry of the same id that has
/// since been replaced (another task, another recipe, another place on disk)
/// is not what was shown, and is left alone.
struct Print
{
    QString kind, label, taskId, sessionId, sourceDatasetId, ownerId;
    QStringList dependsOn;
    QVariantMap params;
    quint64 generation{ 0 };   ///< the registry's: a re-registration or rewrite differs
    bool operator==(const Print &o) const
    {
        return generation == o.generation && kind == o.kind && label == o.label
                && taskId == o.taskId
                && sessionId == o.sessionId && sourceDatasetId == o.sourceDatasetId
                && ownerId == o.ownerId && dependsOn == o.dependsOn && params == o.params;
    }
};
using Prints = QHash<QString, Print>;

inline Print printOf(const AnalysisProduct &p)
{
    return { p.kind, p.label, p.taskId, p.sessionId, p.sourceDatasetId, p.ownerId, p.dependsOn,
             p.params, p.generation };
}

/// The prints of the products @p ids among @p all, taken just before the question.
inline Prints printsOf(const QList<AnalysisProduct> &all, const QStringList &ids)
{
    Prints out;
    for (const AnalysisProduct &p : all)
        if (ids.contains(p.productId))
            out.insert(p.productId, printOf(p));
    return out;
}

/// What the user's answer comes to once the question is closed.
struct Settled
{
    QStringList ids;         ///< to remove now: only what the user was shown and still is so
    bool askAgain = false;   ///< a new dependant appeared under "with what was made from them"
};

/// The removal that matches what was shown, from the registry as it is NOW.
/// @p shown is the plan the question described, @p prints the products in it
/// as they were, @p withDependants the answer. A product that has since become
/// running, was replaced or is gone stays; one that was not in the question
/// (a refused one that finished meanwhile) stays too. A dependant that was not
/// listed cannot be removed unseen: with "with what was made from them" the
/// question is asked again, and with "only these" it is left alone, as it
/// always was.
inline Settled settleAfterQuestion(const QList<AnalysisProduct> &now, const QStringList &requested,
                                   const Plan &shown, const Prints &prints, bool withDependants,
                                   const std::function<QString(const AnalysisProduct &)> &windowRefusal = {})
{
    const Plan fresh = planRemoval(now, requested, windowRefusal);
    QHash<QString, const AnalysisProduct *> byId;
    for (const AnalysisProduct &p : now)
        byId.insert(p.productId, &p);
    const auto unchanged = [&](const QString &id) {
        const auto it = byId.constFind(id);
        return it != byId.constEnd() && prints.contains(id) && prints.value(id) == printOf(**it);
    };

    Settled out;
    for (const QString &id : shown.ids)
        if (fresh.ids.contains(id) && unchanged(id))
            out.ids << id;
    if (!withDependants)
        return out;

    // A dependant goes with its source, so it needs one that is going.
    QSet<QString> going(out.ids.begin(), out.ids.end());
    bool grew = true;
    while (grew) {
        grew = false;
        for (const QString &id : shown.dependants) {
            if (going.contains(id) || !fresh.dependants.contains(id) || !unchanged(id))
                continue;
            for (const QString &source : (*byId.constFind(id))->dependsOn)
                if (going.contains(source)) {
                    going.insert(id);
                    out.ids << id;
                    grew = true;
                    break;
                }
        }
    }
    for (const QString &id : fresh.dependants) {
        if (shown.dependants.contains(id))
            continue;
        for (const QString &source : (*byId.constFind(id))->dependsOn)
            if (going.contains(source)) {
                out.askAgain = true;
                break;
            }
    }
    return out;
}

/// The question for the user, or empty when the plan needs none.
inline QString confirmationText(const QList<AnalysisProduct> &all, const Plan &plan)
{
    if (!plan.needsConfirmation())
        return {};
    QHash<QString, QString> names;
    for (const AnalysisProduct &p : all)
        names.insert(p.productId, displayName(p));
    const auto list = [&names](const QStringList &ids) {
        QStringList out;
        for (const QString &id : ids)
            out << QStringLiteral("“%1”").arg(names.value(id, id));
        return out.join(QStringLiteral(", "));
    };

    QStringList lines;
    if (!plan.unsaved.isEmpty()) {
        lines << (plan.ids.size() == 1
                          ? QStringLiteral("Remove %1 from this session?").arg(list(plan.ids))
                          : QStringLiteral("Remove %1 items from this session?")
                                    .arg(QString::number(plan.ids.size())));
        lines << QStringLiteral("%1 not saved permanently, so it cannot be brought back. "
                                "A permanent copy saved on disk is never touched.")
                         .arg(plan.unsaved.size() == 1 ? QStringLiteral("It is")
                                                       : QStringLiteral("%1 of them are")
                                                                 .arg(QString::number(
                                                                         plan.unsaved.size())));
    } else {
        lines << QStringLiteral("Remove %1 from this session?").arg(list(plan.ids));
    }
    if (!plan.dependants.isEmpty())
        lines << QStringLiteral("Made from %1: %2.")
                         .arg(plan.ids.size() == 1 ? QStringLiteral("it")
                                                   : QStringLiteral("these"),
                              list(plan.dependants));
    return lines.join(QStringLiteral("\n\n"));
}

/// The temporary file behind @p p that removing it deletes, or empty. Only a
/// file the product itself calls temporary, that exists, and that lies under
/// @p tempRoot (the system's temporary directory): never a file the user saved
/// or opened, whatever the product's parameters say.
inline QString temporaryFileToDelete(const AnalysisProduct &p, const QString &tempRoot)
{
    const QString storage = p.params.value(QStringLiteral("Storage")).toString();
    if (!storage.contains(QStringLiteral("temporary"), Qt::CaseInsensitive))
        return {};
    const QString path = p.params.value(QStringLiteral("Output path")).toString();
    if (path.isEmpty() || tempRoot.isEmpty())
        return {};
    const QString real = QFileInfo(path).canonicalFilePath();   // empty when it is gone
    const QString root = QDir(tempRoot).canonicalPath();
    if (real.isEmpty() || root.isEmpty())
        return {};
    return real.startsWith(root + QLatin1Char('/')) ? real : QString();
}

} // namespace visivo::removal

#endif // SESSIONREMOVAL_H
