#pragma once

// The measures both docks share, so that a row of the left dock (Session Data,
// display adjustment) and a row of the right dock (Inspector) have the same
// height, the same label column and the same field size (issue #684).
//
// Pure numbers and text, no widgets: the widgets that apply them are in
// DockWidgets.h, and these are unit-tested without a display.

#include <QString>

#include <algorithm>

namespace visivo::dock {

inline constexpr int kRowHeight = 28;       ///< a row with an editable control
inline constexpr int kInfoRowHeight = 20;   ///< a row that only shows a value
inline constexpr int kFieldHeight = 26;     ///< combo box, line edit, spin box
inline constexpr int kLabelColumn = 72;     ///< the label column of every row
inline constexpr int kColumnGap = 8;        ///< between the label and the value
inline constexpr int kMinLabelColumn = 56;  ///< what a very narrow row may shrink it to
inline constexpr int kMinValueColumn = 72;  ///< and the value column never gives up
inline constexpr int kActionGap = 6;        ///< between a field and the action beside it
inline constexpr int kColourMapIconWidth = 36;   ///< the colour strip in a colour-map combo
inline constexpr int kColourMapNameChars = 8;    ///< "CoolWarm": names shown whole

struct RowColumns
{
    int label{ kLabelColumn };
    int value{ 0 };
};

/// The two columns of a row @p rowWidth px wide. The label column is the same
/// width in every row, so the values of consecutive rows start at the same x;
/// only a row too narrow for both columns takes the room from the label (down
/// to kMinLabelColumn), never from the value.
inline RowColumns rowColumns(int rowWidth)
{
    RowColumns c;
    const int room = std::max(0, rowWidth - kColumnGap);
    c.label = kLabelColumn;
    if (room - c.label < kMinValueColumn)
        c.label = std::max(kMinLabelColumn, room - kMinValueColumn);
    c.value = std::max(0, room - c.label);
    return c;
}

/// Whether a row's value goes under its label instead of beside it: when the
/// value's own minimum is wider than the room beside a label column of
/// kLabelColumn in a row @p rowWidth px wide. Decided by the metrics the row is
/// really drawn with, so a platform whose font is wider simply stacks one row
/// more; a row whose value fits is never stacked, which keeps the values of the
/// others in one column.
inline bool dropsUnderLabel(int rowWidth, int valueMinWidth)
{
    return rowWidth > 0 && valueMinWidth > rowWidth - kColumnGap - kLabelColumn;
}

inline constexpr int kMaxValueWidth = 190;  ///< the widest a value shown as a line edit gets

/// The width of a read-only value field: what its text needs, never more than
/// kMaxValueWidth and never more than the value column its row gives it
/// (@p cap, 0 while the row has not been sized). Recomputed whenever the text or
/// the cap changes, so the field grows back when the dock is widened.
inline int fittedValueWidth(int wanted, int cap)
{
    int w = std::min(wanted, kMaxValueWidth);
    if (cap > 0)
        w = std::min(w, cap);
    return std::max(1, w);
}

/// Row height: a row that holds an editable control keeps the control's step
/// (a 26 px field plus its margins); one that only shows a value is compact.
inline int rowHeight(bool editable)
{
    return editable ? kRowHeight : kInfoRowHeight;
}

/// The text of a collapsible section header, glyph included. One function so
/// the dock on the left and the one on the right cannot drift apart.
inline QString sectionHeaderText(const QString &title, bool expanded)
{
    return (expanded ? QStringLiteral("▼  ") : QStringLiteral("▶  ")) + title;
}

}   // namespace visivo::dock
