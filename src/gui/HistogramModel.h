#pragma once
// HistogramModel.h
// The rules of the pixel histogram of the image and cube windows (#862), apart from the
// widget (PixelHistogramWidget): how the values are binned and clipped, which of the two
// colour-range markers a press picks up, how far a marker may be dragged, and on which side of
// its line a marker's label sits so it never runs off the plot (the "High:" of the old window
// was cut by the right edge, and the low label by the left one). Header-only, no Qt Widgets,
// no VTK, so the rules are unit-tested (TestHistogramModel).

#include <QString>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace visivo::histogram {

/// Equal bins over [vmin, vmax]. A value outside is counted in the first or last bin (a far
/// outlier of a robust range still belongs to the histogram).
struct Bins
{
    double vmin{ 0.0 };
    double vmax{ 0.0 };
    double binWidth{ 0.0 };
    QVector<double> centers;
    QVector<double> counts;

    double maxCount() const
    {
        return counts.isEmpty() ? 1.0 : std::max(1.0, *std::max_element(counts.begin(), counts.end()));
    }
};

inline Bins binValues(const std::vector<double> &values, double vmin, double vmax, int nBins)
{
    Bins b;
    b.vmin = vmin;
    b.vmax = vmax;
    if (nBins <= 0 || !(vmax > vmin))
        return b;
    b.binWidth = (vmax - vmin) / nBins;
    b.centers.resize(nBins);
    b.counts.assign(nBins, 0.0);
    for (int i = 0; i < nBins; ++i)
        b.centers[i] = vmin + (i + 0.5) * b.binWidth;
    for (const double v : values) {
        // Clamped as a DOUBLE before the cast: a far outlier gives an index beyond INT_MAX,
        // and converting that to int is undefined.
        const double raw = (v - vmin) / b.binWidth;
        b.counts[static_cast<int>(std::clamp(raw, 0.0, double(nBins - 1)))] += 1.0;
    }
    return b;
}

/// The value at fraction @p p (0..1) of @p sorted, which must be ascending.
inline double percentile(const std::vector<double> &sorted, double p)
{
    if (sorted.empty())
        return 0.0;
    const double pos = std::clamp(p, 0.0, 1.0) * double(sorted.size() - 1);
    return sorted[static_cast<std::size_t>(pos)];
}

enum class Marker { None, Low, High };

/// The marker a press at @p x picks up: the nearer one, if it is within @p tolerance (same
/// unit as @p x). When both are in reach and equally near (they sit on each other), the one
/// that can still move toward the press: Low for a press on its left, High for the right.
inline Marker markerAt(double x, double low, double high, double tolerance)
{
    const double dLow = std::fabs(x - low);
    const double dHigh = std::fabs(x - high);
    const bool lowNear = dLow <= tolerance;
    const bool highNear = dHigh <= tolerance;
    if (lowNear && highNear) {
        if (dLow < dHigh)
            return Marker::Low;
        if (dHigh < dLow)
            return Marker::High;
        return x < low ? Marker::Low : Marker::High;
    }
    if (lowNear)
        return Marker::Low;
    if (highNear)
        return Marker::High;
    return Marker::None;
}

/// A reach for picking a marker: 1.5 % of the plotted range, never nothing.
inline double pickTolerance(double axisSpan)
{
    return std::max(axisSpan * 0.015, 1e-300);
}

struct Range
{
    double low{ 0.0 };
    double high{ 0.0 };
};

/// The colour range after marker @p which is dragged to @p x: it stays inside the data
/// [dataLo, dataHi] and never crosses or touches the other marker (the colour map needs
/// low < high; a gap of @p minGap is kept). Markers cannot swap places.
inline Range draggedRange(Marker which, double x, Range now, double dataLo, double dataHi,
                          double minGap)
{
    Range r = now;
    if (!std::isfinite(x))
        return r;
    if (which == Marker::Low)
        r.low = std::clamp(x, dataLo, std::max(dataLo, now.high - minGap));
    else if (which == Marker::High)
        r.high = std::clamp(x, std::min(dataHi, now.low + minGap), dataHi);
    return r;
}

/// The range the bins span. Unclipped: the whole data range. Clipped to the robust range
/// (0.5-99.5 %): the robust range, widened to take in a marker the user placed beyond it. A
/// marker the user set above the 99.5 % value (the High of a layer whose colour range reaches
/// there) used to be off the plot with nothing to drag (#948); the view now holds it, and the
/// far outliers stay out.
///
/// A marker that sits at the end of the data (within a thousandth of its range) is the
/// default colour range, not a choice: it does not widen the view, or the clip would never
/// clip. The plot draws it at the edge of the view instead (shownMarker). Never narrower than
/// the robust range, never beyond the data.
inline Range binningRange(bool clip, double robustLo, double robustHi, double dataLo, double dataHi,
                          Range markers)
{
    if (!clip)
        return { dataLo, dataHi };
    Range r{ robustLo, robustHi };
    const double tol = std::max((dataHi - dataLo) * 1e-3, 1e-300);
    if (std::isfinite(markers.low) && markers.low > dataLo + tol)
        r.low = std::min(r.low, markers.low);
    if (std::isfinite(markers.high) && markers.high < dataHi - tol)
        r.high = std::max(r.high, markers.high);
    r.low = std::max(r.low, dataLo);
    r.high = std::min(r.high, dataHi);
    return r;
}

