#ifndef XYPLOTWIDGET_H
#define XYPLOTWIDGET_H

// XyPlotWidget.h
// One plot of curves against each other, shared by the tools that draw a few columns:
// the run logs of a simulation (issue #595) first, the black-hole histories (#708) and
// the catalogue scatter and histogram plots (#47) next. It takes the curves and the
// axes (app/XyPlotData.h), draws them as lines, points or both on linear or logarithmic
// axes with the legend BESIDE the plot (never over the data), lets the user drag and
// zoom, and writes the figure as PNG or PDF.

#include "app/XyPlotData.h"

#include <QColor>
#include <QWidget>

class QCustomPlot;
class QCPLayoutGrid;

class XyPlotWidget : public QWidget
{
    Q_OBJECT

public:
    explicit XyPlotWidget(QWidget *parent = nullptr);

    /// The colour of the i-th curve (cycles every twelve).
    static QColor curveColour(int i);

    /// Draw @p series on @p axes. @p rescale fits the axes to the data; false keeps the
    /// ranges the user has dragged or zoomed to (a log that grows while it is followed).
    void setData(const QVector<visivo::xyplot::Series> &series, const visivo::xyplot::Axes &axes,
                 bool rescale = true);
    void setStyle(visivo::xyplot::Style style);
    /// Fit the axes to the data again.
    void rescale();
    int curveCount() const;

    /// The figure as PNG / PDF, legend included. False when the file cannot be written.
    bool savePng(const QString &path, int width = 1600, int height = 1000);
    bool savePdf(const QString &path, const QString &title);

signals:
    /// The user dragged or zoomed: the view is theirs now.
    void viewChangedByUser();

private:
    void applyStyle();

    QCustomPlot *m_plot{ nullptr };
    visivo::xyplot::Style m_style{ visivo::xyplot::Style::Line };
};

#endif   // XYPLOTWIDGET_H
