#ifndef FIELD_SELECTION_H
#define FIELD_SELECTION_H
// FieldSelection.h
// Which field the cube window's FIELDS section shows the settings of (#684), as
// pure logic.
//
// FIELDS keeps a compact overview of every field of the view (this window's own
// and the ones added), and under it the display settings of ONE of them: its
// colour map, stretch, opacity, range, colour bar and opacity by value. The one
// is the field whose row is selected in Session Data, or the one just added, or
// the one still there after another was removed. The rules are here so they are
// unit-tested (tests/test_field_selection.cpp) and the window only applies them.
//
// A field is named by its name; this window's own field is the first of @c names.
// Its name cannot be an added field's (the run's list offers every field once).

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <optional>

namespace visivo::fields {

/// The field to detail: @p wanted when the view has it (a row was selected, a
/// field was just added), else @p previous while it is still there, else the
/// field added last, else this window's own. @p names lists this window's own
/// field first, then the added ones in the order they were added; empty when
/// there is nothing to detail.
inline QString detailedField(const QStringList &names, const QString &wanted,
                             const QString &previous)
{
    if (names.isEmpty())
        return {};
    if (!wanted.isEmpty() && names.contains(wanted))
        return wanted;
    if (!previous.isEmpty() && names.contains(previous))
        return previous;
    return names.size() > 1 ? names.last() : names.first();
}

/// Whether FIELDS shows the layer controls (the slice layout, this window's own
/// variable's row, tick and weight): only once another field is added. With none,
/// they have nothing to combine, and the weight slider read as the cutting plane's
/// opacity.
inline bool showsLayerControls(int addedFields)
{
    return addedFields > 0;
}

/// The added field whose Session Data row is @p productId: @p rows are (name,
/// row id) of the added fields. Empty when the row is not a field's.
inline QString fieldOfRow(const QList<QPair<QString, QString>> &rows, const QString &productId)
{
    if (productId.isEmpty())
        return {};
    for (const auto &row : rows)
        if (row.second == productId)
            return row.first;
    return {};
}

/// What a row of the overview says besides the name: the colour map and, when
/// the stretch is not the default, the stretch. One line, so the overview stays
/// compact. @p scaleLabel is empty for Linear.
inline QString overviewSummary(const QString &colourMap, const QString &scaleLabel)
{
    if (colourMap.isEmpty())
        return scaleLabel;
    return scaleLabel.isEmpty() ? colourMap : colourMap + QStringLiteral(", ") + scaleLabel;
}

/// The typed Min / Max a field keeps after the colour map editor set the table to
/// @p lo..@p hi on a plane whose own finite range is @p ownLo..@p ownHi. An end the editor
/// put back on the plane's own extreme (its reset) is "auto" again, so it follows the next
/// planes; any other end is the user's.
struct TypedRange
{
    std::optional<double> lo, hi;
};
inline TypedRange rangeAfterEditor(double lo, double hi, double ownLo, double ownHi)
{
    const auto atOwn = [](double v, double own) {
        return std::isfinite(own) && std::abs(v - own) <= 1e-9 * std::max(std::abs(own), 1e-300);
    };
    TypedRange r;
    if (!atOwn(lo, ownLo))
        r.lo = lo;
    if (!atOwn(hi, ownHi))
        r.hi = hi;
    return r;
}

}   // namespace visivo::fields

#endif   // FIELD_SELECTION_H
