#ifndef PANEGRID_H
#define PANEGRID_H

// PaneGrid — the 1 / 2 / 4 pane workspace the cube window built for itself and the
// particle window now uses too. It owns the CHROME of the four slots (frame with the
// active border, a header with dot, title dropdown, qualifier, a per-view control slot,
// maximise and pop-out buttons, and a host the view is mounted in), the two columns
// that arrange them, the pop-out of a pane into its own window with a placeholder in
// the grid, and the in-workspace maximise. It owns NO views: what a slot shows, which
// slot is active and what a layout change does to the views stay with the window,
// which listens to the signals below. The rules of the layout itself (which slots a
// layout shows, how it grows) are in PaneLayoutModel.h.

#include "PaneLayoutModel.h"

#include <QByteArray>
#include <QColor>
#include <QFrame>
#include <QLabel>
#include <QObject>
#include <QPointer>
#include <QSplitter>
#include <QString>
#include <QToolButton>

#include <array>
#include <functional>

class QHBoxLayout;
class QWidget;

class PaneGrid : public QObject
{
    Q_OBJECT
public:
    struct Slot
    {
        QPointer<QFrame> frame;          ///< header + view, carries the active border
        QPointer<QWidget> header;        ///< a press makes the pane active
        QPointer<QLabel> dot;            ///< active indicator
        QPointer<QToolButton> titleBtn;  ///< plain text at 1 pane, dropdown at more
        QPointer<QLabel> qualifier;      ///< mono meta text beside the title
        QPointer<QWidget> viewHost;      ///< the mounted view is reparented in here
        QHBoxLayout *viewHostLayout{ nullptr };
        QHBoxLayout *controls{ nullptr };   ///< per-view control slot in the header
        QPointer<QToolButton> maxBtn;    ///< maximise / restore
        QPointer<QToolButton> detachBtn; ///< pop out / dock back
        // The SAME frame lives temporarily in its own window while popped out; the grid
        // keeps its place with a placeholder, so the layout does not re-flow.
        QPointer<QWidget> detachedWindow;
        QPointer<QWidget> placeholder;
        QByteArray detachedGeometry;     ///< where the pop-out window was left, for a re-detach
    };

    /// Height of a pane header, pixels.
    static constexpr int kHeaderHeight = 34;

    /// The parts of one pane header: the strip the grid builds above every pane's view, and
    /// the image window builds above every panel of its one render window (its panels are
    /// viewports, not widgets, so it cannot use the grid's frames but wants the same header).
    struct HeaderParts
    {
        QWidget *header{ nullptr };
        QLabel *dot{ nullptr };
        QToolButton *titleBtn{ nullptr };
        QLabel *qualifier{ nullptr };
        QHBoxLayout *controls{ nullptr };
        QToolButton *maxBtn{ nullptr };
        QToolButton *detachBtn{ nullptr };   ///< only when asked for
    };
    /// Build a header as a child of @p parent: dot, title (dropdown to be), qualifier, a
    /// control slot, the maximise button and, with @p withDetach, the pop-out button. The
    /// caller connects the buttons.
    static HeaderParts makeHeader(QWidget *parent, bool withDetach = true);
    /// @p content wrapped so a header that is too narrow for it folds it away (a segmented
    /// toggle to a drop-down) instead of cutting its words; add the returned widget to the
    /// header's controls. The headers of makeHeader() do the folding themselves.
    static QWidget *foldable(QWidget *content);
    /// The look of a pane: brand-blue border and dot and a tinted header when @p active,
    /// near-flush otherwise; @p armed wears a thick warning border. @p frame is the pane's
    /// frame (objectName paneFrame), whose border it sets, and may be null for a header
    /// alone. A valid @p headerBase makes the header opaque in that colour (the tint over
    /// it), for a header that stands over something other than the window's background.
    static void styleChrome(QFrame *frame, QLabel *dot, QWidget *header, bool active,
                            bool armed = false, const QColor &headerBase = QColor());

    /// @p mainSplitter must be empty (horizontal): the two columns go into it.
    /// @p window owns the pop-out windows (they close with it).
    PaneGrid(QSplitter *mainSplitter, QWidget *window, QObject *parent = nullptr);
    ~PaneGrid() override;

    /// Build the four slots, and the columns unless @p installColumns is false (the
    /// window then calls installColumns() once the splitter is empty). Once.
    void build(bool installColumns = true);
    /// Put the two columns into the main splitter.
    void installColumns();

    Slot &slot(int i) { return m_slots[i]; }
    const Slot &slot(int i) const { return m_slots[i]; }
    QSplitter *mainSplitter() const { return m_main; }
    QSplitter *leftColumn() const { return m_left; }
    QSplitter *rightColumn() const { return m_right; }
    QSplitter *columnOf(int slot) const { return visivo::panes::inLeftColumn(slot) ? m_left : m_right; }

    /// Put @p w in the header of @p slot, just before the maximise button (the cube's
    /// colour-map strip, the particle panes' link toggle).
    void addHeaderWidget(int slot, QWidget *w);

    /// Called to name a pop-out window; the default is "Pane N".
    void setTitleProvider(std::function<QString(int)> provider) { m_title = std::move(provider); }

