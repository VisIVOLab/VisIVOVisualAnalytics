#ifndef ResultGridPlan_h
#define ResultGridPlan_h

// ResultGridPlan.h
// How the key/value rows of a result are laid out when the result is a tab of the row
// under the image (#948).
//
// A result window is one column of "key: value" lines, which suits a side sheet. In the low
// row under an image the same column is a long strip that has to be scrolled, so there the
// rows fill several columns, column by column, as many as the width holds. Pure functions:
// the widget only applies what they say.

#include <algorithm>

namespace visivo::resultgrid {

/// The width one key/value pair needs: a label of ordinary length, a value of ten or so
/// characters in the monospace face, and the gap to its neighbour.
inline constexpr int kColumnWidth = 260;

/// How many columns `rowCount` rows are spread over in `availableWidth` pixels: as many as
/// fit, never more than there are rows, never fewer than one (a window that is not laid out
/// yet reports a width of 0 and must still show its rows).
inline int columnCount(int availableWidth, int rowCount, int columnWidth = kColumnWidth)
{
    if (rowCount <= 1 || columnWidth <= 0)
        return 1;
    return std::clamp(availableWidth / columnWidth, 1, rowCount);
}

struct Cell
{
    int row{ 0 };
    int column{ 0 };
};

/// Where row `index` (0-based, in reading order) goes among `rowCount` rows spread over
/// `columns` columns: the first column is filled top to bottom, then the next, so the
/// order reads down and the sections stay balanced. The last column may be shorter.
inline Cell cellFor(int index, int rowCount, int columns)
{
    columns = std::max(1, columns);
    const int perColumn = std::max(1, (rowCount + columns - 1) / columns);
    return { index % perColumn, index / perColumn };
}

}   // namespace visivo::resultgrid

#endif   // ResultGridPlan_h
