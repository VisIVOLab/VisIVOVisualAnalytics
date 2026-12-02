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
#include <QString>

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

}   // namespace visivo::provenance
