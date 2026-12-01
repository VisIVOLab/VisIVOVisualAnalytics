#include "ColourBarColumn.h"

#include "ColourBarLayout.h"
#include "VolumeColorbar.h"

#include <QChildEvent>
#include <QFontInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLayout>
#include <QPainter>
#include <QSplitter>

#include <algorithm>

ColourBarColumn::ColourBarColumn(QWidget *parent)
    : QWidget(parent)
{
    setFixedWidth(0);
    setVisible(false);
}

ColourBarColumn *ColourBarColumn::wrap(QWidget *content)
{
    QWidget *parent = content->parentWidget();
    const bool hidden = content->isHidden();
    auto *host = new QWidget(parent);
    host->setObjectName(QStringLiteral("colourBarHost"));
    // The host takes the content's place before the content moves into it: a
    // widget that changes parent leaves its layout item.
    if (auto *splitter = qobject_cast<QSplitter *>(parent)) {
        const int index = splitter->indexOf(content);
        const QList<int> sizes = splitter->sizes();
        splitter->insertWidget(index, host);
        splitter->setSizes(sizes);
    } else if (parent && parent->layout()) {
        parent->layout()->replaceWidget(content, host);
    }
    auto *row = new QHBoxLayout(host);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    auto *column = new ColourBarColumn(host);
    row->addWidget(content, 1);
    row->addWidget(column, 0);
    content->setVisible(!hidden);
    return column;
}

void ColourBarColumn::setBackground(const QColor &colour)
{
    if (colour == m_background)
        return;
    m_background = colour;
    update();
}

bool ColourBarColumn::eventFilter(QObject *obj, QEvent *event)
{
    switch (event->type()) {
    case QEvent::ShowToParent:   // delivered also while the column itself is hidden
    case QEvent::HideToParent:
    case QEvent::Resize:
        if (obj != this && obj->parent() == this)
            refit();
        break;
    default:
        break;
    }
    return QWidget::eventFilter(obj, event);
}

void ColourBarColumn::childEvent(QChildEvent *event)
{
    if (event->added() && event->child()->isWidgetType())
        event->child()->installEventFilter(this);
    QWidget::childEvent(event);
    // A bar that left (a removed field's, deleted later): the strip shrinks once
    // it is out of the children, on the next turn of the loop.
    if (event->removed())
        QMetaObject::invokeMethod(this, &ColourBarColumn::refit, Qt::QueuedConnection);
}

int ColourBarColumn::widthNeeded(const QWidget *host)
{
    // Each child stands its offset from the right edge, so the strip needs the
    // furthest reach of any shown child, not the sum of their widths.
    int reach = 0;
    for (QObject *child : host->children()) {
        auto *w = qobject_cast<QWidget *>(child);
        // Only what stands in the strip: the bars, and what sets kColourBarItem
        // (the isosurface legend); a 2-D view has other overlays on it.
        const auto *bar = qobject_cast<VolumeColorbar *>(w);
        if (!w || w->isHidden() || w->width() <= 0 || !(bar || w->property(kColourBarItem).toBool()))
            continue;
        reach = std::max(reach, (bar ? bar->rightOffset() : 0) + w->width());
    }
    return reach > 0 ? visivo::colourbar::kDataGap + reach + visivo::colourbar::kColumnMargin : 0;
}

void ColourBarColumn::fitToGutter(QWidget *host, double gutterPx)
{
    const bool cramped = widthNeeded(host) > gutterPx + 1.0;
    for (QObject *child : host->children())
        if (auto *bar = qobject_cast<VolumeColorbar *>(child))
            bar->setCramped(cramped);
}

void ColourBarColumn::setSpanOnAll(QWidget *host, std::optional<QPair<int, int>> span)
{
    for (QObject *child : host->children())
        if (auto *bar = qobject_cast<VolumeColorbar *>(child))
            bar->setVerticalSpan(span);
}

ColourBarColumn::Snapshot ColourBarColumn::snapshot() const
{
    Snapshot s;
    s.width = m_width;
    s.background = m_background;
    for (QObject *child : children()) {
        const auto *bar = qobject_cast<VolumeColorbar *>(child);
        if (bar && !bar->isHidden() && !bar->look().colours.isEmpty())
            s.bars << qMakePair(bar->look(), bar->rightOffset());
    }
    return s;
}

void ColourBarColumn::paint(QPainter &painter, const QSize &strip, const Snapshot &snapshot)
{
    QFont font = VolumeColorbar::barFont();
    font.setPixelSize(QFontInfo(font).pixelSize());   // as large as on screen
    painter.save();
    painter.setFont(font);
    painter.setRenderHint(QPainter::Antialiasing);
    const QFontMetrics fm(font);
    for (const auto &[look, offset] : snapshot.bars)
        VolumeColorbar::paint(painter,
                              VolumeColorbar::placement(strip, fm, look, offset), fm, look);
    painter.restore();
}

void ColourBarColumn::refit()
{
    if (m_autoStack && !m_stacking) {
        m_stacking = true;   // setRightOffset() re-fits; this pass is the stack
        QList<VolumeColorbar *> bars;
        for (QObject *child : children()) {
            auto *bar = qobject_cast<VolumeColorbar *>(child);
            if (bar && !bar->isHidden() && bar->width() > 0)
                bars << bar;
        }
        std::sort(bars.begin(), bars.end(),
                  [](const VolumeColorbar *a, const VolumeColorbar *b) { return a->serial() < b->serial(); });
        int offset = 0;
        for (VolumeColorbar *bar : bars) {
            bar->setRightOffset(offset);
            offset += bar->width() + visivo::colourbar::kBarGap;
        }
        m_stacking = false;
    }
    const int needed = widthNeeded(this);
    if (needed == m_width)
        return;
    m_width = needed;
    setFixedWidth(needed);
    setVisible(needed > 0);
    emit reservedWidthChanged(needed);
    update();
}

void ColourBarColumn::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), m_background);
}
