#ifndef PARTICLEPANESTATE_H
#define PARTICLEPANESTATE_H

// The state of the particle window's comparison panes that does not need a widget:
// which quantity the next pane takes, and the layout / quantity-per-pane / link flags
// that a session keeps. Header-only, QtCore only, so it is unit-tested without the
// window (the pane layout rules themselves are in PaneLayoutModel.h).

#include "PaneLayoutModel.h"

#include <array>

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QSet>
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

/// The "Compare quantities" preset (#598): density, temperature and sound speed of a gas
/// component in three panes. Each quantity is found among the "colour by" choices by any of
/// its usual names; the preset is available only when all three are there.
struct ComparePreset
{
    /// The item of each quantity in the choices, in pane order (density, temperature,
    /// sound speed); -1 for one the table does not have.
    std::array<int, 3> items{ -1, -1, -1 };

    static QStringList quantityNames(int quantity)
    {
        switch (quantity) {
        case 0:
            return { QStringLiteral("rho"), QStringLiteral("density") };
        case 1:
            return { QStringLiteral("temperature"), QStringLiteral("temp") };
        default:
            return { QStringLiteral("sound_speed") };
        }
    }
    static QString quantityLabel(int quantity)
    {
        return quantity == 0 ? QStringLiteral("density")
                             : quantity == 1 ? QStringLiteral("temperature")
                                             : QStringLiteral("sound_speed");
    }
    bool available() const { return items[0] >= 0 && items[1] >= 0 && items[2] >= 0; }
    /// The quantities the table lacks, named as the user knows them.
    QStringList missing() const
    {
        QStringList out;
        for (int i = 0; i < 3; ++i)
            if (items[i] < 0)
                out << quantityLabel(i);
        return out;
    }
    /// Why the action is grey (empty when it is available).
    QString unavailableReason() const
    {
        if (available())
            return {};
        return QStringLiteral("This table has no %1 column: the preset needs density, "
                              "temperature and sound_speed (a Gadget gas component with its "
                              "internal energy has all three).")
                .arg(missing().join(QStringLiteral(", ")));
    }
};

/// Finds the preset's three quantities among a window's "colour by" choices.
inline ComparePreset comparePreset(const QList<QuantityChoice> &choices)
{
    ComparePreset preset;
    for (int q = 0; q < 3; ++q) {
        for (const QString &wanted : ComparePreset::quantityNames(q)) {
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
