#ifndef ResultGridPlan_h
#define ResultGridPlan_h

// ResultGridPlan.h
// How the key/value rows of a result are laid out when the result is a tab of the row
// under the image, or a window popped out of it (#948).
//
// A result window is one column of "key: value" lines, which suits a side sheet. In the low
// row under an image the same column is a long strip that has to be scrolled, so there the
// sections stand side by side and a long section fills several columns, column by column,
// as many as the height asks for; a sentence (a note) is not a row of the grid but a
// paragraph under it, as wide as the window. Pure functions on measured pixel widths: the
// widget only applies what they say.

#include <QString>

#include <algorithm>
#include <vector>

namespace visivo::resultgrid {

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

/// A row that is a sentence rather than a figure: it has no key, or its value is long, or it
/// is a note. It is written as a paragraph under the grid, wrapped to the window's width, so
/// it is never cut however narrow the column it would have sat in.
inline bool isNoteRow(const QString &key, const QString &value)
{
    constexpr int kLongValue = 44;
    const QString k = key.trimmed();
    return k.isEmpty() || value.size() > kLongValue || k.compare(QStringLiteral("Note"), Qt::CaseInsensitive) == 0
            || k.endsWith(QStringLiteral(" note"), Qt::CaseInsensitive);
}

/// One section as the planner sees it: how many figure rows it has and the width of one
/// key/value pair of its columns (the widest key, the gap, the widest value), in pixels.
struct SectionSpec
{
    int rows{ 0 };
    int pairWidth{ 0 };
};

/// What the planner decides for one section.
struct SectionPlan
{
    int columns{ 1 };
    int width{ 0 };   ///< the box's width with that many columns
    int line{ 0 };    ///< the line of boxes it stands on (0 = the first, the usual only one)
};

/// The columns that make `rows` rows no more than `maxRows` high.
inline int columnsFor(int rows, int maxRows)
{
    return std::max(1, (std::max(rows, 1) + std::max(maxRows, 1) - 1) / std::max(maxRows, 1));
}

/// The width of a box of `columns` pair-columns: its padding plus the pairs and the gaps.
inline int boxWidth(int pairWidth, int columns, int columnGap, int boxPadding)
{
    return boxPadding + std::max(1, columns) * pairWidth + (std::max(1, columns) - 1) * columnGap;
}

/// Where the sections stand in `availableWidth` pixels, `availableRows` high at first. The
/// sections go side by side on one line, each in as few columns as keep it within
/// `maxRows` rows; if the line is too wide, the rows allowed grow (the columns get fewer and
/// the strip taller) until it fits. If it never fits (many sections, a very narrow window)
/// the boxes wrap onto further lines, in order, in one column each. An empty list gives
/// an empty plan.
inline std::vector<SectionPlan> planSections(const std::vector<SectionSpec> &sections,
                                             int availableWidth, int availableRows,
                                             int boxGap, int columnGap, int boxPadding)
{
    std::vector<SectionPlan> plan(sections.size());
    if (sections.empty())
        return plan;
    const int firstRows = std::max(1, availableRows);
    int tallest = 1;
    for (const SectionSpec &s : sections)
        tallest = std::max(tallest, s.rows);
    const auto build = [&](int maxRows, bool wrap) {
        int used = 0, line = 0;
        for (std::size_t i = 0; i < sections.size(); ++i) {
            SectionPlan &p = plan[i];
            p.columns = columnsFor(sections[i].rows, maxRows);
            p.width = boxWidth(sections[i].pairWidth, p.columns, columnGap, boxPadding);
            if (wrap && used > 0 && used + boxGap + p.width > availableWidth) {
                ++line;
                used = 0;
            }
            used += (used > 0 ? boxGap : 0) + p.width;
            p.line = line;
        }
        return line == 0 && used <= availableWidth;
    };
    for (int maxRows = firstRows; maxRows <= tallest; ++maxRows)
        if (build(maxRows, /*wrap=*/false))
            return plan;
    // The last resort wraps the narrowest boxes there are (one column each, the strip as tall as
    // its longest section), so that as many as possible stand on a line.
    build(tallest, /*wrap=*/true);
    return plan;
}

}   // namespace visivo::resultgrid

#endif   // ResultGridPlan_h
