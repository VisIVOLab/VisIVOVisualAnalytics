#ifndef ElidedLabel_h
#define ElidedLabel_h

#include <QLabel>
#include <QPainter>
#include <QStyle>

// ---------------------------------------------------------------------------
// ElidedLabel — a one-line label that gives way when its row is short of room.
//
// It keeps the full text and asks the layout for the room the full text needs
// (so it grows back when the window does), but it can be squeezed down to
// nothing, and paints the text elided to whatever it was given. A QLabel on its
// own refuses to be narrower than its text and would push the whole row, and
// the window above it, wider. ElideOnResize.h solves the same problem for
// labels that are happy with their elided width as their preferred one; this
// one is for a hint that should always want its full text.
// ---------------------------------------------------------------------------

class ElidedLabel : public QLabel
{
public:
    explicit ElidedLabel(QWidget *parent = nullptr, Qt::TextElideMode mode = Qt::ElideRight)
        : QLabel(parent), m_mode(mode)
    {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    }

    QSize minimumSizeHint() const override
    {
        return QSize(0, QLabel::minimumSizeHint().height());
    }

    /// Show the text only if it fits whole; otherwise show nothing rather than a stump.
    void setWholeOrNothing(bool on)
    {
        m_wholeOrNothing = on;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QRect r = contentsRect();
        const QString shown = fontMetrics().elidedText(text(), m_mode, r.width());
        // A hint cut to "c…" says nothing: when the text does not fit whole, paint no hint at
        // all (the tooltip still has it). Room for nothing but the ellipsis is dropped the
        // same way for a label that is happy to be elided.
        if (m_wholeOrNothing && shown != text())
            return;
        if (text().size() > 1 && shown.size() <= 1)
            return;
        // The label's own palette, as QLabel draws it (the style sheet sets the colour).
        style()->drawItemText(&p, r, int(alignment()) | Qt::AlignVCenter, palette(), isEnabled(),
                              shown, foregroundRole());
    }

private:
    Qt::TextElideMode m_mode;
    bool m_wholeOrNothing = false;
};

// ShrinkableRow — a row of controls that may be clipped rather than widen its parent.
//
// The controls keep their own minimum widths, so the row's layout would report their sum as
// the least the window may be. A toolbar that is only a plain layout (PaneToolbar) passes
// that up to the window. This row reports no minimum width, so the window decides how
// narrow it gets and the right-hand end of the row is cut off instead.
class ShrinkableRow : public QWidget
{
public:
    using QWidget::QWidget;

    QSize minimumSizeHint() const override
    {
        return QSize(0, QWidget::minimumSizeHint().height());
    }
};

#endif // ElidedLabel_h
