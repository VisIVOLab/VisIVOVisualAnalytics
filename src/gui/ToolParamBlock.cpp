#include "ToolParamBlock.h"

#include "theme/VisivoTheme.h"

#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSizePolicy>
#include <QVBoxLayout>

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

void ToolParamBlock::addSection(const QString &title)
{
    m_card->addWidget(VisivoTheme::makeSectionLabel(title));
    m_form = nullptr;   // the next row opens the section's form
}

void ToolParamBlock::addRow(const QString &label, QWidget *field)
{
    if (!m_form) {
        m_form = new QFormLayout;
        m_form->setContentsMargins(0, 0, 0, 0);
        m_form->setHorizontalSpacing(8);
        m_form->setVerticalSpacing(4);
        m_form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        m_card->addLayout(m_form);
    }
    // A long item must not set the width of the Inspector.
    field->setSizePolicy(QSizePolicy::Expanding, field->sizePolicy().verticalPolicy());
    m_form->addRow(label, field);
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
