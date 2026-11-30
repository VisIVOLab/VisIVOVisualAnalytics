#ifndef SnapshotCrop_h
#define SnapshotCrop_h

// SnapshotCrop.h
// Copying the particles of a region, or of a SubFind object, out of a Gadget
// snapshot on the backend and bringing them to this computer (issue #601), as
// POST /v1/tasks/snapshot_crop takes and answers it: the request fields, the
// plan and the result parsed, whether a window offers the copy at all, and the
// words the dialog shows. The selection is the backend's (app/snapshot_crop.py,
// the same box and sphere matcher as the diagnostics); the file it writes is a
// Gadget HDF5 snapshot with the units of the original. Header-only and free of
// widgets so the unit tests reach it.

#include "ByteSize.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <functional>
#include <optional>

namespace visivo::crop {

/// The largest copy a laptop is asked to take by default: the backend's own
/// ceiling (8 GiB) is for the machine next to the run, and the file is read
/// into memory on its way here.
inline constexpr double kDefaultLimitGiB = 2.0;
inline constexpr double kMaxLimitGiB = 64.0;

inline qint64 limitBytes(double gib)
{
    return static_cast<qint64>(std::clamp(gib, 0.0, kMaxLimitGiB) * 1024.0 * 1024.0 * 1024.0);
}

/// A SubFind group or subhalo, by its row in the group catalogue.
struct Object
{
    QString kind{ QStringLiteral("subhalo") };   ///< "group" or "subhalo"
    int index{ 0 };
    /// The catalogue's file on the backend; empty: the one of the same output
    /// beside the snapshot.
    QString catalogue;
    /// How the dialog names it ("subhalo 12 of fof_subhalo_tab_099"), never sent.
    QString label;
};

struct Request
{
    QString datasetId;
    /// With the filters (the box and sphere regions of the window): the
    /// particles inside the object only; both must hold.
    std::optional<Object> object;
    /// Particle types to keep (0..5); empty: every type that holds particles.
    QVector<int> types;
    /// Blocks to keep; empty: all. POS and ID (and MASS where the mass table
    /// gives a type none) are always kept by the backend.
    QStringList blocks;
    QString outputBasename;
    /// Bytes; 0: the backend's own ceiling.
    qint64 maxBytes{ 0 };
    bool planOnly{ false };
};

/// The body of the request, @p filters being the window's regions as the
/// tabular query sends them.
inline QJsonObject cropBody(const Request &req, const QJsonArray &filters)
{
    QJsonObject body{ { QStringLiteral("dataset_id"), req.datasetId },
                      { QStringLiteral("filters"), filters },
                      { QStringLiteral("max_bytes"), static_cast<double>(req.maxBytes) },
                      { QStringLiteral("plan_only"), req.planOnly } };
    if (req.object) {
        body.insert(QStringLiteral("object"),
                    QJsonObject{ { QStringLiteral("kind"), req.object->kind },
                                 { QStringLiteral("index"), req.object->index },
                                 { QStringLiteral("catalogue"), req.object->catalogue } });
    }
    // null (every type, every block) is what the backend takes for "all".
    if (!req.types.isEmpty()) {
        QJsonArray types;
        for (int t : req.types)
            types.append(t);
        body.insert(QStringLiteral("types"), types);
    }
    if (!req.blocks.isEmpty())
        body.insert(QStringLiteral("blocks"), QJsonArray::fromStringList(req.blocks));
    if (!req.outputBasename.trimmed().isEmpty())
        body.insert(QStringLiteral("output_basename"), req.outputBasename.trimmed());
    return body;
}

// ── The plan and the result ──────────────────────────────────────────────────

struct TypePlan
{
    int type{ -1 };
    QString name;
    qint64 sourceRows{ 0 };   ///< particles of this type in the snapshot
    qint64 rows{ 0 };         ///< kept
    qint64 bytes{ 0 };
    QStringList blocks;       ///< the blocks written for it
};

struct Plan
{
    QVector<TypePlan> types;   ///< only the types that hold rows
    qint64 rows{ 0 };
    qint64 bytes{ 0 };
    qint64 maxBytes{ 0 };
    bool exceedsLimit{ false };
};

inline Plan parsePlan(const QJsonObject &plan)
{
    Plan out;
    const QJsonObject types = plan.value(QStringLiteral("types")).toObject();
    for (auto it = types.constBegin(); it != types.constEnd(); ++it) {
        bool ok = false;
        const int type = it.key().toInt(&ok);
        if (!ok)
            continue;
        const QJsonObject t = it.value().toObject();
        TypePlan entry;
        entry.type = type;
        entry.name = t.value(QStringLiteral("name")).toString();
        entry.sourceRows = static_cast<qint64>(t.value(QStringLiteral("source_rows")).toDouble());
        entry.rows = static_cast<qint64>(t.value(QStringLiteral("rows")).toDouble());
        entry.bytes = static_cast<qint64>(t.value(QStringLiteral("bytes")).toDouble());
        for (const QJsonValue &block : t.value(QStringLiteral("blocks")).toArray())
            entry.blocks << block.toString();
        out.types.append(entry);
    }
    // The object's keys are in no stated order.
    std::sort(out.types.begin(), out.types.end(),
              [](const TypePlan &a, const TypePlan &b) { return a.type < b.type; });
    out.rows = static_cast<qint64>(plan.value(QStringLiteral("rows")).toDouble());
    out.bytes = static_cast<qint64>(plan.value(QStringLiteral("bytes")).toDouble());
    out.maxBytes = static_cast<qint64>(plan.value(QStringLiteral("max_bytes")).toDouble());
    out.exceedsLimit = plan.value(QStringLiteral("exceeds_limit")).toBool(false);
    return out;
}

/// The blocks of every type of @p plan, once each, in the order first met.
inline QStringList planBlocks(const Plan &plan)
{
    QStringList blocks;
    for (const TypePlan &t : plan.types)
        for (const QString &block : t.blocks)
            if (!blocks.contains(block))
                blocks << block;
    return blocks;
}

struct Result
{
    bool valid{ false };
    bool cancelled{ false };
    QString error;
    /// "too_large" (the plan is attached, nothing was written),
    /// "snapshot_being_written", or empty.
    QString errorCode;
    Plan plan;
    /// The file's name in the backend's Workspace Exports (what the download takes).
    QString workspaceFilename;
    qint64 bytesWritten{ 0 };
    QJsonObject provenance;

