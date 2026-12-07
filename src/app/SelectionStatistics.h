#ifndef SelectionStatistics_h
#define SelectionStatistics_h

// SelectionStatistics.h
// What the Selection Diagnostics Histogram tab says of one column over the
// selected rows (issue #414): count, range, mean, σ, sum, median and the other
// percentiles the backend read, and the same numbers as the comments of the
// CSV. Header-only and free of widgets so the unit tests reach it.

#include "app/BackendClient.h"

#include <QString>
#include <QStringList>

#include <cmath>

namespace visivo::selection {

/// The percentiles the Histogram tab asks for: the median, the 16-84 band the
/// profiles use, and the usual tails.
inline QVector<double> defaultPercentiles()
{
    return { 1.0, 5.0, 16.0, 25.0, 50.0, 75.0, 84.0, 95.0, 99.0 };
}

/// "p1 12.3, p5 …": every percentile as the backend answered it, the median
/// first named as such. Empty when none was read.
inline QString percentilesText(const QVector<BackendPercentile> &percentiles)
{
    QStringList parts;
    for (const BackendPercentile &p : percentiles)
        parts << (p.percentile == 50.0 ? QStringLiteral("median %1")
                                       : QStringLiteral("p%1 %2").arg(p.percentile, 0, 'g', 4))
                         .arg(p.value, 0, 'g', 6);
    return parts.join(QStringLiteral(", "));
}

/// The summary line of a valid answer.
inline QString statisticsText(const BackendCatalogueDiagnosticsResponse &r)
{
    QString text = QStringLiteral("%L1 selected rows; %L2 finite. %3 [%4]: min %5, max %6, mean %7, "
                                  "σ %8")
                           .arg(r.selectedRows)
                           .arg(r.finiteRows)
                           .arg(r.field, r.fieldUnit)
                           .arg(r.minimum, 0, 'g', 6)
                           .arg(r.maximum, 0, 'g', 6)
                           .arg(r.mean, 0, 'g', 6)
                           .arg(r.stddev, 0, 'g', 6);
    if (std::isfinite(r.sum))
        text += QStringLiteral(", sum %1").arg(r.sum, 0, 'g', 8);
    text += QLatin1Char('.');
    const QString percentiles = percentilesText(r.percentiles);
    if (!percentiles.isEmpty())
        text += QStringLiteral(" %1 (every finite row, not weighted).").arg(percentiles);
    text += QStringLiteral(" %1.").arg(r.weighting);
    if (r.weightedMean)
        text += QStringLiteral(" Weighted mean %1; total weight %2 [%3].")
                        .arg(*r.weightedMean, 0, 'g', 6)
                        .arg(r.weightSum.value_or(0.0), 0, 'g', 6)
                        .arg(r.weightUnit);
    text += QStringLiteral(" Selection: %1.").arg(r.selection.join(QStringLiteral(" AND ")));
    return text;
}

/// "# key,value" lines for the CSV export: the sum and the percentiles.
inline QString csvStatisticsComments(const BackendCatalogueDiagnosticsResponse &r)
{
    QString out;
    if (std::isfinite(r.sum))
        out += QStringLiteral("# sum,%1\n").arg(r.sum, 0, 'g', 17);
    for (const BackendPercentile &p : r.percentiles)
        out += QStringLiteral("# percentile_%1,%2\n")
                       .arg(p.percentile, 0, 'g', 4)
                       .arg(p.value, 0, 'g', 17);
    return out;
}

} // namespace visivo::selection

#endif
