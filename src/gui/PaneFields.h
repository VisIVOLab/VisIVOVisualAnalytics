#ifndef PANEFIELDS_H
#define PANEFIELDS_H

// PaneFields.h
// Add Field on a pane that shows another variable of a gridded simulation output (#825), as
// pure logic.
//
// The window's own variable is the 2-D slice and the 3-D box, and Add Field has always put the
// other variables in those two views. A pane that shows a variable of the run (prs, vx2, the
// panes of PaneVariables.h) takes added fields too: each pane keeps its own list, drawn over
// its plane by the code the slice uses (FieldComposite.h) and shown as the same layer cards.
// Which pane Add Field goes to, what each list may offer, which variables the lists keep read,
// and the tokens that put the lists back from a saved layout (the same tokens carry them to the
// next output of a series) are here, so they are unit-tested (tests/test_pane_fields.cpp). The
// window's side is vtkWindowCube_PaneFields.cpp.
//
// Header-only, QtCore only. The slot numbering is PaneLayoutModel.h's.

#include "FieldOverlay.h"
#include "PaneVariables.h"

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

#include <array>

namespace visivo::panefields {

using Lists = std::array<QStringList, visivo::panes::kSlots>;   ///< the added fields' names, per slot

/// The slot Add Field goes to: the active pane when it shows a variable of the run, else -1 (the
/// window's own view: its slice and its 3-D box, as before). @p shownVariables is the name of the
/// variable each slot shows, empty for a slot that shows anything else.
inline int targetSlot(int activeSlot, const visivo::panevars::SlotNames &shownVariables)
{
    if (activeSlot < 0 || activeSlot >= visivo::panes::kSlots)
        return -1;
    return shownVariables[std::size_t(activeSlot)].isEmpty() ? -1 : activeSlot;
}

/// A pane's list kept as it should be: no variable twice, and never the variable the pane itself
/// shows (it is the first card). Order kept.
inline QStringList normalised(const QStringList &names, const QString &paneVariable)
{
    QStringList out;
    for (const QString &name : names)
        if (!name.isEmpty() && name != paneVariable && !out.contains(name))
            out << name;
    return out;
}

/// Whether a pane that shows a variable and has @p added fields may take another: the pane's own
/// variable counts toward the limit, as the window's own does (visivo::fields::kMaxFields).
inline bool mayAdd(int added)
{
    return added + 1 < visivo::fields::kMaxFields;
}

/// What a pane's Add Field offers: the run's variables other than this window's own field (which
/// is the slice and the 3-D box, not another variable), the pane's variable and the ones already
/// on the pane. (name, reference), in the run's order.
inline visivo::panevars::Siblings offered(const visivo::panevars::Siblings &siblings,
                                          const QString &ownPath, const QString &paneVariable,
                                          const QStringList &added)
{
    visivo::panevars::Siblings out;
    for (const auto &s : visivo::panevars::choices(siblings, ownPath))
        if (s.first != paneVariable && !added.contains(s.first))
            out.append(s);
    return out;
}

/// Why a pane can take no other field now; empty when it can. @p offeredCount is what
/// offered() found.
inline QString whyNone(int added, int offeredCount)
{
    if (!mayAdd(added))
        return QStringLiteral("At most %1 fields in one view, this one included.")
                .arg(visivo::fields::kMaxFields);
    if (offeredCount == 0)
        return QStringLiteral("Every other field is in the view already.");
    return {};
}

/// The variables the panes' lists need read: those of every pane that is in the layout and shows
/// a variable (the pane that shows anything else draws no field), each once, in slot order. They
/// are read and let go as the variables the panes show are (PaneVariables.h reconcile).
inline QStringList needed(const Lists &lists, const visivo::panevars::SlotNames &shownVariables,
                          const std::array<bool, visivo::panes::kSlots> &visible)
{
    QStringList out;
    for (int i = 0; i < visivo::panes::kSlots; ++i) {
        if (!visible[std::size_t(i)] || shownVariables[std::size_t(i)].isEmpty())
            continue;
        for (const QString &name : lists[std::size_t(i)])
            if (!out.contains(name))
                out << name;
    }
    return out;
}

/// One slot's list for a saved layout and for the next output of a series: the names, escaped so
/// no name can split the token. Empty for an empty list.
inline QString encode(const QStringList &names)
{
    QStringList parts;
    for (QString name : names) {
        name.replace(QLatin1Char('%'), QStringLiteral("%25"));
        name.replace(QLatin1Char(','), QStringLiteral("%2C"));
        parts << name;
    }
    return parts.join(QLatin1Char(','));
}

inline QStringList decode(const QString &token)
{
    QStringList out;
    if (token.isEmpty())
        return out;
    for (QString part : token.split(QLatin1Char(','))) {
        part.replace(QStringLiteral("%2C"), QStringLiteral(","));
        part.replace(QStringLiteral("%25"), QStringLiteral("%"));
        if (!part.isEmpty())
            out << part;
    }
    return out;
}

/// The tokens of the four lists, per slot. @p pending: a list restored before the run's variables
/// were known still names its fields; a layout saved in that moment keeps them.
inline QStringList layoutTokens(const Lists &lists, const Lists &pending = {})
{
    QStringList out;
    for (int i = 0; i < visivo::panes::kSlots; ++i)
        out << encode(lists[std::size_t(i)].isEmpty() ? pending[std::size_t(i)] : lists[std::size_t(i)]);
    return out;
}

/// What @p have holds that a layout's list @p wanted does not name: those go when the layout is
/// applied (a layout is the whole list of a pane, an older one with no fields empties it).
inline QStringList unlisted(const QStringList &have, const QStringList &wanted)
{
    QStringList out;
    for (const QString &name : have)
        if (!wanted.contains(name))
            out << name;
    return out;
}

/// @p names in the order @p wanted gives; a name it does not give follows, in the order it had.
inline QStringList orderLike(const QStringList &names, const QStringList &wanted)
{
    QStringList out;
    for (const QString &name : wanted)
        if (names.contains(name) && !out.contains(name))
            out << name;
    for (const QString &name : names)
        if (!out.contains(name))
            out << name;
    return out;
}

/// The names of a slot's saved token that this output has: a name the run's list does not
/// know is left out (another run's layout), the rest keep their order.
inline QStringList resolve(const QString &token, const visivo::panevars::Siblings &siblings,
                           const QString &ownPath, const QString &paneVariable)
{
    QStringList out;
    for (const QString &name : decode(token)) {
        bool known = false;
        for (const auto &s : siblings)
            if (s.first == name && s.second != ownPath)
                known = true;
        if (known)
            out << name;
    }
    return normalised(out, paneVariable).mid(0, visivo::fields::kMaxFields - 1);
}

}   // namespace visivo::panefields

#endif   // PANEFIELDS_H