    bool tooLarge() const { return errorCode == QStringLiteral("too_large"); }
    bool beingWritten() const { return errorCode == QStringLiteral("snapshot_being_written"); }
    /// A plan only (plan_only, or a refusal that carries one), nothing written.
    bool written() const { return valid && !workspaceFilename.isEmpty(); }
};

inline Result parseResult(const QJsonObject &object)
{
    Result result;
    result.valid = object.value(QStringLiteral("valid")).toBool(false);
    result.error = object.value(QStringLiteral("error")).toString();
    result.errorCode = object.value(QStringLiteral("error_code")).toString();
    result.plan = parsePlan(object.value(QStringLiteral("plan")).toObject());
    result.workspaceFilename = object.value(QStringLiteral("workspace_filename")).toString();
    result.bytesWritten = static_cast<qint64>(object.value(QStringLiteral("bytes_written")).toDouble());
    result.provenance = object.value(QStringLiteral("provenance")).toObject();
    return result;
}

// ── Words ────────────────────────────────────────────────────────────────────

inline QString rowsText(qint64 rows)
{
    // Thousands apart, in a locale-free way: the dialog is in English.
    QString digits = QString::number(rows);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3)
        digits.insert(i, QLatin1Char(','));
    return digits;
}

/// What the copy would hold: the particles and the size, then each type.
inline QString planSummary(const Plan &plan)
{
    if (plan.rows <= 0)
        return QStringLiteral("The selection holds no particle.");
    QString text = QStringLiteral("%1 particles, %2").arg(rowsText(plan.rows), formatBytes(plan.bytes));
    if (plan.maxBytes > 0)
        text += QStringLiteral(" (limit %1)").arg(formatBytes(plan.maxBytes));
    QStringList parts;
    for (const TypePlan &t : plan.types)
        parts << QStringLiteral("%1: %2 of %3")
                         .arg(t.name.isEmpty() ? QStringLiteral("type %1").arg(t.type) : t.name,
                              rowsText(t.rows), rowsText(t.sourceRows));
    if (!parts.isEmpty())
        text += QStringLiteral("\n") + parts.join(QStringLiteral("; "));
    return text;
}

