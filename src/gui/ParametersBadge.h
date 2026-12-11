#ifndef PARAMETERS_BADGE_H
#define PARAMETERS_BADGE_H
// ParametersBadge.h
// What the Inspector's Parameters tab says about itself (issue #863).
//
// A tool's settings live in the Parameters tab, and users found them by chance. The
// window reveals the tab when a tool goes on (ToolSettingsStack), but a tool can be
// switched on from the Tools menu, a sidebar, the copilot or a recipe, and the tab may
// be left again for another one while the tool is still on. So the tab itself carries a
// mark while a tool's settings are mounted and another tab is in front, whatever put
// the tool on, and its tooltip names the tool.
//
// Pure logic, no widgets: unit-tested in tests/test_tool_clarity.cpp.

#include <QString>

namespace ParametersBadge {

/// "Parameters" while nothing is waiting there or the tab is in front, "Parameters •"
/// while a tool's settings are mounted and another tab is shown.
inline QString tabText(const QString &base, const QString &activeTool, bool tabInFront)
{
    if (activeTool.isEmpty() || tabInFront)
        return base;
    return base + QStringLiteral(" •");
}

/// The tab's tooltip: which tool's settings wait there, or nothing.
inline QString tabToolTip(const QString &activeTool, bool tabInFront)
{
    if (activeTool.isEmpty() || tabInFront)
        return {};
    return QStringLiteral("The settings of %1 are in this tab.").arg(activeTool);
}

}   // namespace ParametersBadge

#endif   // PARAMETERS_BADGE_H
