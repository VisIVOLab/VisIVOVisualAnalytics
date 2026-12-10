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
// next output of a series, with each field's colour map and stretch) are here, so they are
// unit-tested (tests/test_pane_fields.cpp). The window's own view (its slice and its 3-D box)
// is saved in the same way, with the same tokens, in two keys of its own (#837). The
// window's side is vtkWindowCube_PaneFields.cpp.
//
// Header-only, QtCore only. The slot numbering is PaneLayoutModel.h's.

#include "FieldOverlay.h"
#include "PaneVariables.h"

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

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

// ── The look each field keeps in a saved layout (#832) ─────────────────────

/// A pane's field as it looks, by the field's name: its colour map and stretch, and the opacity
/// where the field has one of its own (an added field does; the pane's own variable keeps its
/// opacity with the pane, so it is not saved). Min and Max are not kept: they follow the data.
struct NamedLook
{
    QString name;
    QString colourMap;
    int scale{ 0 };        ///< LutScale::Mode
    double gamma{ 2.0 };   ///< the Power stretch's exponent
    std::optional<double> opacity;
};

/// The stretches by name, in the order of LutScale::Mode. A name is kept in a layout where the
/// number would break if the enum were ever reordered.
inline QString scaleName(int mode)
{
    static const char *const kNames[] = { "linear", "log", "sqrt", "square", "power" };
    return QString::fromLatin1(kNames[std::clamp(mode, 0, 4)]);
}

/// The stretch a saved name stands for; Linear for a name this version does not know.
inline int scaleFromName(const QString &name)
{
    for (int i = 0; i < 5; ++i)
        if (name.compare(scaleName(i), Qt::CaseInsensitive) == 0)
            return i;
    return 0;
}

namespace detail {
// Entries are split on ',' and their parts on ';', so a name or a colour map can hold neither.
inline QString escapePart(QString text)
{
    text.replace(QLatin1Char('%'), QStringLiteral("%25"));
    text.replace(QLatin1Char(','), QStringLiteral("%2C"));
    text.replace(QLatin1Char(';'), QStringLiteral("%3B"));
    return text;
}
inline QString unescapePart(QString text)
{
    text.replace(QStringLiteral("%3B"), QStringLiteral(";"));
    text.replace(QStringLiteral("%2C"), QStringLiteral(","));
    text.replace(QStringLiteral("%25"), QStringLiteral("%"));
    return text;
}
}   // namespace detail

/// One slot's looks as one token: name;colourMap;scale;gamma;opacity, entries joined by ','
/// (the opacity is empty for a field that keeps none). Empty for no looks.
inline QString encodeLooks(const QList<NamedLook> &looks)
{
    QStringList entries;
    for (const NamedLook &look : looks) {
        if (look.name.isEmpty())
            continue;
        entries << QStringList{ detail::escapePart(look.name), detail::escapePart(look.colourMap),
                                scaleName(look.scale), QString::number(look.gamma, 'g', 6),
                                look.opacity ? QString::number(*look.opacity, 'g', 6) : QString() }
                           .join(QLatin1Char(';'));
    }
    return entries.join(QLatin1Char(','));
}

/// The looks of a slot's token. A layout saved before #832 has no token (nothing comes back, the
/// fields keep their defaults); an entry that cannot be read is left out, a stretch this version
/// does not know is Linear, a gamma out of range is clamped, an opacity out of range too.
inline QList<NamedLook> decodeLooks(const QString &token)
{
    QList<NamedLook> out;
    if (token.isEmpty())
        return out;
    for (const QString &entry : token.split(QLatin1Char(','))) {
        const QStringList parts = entry.split(QLatin1Char(';'));
        if (parts.size() < 3)
            continue;
        NamedLook look;
        look.name = detail::unescapePart(parts[0]);
        if (look.name.isEmpty())
            continue;
        look.colourMap = detail::unescapePart(parts[1]);
        look.scale = scaleFromName(parts[2]);
        bool ok = false;
        const double gamma = parts.value(3).toDouble(&ok);
        look.gamma = ok && std::isfinite(gamma) ? std::clamp(gamma, 0.1, 10.0) : 2.0;
        const double opacity = parts.value(4).toDouble(&ok);
        if (ok && std::isfinite(opacity))
            look.opacity = std::clamp(opacity, 0.0, 1.0);
        out << look;
    }
    return out;
}

/// The look of @p name in @p looks; none when the layout has not one. By name, never by place: a
/// reorder of a pane's fields leaves each field its own colours.
inline std::optional<NamedLook> lookFor(const QList<NamedLook> &looks, const QString &name)
{
    for (const NamedLook &look : looks)
        if (look.name == name)
            return look;
    return std::nullopt;
}

/// The colour map to use for a saved name: itself when the app has it, else @p fallback (a
/// layout from another build may name a map this one lacks).
inline QString knownColourMap(const QString &saved, const QStringList &available,
                              const QString &fallback)
{
    return !saved.isEmpty() && available.contains(saved) ? saved : fallback;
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

/// @p items in the order @p order gives, each kept as it is; true when the order changed. @p order
/// must name every item (panefields::orderLike makes it so): a name it lacks would sort first.
/// The window's own added fields and a pane's share it, so a drag reorders both the same way.
template <class T>
inline bool reorderNamed(std::vector<std::unique_ptr<T>> &items, const QStringList &order)
{
    const auto namesOf = [&items] {
        QStringList out;
        for (const auto &item : items)
            out << item->name;
        return out;
    };
    const QStringList before = namesOf();
    std::stable_sort(items.begin(), items.end(), [&order](const auto &a, const auto &b) {
        return order.indexOf(a->name) < order.indexOf(b->name);
    });
    return namesOf() != before;
}

// ── The window's own view in a saved layout (#837) ─────────────────────────

/// The name the window's own slice goes under in its looks token. A field can never carry it (no
/// variable of a run is called like this), and it does not depend on what the run calls the
/// window's own variable, which another output of the series may spell differently.
inline QString mainLookName()
{
    return QStringLiteral("@main");
}

/// The looks token of the window's own view: its slice's colour map and stretch, then each field
/// added to it. @p fields keep their order, which is the saved one only through the names token.
inline QString encodeMainLooks(NamedLook slice, const QList<NamedLook> &fields)
{
    slice.name = mainLookName();
    slice.opacity = std::nullopt;   // the weight of the window's own variable is not a saved look
    QList<NamedLook> all{ slice };
    for (const NamedLook &look : fields)
        if (look.name != mainLookName())
            all << look;
    return encodeLooks(all);
}

/// What a window's own view's looks token holds. A layout saved before #837 has none: no slice
/// look and no field look, everything opens with its defaults.
struct MainLooks
{
    std::optional<NamedLook> slice;
    QList<NamedLook> fields;
};

inline MainLooks decodeMainLooks(const QString &token)
{
    MainLooks out;
    for (const NamedLook &look : decodeLooks(token)) {
        if (look.name == mainLookName())
            out.slice = look;
        else
            out.fields << look;
    }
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
