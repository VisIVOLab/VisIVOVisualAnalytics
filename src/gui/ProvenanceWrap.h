#pragma once

// ProvenanceWrap.h
// A recorded value made safe for the Inspector's Provenance label (rich text in a
// table cell): HTML-escaped, with zero-width spaces where the line may break.
// A table cell is never narrower than its longest unbroken word, so a value with
// no break in it (a 32-character dataset id, a path with no separators, a hash)
// widens the table past the Inspector and is clipped at its right edge. Breaks
// go after each separator, and after every kMaxRun characters of a word with none.
// Header-only and Qt-core-only so that the rule can be tested without a window.

#include <QChar>
#include <QMetaType>
#include <QString>
#include <QVariant>

#include <algorithm>
#include <cmath>

namespace visivo::provenance {

/// The longest run of characters left without a break opportunity: at the 11 px
/// monospace of the label, 12 of them are about 80 px, which any cell has.
constexpr int kMaxRun = 12;

inline bool isBreakSeparator(QChar c)
{
    return c == QLatin1Char('_') || c == QLatin1Char('/') || c == QLatin1Char(',')
            || c == QLatin1Char(';') || c == QLatin1Char('=') || c == QLatin1Char('-')
            || c == QLatin1Char('.');
}

inline QString breakable(const QString &value)
{
    constexpr QChar kBreak(0x200B);
    QString out;
    out.reserve(value.size() + value.size() / 6);
    int run = 0;
    for (qsizetype i = 0; i < value.size(); ++i) {
        const QChar c = value.at(i);
        // Escaped one character at a time, so a break never lands inside "&amp;".
        out += QString(c).toHtmlEscaped();
        if (c.isSpace() || c == kBreak) {
            run = 0;
            continue;
        }
        ++run;
        // Not between the halves of a surrogate pair.
        if (c.isHighSurrogate())
            continue;
        if (isBreakSeparator(c) || run >= kMaxRun) {
            out += kBreak;
            run = 0;
        }
    }
    return out;
}

/// A recorded value as text. A number a tool stored as a double drops the binary
/// noise of a computed value (11.5, not 11.499999999983999) and keeps the digits
/// that carry data: ten significant digits, and six after the point for a large
/// value (a frequency, a date). A float has seven. A whole number has no decimals
/// and zero has no sign. Anything else is its own text.
inline QString valueText(const QVariant &value)
{
    const int type = value.metaType().id();
    if (type != QMetaType::Double && type != QMetaType::Float)
        return value.toString();
    double d = value.toDouble();
    if (!std::isfinite(d))
        return value.toString();
    if (d == 0.0)
        d = 0.0;   // -0 reads as 0
    if (type == QMetaType::Float)
        return QString::number(double(value.toFloat()), 'g', 7);
    if (std::abs(d) < 1e15 && d == std::floor(d))
        return QString::number(d, 'f', 0);
    const int integerDigits = std::abs(d) >= 1.0 ? int(std::floor(std::log10(std::abs(d)))) + 1 : 0;
    return QString::number(d, 'g', std::min(17, std::max(10, integerDigits + 6)));
}

/// Whether a value is too long for the narrow value column beside its label,
/// and is better written under the label across the whole width.
constexpr int kLongValue = 24;
inline bool isLongValue(const QString &text)
{
    return text.size() > kLongValue;
}

}   // namespace visivo::provenance
