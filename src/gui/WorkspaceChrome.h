#ifndef WORKSPACECHROME_H
#define WORKSPACECHROME_H

// WorkspaceChrome — shared "chrome" wiring for the viewer windows (Design 1d,
// tappa 1). One instance per viewer window (cube / image). It:
//   • wires the command-bar widgets built by VisivoTheme::makeViewerToolbar
//     (⌘K palette, recent-dataset switcher, theme toggle, live remote chip);
//   • installs an *additive* bottom status rail with four fixed slots
//     (health · queue · cache · session) plus a ⌥J "Jobs panel" shortcut;
//   • polls BackendClient::health() on a timer (off the GUI thread) and feeds
//     both the command-bar chip and the status-rail slots.
//
// It keeps the per-window setup identical and avoids duplicating this logic in
// vtkWindowCube and vtkWindowImage.

#include "theme/VisivoTheme.h"

#include <QObject>
#include <QPointer>
#include <QHash>
#include <QList>
#include <QString>
#include <QTimer>
#include <QFutureWatcher>

#include <functional>

class QMainWindow;
class QLabel;
class QToolButton;
class QDockWidget;
class QVBoxLayout;
class QScrollArea;
class QStackedWidget;
class QWidget;
class MainWindow;
class SessionDataTree;
class InspectorPanel;
class AssistantPanel;
class DockRail;

class WorkspaceChrome : public QObject
{
    Q_OBJECT
public:
    WorkspaceChrome(QMainWindow *window,
                    QString backendUrl,
                    QString backendToken,
                    QString sessionId,
                    QObject *parent = nullptr);

    /// Build the command bar, install it at the top of @p window, and return the
    /// chrome that owns it — the whole "make this window look like a viewer"
    /// step in one call.
    ///
    /// Every viewer did this by hand, so the three that came later (the 3-D
    /// catalogue and the two VBT windows) did not do it at all: no path, no kind
    /// tag, no ⌘K, no backend chip, while the image and cube viewers had all
    /// four. @p out receives the widgets for anything the caller wants to wire
    /// itself — typically the kind tag, which each viewer answers differently.
    static WorkspaceChrome *installCommandBar(QMainWindow *window,
                                              const VisivoTheme::ViewerToolbarSpec &spec,
                                              const QString &backendUrl,
                                              const QString &backendToken,
                                              const QString &sessionId,
                                              VisivoTheme::ViewerToolbarWidgets *out = nullptr);

    /// Wire the interactive command-bar widgets (may hold nulls; each is
    /// wired only if present). Also registers the live remote/health chip.
    void attachCommandBar(const VisivoTheme::ViewerToolbarWidgets &widgets);

    /// Build and install the additive status rail on the window's status bar
    /// (four fixed slots + a clickable ⌥J "Jobs panel" affordance).
    void installStatusRail();

    /// Create the left "Session Data" dock (product tree) and seed it with the
    /// current dataset. @p datasetKey is the stable FITS filepath (parent key).
    void installSessionDock(const QString &datasetKey, const QString &datasetLabel,
                            const QString &datasetKind, const QString &ownerScope = QString());

    /// Add a widget to the left column's LAYERS block, below the product tree
    /// (design #1d: the view/rendering controls live here, not in the Inspector).
    void addSessionLayers(QWidget *w);
    /// Lets the combo boxes, spin boxes, line edits and forms inside `w` shrink to
    /// the sidebar column (what addSessionLayers() does to a page it takes). A card
    /// added to a page that is already mounted calls it for itself.
    static void fitControlsToColumn(QWidget *w);

    /// Take a page added with addSessionLayers() out of the LAYERS block again, hidden,
    /// under @p newParent (which then owns it). The particle window swaps the page of the
    /// active pane in and out.
    void removeSessionLayers(QWidget *w, QWidget *newParent);

    /// The scrolling column those pages sit in. Null until the Session Data dock is made.
    QScrollArea *sessionColumn() const;

    /// Create the right "Inspector" dock (Properties / Analysis / Provenance +
    /// cloud chip). Returns the panel so the window can populate its tabs and
    /// wire the pane-layout / Linked controls. Cloud chip is fed by the poll.
    InspectorPanel *installInspectorDock();

    /// The inspector panel itself, so a window can mount an active tool's
    /// settings in its Parameters tab. Null until installInspectorDock().
    InspectorPanel *inspectorPanel() const;

    /// The inspector dock (for wiring a show/hide toggle). Null until installed.
    QDockWidget *inspectorDock() const { return m_inspectorDock; }

    /// Add the scientific-copilot ("Copilot") tab to the inspector and wire it
    /// to the backend endpoint + current dataset (R-22). Returns the panel so the
    /// host viewer can connect its `actionsRequested` signal; nullptr if the
    /// inspector dock has not been installed yet.
    AssistantPanel *installCopilot(const QString &url, const QString &token,
                                   const QString &datasetId);