/// Why a run did not give a file, in the words the dialog shows: the size
/// against the limit for a copy that is too large (what to do about it), the
/// run's advice for a snapshot still being written, the backend's text else.
inline QString refusalText(const Result &result)
{
    if (result.cancelled)
        return QStringLiteral("Cancelled: nothing was copied.");
    if (result.tooLarge()) {
        QString text = QStringLiteral("Too large for the limit");
        if (result.plan.bytes > 0)
            text += QStringLiteral(": %1 against %2").arg(formatBytes(result.plan.bytes),
                                                          formatBytes(result.plan.maxBytes));
        return text + QStringLiteral(". Choose a smaller region, fewer particle types or "
                                     "blocks, or raise the limit.");
    }
    if (result.beingWritten())
        return QStringLiteral("The snapshot is still being written — try again when the run "
                              "has finished writing it.");
    return result.error.isEmpty() ? QStringLiteral("The backend gave no file.") : result.error;
}

/// Whether the file a run wrote in the backend's workspace is removed now. It
/// is, once it is here (@p downloaded) and whenever the run was cancelled or
/// its window closed (@p cancelled), even when the file arrived just before:
/// nothing the user abandoned stays on the backend. A download that failed
/// without a cancel keeps it, the one place the user is told to find it.
inline bool deleteWorkspaceFile(const Result &result, bool cancelled, bool downloaded)
{
    return !result.workspaceFilename.isEmpty() && (cancelled || downloaded);
}

/// The local name for @p name in a folder where @p exists says which names are
/// taken: @p name itself, else "stem_1.ext", "stem_2.ext" ...: a copy never
/// replaces a file the user already has.
inline QString uniqueFileName(const QString &name, const std::function<bool(const QString &)> &exists)
{
    if (!exists(name))
        return name;
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    const QString stem = dot > 0 ? name.left(dot) : name;
    const QString extension = dot > 0 ? name.mid(dot) : QString();
    for (int k = 1; k < 10000; ++k) {
        const QString candidate = QStringLiteral("%1_%2%3").arg(stem).arg(k).arg(extension);
        if (!exists(candidate))
            return candidate;
    }
    return name;
}

// ── Whether it is offered, and for what ──────────────────────────────────────

/// What a particle window knows about itself.
struct Availability
{
    QString format;          ///< the format the backend read: "gadget" for a snapshot
    QJsonObject component;   ///< the backend's description of the component
    bool onBackend{ false };
};

/// Empty when the copy is offered, otherwise why not (the entry's tooltip and
/// the message a click on it gives). A Gadget snapshot's particle type on the
/// backend: the backend crops the snapshot the table belongs to.
inline QString unavailableReason(const Availability &a)
{
    if (a.format != QLatin1String("gadget"))
        return QStringLiteral("Copy Region is for the particles of a Gadget snapshot.");
    if (!a.onBackend)
        return QStringLiteral("The particles are not held by the backend: open the snapshot "
                              "again to copy a region of it.");
    if (a.component.value(QStringLiteral("catalogue_kind")).toString()
        == QLatin1String("subfind"))
        return QStringLiteral("A SubFind catalogue lists objects, not particles. Open a "
                              "particle type of the snapshot, with this object selected, to "
                              "copy its members.");
    return {};
}

enum class Source { Region, Object };

/// Empty when @p source can be copied, otherwise why not. The region is the
/// box and sphere predicates applied in the window (a scalar predicate is
/// not carried over: it would have to exist for every particle type).
inline QString sourceReason(Source source, int spatialFilters, bool objectInFocus)
{
    if (source == Source::Region && spatialFilters <= 0)
        return QStringLiteral("No box or sphere region is applied in this window.");
    if (source == Source::Object && !objectInFocus)
        return QStringLiteral("No SubFind object is selected in a window of this session.");
    return {};
}

/// The source the dialog starts on: the object in focus when there is one
/// (the more specific thing the user pointed at), else the region.
inline Source defaultSource(bool objectInFocus)
{
    return objectInFocus ? Source::Object : Source::Region;
}

}   // namespace visivo::crop

#endif