/// Where a marker is drawn on an axis that shows [axisLo, axisHi]: at its value, or at the
/// edge when the clip leaves it outside (its label still says the real value).
inline double shownMarker(double value, double axisLo, double axisHi)
{
    return std::clamp(value, axisLo, axisHi);
}

/// How far (px) the pointer must move after a press before a marker is taken along: a click
/// with a little jitter changes nothing.
inline constexpr int kDragStartPx = 4;

/// Is marker `which` of `now` drawn at the edge because the view leaves its value out?
inline bool markerOffView(Marker which, Range now, double axisLo, double axisHi)
{
    return (which == Marker::Low && now.low < axisLo) || (which == Marker::High && now.high > axisHi);
}

/// draggedRange for a plot that shows [axisLo, axisHi]. A marker the clip leaves out is drawn at
/// the edge; it moves only when the pointer is brought strictly inside the view. At the edge, or
/// beyond it, the dragged value would be no more than the clamp of where the marker is drawn
/// (the end of the view), and committing it would change the colour range from the data's end to
/// the clip's without the user asking (#948).
inline Range draggedRangeInView(Marker which, double x, Range now, double dataLo, double dataHi,
                                double minGap, double axisLo, double axisHi)
{
    if (markerOffView(which, now, axisLo, axisHi) && !(x > axisLo && x < axisHi))
        return now;
    return draggedRange(which, x, now, std::max(dataLo, axisLo), std::min(dataHi, axisHi), minGap);
}

/// The smallest gap two markers may be apart: a thousandth of the data range.
inline double minMarkerGap(double dataLo, double dataHi)
{
    return std::max((dataHi - dataLo) * 1e-3, 1e-300);
}

/// Which way a marker's label runs from its line. A label starts at its line and runs to the
/// right in the left half of the plotted range and to the left in the right half, so it is
/// always inside the plot, however close the marker is to either edge.
enum class LabelSide { RunsRight, RunsLeft };

inline LabelSide labelSide(double x, double axisLo, double axisHi)
{
    return x < 0.5 * (axisLo + axisHi) ? LabelSide::RunsRight : LabelSide::RunsLeft;
}

/// The stretch of the axis a label covers: from its line, inward (see labelSide). @p width is
/// the text's width in axis units.
inline std::pair<double, double> labelExtent(double x, double width, double axisLo, double axisHi)
{
    return labelSide(x, axisLo, axisHi) == LabelSide::RunsRight ? std::pair<double, double>{ x, x + width }
                                                                : std::pair<double, double>{ x - width, x };
}

/// Two labels whose texts would be printed over each other (their stretches of the axis
/// meet, whichever way each runs: toward each other near the middle, or the same way) go on
/// two rows, the high one lower. Rows are 0 (top) and 1. Returns {rowOfLow, rowOfHigh}.
inline std::pair<int, int> labelRows(double low, double high, double lowWidth, double highWidth,
                                     double axisLo, double axisHi)
{
    const auto a = labelExtent(low, lowWidth, axisLo, axisHi);
    const auto b = labelExtent(high, highWidth, axisLo, axisHi);
    const bool meet = a.first < b.second && b.first < a.second;
    return { 0, meet ? 1 : 0 };
}

/// "Low: 0.0012" / "High: 12.5".
inline QString markerLabel(Marker which, double value)
{
    return QStringLiteral("%1: %2").arg(which == Marker::Low ? QStringLiteral("Low")
                                                              : QStringLiteral("High"))
            .arg(value, 0, 'g', 5);
}

/// The x axis title: the display unit when there is one.
inline QString axisTitle(const QString &unit)
{
    return unit.trimmed().isEmpty() ? QStringLiteral("Pixel value")
                                    : QStringLiteral("Pixel value (%1)").arg(unit.trimmed());
}

/// The line above the cube's histogram: what the slice shows, its range, how many pixels it
/// counts. A map on the slice (``mapName`` not empty) has no slice number.
inline QString sliceInfo(const QString &mapName, int channel, int depth, double vmin, double vmax,
                         std::size_t count, int sampledEvery)
{
    const QString shown = mapName.isEmpty()
            ? QStringLiteral("Slice %1 of %2").arg(channel).arg(depth)
            : mapName;
    // One substitution for the whole line: a "%1" in a map's name stays as it is.
    QString text = shown
            + QStringLiteral("  ·  range %1, %2  ·  %3 valid pixels")
                      .arg(vmin, 0, 'g', 6).arg(vmax, 0, 'g', 6).arg(count);
    if (sampledEvery > 1)
        text += QStringLiteral("  ·  sampled every %1 px").arg(sampledEvery);
    return text;
}

}   // namespace visivo::histogram
