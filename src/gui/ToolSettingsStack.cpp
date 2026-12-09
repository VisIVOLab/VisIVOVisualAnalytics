#include "ToolSettingsStack.h"

#include <QDockWidget>

#include "InspectorPanel.h"
#include "ToolParamBlock.h"
#include "WorkspaceChrome.h"
#include "theme/DockWidgets.h"

InspectorPanel *ToolSettingsStack::panel() const
{
    WorkspaceChrome *chrome = m_chrome ? m_chrome() : nullptr;
    return chrome ? chrome->inspectorPanel() : nullptr;
}

void ToolSettingsStack::claim(const QString &toolName, QWidget *settings, bool reveal)
{
    if (!settings)
        return;
    release(toolName);   // no duplicate entries
    m_entries.append({ toolName, QPointer<QWidget>(settings) });
    refresh(reveal, /*refit=*/true);
}

bool ToolSettingsStack::claimed(const QString &toolName) const
{
    for (const auto &entry : m_entries)
        if (entry.first == toolName && entry.second)
            return true;
    return false;
}

void ToolSettingsStack::release(const QString &toolName)
{
    for (int i = m_entries.size() - 1; i >= 0; --i)
        if (m_entries.at(i).first == toolName)
            m_entries.removeAt(i);
}

void ToolSettingsStack::refresh(bool reveal, bool refit)
{
    InspectorPanel *inspector = panel();
    if (!inspector)
        return;
    // A block deleted while on top is not a tool still on.
    while (!m_entries.isEmpty() && !m_entries.last().second)
        m_entries.removeLast();
    if (m_entries.isEmpty()) {
        inspector->clearToolSettings();
        m_mounted.clear();
        return;
    }
    const auto &entry = m_entries.last();
    if (inspector->activeToolSettings() != entry.first || m_mounted != entry.second) {
        inspector->setToolSettings(entry.first, entry.second);
        m_mounted = entry.second;
    } else if (refit) {
        // What mounting does: the generic fit, then (a block of the shared layout) its own
        // sizing, which a show event gives on a first mount and this path does not.
        visivo::dock::fitControlsToColumn(entry.second);
        if (auto *block = qobject_cast<ToolParamBlock *>(entry.second.data()))
            block->fitControls();
    }
    if (reveal)
        if (WorkspaceChrome *chrome = m_chrome())
            chrome->revealParametersTab();
}
