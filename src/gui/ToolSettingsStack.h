#ifndef ToolSettingsStack_h
#define ToolSettingsStack_h

// ToolSettingsStack.h
// The stack of tool-settings blocks behind a window's Inspector > Parameters
// tab (issue #685), shared by the cube, image and particle windows.
//
// Several tools can be on at once (contours and a moment, say) but the tab shows
// one block. The most recent tool still on is the one shown; switching it off
// brings back the one underneath instead of blanking the tab while that tool is
// still on. The blocks belong to their windows, so entries are weak: a block
// deleted while claimed is simply skipped.

#include <QList>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <functional>

class InspectorPanel;
class WorkspaceChrome;

class ToolSettingsStack
{
public:
    /// @p chrome answers the window's chrome when asked (it is made after the
    /// window), or null while there is none.
    using ChromeSource = std::function<WorkspaceChrome *()>;
    explicit ToolSettingsStack(ChromeSource chrome) : m_chrome(std::move(chrome)) {}

    /// Put @p settings on top under @p toolName (replacing an entry of that name)
    /// and show it; @p reveal also brings the Parameters tab to the front.
    void claim(const QString &toolName, QWidget *settings, bool reveal = true);
    /// Take @p toolName's entry off the stack. Call refresh() to update the tab.
    void release(const QString &toolName);
    bool claimed(const QString &toolName) const;
    /// Show the top entry, or clear the section when none is left.
    /// @p refit fits the block's controls to the column again even when it is the one
    /// already shown (a block whose rows changed since).
    void refresh(bool reveal, bool refit = false);
    /// The Inspector the blocks are mounted in, or null with no chrome.
    InspectorPanel *panel() const;

private:
    ChromeSource m_chrome;
    QList<QPair<QString, QPointer<QWidget>>> m_entries;
    /// What the panel was last given, so a block already shown is not mounted
    /// again (that parks it and re-shows it, which can cost a slider its focus).
    QPointer<QWidget> m_mounted;
};

#endif   // ToolSettingsStack_h
