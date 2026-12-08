#ifndef TOOL_ROW_TEXT_H
#define TOOL_ROW_TEXT_H
// ToolRowText.h
// How a row of the Inspector's Analysis list is worded, as pure logic.
//
// The list holds two kinds of action that used to look alike: a command (it
// runs, nothing stays on) and a setting or mode (Live Region Spectrum, a region
// tool, Headset Activity), which has a state. A flat text row for a state says
// nothing about it, and a click can switch the thing off without the user
// noticing. A checkable action therefore carries its state in the label, as a
// check box does; a command keeps its plain text.

#include <QString>

namespace ToolRowText {

/// The glyph in front of a checkable row's label.
inline QString checkMark(bool on)
{
    return on ? QStringLiteral(u"☑") : QStringLiteral(u"☐");
}

/// The label as drawn: "text" for a command, "<mark> text" for a checkable action.
inline QString rowLabel(const QString &text, bool checkable, bool checked)
{
    return checkable ? checkMark(checked) + QLatin1Char(' ') + text : text;
}

}   // namespace ToolRowText

#endif   // TOOL_ROW_TEXT_H
