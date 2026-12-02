#ifndef FlowLayout_h
#define FlowLayout_h

// FlowLayout.h
// A row of controls that wraps onto the next line when the widget is narrower
// than the row, instead of clipping its last items. For the strips of buttons
// and fields that sit in a dock or a pane whose width the user decides (the PV
// diagram's footer, a tool's button row): a label must never be cut short.
//
// Header-only so a widget test can use it without the rest of the app. The
// parent has to honour height-for-width (any layout of Qt's does).

#include <QLayout>
#include <QLayoutItem>
#include <QList>
#include <QRect>
#include <QSize>
#include <QStyle>
#include <QWidget>

#include <algorithm>

class FlowLayout : public QLayout
{
public:
    explicit FlowLayout(QWidget *parent = nullptr, int hSpacing = 8, int vSpacing = 6)
        : QLayout(parent), m_hSpacing(hSpacing), m_vSpacing(vSpacing)
    {
        setContentsMargins(0, 0, 0, 0);   // the owner's frame has its own
    }

    ~FlowLayout() override
    {
        while (QLayoutItem *item = takeAt(0))
            delete item;
    }

    void addItem(QLayoutItem *item) override { m_items.append(item); }
    int count() const override { return int(m_items.size()); }
    QLayoutItem *itemAt(int index) const override
    {
        return index >= 0 && index < m_items.size() ? m_items.at(index) : nullptr;
    }
    QLayoutItem *takeAt(int index) override
    {
        return index >= 0 && index < m_items.size() ? m_items.takeAt(index) : nullptr;
    }

    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return place(QRect(0, 0, width, 0), false); }
    void setGeometry(const QRect &rect) override
    {
        QLayout::setGeometry(rect);
        place(rect, true);
    }
    QSize sizeHint() const override { return minimumSize(); }
    QSize minimumSize() const override
    {
        // One item wide: the row can be as narrow as its widest item.
        QSize size;
        for (const QLayoutItem *item : m_items)
            size = size.expandedTo(item->minimumSize());
        const QMargins m = contentsMargins();
        return size + QSize(m.left() + m.right(), m.top() + m.bottom());
    }

private:
    /// Lays the items out in @p rect (when @p apply) and returns the height used.
    int place(const QRect &rect, bool apply) const
    {
        const QMargins m = contentsMargins();
        const QRect inner = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());
        int x = inner.x();
        int y = inner.y();
        int lineHeight = 0;
        for (QLayoutItem *item : m_items) {
            if (item->isEmpty())
                continue;
            const QSize hint = item->sizeHint();
            if (x > inner.x() && x + hint.width() > inner.right() + 1) {
                x = inner.x();
                y += lineHeight + m_vSpacing;
                lineHeight = 0;
            }
            // An item wider than the line is squeezed to it, never pushed out.
            const int w = std::min(hint.width(), std::max(inner.width(), 1));
            if (apply)
                item->setGeometry(QRect(QPoint(x, y), QSize(w, hint.height())));
            x += w + m_hSpacing;
            lineHeight = std::max(lineHeight, hint.height());
        }
        return y + lineHeight - rect.y() + m.bottom();
    }

    QList<QLayoutItem *> m_items;
    int m_hSpacing;
    int m_vSpacing;
};

#endif   // FlowLayout_h
