#include "SnapshotTimelineCard.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

SnapshotTimelineCard::SnapshotTimelineCard(const QString &title, const QString &sliderToolTip,
                                           const QString &cardStyle, const QString &headerStyle,
                                           QWidget *parent)
    : QFrame(parent)
{
    if (!cardStyle.isEmpty())
        setStyleSheet(cardStyle);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);
    m_layout = layout;

    // A host that captions the card itself (the cube window's Inspector) leaves
    // the title empty.
    if (!title.isEmpty()) {
        auto *header = new QLabel(title, this);
        header->setStyleSheet(headerStyle);
        layout->addWidget(header);
    }

    m_summary = new QLabel(this);
    m_summary->setWordWrap(true);
    layout->addWidget(m_summary);

    m_slider = new QSlider(Qt::Horizontal, this);
    m_slider->setTracking(false);
    m_slider->setToolTip(sliderToolTip);
    layout->addWidget(m_slider);

    auto *buttons = new QHBoxLayout;
    m_previous = new QPushButton(QStringLiteral("Previous"), this);
    m_play = new QPushButton(QStringLiteral("Play"), this);
    m_next = new QPushButton(QStringLiteral("Next"), this);
    buttons->addWidget(m_previous);
    buttons->addWidget(m_play);
    buttons->addWidget(m_next);
    layout->addLayout(buttons);
}
