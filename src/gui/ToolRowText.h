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

#include <QAction>
#include <QObject>
#include <QtGlobal>
#include <QString>
#include <QVariant>

namespace ToolRowText {

/// The glyph in front of a checkable row's label.
inline QString checkMark(bool on)
{
    return on ? QStringLiteral(u"☑") : QStringLiteral(u"☐");
}

/// Property on an action whose checked state only means "its settings panel is
/// open in the Inspector": Compute Moment, Channel Maps, Estimate Noise and the
/// other tools that are run from a button in their panel and leave a product. A
/// check box there reads as a setting that is on or off, when the user sees a
/// command; the action stays checkable (it is what shows and hides the panel).
inline constexpr char kPanelToolProperty[] = "visivoPanelTool";

/// Mark an action as a panel tool: no check mark in the Analysis list.
inline void markPanelTool(QObject *action)
{
    if (action)
        action->setProperty(kPanelToolProperty, true);
}

/// A tool that runs once and leaves a product is on only while its block is open in the
/// Inspector. Once it has run, its button goes off, or it would read as a mode still armed
/// (and stay lit after its product is removed). False, and nothing touched, for an action
/// that is a real setting or mode.
inline bool releasePanelTool(QAction *action)
{
    if (!action || !action->isChecked() || !action->property(kPanelToolProperty).toBool())
        return false;
    action->setChecked(false);   // its toggled(false) hands the settings block back
    return true;
}

/// A run may switch its tool off when it ends only if it was started from the block that is
/// on screen NOW: not a headless run (the copilot, a recipe: @p startedIn is 0), and not a run
/// whose tool was switched off and on again meanwhile, which put a new block there that the
/// user may be setting up. Both numbers are the tool's "session" counter, bumped each time its
/// block is made or its tool is switched on; @p liveNow is 0 while the tool is off.
inline bool runReleasesTool(quint64 startedIn, quint64 liveNow)
{
    return startedIn != 0 && startedIn == liveNow;
}

/// True when a row shows an on/off mark: a checkable action that is a real
/// setting or mode (Live Region Spectrum, a region shape, Headset Activity),
/// not a panel tool.
inline bool showsState(bool checkable, bool panelTool)
{
    return checkable && !panelTool;
}

/// The label as drawn: "text" for a command or panel tool, "<mark> text" for a
/// setting or mode.
inline QString rowLabel(const QString &text, bool showsStateMark, bool checked)
{
    return showsStateMark ? checkMark(checked) + QLatin1Char(' ') + text : text;
}

}   // namespace ToolRowText

#endif   // TOOL_ROW_TEXT_H
