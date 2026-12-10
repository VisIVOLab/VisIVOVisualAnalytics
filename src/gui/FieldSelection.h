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
#include <array>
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

/// What the colour map editor did to one end of the range (LUTCustomizerWidget::RangeEnd).
enum class EndEdit { Untouched, Typed, Reset };

/// A field's typed end after an edit: untouched keeps what it was (typed or auto), a value
/// typed or dragged is the user's, and the editor's reset puts the end back to auto, which
/// follows the planes. The editor floors a Log range by itself, so an end it did not touch
/// is never read back from its table.
inline std::optional<double> endAfterEditor(std::optional<double> current, EndEdit how, double value)
{
    switch (how) {
    case EndEdit::Typed:
        return value;
    case EndEdit::Reset:
        return std::nullopt;
    case EndEdit::Untouched:
        break;
    }
    return current;
}

/// The range a field is drawn over, in its plane or in its volume: each typed end as it is,
/// an auto end from @p locked (the range kept while the slice range is locked, when
/// @p lockedRangeKnown) else from @p own (the plane's or the volume's finite range). In Log
/// an auto Min is the positive floor (@p logFloor, 0: none), found the same way in both
/// views; a typed Min is the user's. A range that crosses or is flat is repaired by moving
/// the auto end when only one end is typed (a typed Max stands, the Min goes below it; a
/// typed Min stands, the Max goes above it), else by opening the Max a little.
inline std::array<double, 2> tableRange(std::optional<double> typedLo, std::optional<double> typedHi,
                                        bool lockedRangeKnown, const std::array<double, 2> &locked,
                                        const std::array<double, 2> &own, bool logScale,
                                        double logFloor)
{
    const auto &autoRange = lockedRangeKnown ? locked : own;
    double lo = typedLo.value_or(autoRange[0]);
    double hi = typedHi.value_or(autoRange[1]);
    if (logScale && !typedLo && logFloor > 0.0)
        lo = logFloor;
    if (!(hi > lo)) {
        const auto gap = [](double v) { return std::max(1e-12, std::abs(v) * 1e-6); };
        if (typedHi && !typedLo) {
            lo = hi - gap(hi);
            if (logScale && !(lo > 0.0) && hi > 0.0)
                lo = 0.5 * hi;   // a Log range stays positive
        } else {
            hi = lo + gap(lo);
        }
    }
    return { lo, hi };
}

/// A range with no width (a constant plane) as the Colour map editor shows it: a small span around
/// the value, so Min and Max can be edited and reset without telling the user off for a range
/// they cannot change. A range that has a width, or is not finite, is returned as it is.
inline std::array<double, 2> openedRange(double lo, double hi)
{
    if (!std::isfinite(lo) || !std::isfinite(hi) || hi > lo)
        return { lo, hi };
    const double middle = 0.5 * (lo + hi);
    const double half = middle != 0.0 ? std::abs(middle) * 0.05 : 0.5;
    return { middle - half, middle + half };
}

/// The positive floor of a field's volume for a Log colour range. Blank voxels of the volume
/// are set to a sentinel (a value below the data's, which is positive for positive data), so a
/// sampled floor below the data's own minimum is the sentinel's and not the data's: the floor
/// is never below @p dataMin when that is positive. 0 (no floor) stays 0.
inline double volumeLogFloor(double sampledFloor, double dataMin)
{
    if (sampledFloor > 0.0 && dataMin > 0.0)
        return std::max(sampledFloor, dataMin);
    return sampledFloor;
}

/// What a field's colour bar says about its auto ends: where they come from (@p source:
/// "plane" in the slice, "volume" in the box), so the two views' different auto ranges are
/// not mistaken for one. Empty when both ends are typed (identical in both views).
inline QString autoEndsNote(std::optional<double> typedLo, std::optional<double> typedHi,
                            const QString &source)
{
    if (typedLo && typedHi)
        return {};
    const QString which = typedLo ? QStringLiteral("max") : typedHi ? QStringLiteral("min") : QString();
    return which.isEmpty() ? QStringLiteral("auto: ") + source
                           : QStringLiteral("auto ") + which + QStringLiteral(": ") + source;
}

}   // namespace visivo::fields

#endif   // FIELD_SELECTION_H
