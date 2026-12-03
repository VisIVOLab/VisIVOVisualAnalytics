#ifndef PARTICLEPANESTATE_H
#define PARTICLEPANESTATE_H

// The state of the particle window's comparison panes that does not need a widget:
// which quantity the next pane takes, and the layout / quantity-per-pane / link flags
// that a session keeps. Header-only, QtCore only, so it is unit-tested without the
// window (the pane layout rules themselves are in PaneLayoutModel.h).

#include "PaneLayoutModel.h"
#include "app/ParticleSmooth.h"
#include "SubfindTargetFraming.h"

#include <array>
#include <cmath>
#include <optional>

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>

namespace visivo::particlepanes {

/// The quantities a comparison proposes first: the three of the MVP (density,
/// temperature, entropy), then other physical scalars.
inline QStringList preferredQuantities()
{
    return { QStringLiteral("rho"),      QStringLiteral("density"),  QStringLiteral("temperature"),
             QStringLiteral("temp"),     QStringLiteral("entropy"),  QStringLiteral("k"),
             QStringLiteral("u"),        QStringLiteral("pressure"), QStringLiteral("metallicity"),
             QStringLiteral("mass"),     QStringLiteral("sfr"),      QStringLiteral("age") };
}

/// A streamed (Remote) pane that is not on screen gives its backend session back after
/// this long, so a layout change that only moves the view for a moment costs nothing.
constexpr int kPauseGraceMs = 2000;

/// Whether a streamed pane should give its session back: its view is not on screen
/// while the window that holds it is (a pane the layout hides), and it is a pane of a
/// grid at all (a window of its own that was minimised or closed keeps its stream).
constexpr bool pauseStream(bool inGrid, bool viewVisible, bool hostVisible)
{
    return inGrid && !viewVisible && hostVisible;
}

/// One colour choice of the window's "colour by" list.
struct QuantityChoice
{
    QString key;    ///< "raw:<column>" for a data column; others are built-in modes
    QString name;   ///< the column's name (raw columns only)
};

/// The item a new pane colours by: the first preferred quantity not already shown, else
/// the first other column. Positions and velocity components are not quantities to
/// compare. -1 when no column is left.
inline int nextQuantity(const QList<QuantityChoice> &choices, const QSet<QString> &usedKeys,
                        const QStringList &notQuantities,
                        const QStringList &preferred = preferredQuantities())
{
    const auto usable = [&](int i) {
        const QuantityChoice &c = choices.at(i);
        return c.key.startsWith(QStringLiteral("raw:")) && !usedKeys.contains(c.key)
                && !notQuantities.contains(c.name, Qt::CaseInsensitive);
    };
    for (const QString &wanted : preferred)
        for (int i = 0; i < choices.size(); ++i)
            if (usable(i) && choices.at(i).name.compare(wanted, Qt::CaseInsensitive) == 0)
                return i;
    for (int i = 0; i < choices.size(); ++i)
        if (usable(i))
            return i;
    return -1;
}

/// Which trio of quantities a preset opens in its three panes: the "Compare quantities" one
/// (#598), or the maps of one object (#393), the same view in projected maps of the gas's
/// surface density and its mass-weighted temperature and entropy.
enum class PresetKind { Quantities, ObjectMaps };

/// The "Compare quantities" preset (#598): density, temperature and sound speed of a gas
/// component in three panes; with PresetKind::ObjectMaps (#393), density, temperature and
/// entropy. Each quantity is found among the "colour by" choices by any of its usual names;
/// the preset is available only when all three are there.
struct ComparePreset
{
    PresetKind kind{ PresetKind::Quantities };
    /// The item of each quantity in the choices, in pane order (density, temperature,
    /// sound speed or entropy); -1 for one the table does not have.
    std::array<int, 3> items{ -1, -1, -1 };

