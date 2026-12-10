#ifndef PANEVARIABLES_H
#define PANEVARIABLES_H

// PaneVariables.h
// The variables of a gridded simulation output (PLUTO, AMR uniform cubes, RAMSES, VTK and
// HDF5 grids, yt) as choices of the panes of ONE cube window (#798), as pure logic.
//
// The window lists the output's variables (the sibling-field list the backend reports for
// every gridded format) in Session Data and in the title dropdown of each pane, beside the
// views. A pane that shows a variable shows the plane the window's slice is on, so the
// camera, the slice position and the time step are shared by construction. A variable is
// read when a pane first shows it and let go when no pane shows it any more; the rules for
// that, the look each variable keeps, and the layout tokens that restore which variable a
// pane showed are here, so they are unit-tested (tests/test_pane_variables.cpp). The window's
// side is vtkWindowCube_PaneVariables.cpp.
//
// Header-only, QtCore only. The slot numbering is PaneLayoutModel.h's.

#include "PaneLayoutModel.h"

#include <QHash>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

#include <array>
#include <optional>

namespace visivo::panevars {

using Siblings = QList<QPair<QString, QString>>;   ///< (name, reference), as /v1/datasets/open lists them
using SlotNames = std::array<QString, visivo::panes::kSlots>;   ///< a variable's name per slot, empty: none

/// The variables a pane can be given besides the window's own field (which is the
/// 3-D view and the 2-D slice): every sibling of the run, in the run's order. Empty
/// when the run has only the one field, so a plain cube offers none.
inline Siblings choices(const Siblings &siblings, const QString &ownPath)
{
    Siblings out;
    if (siblings.size() < 2)
        return out;
    for (const auto &s : siblings)
        if (s.second != ownPath)
            out.append(s);
    return out;
}

/// The variables the panes show now, each once, in slot order. A variable counts only while its
/// pane is in the layout (a 4 -> 1 switch hides three panes and what they show is not shown).
/// A pane popped out into its own window is still a pane of the layout: it counts.
inline QStringList shown(const SlotNames &variables, const std::array<bool, visivo::panes::kSlots> &visible)
{
    QStringList out;
    for (int i = 0; i < visivo::panes::kSlots; ++i)
        if (visible[i] && !variables[i].isEmpty() && !out.contains(variables[i]))
            out << variables[i];
    return out;
}

/// What a change of the panes asks of the window's variables.
struct Plan
{
    QStringList toRead;   ///< shown, and nothing holds them yet: read when first shown
    QStringList toFree;   ///< held for the panes alone, and no pane shows them now
};

/// @p shownNow: the variables the panes show. @p heldForPanes: those the window keeps only
/// for its panes. @p inCombinedView: those that are also in the 3-D box / the combined slice
/// (Add Field): that view keeps them, so a pane never reads or frees one of those.
inline Plan reconcile(const QStringList &shownNow, const QStringList &heldForPanes,
                      const QStringList &inCombinedView)
{
    Plan plan;
    for (const QString &name : shownNow)
        if (!heldForPanes.contains(name) && !inCombinedView.contains(name))
            plan.toRead << name;
    for (const QString &name : heldForPanes)
        if (!shownNow.contains(name))
            plan.toFree << name;
    return plan;
}

/// How a variable looks in a pane. Kept by name so it follows the variable to another pane,
/// to the next output of a time series and into a saved layout, and is not the combined
/// view's colours for the same variable.
struct Look
{
    QString colourMap;
    int scale{ 0 };            ///< LutScale::Mode
    double gamma{ 2.0 };
    bool invert{ false };
    bool hasRange{ false };    ///< the user typed or dragged a range
    double lo{ 0.0 }, hi{ 0.0 };

    bool isEmpty() const { return colourMap.isEmpty() && !hasRange; }
};

class Looks
{
public:
    void remember(const QString &name, const Look &look)
    {
        if (!name.isEmpty())
            m_looks.insert(name, look);
    }
    std::optional<Look> lookOf(const QString &name) const
    {
        const auto it = m_looks.constFind(name);
        if (it == m_looks.constEnd())
            return std::nullopt;
        return *it;
    }
    /// The variable is gone for good (removed from Session Data): its look goes too.
    void forget(const QString &name) { m_looks.remove(name); }
    /// The units the values are shown in changed by @p ratio (new / old): a range the user chose
    /// keeps its physical value.
    void rescaleRange(const QString &name, double ratio)
    {
        auto it = m_looks.find(name);
        if (it == m_looks.end() || !it->hasRange)
            return;
        if (!(ratio > 0.0)) {
            it->hasRange = false;
            return;
        }
        it->lo *= ratio;
        it->hi *= ratio;
    }
    /// A range in units that cannot be converted (the variable is not read, so its units are
    /// not known): it is dropped and the plane's own range is used.
    void dropRange(const QString &name)
    {
        auto it = m_looks.find(name);
        if (it != m_looks.end())
            it->hasRange = false;
    }
    int size() const { return int(m_looks.size()); }

private:
    QHash<QString, Look> m_looks;
};

/// The variable each slot shows, by name, for a saved layout and for the next output of a
/// time series: a slot whose view is a variable row of this window. @p rowToName maps a
/// Session Data row id to its variable's name. Names, not row ids: the rows of another
/// window (another output) have other ids, the variable has the same name.
///
/// @p pending: a pane restored before the run's list was known still names its variable; a
/// layout saved in that moment keeps it (otherwise the saved variable is overwritten by "none").
inline QStringList layoutTokens(const QStringList &slotProductIds,
                                const QHash<QString, QString> &rowToName,
                                const SlotNames &pending = {})
{
    QStringList out;
    for (int i = 0; i < slotProductIds.size(); ++i) {
        // A slot with no product names no variable, whatever rows the map holds for "no row".
        const QString name = slotProductIds[i].isEmpty() ? QString()
                                                         : rowToName.value(slotProductIds[i]);
        out << (name.isEmpty() && i < visivo::panes::kSlots ? pending[i] : name);
    }
    return out;
}

/// The row a saved name stands for in this window; empty when this output has no such
/// variable (the pane then falls back to the fill order, as a gone product does).
inline QString rowForToken(const QString &name, const QHash<QString, QString> &nameToRow)
{
    return name.isEmpty() ? QString() : nameToRow.value(name);
}

}   // namespace visivo::panevars

#endif   // PANEVARIABLES_H
