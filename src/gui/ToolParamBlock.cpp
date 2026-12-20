#include "ToolParamBlock.h"

#include "ToolRunStrip.h"
#include "theme/VisivoTheme.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShowEvent>
#include <QSizePolicy>
#include <QSpinBox>
#include <QTimer>
#include <QValidator>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

using namespace Qt::StringLiterals;

ToolParamBlock::ToolParamBlock(QWidget *parent)
    : QWidget(parent)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    // No title of its own: the Parameters tab captions the block with the tool's
    // name, so a second one here would only repeat it.
    auto *card = new QFrame(this);
    card->setStyleSheet(VisivoTheme::sidebarCardStyleSheet());
    m_card = new QVBoxLayout(card);
    m_card->setContentsMargins(8, 8, 8, 8);
    m_card->setSpacing(6);
    outer->addWidget(card);
}

QLabel *ToolParamBlock::addSection(const QString &title)
{
    QLabel *label = VisivoTheme::makeSectionLabel(title);
    m_card->addWidget(label);
    m_form = nullptr;   // the next row opens the section's form
    return label;
}

void ToolParamBlock::setRowVisible(QWidget *field, bool visible)
{
    // The rows of a section are one form each, among the card's items.
    for (int i = 0; i < m_card->count(); ++i) {
        auto *form = qobject_cast<QFormLayout *>(m_card->itemAt(i)->layout());
        if (!form)
            continue;
        int row = -1;
        QFormLayout::ItemRole role;
        form->getWidgetPosition(field, &row, &role);
        if (row >= 0) {
            form->setRowVisible(row, visible);
            return;
        }
    }
}

void ToolParamBlock::addRow(const QString &label, QWidget *field)
{
    if (!m_form) {
        m_form = new QFormLayout;
        m_form->setContentsMargins(0, 0, 0, 0);
        // The gap between label and field is the label's own right margin (below),
        // not the form's spacing: QFormLayout leaves the spacing out when it decides
        // whether "label | field" fits, and a field that only just fits beside its
        // label was drawn that many pixels past the card's edge.
        m_form->setHorizontalSpacing(0);
        m_form->setVerticalSpacing(4);
        m_form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        // A field too wide for "label | field" goes under its label, whole,
        // rather than past the card's edge (the page never scrolls sideways).
        m_form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        m_card->addLayout(m_form);
    }
    // The page is given the viewport's width whatever a long item asks for, so a
    // field may ask for what it shows; fitControls() sizes it to that.
    field->setSizePolicy(QSizePolicy::Expanding, field->sizePolicy().verticalPolicy());
    // No label: the field takes the whole row. Left in the field column it had the
    // label column's width less (a check box's text was cut at some Inspector
    // widths) and the column was empty beside it.
    if (label.isEmpty())
        m_form->addRow(field);
    else {
        m_form->addRow(label, field);
        if (auto *caption = qobject_cast<QLabel *>(m_form->labelForField(field)))
            caption->setContentsMargins(0, 0, kLabelGap, 0);
    }
}

QLabel *ToolParamBlock::addNote(const QString &text)
{
    auto *note = new QLabel(text);
    note->setWordWrap(true);
    note->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    m_card->addWidget(note);
    m_form = nullptr;
    return note;
}

void ToolParamBlock::addWidget(QWidget *widget)
{
    m_card->addWidget(widget);
    m_form = nullptr;
}

void ToolParamBlock::clickOnEnter(QAbstractSpinBox *spin, QPushButton *button)
{
    QLineEdit *edit = spin->findChild<QLineEdit *>();
    if (!edit)
        return;
    auto pending = std::make_shared<bool>(false);
    connect(edit, &QLineEdit::returnPressed, button, [spin, button, pending]() {
        spin->interpretText();
        if (*pending)
            return;
        *pending = true;
        QTimer::singleShot(0, button, [button, pending]() {
            *pending = false;
            button->click();
        });
    });
}

