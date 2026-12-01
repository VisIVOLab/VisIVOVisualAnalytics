#ifndef LutPanelDock_h
#define LutPanelDock_h

// The colour map editor as a panel under a viewer. The editor is the same
// LUTCustomizerWidget the floating LUTCustomizerDialog hosts; this is only the
// dock around it, the View-menu / toolbar toggle that shows it, and the
// remembered choice (LutEditorPrefs.h). The image and the cube window each own
// one and bind it to the layer being edited.

#include <QDockWidget>
#include <QPointer>

class QAction;
class QMainWindow;
class QToolButton;
class LUTCustomizerWidget;

class LutPanelDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit LutPanelDock(QMainWindow *window);

    LUTCustomizerWidget *editor() const { return m_editor; }
    /// "Colour Map Panel" for the View menu. Checked while the panel is shown.
    QAction *toggleAction() const { return m_toggle; }
    /// Make @p button (the toolbar's) follow and drive the same toggle.
    void attachToolButton(QToolButton *button);

    /// Show or hide the panel and remember it. Showing it also chooses the panel
    /// over the floating window for the Edit buttons.
    void setPanelShown(bool shown);
    /// Is the panel up (explicitly shown, even when another bottom dock holds
    /// the tab). The window binds the editor only then.
    bool panelShown() const { return !isHidden(); }

    /// What was remembered: the Edit buttons open the panel rather than the window.
    static bool preferred();
    /// The panel was open when the last window closed.
    static bool reopenOnStart();

signals:
    /// The panel appeared or went away, by the toggle, its Close button or its
    /// title-bar X. The window binds the editor on true.
    void shownChanged(bool shown);
    /// "Open in window": the panel is already hidden and the choice remembered.
    void popOutRequested();

private:
    void onVisibilityChanged();

    QPointer<LUTCustomizerWidget> m_editor;
    QPointer<QAction> m_toggle;
    bool m_known = false;       ///< what the last shownChanged() said
    bool m_poppingOut = false;
};

#endif
