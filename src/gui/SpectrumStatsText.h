#ifndef SPECTRUMSTATSTEXT_H
#define SPECTRUMSTATSTEXT_H

#include "app/ToolTipText.h"

#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>

// The one-line statistics under a spectrum plot (ProfileWidget's stats bar), in the cube window
// and in the image window: the numbers, and the text they are written in. Pure, so a test reads
// both. The unit is the one the value axis names, which follows Show as, so a figure in the
// stats line and a tick on the axis are in the same unit.
namespace visivo::spectrumstats {

struct Stats
{
    int n{ 0 };   ///< finite samples
    double min{ 0.0 }, max{ 0.0 }, mean{ 0.0 }, rms{ 0.0 };
    double median{ 0.0 }, sigmaMad{ 0.0 };   ///< sigma = 1.4826 * MAD: the noise one bright line barely moves
    /// Rectangular sum of the values times the median channel width; NaN when the axis has
    /// fewer than two channels or does not match the values.
    double integral{ std::numeric_limits<double>::quiet_NaN() };
};

namespace detail {
inline double medianOf(QVector<double> &v)
{
    const auto mid = v.begin() + v.size() / 2;
    std::nth_element(v.begin(), mid, v.end());
    double m = *mid;
    if (v.size() % 2 == 0)
        m = 0.5 * (m + *std::max_element(v.begin(), mid));
    return m;
}
}  // namespace detail

/// The statistics of @p values (NaN and inf are skipped) against the spectral axis @p key.
inline Stats compute(const QVector<double> &key, const QVector<double> &values)
{
    Stats s;
    double mn = std::numeric_limits<double>::infinity();
    double mx = -std::numeric_limits<double>::infinity();
    double sum = 0.0, sumSq = 0.0;
    QVector<double> finite;
    finite.reserve(values.size());
    for (double v : values) {
        if (!std::isfinite(v))
            continue;
        mn = std::min(mn, v);
        mx = std::max(mx, v);
        sum += v;
        sumSq += v * v;
        finite.push_back(v);
    }
    s.n = int(finite.size());
    if (s.n == 0)
        return s;
    s.min = mn;
    s.max = mx;
    s.mean = sum / s.n;
    // Population RMS of the values themselves: a quick noise indicator on a line-free spectrum.
    s.rms = std::sqrt(sumSq / s.n);
    if (key.size() == values.size() && key.size() >= 2) {
        QVector<double> deltas;
        deltas.reserve(key.size() - 1);
        for (int i = 1; i < key.size(); ++i)
            deltas.push_back(std::abs(key[i] - key[i - 1]));
        std::sort(deltas.begin(), deltas.end());
        s.integral = sum * deltas[deltas.size() / 2];
    }
    s.median = detail::medianOf(finite);
    for (double &v : finite)
        v = std::abs(v - s.median);
    s.sigmaMad = 1.4826 * detail::medianOf(finite);
    return s;
}

/// "Jy/beam" and "km/s" give "Jy/beam·km/s"; a missing one leaves the integral without a unit
/// rather than with half of one.
inline QString integralUnit(const QString &valueUnit, const QString &axisUnit)
{
    return valueUnit.isEmpty() || axisUnit.isEmpty() ? QString()
                                                     : valueUnit + QChar(0x00B7) + axisUnit;
}

/// "N=…   Min=… Jy/beam   Max=… …   ∫=… Jy/beam·km/s". @p valueUnit is the unit of the value
/// axis ("" when it names none), @p axisUnit that of the spectral axis. A narrow pane wraps the
/// line between these items only (#1056).
inline QString text(const Stats &s, const QString &valueUnit, const QString &axisUnit)
{
    if (s.n == 0)
        return QStringLiteral("N=0 (all NaN)");
    QStringList items{ QStringLiteral("N=%1").arg(s.n) };
    const auto add = [&items](const QString &label, double v, const QString &unit) {
        QString item = label + QLatin1Char('=') + QString::number(v, 'g', 6);
        if (!unit.isEmpty())
            item += QLatin1Char(' ') + unit;
        items << unbreakableText(item);
    };
    add(QStringLiteral("Min"), s.min, valueUnit);
    add(QStringLiteral("Max"), s.max, valueUnit);
    add(QStringLiteral("Mean"), s.mean, valueUnit);
    add(QStringLiteral("RMS"), s.rms, valueUnit);
    add(QStringLiteral("Median"), s.median, valueUnit);
    add(QStringLiteral("\u03c3(MAD)"), s.sigmaMad, valueUnit);
    if (std::isfinite(s.integral))
        add(QStringLiteral("\u222b"), s.integral, integralUnit(valueUnit, axisUnit));
    return items.join(QStringLiteral("   "));
}

}  // namespace visivo::spectrumstats

#endif  // SPECTRUMSTATSTEXT_H