void ToolParamBlock::revealInScrollArea()
{
    // Twice: the page is laid out when the loop is back, and its scroll range is updated
    // after that; the second pass takes the range the first one did not yet have.
    const QPointer<ToolParamBlock> self(this);
    const auto scroll = [self]() {
        if (!self || !self->isVisible())
            return;
        QScrollArea *area = nullptr;
        for (QWidget *w = self->parentWidget(); w && !area; w = w->parentWidget())
            area = qobject_cast<QScrollArea *>(w);
        if (!area || !area->widget())
            return;
        if (QLayout *layout = area->widget()->layout())
            layout->activate();
        const int top = self->mapTo(area->widget(), QPoint(0, 0)).y();
        const int view = area->viewport()->height();
        QScrollBar *bar = area->verticalScrollBar();
        int value = bar->value();
        if (self->height() >= view || top < value)
            value = top;                                // the top, when it cannot all show
        else if (top + self->height() > value + view)
            value = top + self->height() - view;        // just far enough to show the end
        bar->setValue(value);
    };
    QTimer::singleShot(0, this, scroll);
    QTimer::singleShot(50, this, scroll);
}

QWidget *ToolParamBlock::rangeRow(QWidget *from, QWidget *to)
{
    auto *row = new QWidget;
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    layout->addWidget(from, 1);
    auto *arrow = new QLabel(u"→"_s, row);
    arrow->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    layout->addWidget(arrow);
    layout->addWidget(to, 1);
    return row;
}

void ToolParamBlock::ensureButtonRow()
{
    if (m_buttonHost)
        return;
    m_buttonHost = new QWidget;
    auto *layout = new QHBoxLayout(m_buttonHost);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    m_card->addWidget(m_buttonHost);
    m_status = new QLabel;
    m_status->setWordWrap(true);
    m_status->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    m_status->hide();
    m_card->addWidget(m_status);
    m_form = nullptr;
}

QPushButton *ToolParamBlock::addButton(const QString &text, bool primary)
{
    ensureButtonRow();
    QPushButton *button = primary ? VisivoTheme::makePrimaryButton(text, m_buttonHost)
                                  : VisivoTheme::makeSecondaryButton(text, m_buttonHost);
    button->setAutoDefault(false);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    qobject_cast<QHBoxLayout *>(m_buttonHost->layout())->addWidget(button);
    m_buttons.append(button);
    return button;
}

ToolRunStrip *ToolParamBlock::attachRun(ToolRun *run)
{
    ensureButtonRow();
    if (!m_runStrip) {
        m_runStrip = new ToolRunStrip(this);
        m_runStrip->replaceWhileShown(m_buttonHost);
        // Right under the buttons it replaces, above the status line.
        const int at = m_card->indexOf(m_buttonHost);
        m_card->insertWidget(at + 1, m_runStrip);
    }
    m_runStrip->attach(run, ToolRunStrip::Role::Primary);
    return m_runStrip;
}

void ToolParamBlock::setStatus(const QString &text, bool error)
{
    ensureButtonRow();
    m_status->setStyleSheet(error ? u"QLabel { color: #d9534f; font-size: 10px; }"_s
                                  : VisivoTheme::infoKeyStyleSheet());
    m_status->setText(text);
    m_status->setVisible(!text.isEmpty());
}

void ToolParamBlock::setRunnable(bool enabled, const QString &reason)
{
    for (const auto &button : std::as_const(m_buttons)) {
        if (!button)
            continue;
        button->setEnabled(enabled);
        button->setToolTip(enabled ? QString() : reason);
    }
}

void ToolParamBlock::showEvent(QShowEvent *event)
{
    fitControls();
    QWidget::showEvent(event);
}

void ToolParamBlock::fitComboMinimum(QComboBox *combo)
{
    // The form decides whether "label | combo" fits from the combo's MINIMUM
    // width, which for a combo left like this is a few characters: the row stayed
    // on one line, the combo got what the (wider) label column left it and its
    // text was elided ("FWHM, Gaussian fit (slow") over a stretch of Inspector
    // widths. With the minimum at what it shows, the row wraps instead. Capped, so
    // a very long entry elides rather than push past the card.
    combo->ensurePolished();
    combo->setMinimumWidth(0);
    combo->setMinimumWidth(std::min(combo->sizeHint().width(), kComboMinimumCap));
}

