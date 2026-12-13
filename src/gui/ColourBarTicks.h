#pragma once

// ColourBarTicks.h
// The labels down a colour bar, the 3-D view's and the ray-traced views'
// alike (VolumeColorbar): one notation for every tick.
//
// No widgets, so it can be tested.

#include <QSet>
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
/// Ticks that a stretch has bunched (a power stretch puts the first three quarters of the bar
/// within a hair of Min: 833.309, 833.310, 834.127 over 833..1673) are not told apart with more
/// digits: each reads as the three digits of its value, the decimals come from the spacing the
/// whole bar has, and two ticks that then read alike are one label (scaleTicks drops the later).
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
    // Ticks closer than this many digits tell apart stay as they were: they are
    // a hair apart, and a bar over such a range is not worth reading.
    constexpr int kMostDigits = 7;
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
    // A stretched bar: ticks at even places along it whose values are not evenly spaced (a power
    // or square stretch). Where its ticks read alike, more digits would only write the bunching
    // out; an even range that is simply narrow does need them. Only when three digits still tell
    // at least three of the ticks apart (a bar over 833..834 does not: its ticks need the
    // decimals) and the bar does not run over decades (a log bar keeps its own notation).
    double span = 0.0, nearest = std::numeric_limits<double>::infinity();
    int gaps = 0;
    for (int i = 1; i < values.size(); ++i) {
        if (values[i] != values[i - 1]) {
            step = std::min(step, std::abs(values[i] - values[i - 1]));
            ++gaps;
        }
        span += std::abs(values[i] - values[i - 1]);
    }
    for (const double v : values)
        if (v != 0.0)
            nearest = std::min(nearest, std::abs(v));
    QSet<QString> readAs;
    for (const double v : values)
        readAs.insert(QString::number(v, 'g', 3));
    const double evenStep = values.size() > 1 ? span / (values.size() - 1) : 0.0;
    const bool stretched = values.size() > 2 && gaps > 1 && step < 0.5 * evenStep
            && readAs.size() >= 3 && nearest >= largest * 1e-3;
    if (stretched)
        step = evenStep;   // the decimals the bar's own spacing needs, not its most bunched pair
    // Whether two neighbouring ticks that differ read alike in `format` with `d` digits.
    const auto alike = [&values, stretched](char format, int d) {
        if (stretched)
            return false;
        for (int i = 1; i < values.size(); ++i)
            if (values[i] != values[i - 1]
                && QString::number(values[i], format, d) == QString::number(values[i - 1], format, d))
                return true;
        return false;
    };
    QStringList labels;
    bool exponent = false;
    double smallest = std::numeric_limits<double>::infinity();
    for (int i = 0; i < values.size(); ++i) {
        labels << QString::number(values[i], 'g', 3);
        exponent = exponent || labels.back().contains(u'e');
        if (values[i] != 0.0)
            smallest = std::min(smallest, std::abs(values[i]));
    }
    if (!exponent) {
        // A range so narrow that three digits write every tick alike (0.0100003 to
        // 0.0100053 reads 0.01 five times): the digits the spacing needs for each
        // tick to read differently, in the one notation of the lot.
        int digits = 3;
        while (digits < kMostDigits && alike('g', digits))
            ++digits;
        if (digits == 3 || alike('g', digits))
            return labels;
        QStringList narrow;
        bool anyExponent = false;
        for (const double v : values) {
            narrow << QString::number(v, 'g', digits);
            anyExponent = anyExponent || narrow.back().contains(u'e');
        }
        if (anyExponent) {
            narrow.clear();
            for (const double v : values)
                narrow << QString::number(v, 'e', digits - 1);
        }
        return narrow;
    }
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
            distinct = distinct
                    && (stretched || values[i] == values[i - 1] || fixed[i] != fixed[i - 1]);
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
                    && (stretched || i == 0 || values[i] == values[i - 1] || fixed[i] != fixed[i - 1]);
        }
        if (readable)
            return fixed;
    }
    // Exponents, with the digits the spacing needs when two ticks would read alike.
    int places = 2;
    while (places < kMostDigits - 1 && alike('e', places))
        ++places;
    if (alike('e', places))
        places = 2;   // a hair apart: not worth reading
    labels.clear();
    for (const double v : values)
        labels << QString::number(v, 'e', places);
    return labels;
}

} // namespace visivo
