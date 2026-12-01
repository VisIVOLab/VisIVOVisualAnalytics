#pragma once

// The widgets both docks are made of (issue #684): the collapsible section
// header and the label-column / value-column row. The left dock (Session Data,
// display adjustment) and the right one (Inspector: information and analysis)
// build their sections and rows with these and nothing else, so they read as one
// application: the same header, the same row height, the same label column.
// The measures are in DockRowLayout.h.

#include <QString>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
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

/// One row: the key in the label column, the value in the value column. Every
/// row has the same label column, so the values of a section line up. A label or
/// a read-only line edit is shown right-aligned at the column's edge; an
/// editable control (combo box, field, composite) fills the column.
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
