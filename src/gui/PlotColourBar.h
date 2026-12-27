#pragma once

// PlotColourBar.h
// The colour bar of the QCustomPlot views (PV diagram, channel maps, the phase
// diagram): the one bar every other viewer draws (VolumeColorbar, issue #682),
// not a QCPColorScale restyled to resemble it. The plot stands in a ColourBarColumn
// beside the bar, so the bar is never over the data, and its strip is levelled with
// the axes. A saved picture carries the same bar, drawn by the same code (the
// column's snapshot), so the file reads as the window does.

#include "ColourBarColumn.h"

#include "qcustomplot/qcustomplot.h"

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QString>

class VolumeColorbar;

class PlotColourBar : public QObject
{
    Q_OBJECT

public:
    /// Puts `plot` in a column of its own: `plot` must already stand in a layout or
    /// splitter, which the column's host takes the place of. The object belongs to
    /// the plot.
    explicit PlotColourBar(QCustomPlot *plot);

    /// The map whose colours, range and scale the bar shows; the bar follows its
    /// changes. None (null) shows no bar.
    void follow(QCPColorMap *map);
    /// The quantity and its unit, above the bar.
    void setTitle(const QString &title);
    /// The plot's background, which the strip beside it takes.
    void setBackground(const QColor &colour);
    /// The bar beside the plot, on screen only: the plot takes its room when it is off.
    /// A saved picture carries it either way.
    void setShown(bool on);
    VolumeColorbar *bar() const { return m_bar; }
    ColourBarColumn *column() const { return m_column; }

    /// The plot and its bar as one picture, as QCustomPlot::savePng does for the
    /// plot alone: `width` x `height` is the plot part (0 for the window's own),
    /// the strip is added to its right.
    bool savePng(const QString &path, int width = 0, int height = 0, double scale = 1.0,
                 int quality = -1, int dpi = 0);
    /// The same as a vector PDF (QCustomPlot::savePdf with the bar's strip added).
    bool savePdf(const QString &path, int width, int height, QCP::ExportPen pen,
                 const QString &creator, const QString &title);

private:
    void refresh();
    void levelWithAxes();
    /// The strip a saved picture takes: the bar, also when it is off on screen.
    ColourBarColumn::Snapshot strip(int *width) const;

    QPointer<QCustomPlot> m_plot;
    QPointer<ColourBarColumn> m_column;
    QPointer<VolumeColorbar> m_bar;
    QPointer<QCPColorMap> m_map;
    QString m_title;
    bool m_shown{ true };
};