void ToolParamBlock::fitControls()
{
    // The Inspector is a fixed 320 px column whose page is given the viewport's
    // width whatever the controls inside ask for, so a control wider than the
    // column is clipped, not scrolled to. What was cut: a combo shrunk to ten
    // characters, a number field left at the minimum width a style gives an
    // empty one. Here each asks for what it shows; QFormLayout (wrap long rows)
    // then moves a field that does not fit beside its label to a row of its own.
    ensurePolished();
    for (QComboBox *combo : findChildren<QComboBox *>()) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        combo->setMinimumContentsLength(0);
        fitComboMinimum(combo);
        // A combo filled once the block is on screen (a list the backend answers)
        // is measured again when its items change.
        if (!combo->property("visivoComboWatched").toBool()) {
            combo->setProperty("visivoComboWatched", true);
            const auto refit = [this, combo]() { fitComboMinimum(combo); };
            connect(combo->model(), &QAbstractItemModel::rowsInserted, combo, refit);
            connect(combo->model(), &QAbstractItemModel::rowsRemoved, combo, refit);
            connect(combo->model(), &QAbstractItemModel::modelReset, combo, refit);
            connect(combo->model(), &QAbstractItemModel::dataChanged, combo, refit);
        }
    }
    for (QLineEdit *edit : findChildren<QLineEdit *>()) {
        // A spin box's or a combo's editor is sized by its owner.
        if (qobject_cast<QAbstractSpinBox *>(edit->parentWidget())
            || qobject_cast<QComboBox *>(edit->parentWidget()))
            continue;
        edit->ensurePolished();
        const QFontMetrics fm(edit->font());
        // What the field has to show: its placeholder, and for a number field the
        // longest number it takes ("-1.23457e-10" is as long as a six-figure value
        // gets; a block may name another with the kNumberSample property).
        int shown = fm.horizontalAdvance(edit->placeholderText());
        const QString sample = edit->property(kNumberSample).toString();
        if (!sample.isEmpty())
            shown = std::max(shown, fm.horizontalAdvance(sample));
        else if (qobject_cast<const QDoubleValidator *>(edit->validator())
                 || qobject_cast<const QIntValidator *>(edit->validator()))
            shown = std::max(shown, fm.horizontalAdvance(u"-1.23457e-10"_s));
        if (shown == 0)
            continue;
        // QLineEdit::sizeHint() is 17 "x" plus the style's frame and padding,
        // so what is left after the 17 is the chrome around any text; the clear
        // button takes its own room inside the box.
        const int chrome = edit->sizeHint().width() - 17 * fm.horizontalAdvance(u'x')
                + (edit->isClearButtonEnabled() ? kClearButtonRoom : 0);
        edit->setMinimumWidth(chrome + shown);
    }
    for (QPushButton *button : findChildren<QPushButton *>()) {
        // Never squeezed below its text: a row of buttons too wide for the
        // column wraps (or the form moves it under its label) instead of
        // cutting a caption. Measured here, in the block's own style.
        button->ensurePolished();
        button->setMinimumWidth(0);
        button->setMinimumWidth(button->sizeHint().width());
    }
    for (QAbstractSpinBox *spin : findChildren<QAbstractSpinBox *>()) {
        // A spin box in a table cell is sized by its column; a minimum width here
        // made it wider than the cell, and the table clipped its arrows.
        if (qobject_cast<QAbstractItemView *>(spin->parentWidget()
                                                      ? spin->parentWidget()->parentWidget()
                                                      : nullptr))
            continue;
        spin->ensurePolished();
        // The chrome (frame, padding, the two arrows) is what a box showing one
        // number asks for over that number.
        QSpinBox probe(spin->parentWidget());
        probe.setAttribute(Qt::WA_DontShowOnScreen);
        probe.setRange(0, 0);
        probe.ensurePolished();
        const QFontMetrics fm(spin->font());
        const int chrome = probe.sizeHint().width() - fm.horizontalAdvance(u"0 "_s);
        // The current text and two figures more: the value may grow as it is edited.
        spin->setMinimumWidth(chrome + fm.horizontalAdvance(spin->text() + u"00 "_s));
    }
}
