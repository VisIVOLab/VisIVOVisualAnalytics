#ifndef WHEELTOSCROLLAREA_H
#define WHEELTOSCROLLAREA_H
// WheelToScrollArea.h
// A plot (QCustomPlot) takes every wheel event, even with no interactions set, so a scroll
// area full of plots never scrolls under the pointer: the scroll bar has to be dragged
// (#1027). forwardWheelToScrollArea() hands the wheel of such a plot on to the scroll area
// around it, unless the plot zooms with the wheel itself.
//
// One helper for every scrolled grid or page of plots (the channel maps mosaic, the
// simulation diagnostics' pages): install it on each plot when the plot is made.

#include "qcustomplot.h"

#include <QAbstractScrollArea>
#include <QCoreApplication>
#include <QEvent>
#include <QObject>
#include <QPointer>
#include <QWheelEvent>
#include <QWidget>

namespace visivo::wheel {

/// The scroll area @p w is shown in, or null.
inline QAbstractScrollArea *scrollAreaAbove(QWidget *w)
{
    for (QWidget *p = w ? w->parentWidget() : nullptr; p; p = p->parentWidget())
        if (auto *area = qobject_cast<QAbstractScrollArea *>(p))
            return area;
    return nullptr;
}

/// Send a copy of @p e to the viewport of the scroll area above @p from, as if the pointer
/// were over it. False (nothing sent) when there is no scroll area.
inline bool sendToScrollArea(const QWheelEvent *e, QWidget *from)
{
    QAbstractScrollArea *area = scrollAreaAbove(from);
    if (!area)
        return false;
    QWidget *viewport = area->viewport();
    const QPointF local = viewport->mapFromGlobal(e->globalPosition());
    QWheelEvent copy(local, e->globalPosition(), e->pixelDelta(), e->angleDelta(), e->buttons(),
                     e->modifiers(), e->phase(), e->inverted(), e->source(), e->pointingDevice());
    copy.setTimestamp(e->timestamp());
    QCoreApplication::sendEvent(viewport, &copy);
    return true;
}

class WheelToScrollArea : public QObject
{
public:
    explicit WheelToScrollArea(QWidget *plot) : QObject(plot) { plot->installEventFilter(this); }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::Wheel || !watched->isWidgetType())
            return false;
        auto *widget = static_cast<QWidget *>(watched);
        // A plot that zooms with the wheel keeps it: the pointer over it is a zoom.
        if (const auto *plot = qobject_cast<QCustomPlot *>(widget);
            plot && plot->interactions().testFlag(QCP::iRangeZoom))
            return false;
        return sendToScrollArea(static_cast<QWheelEvent *>(event), widget);
    }
};

/// Let the wheel over @p plot scroll the scroll area it is in (a plot with no zoom of its
/// own). Lives and dies with @p plot.
inline void forwardWheelToScrollArea(QWidget *plot)
{
    if (plot)
        new WheelToScrollArea(plot);
}

}   // namespace visivo::wheel

#endif   // WHEELTOSCROLLAREA_H
