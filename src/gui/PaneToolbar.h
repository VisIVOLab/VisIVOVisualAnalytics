#ifndef PANETOOLBAR_H
#define PANETOOLBAR_H

// PaneToolbar — the thin strip above the pane grid of the cube window and the particle
// window: 1 / 2 / 4 pane toggle, a slot for the window's own widgets, the Linked master
// button, the per-facet chips, and a slot at the right end for the cursor readout. Both
// windows build it from here, so they are the same strip by construction: the same
// height, margins, spacing, glyphs and styles. What a window links, and what each chip
// gates, is the window's; the strip only draws the controls and reports clicks.

#include <QList>
#include <QString>
#include <QWidget>

#include <functional>

class QAction;
class QHBoxLayout;
class QResizeEvent;
class QToolButton;
class SegmentedToggle;

class PaneToolbar : public QWidget
{
    Q_OBJECT
public:
    /// One facet chip: a small bordered toggle that gates one kind of propagation.
    struct Chip
    {
        QString text;
        QString toolTip;
        bool checked{ true };
        std::function<void(bool)> onToggled;   ///< the chip was flipped by the user
    };

    explicit PaneToolbar(QWidget *parent = nullptr);

    SegmentedToggle *paneCountToggle() const { return m_countToggle; }
    QToolButton *linkedButton() const { return m_linked; }

    /// The View-menu twin of the "2" segment's second click: a checkable "Stack Two
    /// Panes" (checked = stacked). It follows setLayoutState(), is enabled at two panes
    /// only, and a user click on it reports splitFlipRequested, like the second click.
    /// A window adds it to its View menu; the strip owns it.
    QAction *stackPanesAction() const { return m_stackAction; }
    /// The split direction the strip shows now (the "2" glyph, tooltip and action).
    bool stacked() const { return m_stacked; }

    /// A window-specific widget between the 1/2/4 toggle and the Linked button (the
    /// cube's 3D/2D switch). Reparented into the strip.
    void addWindowWidget(QWidget *w);
    /// A facet chip after the Linked button (and after the chips added before). Returns it.
    QToolButton *addChip(const Chip &chip);
    /// A push button (not a toggle) after the chips, for a one-shot action of the window
    /// (the particle window's "Compare quantities" preset). Returns it.
    QToolButton *addActionButton(const QString &text, const QString &toolTip,
                                 std::function<void()> onClicked);
    /// A small field after the action buttons (the particle window's box size for "Object
    /// maps"). Reparented into the strip.
    void addActionWidget(QWidget *w);
    /// The cursor readout, at the right end. Reparented into the strip.
    void setReadoutWidget(QWidget *w);

    /// Show the layout the window has now: the toggle's segment, and the "2" glyph, its
    /// tooltip and the View-menu action as two rows or two columns. `stacked` is the
    /// remembered split direction, also while one or four panes are shown. Does not
    /// emit paneCountRequested.
    void setLayoutState(int panes, bool stacked);
    /// A pane fills the grid: the toggle reads 1 (the pane on screen) with the remembered split
    /// direction, and a click on that "1" asks for a single pane (paneCountRequested(1)), which
    /// keeps the maximised pane; 2 or 4 ask for that layout as usual. Any later
    /// setLayoutState() is the window leaving maximise (#993).
    void setMaximised(bool stacked);
    bool maximised() const { return m_maximised; }
    /// Where the remembered split direction comes from (the window's own rule: the user's
    /// choice, else the width of the pane area). While one or four panes are shown, the
    /// "2" glyph follows it when the strip changes width, so it always shows what a click
    /// will open. At two panes the glyph shows the layout on screen and is left alone.
    void setStackedSource(std::function<bool()> source);
    /// The Linked button and the chips need something to link to: with none they are
    /// disabled (they keep their checked state); the chips also need Linked on.
    void setLinkAvailable(bool hasTargets, bool linkedOn);
    /// Set a chip's state without calling its callback.
    static void setChipChecked(QToolButton *chip, bool checked);

    int itemCount() const;

protected:
    void resizeEvent(QResizeEvent *event) override;

signals:
    /// The user chose 1, 2 or 4 panes in the toggle.
    void paneCountRequested(int panes);
    /// The user clicked the "2" segment while two panes are shown: flip the split.
    void splitFlipRequested();

private:
    void showLayout(int panes, bool stacked);   ///< setLayoutState without touching maximised

    QHBoxLayout *m_layout{ nullptr };
    SegmentedToggle *m_countToggle{ nullptr };
    QToolButton *m_linked{ nullptr };
    QAction *m_stackAction{ nullptr };
    bool m_stacked{ false };
    bool m_maximised{ false };   ///< a pane fills the grid: the toggle reads 1
    std::function<bool()> m_stackedSource;
    bool m_sourceQueued{ false };   ///< one re-read per burst of resizes
    QList<QToolButton *> m_chips;
    int m_panes{ 1 };
    int m_windowWidgets{ 0 };   ///< widgets added between the toggle and Linked
    int m_chipItems{ 0 };       ///< layout items the chips (and their gaps) take
    int m_actionItems{ 0 };     ///< layout items the action buttons (and their gaps) take
};

#endif // PANETOOLBAR_H