    bool isDetached(int slot) const { return m_state.isDetached(slot); }
    bool isMaximised() const { return m_state.maximised; }
    /// Move the pane's frame to its own window. False when it already is, or there is
    /// no such pane. Emits paneDetached afterwards.
    bool detach(int slot);
    /// Put a popped-out pane back where it was. Idempotent. Emits paneDocked.
    bool dock(int slot);

    /// Show only @p slot (and its column), turning its button into "restore".
    void showOnly(int slot);
    /// Undo showOnly's buttons (visibility is the layout's to reapply).
    void resetMaximiseButtons();
    /// Show the frames of @p visible and the columns that hold any.
    void applyVisibility(const std::array<bool, visivo::panes::kSlots> &visible);

    // ── The spectrum row (#843) ────────────────────────────────────────────────
    // One more pane of the grid, full width under the columns, with the chrome of a slot
    // (active border and dot, a title dropdown, a qualifier, a control slot, maximise) and a
    // close button instead of the pop-out. It is NOT one of the 1 / 2 / 4 slots: opening or
    // closing it never changes the layout above it. It sits in @p outer, a vertical splitter
    // whose first widget is the main splitter, so its height is the splitter's.

    /// Build the row's frame, header and view host into @p outer (hidden). Once.
    void buildRow(QSplitter *outer);
    /// The row's chrome, as a slot's (pop-out button included, #1025).
    const Slot &row() const { return m_row; }
    QToolButton *rowCloseButton() const { return m_rowClose; }
    void setRowVisible(bool visible);
    bool rowVisible() const { return m_row.frame && !m_row.frame->isHidden(); }
    /// The look of the row: like styleSlot, for the row's own frame and header.
    void styleRow(bool active);
    /// Fill the workspace with the row (the grid above it is hidden) or give it back; the
    /// button turns into "restore". Pure visibility, like showOnly.
    void setRowMaximised(bool on);
    bool rowMaximised() const { return m_state.rowMaximised; }
    /// Pop the row out to a window of its own, like a pane (#1025): a placeholder keeps its
    /// place under the grid, the row's own ⤵, the placeholder's Bring back or closing the
    /// window dock it back. False when it is out already, maximised or not built.
    bool detachRow();
    /// Put a popped-out row back where it was. Idempotent.
    bool dockRow();
    bool rowDetached() const { return m_state.rowDetached; }
    /// The name of the row's pop-out window and placeholder; "Spectra" by default.
    void setRowTitle(const QString &title) { m_rowTitle = title; }

    /// Pixel-equal halves for a fresh 2- or 4-pane arrangement.
    void equaliseSplits(int panes, bool stacked);

    /// The look of the active pane: brand-blue border and dot and a tinted header, the
    /// others near-flush. @p armed (a tool listens in this pane) wears a thick warning border.
    void styleSlot(int slot, bool active, bool armed = false);

    /// A press ANYWHERE in a pane (its view too, not only the header) emits
    /// headerPressed. Off by default: the cube has its own rule for idle views. The grid
    /// then watches the whole application, so views created later are covered.
    void setPressActivates(bool on);

signals:
    /// A press on a pane header: the window makes that pane active.
    void headerPressed(int slot);
    /// The ⤢ / ⤡ button: the window maximises or restores.
    void maximiseToggled(int slot);
    void paneDetached(int slot);
    void paneDocked(int slot);
    /// A press on the spectrum row's header: the window makes the row the selected pane.
    void rowPressed();
    /// The row's maximise / restore button.
    void rowMaximiseToggled();
    /// The row's close button.
    void rowCloseRequested();
    /// The row went out into a window / came back.
    void rowDetachedChanged(bool detached);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// A pop-out's stand-in in the layout: the pane's chrome with @p title and a Bring back
    /// button that calls @p bringBack.
    QWidget *makeDetachPlaceholder(const QString &title, std::function<void()> bringBack);
    /// The pop-out of a slot or of the row: swap @p s.frame for a placeholder in @p container
    /// and move it into a window of its own. @p also is a second splitter whose sizes are
    /// kept (the grid's main splitter), or null. False when the frame is not in @p container.
    bool detachFrame(Slot &s, QSplitter *container, QSplitter *also, const QString &placeholderTitle,
                     const QString &windowTitle, const QString &objectName,
                     std::function<void()> bringBack);
    /// The reverse: the frame back into the placeholder's place, the window gone.
    void dockFrame(Slot &s, QSplitter *container, QSplitter *also);

    QPointer<QSplitter> m_main;
    QPointer<QWidget> m_window;
    QPointer<QSplitter> m_left;     ///< slot 0 (top) + slot 2 (bottom)
    QPointer<QSplitter> m_right;    ///< slot 1 (top) + slot 3 (bottom)
    std::array<Slot, visivo::panes::kSlots> m_slots;
    Slot m_row;                          ///< the spectrum row's chrome
    QPointer<QToolButton> m_rowClose;
    QPointer<QSplitter> m_rowOuter;   ///< the splitter the row's frame sits in
    QString m_rowTitle{ QStringLiteral("Spectra") };
    std::function<QString(int)> m_title;
    visivo::panes::GridState m_state;
    bool m_pressActivates{ false };
};

#endif // PANEGRID_H
