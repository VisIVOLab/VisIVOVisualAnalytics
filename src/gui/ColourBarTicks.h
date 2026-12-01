#pragma once

// ColourBarTicks.h
// The labels down a colour bar, the 3-D view's and the ray-traced views'
// alike (VolumeColorbar): one notation for every tick.
//
// No widgets, so it can be tested.

#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>

namespace visivo {

/// The labels of `values`: three significant digits; written out when they
/// reach a thousand (a velocity in km/s), with the decimals their spacing
/// needs; else in exponents when any needs one ("0.000183" over "5.31e-06"
/// reads as two scales).
///
/// The notation follows the range, not the one tick that happens to be small:
/// a bar over -9.88e-4..1.06e-3 has a tick at 3.6e-5, and that alone must not
/// turn the whole bar to exponents while a bar over -0.00117..0.00892 is written
/// out. So a range that reaches a thousandth (and whose ticks stay within three
/// decades of its largest) is written out in fixed notation; below that it takes
/// exponents. A tick that is only rounding noise around zero in a range that
/// crosses it reads 0.
inline QStringList tickLabels(const QVector<double> &raw)
{
    QVector<double> values = raw;
    double largest = 0.0, step = std::numeric_limits<double>::infinity();
    bool negative = false, positive = false;
    for (const double v : values) {
        largest = std::max(largest, std::abs(v));
        negative = negative || v < 0.0;
        positive = positive || v > 0.0;
    }
    if (negative && positive)
        for (double &v : values)
            if (std::abs(v) < largest * 1e-6)
                v = 0.0;
    QStringList labels;
    bool exponent = false;
    double smallest = std::numeric_limits<double>::infinity();
    for (int i = 0; i < values.size(); ++i) {
        labels << QString::number(values[i], 'g', 3);
        exponent = exponent || labels.back().contains(u'e');
        if (values[i] != 0.0)
            smallest = std::min(smallest, std::abs(values[i]));
        if (i > 0 && values[i] != values[i - 1])
            step = std::min(step, std::abs(values[i] - values[i - 1]));
    }
    if (!exponent)
        return labels;
    if (largest >= 1e-3 && largest < 1e3 && smallest >= largest * 1e-3) {
        // Written out, each value with the decimals its own three digits need.
        QStringList fixed;
        for (const double v : values) {
            if (v == 0.0) {
                fixed << QStringLiteral("0");
                continue;
            }
            const int decimals = std::clamp(2 - static_cast<int>(std::floor(std::log10(std::abs(v)))), 0, 8);
            QString text = QString::number(v, 'f', decimals);
            if (text.contains(u'.')) {
                while (text.endsWith(u'0'))
                    text.chop(1);
                if (text.endsWith(u'.'))
                    text.chop(1);
            }
            fixed << text;
        }
        bool distinct = true;
        for (int i = 1; i < fixed.size(); ++i)
            distinct = distinct && (values[i] == values[i - 1] || fixed[i] != fixed[i - 1]);
        if (distinct)
            return fixed;
    }
    if (largest >= 1e3 && largest < 1e5 && std::isfinite(step)) {
        const int decimals = std::clamp(1 - static_cast<int>(std::floor(std::log10(step))), 0, 3);
        QStringList fixed;
        bool readable = true;
        for (int i = 0; i < values.size(); ++i) {
            fixed << QString::number(values[i], 'f', decimals);
            // Not when two ticks read alike, or a value reads as nothing (a
            // log bar over many decades): exponents then.
            readable = readable && (values[i] == 0.0 || fixed.back().toDouble() != 0.0)
                    && (i == 0 || values[i] == values[i - 1] || fixed[i] != fixed[i - 1]);
        }
        if (readable)
            return fixed;
    }
    labels.clear();
    for (const double v : values)
        labels << QString::number(v, 'e', 2);
    return labels;
}

} // namespace visivo
