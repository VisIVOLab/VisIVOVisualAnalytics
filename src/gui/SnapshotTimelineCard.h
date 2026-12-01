#ifndef SNAPSHOT_TIMELINE_CARD_H
#define SNAPSHOT_TIMELINE_CARD_H

#include <QFrame>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

/// The controls of a snapshot timeline: a title, a summary line, a slider over
/// the outputs and Previous / Play / Next. The particle window (#424) and the
/// cube window (#586) host the same card; each adds what is its own under it
/// (the particle window's list of unfinished outputs and its look for new
/// ones) through body(), and drives the controls through the accessors. What a
/// step does, and which outputs it may land on, is SnapshotTimelineSteps.h.
class SnapshotTimelineCard : public QFrame
{
    Q_OBJECT

public:
    /// @p cardStyle and @p headerStyle are the sidebar's (VisivoTheme).
    SnapshotTimelineCard(const QString &title, const QString &sliderToolTip,
                         const QString &cardStyle, const QString &headerStyle,
                         QWidget *parent = nullptr);

    QLabel *summary() const { return m_summary; }
    /// Acts on release only (tracking is off): dragging does not open every
    /// output it passes.
    QSlider *slider() const { return m_slider; }
    QPushButton *previous() const { return m_previous; }
    QPushButton *play() const { return m_play; }
    QPushButton *next() const { return m_next; }
    /// The card's layout, for what a window adds under the buttons.
    QVBoxLayout *body() const { return m_layout; }

private:
    QPointer<QVBoxLayout> m_layout;
    QPointer<QLabel> m_summary;
    QPointer<QSlider> m_slider;
    QPointer<QPushButton> m_previous;
    QPointer<QPushButton> m_play;
    QPointer<QPushButton> m_next;
};

#endif // SNAPSHOT_TIMELINE_CARD_H
