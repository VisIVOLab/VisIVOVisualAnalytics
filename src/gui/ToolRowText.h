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

/// What a tool does with its switch when it has done its job: the ONE rule for "does it stay
/// on after its result". It is declared once per tool, in the window's tool table
/// (cubeTools(), imageTools()), where a new tool has to choose it.
enum class ToolRole {
    /// Runs from the settings block in the Inspector and leaves a product: off after a
    /// SUCCESSFUL result (a failed or cancelled run keeps its block, with the parameters).
    Compute,
    /// One drawn gesture whose result is kept and edited elsewhere (Extract PV Diagram): off
    /// when the gesture is finished and its result is up.
    Gesture,
    /// A pointer tool that repeats (a region shape, the pixel probe, Pick Spectrum, the
    /// Kinematic Lasso, a ruler): armed until the user switches it off or arms another.
    Pointer,
    /// A setting or mode with a state of its own (Live Region Spectrum, an overlay, Link Views,
    /// HI Mass, Spectral Line Fit): stays as set.
    Mode,
    /// Runs and leaves nothing on: a menu command, an export, a dialog.
    Command,
};

/// True for the roles whose switch goes off by itself once the job is done.
inline constexpr bool closesOnSuccess(ToolRole role)
{
    return role == ToolRole::Compute || role == ToolRole::Gesture;
}

/// Property carrying an action's ToolRole (an int); unset until its table declares it.
inline constexpr char kRoleProperty[] = "visivoToolRole";

inline void setRole(QObject *action, ToolRole role)
{
    if (action)
        action->setProperty(kRoleProperty, int(role));
}

/// The declared role, Command (nothing closes) for an action that declares none.
inline ToolRole roleOf(const QObject *action)
{
    const QVariant v = action ? action->property(kRoleProperty) : QVariant();
    return v.isValid() ? ToolRole(v.toInt()) : ToolRole::Command;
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
    if (!action)
        return;
    action->setProperty(kPanelToolProperty, true);
    // A panel tool is a Compute tool unless its table says otherwise (HI Mass is a setting).
    if (!action->property(kRoleProperty).isValid())
        setRole(action, ToolRole::Compute);
}

/// A tool that runs once and leaves a product is on only while its block is open in the
/// Inspector. Once it has run, its button goes off, or it would read as a mode still armed
/// (and stay lit after its product is removed). False, and nothing touched, for an action
/// whose role keeps it on (a setting, a mode, a pointer tool that repeats).
inline bool releasePanelTool(QAction *action)
{
    if (!action || !action->isChecked() || !closesOnSuccess(roleOf(action)))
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

/// The end of a run, for every tool: the tool's switch goes off when the run SUCCEEDED and was
/// started from the block that is on screen now. A failed or cancelled run leaves the tool on
/// with its parameters, so it can be corrected and run again.
inline bool finishRun(QAction *action, bool succeeded, quint64 startedIn, quint64 liveNow)
{
    return succeeded && runReleasesTool(startedIn, liveNow) && releasePanelTool(action);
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
