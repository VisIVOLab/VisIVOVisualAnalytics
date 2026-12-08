#ifndef XYPLOTDATA_H
#define XYPLOTDATA_H

// XyPlotData.h
// What the shared column-against-column plot (gui/XyPlotWidget) is given, in plain Qt
// containers so that what is put on it can be tested without widgets: the curves, the
// axes, and the rule for which points a log axis can hold. The run-log plots (issue
// #595) are its first user; the black-hole histories (#708) and the catalogue scatter
// plots (#47) are meant to draw through the same widget.

#include <QString>
#include <QStringList>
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

/// A legend name broken into lines of at most @p width characters: at spaces, and a word
/// longer than that after a "_", "/", "." or "-" (else where it must be), so that no line is
/// wider than the legend may be. The legend takes room from the plot, and a name must neither
/// be cut nor push the plot away. Nothing is dropped: only the spaces and the line breaks
/// change, and the lines without them are the name without them.
inline QString wrappedName(const QString &name, int width = 26)
{
    width = std::max(width, 4);
    QStringList lines;
    QString line;
    auto flush = [&]() {
        if (!line.isEmpty())
            lines << line;
        line.clear();
    };
    for (const QString &word : name.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        QString rest = word;
        // A word that does not fit on a line of its own is cut into lines of its own.
        while (rest.size() > width) {
            flush();
            int cut = width;
            for (int i = width - 1; i >= width / 3; --i) {
                const QChar c = rest[i];
                if (c == QLatin1Char('_') || c == QLatin1Char('/') || c == QLatin1Char('.') ||
                    c == QLatin1Char('-')) {
                    cut = i + 1;
                    break;
                }
            }
            lines << rest.left(cut);
            rest = rest.mid(cut);
        }
        if (rest.isEmpty())
            continue;
        if (!line.isEmpty() && line.size() + 1 + rest.size() > width)
            flush();
        line += (line.isEmpty() ? QString() : QStringLiteral(" ")) + rest;
    }
    flush();
    return lines.join(QLatin1Char('\n'));
}

}   // namespace visivo::xyplot

#endif   // XYPLOTDATA_H