    static QStringList quantityNames(int quantity, PresetKind kind = PresetKind::Quantities)
    {
        switch (quantity) {
        case 0:
            return { QStringLiteral("rho"), QStringLiteral("density") };
        case 1:
            return { QStringLiteral("temperature"), QStringLiteral("temp") };
        default:
            return kind == PresetKind::ObjectMaps ? QStringList{ QStringLiteral("entropy") }
                                                  : QStringList{ QStringLiteral("sound_speed") };
        }
    }
    static QString quantityLabel(int quantity, PresetKind kind = PresetKind::Quantities)
    {
        return quantity == 0 ? QStringLiteral("density")
                             : quantity == 1 ? QStringLiteral("temperature")
                                             : kind == PresetKind::ObjectMaps
                                                     ? QStringLiteral("entropy")
                                                     : QStringLiteral("sound_speed");
    }
    bool available() const { return items[0] >= 0 && items[1] >= 0 && items[2] >= 0; }
    /// The quantities the table lacks, named as the user knows them.
    QStringList missing() const
    {
        QStringList out;
        for (int i = 0; i < 3; ++i)
            if (items[i] < 0)
                out << quantityLabel(i, kind);
        return out;
    }
    /// Why the action is grey (empty when it is available).
    QString unavailableReason() const
    {
        if (available())
            return {};
        return QStringLiteral("This table has no %1 column: the preset needs density, "
                              "temperature and %2 (a Gadget gas component with its "
                              "internal energy has all three).")
                .arg(missing().join(QStringLiteral(", ")), quantityLabel(2, kind));
    }
};

/// Finds the preset's three quantities among a window's "colour by" choices.
inline ComparePreset comparePreset(const QList<QuantityChoice> &choices,
                                   PresetKind kind = PresetKind::Quantities)
{
    ComparePreset preset;
    preset.kind = kind;
    for (int q = 0; q < 3; ++q) {
        for (const QString &wanted : ComparePreset::quantityNames(q, kind)) {
            for (int i = 0; i < choices.size() && preset.items[q] < 0; ++i)
                if (choices.at(i).key.startsWith(QStringLiteral("raw:"))
                    && choices.at(i).name.compare(wanted, Qt::CaseInsensitive) == 0)
                    preset.items[q] = i;
            if (preset.items[q] >= 0)
                break;
        }
    }
    return preset;
}

// -- The maps of one object (#393) ---------------------------------------------------------

/// What a map shows of its quantity: a density is a surface density, the mass per area; any
/// other quantity is the mean along each line of sight weighted by the particles' mass (the
/// mass-weighted temperature or entropy). Summing a temperature would mean nothing.
enum class MapKind { SurfaceDensity, WeightedMean };

inline MapKind mapKindFor(const QString &column)
{
    for (const QString &name : ComparePreset::quantityNames(0))
        if (column.compare(name, Qt::CaseInsensitive) == 0)
            return MapKind::SurfaceDensity;
    return MapKind::WeightedMean;
}

/// The maps of @p columns in the backend's terms (routers/particle_maps.py, ParticleMapSpec).
inline QJsonArray mapSpecs(const QStringList &columns)
{
    QJsonArray out;
    for (const QString &column : columns) {
        if (mapKindFor(column) == MapKind::SurfaceDensity)
            out.append(QJsonObject{ { QStringLiteral("kind"), QStringLiteral("surface_density") } });
        else
            out.append(QJsonObject{ { QStringLiteral("kind"), QStringLiteral("weighted_mean") },
                                    { QStringLiteral("field"), column } });
    }
    return out;
}

/// The depth a map integrates along the line of sight, centred on the focal plane: a cube
/// about the object, as deep as the map is wide. 0 (everything) for a view with no size.
inline double defaultMapDepth(double parallelScale)
{
    return parallelScale > 0.0 && std::isfinite(parallelScale) ? 2.0 * parallelScale : 0.0;
}

/// The physical box the maps of an object cover when its catalogue states no radius (a legacy
/// FoF group lists only a centre of mass): a cube of this side in physical kpc, editable.
inline constexpr double kDefaultObjectBoxKpc = 1000.0;
/// How far from a catalogue's centre of mass the deepest potential is looked for, physical kpc:
/// a lopsided or merging cluster has its core further than the box.
inline constexpr double kObjectCentreSearchKpc = 2000.0;

/// Physical kpc per unit of the table's positions, from a component's metadata ("physical" of
/// "x": a Gadget snapshot states it, comoving and h removed); 0 when the table does not say,
/// and then no length can be given in kpc.
inline double kpcPerUnit(const QJsonObject &component)
{
    const QJsonObject x = component.value(QStringLiteral("physical")).toObject()
                                  .value(QStringLiteral("x")).toObject();
    const double factor = x.value(QStringLiteral("factor")).toDouble(0.0);
    return x.value(QStringLiteral("unit")).toString() == QLatin1String("kpc") && factor > 0.0
                    && std::isfinite(factor)
            ? factor
            : 0.0;
}

/// How the object is framed: the half-height of the picture in the table's units (0: what the
/// view showed), and a sentence that says it for the figure and the FITS headers.
struct ObjectFrame
{
    double halfHeight{ 0.0 };
    double boxKpc{ 0.0 };   ///< the side in physical kpc; 0 when the table states no lengths
    QString text;           ///< how the size was chosen, without the number
};

/// The frame of an object: its catalogue @p radius (R_200, R_500, the half-mass radius...) with
/// the margin a double-click frames it with when the catalogue has one; otherwise a box of
/// @p boxKpc physical kpc across (the legacy FoF group has no radius, and the whole group is
/// tens of Mpc across); else, for a table that states no lengths, what the view showed.
/// @p kpcPerUnit as kpcPerUnit(); @p radiusField names the radius column in the sentence.
inline ObjectFrame objectFrame(double radius, const QString &radiusField, double kpcPerUnit,
                               double boxKpc)
{
    ObjectFrame frame;
    const bool known = kpcPerUnit > 0.0 && std::isfinite(kpcPerUnit);
    if (radius > 0.0 && std::isfinite(radius)) {
        const QString field = radiusField.isEmpty() ? QStringLiteral("radius") : radiusField;
        frame.halfHeight = radius * visivo::framing::kRadiusMargin;
        frame.boxKpc = known ? 2.0 * frame.halfHeight * kpcPerUnit : 0.0;
        frame.text = QStringLiteral("the object's %1 with a margin").arg(field);
    } else if (known && boxKpc > 0.0 && std::isfinite(boxKpc)) {
        frame.halfHeight = 0.5 * boxKpc / kpcPerUnit;
        frame.boxKpc = boxKpc;
        frame.text = QStringLiteral("a physical box, the catalogue has no radius for this object");
    } else {
        frame.text = QStringLiteral("the size the view had, the table states no physical lengths");
    }
    return frame;
}

/// The question to the backend: where is the deepest potential within the search radius of the
/// catalogue's centre of mass @p around (a dataset's table, the same units as the positions).
/// Empty when the table gives no length in kpc to search by.
inline QJsonObject objectCentreRequest(const QString &datasetId,
                                       const std::array<double, 3> &around, double kpcPerUnit)
{
    if (datasetId.isEmpty() || !(kpcPerUnit > 0.0) || !std::isfinite(kpcPerUnit))
        return {};
    return { { QStringLiteral("dataset_id"), datasetId },
             { QStringLiteral("around"), QJsonArray{ around[0], around[1], around[2] } },
             { QStringLiteral("radius"), kObjectCentreSearchKpc / kpcPerUnit } };
}

/// The centre the backend found, or nothing when it found none (no potential column, no
/// particle there) or the answer is not three finite numbers.
inline std::optional<std::array<double, 3>> objectCentreFrom(const QJsonObject &reply)
{
    const QJsonArray centre = reply.value(QStringLiteral("centre")).toArray();
    if (centre.size() != 3)
        return std::nullopt;
    std::array<double, 3> out{};
    for (int i = 0; i < 3; ++i) {
        if (!centre.at(i).isDouble() || !std::isfinite(centre.at(i).toDouble()))
            return std::nullopt;
        out[static_cast<std::size_t>(i)] = centre.at(i).toDouble();
    }
    return out;
}

/// The camera the object's maps share: @p view looking at @p target (or at what it already
/// looks at) along the direction it looks from, without perspective, the half-height of the
/// picture @p halfHeight (see objectFrame), or, with none, what the view showed at its focal
/// plane. A projected map is drawn that way whatever the view's projection.
inline visivo::framing::Camera objectMapCamera(visivo::framing::Camera view,
                                               const std::optional<std::array<double, 3>> &target,
                                               double halfHeight)
{
    std::array<double, 3> back{ view.position[0] - view.focal[0], view.position[1] - view.focal[1],
                                view.position[2] - view.focal[2] };
    double distance = std::sqrt(back[0] * back[0] + back[1] * back[1] + back[2] * back[2]);
    if (!(distance > 0.0) || !std::isfinite(distance)) {
        back = { 0.0, 0.0, 1.0 };   // no direction to keep: from the front
        distance = 1.0;
    }
    for (double &c : back)
        c /= distance;
    const double shown = view.parallel
            ? view.parallelScale
            : distance * std::tan(view.viewAngle * 0.5 * 3.14159265358979323846 / 180.0);
    const bool framed = halfHeight > 0.0 && std::isfinite(halfHeight);
    const std::array<double, 3> focal = target ? *target : view.focal;
    visivo::framing::Camera out = view;
    out.focal = focal;
    for (std::size_t i = 0; i < 3; ++i)
        out.position[i] = focal[i] + back[i] * distance;
    out.parallel = true;
    out.parallelScale = framed ? halfHeight : shown;
    return out;
}

/// The index, among @p columns, of the column a ray-traced view starts sized by: the one the
/// backend declares as the component's smoothing lengths (@p declared, the component's
/// ``smoothing_column``: a Gadget gas's HSML), -1 (the neighbours) when it declares none, as for
/// a catalogue, a VBT or another format's column that merely has such a name (#728). The same
/// rule as the backend's, which sizes a request that names no size by that column. The
/// neighbour search over the whole table is what makes a first frame take minutes.
inline int defaultSizeColumn(const QStringList &columns, const QString &declared)
{
    if (declared.isEmpty())
        return -1;
    for (int i = 0; i < columns.size(); ++i)
        if (columns.at(i) == declared)
            return i;
    return -1;
}

/// The size of a request: the @p column (a smoothing length, any other), or, with none, the
/// neighbours asked for by name, as the backend would otherwise size a snapshot's particles by
/// their own smoothing lengths (``size_from``, #728).
inline QJsonObject sizeFields(const QString &column)
{
    if (column.isEmpty())
        return { { QStringLiteral("size_from"), QStringLiteral("neighbours") } };
    return { { QStringLiteral("radius_field"), column } };
}

/// The kernel of a request sized by smoothing lengths (#709, #728): the SPH kernel chosen in
/// the panel, which a projected map integrates and a 3-D render's Gaussian has the projected
/// width of, or ``auto`` (the kernel the run states, else the cubic spline assumed); nothing
/// otherwise, so a table the backend draws with the Gaussian keeps doing so. Merged into the
/// request by the panel's fields(), which every render, map, movie and Object-maps request is
/// built from.
inline QJsonObject kernelFields(bool sphMap, const QString &kernel)
{
    if (!sphMap)
        return {};
    return { { QStringLiteral("kernel"), visivo::smooth::sphKernelOrAuto(kernel) } };
}

/// The kernel a panel's saved settings (RaytraceSettingsPanel::settings()) hold: one of
/// kSphKernels, or ``auto`` (also for settings saved before the choice existed).
inline QString kernelOfSettings(const QJsonObject &settings)
{
    return visivo::smooth::sphKernelOrAuto(settings.value(QStringLiteral("kernel")).toString());
}

/// The request of the object's maps: a pane's render request @p base (the rows, filters,
/// sizes and weights the pane shows, its slab as the depth; @p depth fills it when the pane
/// has none), the @p columns of the group's panes as maps, the shared @p camera and the size
/// of every map. @p label names the object and snapshot, @p framing how it was framed, for the
/// figure and the FITS headers. The dataset stays the pane's (@p base): the whole component
/// the backend reads from its files, never the rows a window holds.
inline QJsonObject objectMapsRequest(QJsonObject base, const QStringList &columns,
                                     const QJsonObject &camera, const QString &label,
                                     double depth, const QSize &size,
                                     const QString &framing = QString())
{
    // The backend sets each map's mode and colouring itself, and the maps use every row.
    for (const char *key : { "mode", "colour_by", "tone", "cameras", "colour_values", "local_frame",
                             "max_particles" })
        base.remove(QLatin1String(key));
    if (!base.contains(QStringLiteral("slab")) && depth > 0.0)
        base.insert(QStringLiteral("slab"), depth);
    // The weight of every map is the particles' mass as it is: a log or a power chosen for
    // the 3-D light would make a "mass-weighted" mean weighted by something else.
    base.insert(QStringLiteral("intensity_log10"), false);
    base.insert(QStringLiteral("intensity_power"), 1.0);
    base.insert(QStringLiteral("maps"), mapSpecs(columns));
    base.insert(QStringLiteral("label"), label);
    base.insert(QStringLiteral("framing"), framing);
    base.insert(QStringLiteral("cameras"), QJsonArray{ camera });
    base.insert(QStringLiteral("width"), size.width());
    base.insert(QStringLiteral("height"), size.height());
    return base;
}

/// Where the maps are saved, without a suffix: the figure's path as the dialog returned it with
/// any ".png" taken off (a dialog that adds the suffix to a name that already has it returns
/// "object_maps.png.png"); each map's FITS follows it: <base>_map_1_<quantity>.fits.
inline QString mapsFileBase(const QString &path)
{
    const QFileInfo info(path);
    QString name = info.completeBaseName();
    while (name.endsWith(QLatin1String(".png"), Qt::CaseInsensitive))
        name.chop(4);
    if (name.isEmpty())
        name = QStringLiteral("object_maps");
    return info.absoluteDir().filePath(name);
}

/// Whether a grid in layout @p count with the @p taken slots has room for @p wanted more
/// panes, growing as a new pane does (1 -> 2 -> 4). Checked before the preset changes
/// anything, so a full grid leaves the comparison as it was.
inline bool canAddPanes(int count, bool stacked, std::array<bool, visivo::panes::kSlots> taken,
                        int wanted)
{
    for (int i = 0; i < wanted; ++i) {
        int grown = count;
        const int slot = visivo::panes::slotForNewPane(count, stacked, taken, &grown);
        if (slot < 0)
            return false;
        taken[slot] = true;
        count = grown;
    }
    return true;
}

/// What a pane's filter answer needs to know about another pane of the grid.
struct PaneFilterLink
{
    bool present{ false };     ///< the slot holds a pane
    bool linked{ false };      ///< its camera, selection and filters follow the group
    bool sameTable{ false };   ///< it looks at the same backend dataset
};

/// The slots that take the rows a filter answered in @p source: the other linked panes of
/// the same table, whichever pane the filter was edited in. An unlinked source keeps its
/// filters to itself, and an unlinked pane keeps its own.
inline QList<int> filterTargets(int source, const std::array<PaneFilterLink, visivo::panes::kSlots> &panes)
{
    QList<int> out;
    if (source < 0 || source >= visivo::panes::kSlots || !panes[source].present
        || !panes[source].linked)
        return out;
    for (int i = 0; i < visivo::panes::kSlots; ++i)
        if (i != source && panes[i].present && panes[i].linked && panes[i].sameTable)
            out << i;
    return out;
}

/// What a session keeps of the panes: the layout, each pane's quantity (by column name,
/// which outlives the column order) and slot, whether it is linked to the group, and which
/// pane was active. Camera and filters are the group's, so they are not stored per pane.
struct PaneSession
{
    struct Pane
    {
        QString quantity;       ///< the column's name; empty: the pane's own default
        bool linked{ true };
        int slot{ -1 };         ///< the grid slot it sat in; -1: not kept (an older session)
    };
    int count{ 1 };
    int active{ 0 };            ///< the active pane's place in @ref panes (its slot is its own)
    bool stacked{ false };      ///< two panes were one above the other, not side by side
    QList<Pane> panes;          ///< the host's pane first, then the others in slot order

