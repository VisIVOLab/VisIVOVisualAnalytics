#pragma once

// The widgets both docks are made of (issue #684): the collapsible section
// header and the label-column / value-column row. The left dock (Session Data,
// display adjustment) and the right one (Inspector: information and analysis)
// build their sections and rows with these and nothing else, so they read as one
// application: the same header, the same row height, the same label column.
// The measures are in DockRowLayout.h.

#include <QString>
#include <QWidget>

class QAbstractButton;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace visivo::dock {

/// A section of a dock: a header that collapses and expands its content, and
/// optionally a rule under it. The content is a QVBoxLayout of rows.
class CollapsibleSection : public QWidget
{
    Q_OBJECT
public:
    explicit CollapsibleSection(const QString &title, bool expanded = true, bool divider = true,
                                QWidget *parent = nullptr);

    QVBoxLayout *contentLayout() const { return m_contentLayout; }
    QWidget *content() const { return m_content; }
    QPushButton *header() const { return m_header; }

    /// The title without the glyph. Setting it keeps the glyph in step with the
    /// state, so a window that renames its section (the display section follows
    /// the active pane) never has to know about collapse.
    QString title() const { return m_title; }
    void setTitle(const QString &title);

    bool isExpanded() const;
    void setExpanded(bool expanded);

signals:
    void expandedChanged(bool expanded);

private:
    QPushButton *m_header{ nullptr };
    QWidget *m_content{ nullptr };
    QVBoxLayout *m_contentLayout{ nullptr };
    QString m_title;
};

/// Look of a value shown as text (monospace, right-aligned, elided to the room
/// its row gives it, the whole text in the tooltip). A long path or session id
/// must not widen the dock, so the label may shrink to nothing and elides.
void styleValueLabel(QLabel *label, const QString &value);

/// The CSS of a read-only line edit that is made to read as a value (the cube's
/// statistics): no frame, no padding, so it ends at the same edge as a label.
QString flatValueCss();

/// A dock never scrolls sideways: a control that does not fit would sit beyond
/// the right edge where nobody can reach it. The scroll area gives @p page the
/// viewport's width whatever the page's own minimum, and the controls inside
/// shrink to it (see fitControlsToColumn). Call it once the page is made,
/// before it is set on the scroll area. The left dock's column and the
/// Inspector's three pages are hosted this way.
void fitPageToViewportWidth(QScrollArea *scroll, QWidget *page);

/// The scrolling column the left dock hosts its pages in: a frameless scroll
/// area over a page with a QVBoxLayout (returned in @p contentLayout, a trailing
/// stretch already in it, so a section goes in before the last item), fitted to
/// the viewport as fitPageToViewportWidth() says.
QScrollArea *makeDockColumn(QWidget *parent, QVBoxLayout **contentLayout);

/// Gives @p to the scroll position @p from has now, 0 included: the column of a window that
/// replaces another one (a series step, #1141). Put in once, after what is already queued (a
/// window shown only now is not laid out yet), as far down as the content of @p to goes, over
/// whatever moved it until then. Nothing stays connected: a later scroll is left alone.
void carryColumnScroll(const QScrollArea *from, QScrollArea *to);

/// Lets the combo boxes, spin boxes, line edits and forms inside @p w shrink to
/// a dock column and gives them the compact field both docks share (height,
/// padding, font). makeKeyValueRow() applies it to every row it builds, and
/// WorkspaceChrome::fitControlsToColumn() is this function.
void fitControlsToColumn(QWidget *w);

/// A colour-map combo that shows its names whole (the longest of the curated
/// maps, an icon and the arrow) instead of the four characters a dock field is
/// shrunk to. One function for the cube, the image and the particle windows.
void styleColourMapCombo(QComboBox *combo);

/// The style of a small action that sits beside a field ("Edit", "Levels...",
/// "Cube range"): text only, the brand colour, 11 px.
void styleLinkButton(QAbstractButton *button);

/// A field with a small action to its right (a colour map and its Edit): the
/// field takes the room, the action its own width. The result is a value for
/// makeKeyValueRow(), which owns both widgets.
QWidget *makeValueWithAction(QWidget *field, QWidget *action, QWidget *parent = nullptr);

/// Two fields of the same width side by side (the Clip minimum and maximum).
QWidget *makeValuePair(QWidget *first, QWidget *second, QWidget *parent = nullptr);

/// A row that is not label/value: a check box with an optional action to its
/// right. It has the row height of the rest of the dock; the check box keeps
/// its whole text and the action its width.
QWidget *makeCheckRow(QWidget *check, QWidget *action = nullptr, QWidget *parent = nullptr);

/// The narrowest a value widget can be laid out in a row: its layout's minimum
/// for a composite, else what a layout would take (its explicit minimum width, or
/// its minimum size hint). A text value, which elides, needs none.
int valueMinWidth(const QWidget *value);

/// One row: the key in the label column, the value in the value column. Every
/// row has the same label column, so the values of a section line up. A label or
/// a read-only line edit is shown right-aligned at the column's edge; an
/// editable control (combo box, field, composite) fills the column.
/// A value whose own minimum does not fit beside the label (dropsUnderLabel) goes
/// under it, full width, and comes back beside it when the row is widened; the
/// row then carries the property "dockStacked". One rule for every row of both
/// docks, so no value is cut or pushes the dock wider.
/// @p value is re-parented to the row; the row is returned unparented.
QWidget *makeKeyValueRow(const QString &key, QWidget *value, QWidget *parent = nullptr);

/// The same, for a value that is just text.
QWidget *makeKeyValueRow(const QString &key, const QString &value, QWidget *parent = nullptr);

/// The row makeKeyValueRow() put @p value in; null when @p value is not in one.
/// A window that shows, greys or renames a control by its mode asks the row, not
/// the control: hiding only the control left its label behind (what QFormLayout's
/// setRowVisible / labelForField did for the forms these rows replace).
QWidget *keyValueRowOf(QWidget *value);

/// Show or hide the whole row of @p value; a widget that is not in such a row
/// (a block laid out by hand) is shown or hidden itself.
void setRowVisible(QWidget *value, bool visible);

/// Enable or disable the row of @p value, its label with it.
void setRowEnabled(QWidget *value, bool enabled);

/// Rename the row of @p value (the label column's text, whole in the tooltip).
void setRowKey(QWidget *value, const QString &key);

}   // namespace visivo::dock