    // ── Collapsible rails (§4.1) ──────────────────────────────────────────────
    // Each dock is two-state: full content (272 / 320 px) or a 36 px rail. Never
    // 0, never hidden. Only the user's click, focus mode, or a restored setting
    // collapses — never auto-collapse.
    void setSessionCollapsed(bool collapsed);
    void setInspectorCollapsed(bool collapsed);
    bool sessionCollapsed() const { return m_sessionCollapsed; }
    bool inspectorCollapsed() const { return m_inspectorCollapsed; }
    /// Expand the Inspector + select a tab. Called by the rail entries and by the
    /// auto-expand triggers (tool launch → Analysis, product → Provenance).
    void revealInspectorTab(int index);
    /// Expand the Inspector on the Parameters tab. Named rather than the bare
    /// index 2 the call sites used: a tool that mounts its settings there has to
    /// SHOW them, or the settings exist in a tab nobody was looking at.
    void revealParametersTab() { revealInspectorTab(2); }
    /// Left-rail product count (fed by the window from ProductRegistry).
    void setSessionRailCount(int count);

    /// Select a product row in the Session tree → drives Inspector › Provenance.
    void selectSessionProduct(const QString &productId);

    /// Reverse sync: highlight the Session-tree row for the now-active pane (view or
    /// product) without re-triggering activation.
    bool selectSessionRowForView(const QString &viewTag, const QString &productId);

    /// The Session Data tree itself (#388: the windows write their regions
    /// into it). Null until installSessionDock().
    SessionDataTree *sessionTree() const;

    /// (#4) Push which pane(s) show each product → pane-number badges in the tree.
    void setSessionProductPaneAssignments(const QHash<QString, QList<int>> &assignments);

    /// Focus mode thins the status rail to health + queue (the two that change);
    /// hides the cache + session slots. @p compact = true while focus is active.
    void setStatusRailCompact(bool compact);

    /// Begin polling backend health (safe no-op if no backend URL).
    void start();

    /// The session this window belongs to CAN change: an expired session is
    /// recovered by reopening the dataset, and the status rail then named the
    /// dead one for the rest of the window's life.
    void setSessionId(const QString &sessionId);

    /// Snapshot returned by the health worker (backend health + latency).
    struct HealthSnapshot;

signals:
    void dockCollapseChanged();   ///< so the window can re-fit the 2-D panes
    /// A Session-tree row was selected → the viewer should activate the matching pane.
    /// @p viewTag is "view3d"/"slice2d" for intrinsic views; @p productId for a product.
    void sessionRowActivated(const QString &viewTag, const QString &productId);
    /// The user moved the tree selection: focus the pane already showing that row.
    /// Never mounts — see SessionDataTree::rowSelected.
    void sessionRowSelected(const QString &viewTag, const QString &productId);

    /// (#4) A pane-number badge in the tree was clicked → activate that pane (1-based).
    void sessionPaneBadgeActivated(int paneNumber);

    /// Right-click on a product row → the viewer shows the "Show in ▸" menu at globalPos.
    void sessionRowContextMenu(const QString &viewTag, const QString &productId,
                               const QPoint &globalPos);
    void sessionProductReopen(const QString &productId);

private:
    MainWindow *mainWindow() const;
    void poll();
    void refreshSessionSlot();
    void onPollFinished();
    /// Custom dock title bar (label + collapse glyph). Lets the header hide cleanly.
    QWidget *makeDockTitleBar(const QString &title, const QString &glyph,
                              const std::function<void()> &onToggle);
    /// Swap the stack page + pin the dock width to rail (36) or open width. Also
    /// relaxes page 0's pinned min/max while hidden (QStackedWidget::minimumSizeHint
    /// is the max over ALL pages, so a pinned page-0 would keep the rail wide).
    /// @p openMaxWidth > @p openWidth lets the user drag the open dock wider (the
    /// Inspector); 0 pins it at @p openWidth.
    void applyDockWidth(QDockWidget *dock, QStackedWidget *stack, bool collapsed, int openWidth,
                        int openMaxWidth = 0);
    /// Re-apply theme-token styles to the rail widgets after a dark⇄light flip
    /// (they bake token colours at build time and don't follow the global QSS).
    void restyleForTheme();

    QPointer<QMainWindow> m_window;
    QString m_url;
    QString m_token;
    QString m_session;

    // Command-bar chip (live "host · N running").
    QPointer<QLabel> m_remoteChip;
    // Status-rail fixed slots.
    QPointer<QLabel> m_healthSlot;
    QPointer<QLabel> m_queueSlot;
    QPointer<QLabel> m_cacheSlot;
    QPointer<QLabel> m_sessionSlot;
    QPointer<QToolButton> m_jobsBtn;

    QPointer<QDockWidget> m_sessionDock;
    QPointer<SessionDataTree> m_sessionTree;
    QVBoxLayout *m_sessionLayersLayout = nullptr;   ///< view/rendering controls below the tree
    QPointer<QScrollArea> m_sessionColumn;          ///< scrolls them
    QPointer<QDockWidget> m_inspectorDock;
    QPointer<InspectorPanel> m_inspector;
    QPointer<QLabel> m_cloudChip;   // inspector cloud chip, fed by the poll

    // Collapsible-rail state (§4.1).
    QPointer<QStackedWidget> m_sessionStack;    ///< page 0 content, page 1 rail
    QPointer<QStackedWidget> m_inspectorStack;
    QPointer<DockRail> m_sessionRail;
    QPointer<DockRail> m_inspectorRail;
    bool m_sessionCollapsed = false;
    bool m_inspectorCollapsed = false;

    QTimer m_timer;
    QFutureWatcher<HealthSnapshot> *m_watcher = nullptr;
    mutable QPointer<MainWindow> m_mainWindow;   // cached lookup
};

#endif // WORKSPACECHROME_H
