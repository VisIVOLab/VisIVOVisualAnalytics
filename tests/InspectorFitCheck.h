#pragma once

// InspectorFitCheck.h
// The measurable proxy for "no truncated labels in the Inspector" (issue #685).
// The Parameters tab is a QScrollArea that never scrolls sideways and gives its
// page the viewport's width whatever the controls ask for, so a control that
// needs more than the column gets is clipped, not reached. InspectorHost builds
// that same scroll area around a tool block, at the width the block really has
// in the Inspector, and clippedControls() lists what does not fit in it:
//   - a label that cannot wrap and is wider than its box, or a wrapped one whose
//     box is shorter than its text;
//   - a button, check box or combo whose size hint is wider than its box;
//   - a line edit or spin box whose text (or placeholder) is wider than its field;
//   - a table with a column cut, a header text cut, or a scroll bar;
//   - any control that reaches past the block's right edge.
// A process of its own links it: it needs QtWidgets, which VisIVOTests does not.

#include "ToolParamBlock.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QFontMetrics>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QStringList>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QTableView>
#include <QVBoxLayout>

#include <algorithm>

namespace InspectorFit {

// The Inspector is 320 px wide at its narrowest and its default (the dock's
// minimum is its opening width); its Parameters page sits in a tab, a scroll
// area and the page's own 4 px margins, which leaves a tool block about this wide.
// Measured on the real window: the block's card is 265 px wide.
constexpr int kBlockWidth = 264;
constexpr int kPageMargin = 4;
// The card's content margin (ToolParamBlock): controls end this far inside the block.
constexpr int kCardInset = 8;

class InspectorHost : public QScrollArea
{
public:
    explicit InspectorHost(QWidget *block, int blockWidth = kBlockWidth)
    {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        // Tall enough that the page does not scroll: the scroll bar is not what
        // is being measured, and the real one takes room the card does not lose.
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto *page = new QWidget;
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(kPageMargin, 8, kPageMargin, 4);
        layout->addWidget(block);
        layout->addStretch(1);
        // As InspectorPanel's fitPageToViewportWidth(): the page takes no minimum
        // width from what is in it.
        page->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setWidget(page);
        resize(blockWidth + 2 * kPageMargin, 3000);
    }
};

inline QString nameOf(const QWidget *w)
{
    QString text;
    if (const auto *l = qobject_cast<const QLabel *>(w))
        text = l->text();
    else if (const auto *b = qobject_cast<const QAbstractButton *>(w))
        text = b->text();
    else if (const auto *c = qobject_cast<const QComboBox *>(w))
        text = c->currentText();
    else if (const auto *e = qobject_cast<const QLineEdit *>(w))
        text = e->text().isEmpty() ? e->placeholderText() : e->text();
    return QStringLiteral("%1 \"%2\"").arg(QString::fromLatin1(w->metaObject()->className()),
                                           text.left(40));
}

/// The width the widest cell of column \a column asks for: its text in the
/// cell's own font (FontRole), with the cell's margin, and the room of a check
/// box or an icon when it has one. A cell that holds a widget (setIndexWidget)
/// is not measured here: the widget is checked as a control of its own.
inline int cellTextWidth(const QTableView *table, int column)
{
    const QStyle *style = table->style();
    const int margin = 2 * (style->pixelMetric(QStyle::PM_FocusFrameHMargin) + 1);
    int widest = 0;
    for (int row = 0; row < table->model()->rowCount(); ++row) {
        const QModelIndex index = table->model()->index(row, column);
        if (table->indexWidget(index))
            continue;
        const QString text = index.data(Qt::DisplayRole).toString();
        const bool checked = index.data(Qt::CheckStateRole).isValid();
        const bool icon = index.data(Qt::DecorationRole).isValid();
        if (text.isEmpty() && !checked && !icon)
            continue;
        // A partial font (bold only) is completed from the table's, as the delegate does.
        const QVariant fontData = index.data(Qt::FontRole);
        const QFontMetrics fm(fontData.isValid() ? qvariant_cast<QFont>(fontData).resolve(table->font())
                                                 : table->font());
        int w = (text.isEmpty() ? 0 : fm.horizontalAdvance(text)) + margin;
        if (checked)
            w += style->pixelMetric(QStyle::PM_IndicatorWidth) + style->pixelMetric(QStyle::PM_CheckBoxLabelSpacing);
        if (icon) {
            // An unset icon size is the style's small icon, as the view draws it.
            const int side = table->iconSize().isValid() ? table->iconSize().width()
                                                         : style->pixelMetric(QStyle::PM_SmallIconSize);
            w += side + style->pixelMetric(QStyle::PM_FocusFrameHMargin) + 1;
        }
        widest = std::max(widest, w);
    }
    return widest;
}

/// What of the block's controls is cut at the block's current width. @p insideCard also
/// flags a field, combo or button whose right side is on the card's border (within
/// kCardInset of the block's edge): a block built to the card's width asks for it.
/// The host has to be shown and laid out.
inline QStringList clippedControls(QWidget *block, bool insideCard = false)
{
    QStringList out;
    const QRect blockRect = block->rect();
    const auto add = [&](const QWidget *w, const QString &why) {
        out << QStringLiteral("%1: %2").arg(nameOf(w), why);
    };
    const auto widthOf = [](const QFontMetrics &fm, const QString &text) {
        int w = 0;
        for (const QString &line : text.split(QLatin1Char('\n')))
            w = std::max(w, fm.horizontalAdvance(line));
        return w;
    };

    for (QWidget *w : block->findChildren<QWidget *>()) {
        if (!w->isVisibleTo(block))
            continue;

        // Past the block's right edge: nobody can reach it. The widgets of a
        // table's own viewport and headers are the table's business.
        QWidget *p = w->parentWidget();
        const QAbstractItemView *table = nullptr;
        for (; p && p != block; p = p->parentWidget())
            if ((table = qobject_cast<QAbstractItemView *>(p)))
                break;
        if (!table) {
            const QRect r(w->mapTo(block, QPoint(0, 0)), w->size());
            if (r.right() > blockRect.right())
                add(w, QStringLiteral("reaches %1 px past the block").arg(r.right() - blockRect.right()));
            else if (insideCard && r.right() > blockRect.right() - kCardInset
                     && (qobject_cast<const QAbstractSpinBox *>(w) || qobject_cast<const QComboBox *>(w)
                         || qobject_cast<const QLineEdit *>(w) || qobject_cast<const QAbstractButton *>(w)))
                // Inside the block but over the card's edge: a control's right side is drawn
                // on the card's border, which reads as an overflow.
                add(w, QStringLiteral("reaches %1 px past the card's inner edge")
                               .arg(r.right() - (blockRect.right() - kCardInset)));
        } else if (w->parentWidget() == table->viewport()) {
            // A cell's widget (a spin box in the Opacity column): the table clips
            // it to its viewport, so one that asks for more than its cell is cut
            // there, arrows and all, even though it is inside the block.
            const QRect r(w->mapTo(table->viewport(), QPoint(0, 0)), w->size());
            if (r.right() > table->viewport()->rect().right())
                add(w, QStringLiteral("cell widget reaches %1 px past the table")
                               .arg(r.right() - table->viewport()->rect().right()));
        }

        if (const auto *label = qobject_cast<const QLabel *>(w)) {
            if (label->text().isEmpty())
                continue;
            if (label->wordWrap()) {
                if (label->height() + 1 < label->heightForWidth(label->width()))
                    add(w, QStringLiteral("wrapped text taller than its box"));
            } else if (label->sizeHint().width() > label->width()) {
                add(w, QStringLiteral("hint %1 px, box %2 px")
                               .arg(label->sizeHint().width()).arg(label->width()));
            }
        } else if (const auto *button = qobject_cast<const QAbstractButton *>(w)) {
            if (!button->text().isEmpty() && button->sizeHint().width() > button->width())
                add(w, QStringLiteral("hint %1 px, box %2 px")
                               .arg(button->sizeHint().width()).arg(button->width()));
        } else if (const auto *combo = qobject_cast<const QComboBox *>(w)) {
            if (combo->sizeHint().width() > combo->width())
                add(w, QStringLiteral("hint %1 px, box %2 px")
                               .arg(combo->sizeHint().width()).arg(combo->width()));
            // The size hint is what the combo asks for, not what it draws: the
            // style (and the application's style sheet) may leave the text less
            // room than the hint assumed, and the text is then elided ("FWHM,
            // Gaussian fit (slow") whatever the hint says. So each choice is
            // measured against the room the style gives the text of this very box.
            QStyleOptionComboBox opt;
            opt.initFrom(combo);
            opt.editable = combo->isEditable();
            opt.frame = combo->hasFrame();
            const QRect field = combo->style()->subControlRect(
                    QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, combo);
            const QFontMetrics fm(combo->font());
            for (int i = 0; i < combo->count(); ++i)
                if (fm.horizontalAdvance(combo->itemText(i)) > field.width())
                    add(w, QStringLiteral("choice \"%1\" %2 px, room for the text %3 px")
                                   .arg(combo->itemText(i))
                                   .arg(fm.horizontalAdvance(combo->itemText(i)))
                                   .arg(field.width()));
        } else if (const auto *spin = qobject_cast<const QAbstractSpinBox *>(w)) {
            const QLineEdit *edit = spin->findChild<QLineEdit *>();
            const QFontMetrics fm(spin->font());
            if (edit && widthOf(fm, spin->text()) + 2 > edit->width())
                add(w, QStringLiteral("text \"%1\" %2 px, field %3 px")
                               .arg(spin->text()).arg(widthOf(fm, spin->text())).arg(edit->width()));
        } else if (const auto *edit = qobject_cast<const QLineEdit *>(w)) {
            if (qobject_cast<QAbstractSpinBox *>(edit->parentWidget())
                || qobject_cast<QComboBox *>(edit->parentWidget()))
                continue;
            const QFontMetrics fm(edit->font());
            // What is left of the box once the style's frame and padding are taken:
            // QLineEdit's size hint is 17 "x" plus exactly that.
            const int chrome = edit->sizeHint().width() - 17 * fm.horizontalAdvance(QLatin1Char('x'));
            // The clear button is drawn over the text once there is some.
            const int clear = edit->isClearButtonEnabled() && !edit->text().isEmpty()
                    ? ToolParamBlock::kClearButtonRoom : 0;
            const int room = edit->width() - chrome - clear;
            const QString shown = edit->text().isEmpty() ? edit->placeholderText() : edit->text();
            if (widthOf(fm, shown) > room)
                add(w, QStringLiteral("text %1 px, room %2 px").arg(widthOf(fm, shown)).arg(room));
        } else if (const auto *table = qobject_cast<const QTableView *>(w)) {
            const QHeaderView *header = table->horizontalHeader();
            int sum = 0;
            for (int i = 0; i < header->count(); ++i) {
                sum += header->sectionSize(i);
                if (header->sectionSize(i) < header->sectionSizeHint(i))
                    add(w, QStringLiteral("column %1 is %2 px, its content needs %3 px")
                                   .arg(i).arg(header->sectionSize(i)).arg(header->sectionSizeHint(i)));
                // The header's hint is its caption's; the cells' text is what a
                // narrow column elides ("10:21:57...").
                else if (const int need = cellTextWidth(table, i); need > header->sectionSize(i))
                    add(w, QStringLiteral("column %1 is %2 px, its cells need %3 px")
                                   .arg(i).arg(header->sectionSize(i)).arg(need));
            }
            if (sum > table->viewport()->width())
                add(w, QStringLiteral("columns %1 px, viewport %2 px")
                               .arg(sum).arg(table->viewport()->width()));
            if (table->horizontalScrollBar()->isVisible())
                add(w, QStringLiteral("horizontal scroll bar"));
        }
    }
    return out;
}

}   // namespace InspectorFit
