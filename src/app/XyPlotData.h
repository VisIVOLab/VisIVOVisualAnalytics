#ifndef XYPLOTDATA_H
#define XYPLOTDATA_H

// XyPlotData.h
// What the shared column-against-column plot (gui/XyPlotWidget) is given, in plain Qt
// containers so that what is put on it can be tested without widgets: the curves, the
// axes, and the rule for which points a log axis can hold. The run-log plots (issue
// #595) are its first user; the black-hole histories (#708) and the catalogue scatter
// plots (#47) are meant to draw through the same widget.

#include <QString>
#include <QVector>

#include <algorithm>
#include <cmath>

namespace visivo::xyplot {

/// One curve: its name in the legend and its points. x and y have the same length.
struct Series
{
    QString name;
    QVector<double> x;
    QVector<double> y;
};

/// What the axes show.
struct Axes
{
    QString xLabel;
    QString yLabel;
    bool logX{ false };
    bool logY{ false };
    /// Larger values to the left (redshift: the run goes from left to right as time does).
    bool reverseX{ false };
};

enum class Style { Line, Points, LineAndPoints };

/// Whether a value can sit on an axis: finite, and above zero on a logarithmic one.
inline bool plottable(double v, bool logAxis)
{
    return std::isfinite(v) && (!logAxis || v > 0.0);
}

/// The points of @p x, @p y that both axes can hold (a log axis cannot hold zero or a
/// negative number; a hole in the data is NaN), as a Series called @p name.
inline Series filtered(const QString &name, const QVector<double> &x, const QVector<double> &y,
                       bool logX, bool logY)
{
    Series s;
    s.name = name;
    const int n = std::min(x.size(), y.size());
    s.x.reserve(n);
    s.y.reserve(n);
    for (int i = 0; i < n; ++i) {
        if (plottable(x[i], logX) && plottable(y[i], logY)) {
            s.x.append(x[i]);
            s.y.append(y[i]);
        }
    }
    return s;
}

}   // namespace visivo::xyplot

#endif   // XYPLOTDATA_H
