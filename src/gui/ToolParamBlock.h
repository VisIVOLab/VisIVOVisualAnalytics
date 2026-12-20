#ifndef ToolParamBlock_h
#define ToolParamBlock_h

// ToolParamBlock.h
// The one layout of an analysis tool's parameters in the right Inspector (issue
// #685): a card with titled sections of "label | field" rows, notes in muted
// small text, and the tool's own buttons at the bottom, Compute / Apply first.
// Moments, isosurface levels, channel maps and the noise estimate are built on
// it, so each of them looks like the other three and like the Contours block
// (ContourToolBlock, which shares the card style). It holds no tool logic: a
// subclass adds its rows and widgets, and the window mounts the block with
// claimToolSettings() while the tool is on.

#include <QPointer>
#include <QVector>
#include <QWidget>

class QAbstractSpinBox;
class QFormLayout;
class QComboBox;
class QLabel;
class QPushButton;
class QVBoxLayout;
class ToolRun;
class ToolRunStrip;

class ToolParamBlock : public QWidget
{
    Q_OBJECT
public:
    /// Dynamic property of a line edit: the longest number it takes, as text, which
    /// fitControls() makes room for. Without it a validator (or none) means 12 characters.
    static constexpr const char *kNumberSample = "visivoNumberSample";
    /// What a line edit's clear button takes of its text room, in px.
    static constexpr int kClearButtonRoom = 24;
    /// The gap between a row's label and its field.
    static constexpr int kLabelGap = 8;
    /// The most a combo box asks for as its minimum width (see fitControls()).
    static constexpr int kComboMinimumCap = 240;

    explicit ToolParamBlock(QWidget *parent = nullptr);

    /// Start a titled section: the rows added next go under @p title. The title's
    /// label is returned, for a block whose heading changes with what it edits.
    QLabel *addSection(const QString &title);
    /// One "label | field" row of the current section.
    void addRow(const QString &label, QWidget *field);
    /// A line of muted, wrapped text across the block (a hint or a warning).
    QLabel *addNote(const QString &text);
    /// A widget across the block (a table, a progress line).
    void addWidget(QWidget *widget);
    /// Show or hide the "label | field" row that holds @p field (a field given to
    /// addRow(), not one nested in a row widget), label and all: for the rows only some
    /// choices of the tool use.
    void setRowVisible(QWidget *field, bool visible);
    /// Enter in @p spin presses @p button (settling the number typed first), as a dialog's
    /// default button did. A spin box passes the key on to its parent after its line edit
    /// has taken it, so a second press in the same event is dropped.
    void clickOnEnter(QAbstractSpinBox *spin, QPushButton *button);
    /// Scroll the Inspector's page (the scroll area this block is in, if any) so that the
    /// whole block is on show, or its top when it is taller than the view. For a block that
    /// opens low in a long page (an editor under a list). Queued, so the geometry is final.
    void revealInScrollArea();
    /// "from → to": two fields on one line, for a range.
    QWidget *rangeRow(QWidget *from, QWidget *to);
    /// A button at the bottom. The primary one (Compute / Apply) is the filled
    /// one; the others sit beside it. Buttons never become a dialog's default.
    QPushButton *addButton(const QString &text, bool primary = false);
    /// The status line under the buttons: what the last run did, or why it
    /// cannot run. @p error colours it as a problem.
    void setStatus(const QString &text, bool error = false);

    /// Show @p run (the tool's current run, owned by its controller) in the block: a strip
    /// under the buttons that stands in for them while the run shows, with the bar, the
    /// elapsed time and Cancel (ToolRunStrip.h). The run outlives the block, so a tool
    /// switched off and on again mid-run finds its run still on show.
    ToolRunStrip *attachRun(ToolRun *run);
    /// The strip made by attachRun(), or null.
    ToolRunStrip *runStrip() const { return m_runStrip; }

    /// Grey the tool's buttons while a run is in flight, or when the cube cannot
    /// take one. @p reason is the buttons' tooltip while @p enabled is false.
    void setRunnable(bool enabled, const QString &reason = {});

    /// Size the block's fields to what they show, so nothing is cut at the
    /// Inspector's width: a combo to its longest entry (a row too long for
    /// "label | field" drops its field under the label), a number field to its
    /// figures. Run when the block is shown; a subclass that changes what a field
    /// shows (a spin box's decimals) calls it again.
    void fitControls();

protected:
    void showEvent(QShowEvent *event) override;

private:
    void ensureButtonRow();
    /// The combo's minimum width: what it shows, up to kComboMinimumCap.
    static void fitComboMinimum(QComboBox *combo);

    QPointer<QVBoxLayout> m_card;
    QPointer<QFormLayout> m_form;   ///< the open section's rows, or null
    QPointer<QWidget> m_buttonHost;
    QPointer<QLabel> m_status;
    ToolRunStrip *m_runStrip{ nullptr };   ///< a child of this block
    QVector<QPointer<QPushButton>> m_buttons;
};

#endif   // ToolParamBlock_h