    bool operator==(const PaneSession &o) const
    {
        if (count != o.count || active != o.active || stacked != o.stacked
            || panes.size() != o.panes.size())
            return false;
        for (int i = 0; i < panes.size(); ++i)
            if (panes[i].quantity != o.panes[i].quantity || panes[i].linked != o.panes[i].linked
                || panes[i].slot != o.panes[i].slot)
                return false;
        return true;
    }
};

/// One slot of the grid as a session sees it.
struct PaneSlotState
{
    bool present{ false };
    QString quantity;
    bool linked{ true };
};

/// The session of a grid: the HOST's pane first (a session is restored from the host's
/// window, whichever slot it sat in), then the others in slot order. @p activeSlot is a slot;
/// the session names it by its place in that order. Every pane keeps its slot, and the
/// layout whether two panes were @p stacked, so a restore puts each one back where it sat.
inline PaneSession makeSession(int count, int activeSlot, int hostSlot,
                               const std::array<PaneSlotState, visivo::panes::kSlots> &cells,
                               bool stacked = false)
{
    PaneSession s;
    s.count = visivo::panes::normalisedCount(count);
    s.stacked = s.count == 2 && stacked;
    const auto add = [&](int slot) {
        if (slot == activeSlot)
            s.active = s.panes.size();
        s.panes.append({ cells[slot].quantity, cells[slot].linked, slot });
    };
    if (hostSlot >= 0 && hostSlot < visivo::panes::kSlots && cells[hostSlot].present)
        add(hostSlot);
    for (int i = 0; i < visivo::panes::kSlots; ++i)
        if (cells[i].present && i != hostSlot)
            add(i);
    return s;
}

inline QJsonObject toJson(const PaneSession &s)
{
    QJsonArray panes;
    for (const PaneSession::Pane &p : s.panes)
        panes.append(QJsonObject{ { QStringLiteral("quantity"), p.quantity },
                                  { QStringLiteral("linked"), p.linked },
                                  { QStringLiteral("slot"), p.slot } });
    return { { QStringLiteral("version"), 1 },
             { QStringLiteral("count"), s.count },
             { QStringLiteral("active"), s.active },
             { QStringLiteral("stacked"), s.stacked },
             { QStringLiteral("panes"), panes } };
}

/// Tolerant: a malformed or foreign object reads as one pane with no quantity.
inline PaneSession fromJson(const QJsonObject &o)
{
    PaneSession s;
    const QJsonArray panes = o.value(QStringLiteral("panes")).toArray();
    for (const QJsonValue &v : panes) {
        if (s.panes.size() >= visivo::panes::kSlots)
            break;
        const QJsonObject p = v.toObject();
        // A session of an earlier build has no slots: they read as not kept.
        const int slot = p.value(QStringLiteral("slot")).toInt(-1);
        s.panes.append({ p.value(QStringLiteral("quantity")).toString(),
                         p.value(QStringLiteral("linked")).toBool(true),
                         slot >= 0 && slot < visivo::panes::kSlots ? slot : -1 });
    }
    s.stacked = o.value(QStringLiteral("stacked")).toBool(false);
    // The layout is 1, 2 or 4 and may show fewer panes than were kept: the others stay in
    // hidden slots, as they were (the list is capped at the slots above).
    s.count = visivo::panes::normalisedCount(o.value(QStringLiteral("count")).toInt(1));
    s.active = qBound(0, o.value(QStringLiteral("active")).toInt(0), qMax(0, s.panes.size() - 1));
    s.stacked = s.stacked && s.count == 2;
    return s;
}

/// The slot each of the first @p made panes of @p s goes back to, in session order, for a
/// grid that is @p stackedNow when it is restored. Empty when the session does not say (no
/// slots, a slot twice): the panes then stay in the order they were made. A two-pane
/// layout saved in the other orientation swaps the slots 1 and 2, which turns the pair
/// {0, 2} into {0, 1} and the other way round, the hidden ones with them.
inline QList<int> restoredSlots(const PaneSession &s, int made, bool stackedNow)
{
    QList<int> out;
    QSet<int> seen;
    if (made < 1 || made > s.panes.size())
        return out;
    const bool swap = s.count == 2 && s.stacked != stackedNow;
    for (int i = 0; i < made; ++i) {
        int slot = s.panes[i].slot;
        if (slot < 0 || slot >= visivo::panes::kSlots || seen.contains(slot))
            return {};
        seen.insert(slot);
        if (swap && (slot == 1 || slot == 2))
            slot = 3 - slot;
        out << slot;
    }
    return out;
}

} // namespace visivo::particlepanes

#endif // PARTICLEPANESTATE_H
