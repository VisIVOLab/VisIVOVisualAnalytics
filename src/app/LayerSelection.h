#ifndef LAYERSELECTION_H
#define LAYERSELECTION_H

// Which layers of an image window a mode acts on (issue #577, with the blink
// part of #48): the layers ticked for Blend, the ones Blink cycles, and the one
// Step mode shows. The window and the layer list hold the state; this is the
// arithmetic that does not need either, so it is unit-tested.
//
// Layers are numbered by ROW, as everywhere in the image window. A row moves
// when a layer above it goes or the list is reordered, so a SET of rows has to
// follow (shiftedSetAfterRemoval, movedSet); a mode that outlives such a change
// keeps the layers themselves, not their rows (the window resolves them again).

#include "SessionRemoval.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include <algorithm>
#include <vector>

namespace visivo::layersel {

/// The rows kept after layer @p row is gone, those below it moved up. The same
/// shift as every other per-row state of the window (removal::shiftedAfterRemoval).
inline QSet<int> shiftedSetAfterRemoval(const QSet<int> &rows, int row)
{
    QHash<int, bool> byRow;
    for (int r : rows)
        byRow.insert(r, true);
    const QHash<int, bool> shifted = removal::shiftedAfterRemoval(byRow, row);
    QSet<int> out;
    for (auto it = shifted.cbegin(); it != shifted.cend(); ++it)
        out.insert(it.key());
    return out;
}

/// A row after the layer at @p source has been moved so that it ends at
/// @p insertIndex (the index it has once taken out and put back, as
/// ImageLayerSet::moveLayer computes it).
inline int rowAfterMove(int row, int source, int insertIndex)
{
    if (row == source)
        return insertIndex;
    if (source < insertIndex && row > source && row <= insertIndex)
        return row - 1;
    if (source > insertIndex && row >= insertIndex && row < source)
        return row + 1;
    return row;
}

/// The rows ticked, after a layer moved from @p source to @p insertIndex.
inline QSet<int> movedSet(const QSet<int> &rows, int source, int insertIndex)
{
    QSet<int> out;
    for (int r : rows)
        out.insert(rowAfterMove(r, source, insertIndex));
    return out;
}

/// State kept by layer ROW (names, Stokes roles, ...) after the layer at
/// @p source moved to @p insertIndex: every entry goes with its layer. Without
/// it a reorder leaves each value on its row, so the layer that lands there is
/// shown with another layer's name, role or range.
template <class T>
QHash<int, T> movedByRow(const QHash<int, T> &byRow, int source, int insertIndex)
{
    QHash<int, T> out;
    for (auto it = byRow.cbegin(); it != byRow.cend(); ++it)
        out.insert(rowAfterMove(it.key(), source, insertIndex), it.value());
    return out;
}

/// The same for a list with one entry per row. A list shorter than the rows
/// involved is padded with @p fill first (the window keeps some of these lazily).
template <class T>
std::vector<T> movedVector(std::vector<T> byRow, int source, int insertIndex, const T &fill)
{
    const std::size_t need = static_cast<std::size_t>(std::max(source, insertIndex)) + 1;
    if (source < 0 || insertIndex < 0 || byRow.empty())
        return byRow;
    if (byRow.size() < need)
        byRow.resize(need, fill);
    auto moved = std::move(byRow[static_cast<std::size_t>(source)]);
    byRow.erase(byRow.begin() + source);
    byRow.insert(byRow.begin() + insertIndex, std::move(moved));
    return byRow;
}

/// What the layer list keeps by row besides the layers themselves: the names the
/// user (or a rebuild) gave, and the rows ticked for Blend. LayerListModel holds
/// one and calls these on every structural change, so the rule is tested without
/// the model (which needs VTK).
struct RowState
{
    QHash<int, QString> names;
    QSet<int> ticks;

    /// Layer @p row is gone: its entries go, those below move up.
    void afterRemoval(int row)
    {
        names = removal::shiftedAfterRemoval(names, row);
        ticks = shiftedSetAfterRemoval(ticks, row);
    }
    /// The layer at @p source now sits at @p insertIndex: its entries went with it.
    void afterMove(int source, int insertIndex)
    {
        names = movedByRow(names, source, insertIndex);
        ticks = movedSet(ticks, source, insertIndex);
    }
};

/// The rows of @p ticked that exist among @p rowCount rows, ascending.
inline QList<int> tickedRows(const QSet<int> &ticked, int rowCount)
{
    QList<int> rows;
    for (int r : ticked)
        if (r >= 0 && r < rowCount)
            rows.append(r);
    std::sort(rows.begin(), rows.end());
    return rows;
}

inline QList<int> visibleRows(const QList<bool> &visible)
{
    QList<int> rows;
    for (int r = 0; r < visible.size(); ++r)
        if (visible.at(r))
            rows.append(r);
    return rows;
}

/// The layers an Additive blend or an RGB composite sums: the ticked ones, or
/// the visible ones when nothing is ticked (what the blend did before it had a
/// set of its own). @p visible has one entry per layer.
inline QList<int> blendRows(const QSet<int> &ticked, const QList<bool> &visible)
{
    const QList<int> chosen = tickedRows(ticked, static_cast<int>(visible.size()));
    return chosen.isEmpty() ? visibleRows(visible) : chosen;
}

/// The layers Blink cycles: the ticked ones when there are two or more, else
/// the visible ones, else every layer (Blink used to flip layers 0 and 1
/// whether or not they were shown). Fewer than two rows come back only when the
/// window has fewer than two layers.
inline QList<int> blinkRows(const QSet<int> &ticked, const QList<bool> &visible)
{
    const int n = static_cast<int>(visible.size());
    const QList<int> chosen = tickedRows(ticked, n);
    if (chosen.size() >= 2)
        return chosen;
    const QList<int> shown = visibleRows(visible);
    if (shown.size() >= 2)
        return shown;
    QList<int> all;
    for (int r = 0; r < n; ++r)
        all.append(r);
    return all;
}

/// Position @p delta places after @p current in a cycle of @p count, wrapping
/// at both ends; -1 for an empty cycle. A current outside the cycle counts as
/// before the first (so +1 gives the first) or after the last (so -1 gives it).
inline int steppedPosition(int current, int delta, int count)
{
    if (count <= 0)
        return -1;
    if (current < 0 || current >= count)
        return delta >= 0 ? 0 : count - 1;
    const int next = (current + delta) % count;
    return next < 0 ? next + count : next;
}

/// One visibility per layer (@p layers in row order) from what was saved by
/// layer; a layer with nothing saved counts as on (it joined after the save).
/// Key is whatever identifies a layer across row changes (its actor).
template<class Key>
inline QList<bool> visibilityFromSaved(const QList<Key> &layers, const QHash<Key, bool> &saved)
{
    QList<bool> visible;
    for (const Key &layer : layers)
        visible.append(saved.value(layer, true));
    return visible;
}

/// What a layer's visibility box shows while a mode has hidden the layer
/// actors: what the user had on (@p saved), else, for a layer that joined after
/// the save, what it is now (@p actual).
template<class Key>
inline bool shownVisibility(const QHash<Key, bool> &saved, const Key &layer, bool actual)
{
    return saved.value(layer, actual);
}

/// Visibility with only layer @p shown on: what Step mode puts on screen.
inline QList<bool> onlyShown(int count, int shown)
{
    QList<bool> visible;
    for (int r = 0; r < count; ++r)
        visible.append(r == shown);
    return visible;
}

/// How the layers of the window are compared (issue #860): the one segmented
/// control "Compare [Overlay | Additive | Swipe | Step]" of the layer list. The
/// three modes behind it stay separate switches (each undoes the others when it
/// starts); Overlay is "none of them": the layers painted one over the other.
enum class CompareMode { Overlay = 0, Additive, Swipe, Step };

/// The segment to show for the state of the three switches. They exclude each
/// other, so at most one is on; if a state ever says two, the one that hides the
/// most wins (Step shows a single layer, Swipe two, the sum covers the stack).
inline CompareMode compareModeOf(bool additive, bool swipe, bool step)
{
    if (step)
        return CompareMode::Step;
    if (swipe)
        return CompareMode::Swipe;
    if (additive)
        return CompareMode::Additive;
    return CompareMode::Overlay;
}

/// The switches a segment asks for: only the chosen mode is on.
struct CompareSwitches
{
    bool additive{ false };
    bool swipe{ false };
    bool step{ false };
};

inline CompareSwitches compareSwitchesFor(CompareMode mode)
{
    CompareSwitches s;
    s.additive = mode == CompareMode::Additive;
    s.swipe = mode == CompareMode::Swipe;
    s.step = mode == CompareMode::Step;
    return s;
}

}   // namespace visivo::layersel

#endif   // LAYERSELECTION_H
