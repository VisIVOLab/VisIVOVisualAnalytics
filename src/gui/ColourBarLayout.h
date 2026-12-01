#pragma once

// ColourBarLayout.h
// The numbers behind the one colour bar every viewer draws (VolumeColorbar):
// how wide a bar is, how wide the column that holds several of them is, which
// values it labels and what its threshold caption says. Widget-free, so the
// rules can be unit-tested; VolumeColorbar and ColourBarColumn only apply them.

#include "ColourBarTicks.h"

#include <QPair>
#include <QString>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <functional>

namespace visivo::colourbar {

inline constexpr int kPad = 8;          ///< around a bar's own text
inline constexpr int kSwatchWidth = 14; ///< the colour strip
inline constexpr int kTickLength = 4;
inline constexpr int kBarGap = 6;       ///< between two bars side by side
inline constexpr int kColumnMargin = 12;///< from the column's outer (right) edge
inline constexpr int kDataGap = 10;     ///< from the data to the first bar

/// The widest caption a threshold can need ("threshold -8.88e-88 < Min"), so a
/// bar does not change width as its value or the blend mode changes.
inline QString widestThresholdCaption()
{
    return QStringLiteral("threshold -8.88e-88 < Min");
}

/// The width of one bar: the strip and its tick labels, or the longest of its
/// title, note and threshold caption when one of those is wider. All are text
/// widths in pixels; `captionReserve` is the width of widestThresholdCaption().
inline int barWidth(int labelsPx, int titlePx, int notePx, int captionPx, int captionReserve)
{
    return std::max({ kPad + kSwatchWidth + kTickLength + 4 + labelsPx + kPad,
                      kPad + titlePx + kPad, kPad + notePx + kPad, kPad + captionPx + kPad,
                      kPad + captionReserve + kPad });
}

/// Where each bar sits, as its distance from the column's right edge (the
/// margin not counted): the first is at 0, each next one a gap past the widths
/// of those before it. Empty widths (hidden bars) are left out by the caller.
inline QVector<int> offsetsFromRight(const QVector<int> &widths)
{
    QVector<int> offsets;
    int offset = 0;
    for (const int w : widths) {
        offsets << offset;
        offset += w + kBarGap;
    }
    return offsets;
}

/// The width of the column that holds `widths` side by side, with its margin
/// on the right and its gap to the data on the left; 0 for no bar (the data
/// then has the whole view).
inline int columnWidth(const QVector<int> &widths)
{
    if (widths.isEmpty())
        return 0;
    int total = 0;
    for (const int w : widths)
        total += w;
    total += kBarGap * (static_cast<int>(widths.size()) - 1);
    return kDataGap + total + kColumnMargin;
}

/// The bar's ticks over `valueAt` (position 0 bottom, 1 top to value): five
/// labelled values at the quarters, in the one notation of tickLabels().
inline QVector<QPair<double, QString>> scaleTicks(const std::function<double(double)> &valueAt)
{
    const QVector<double> at{ 0.0, 0.25, 0.5, 0.75, 1.0 };
    QVector<double> values;
    for (const double u : at)
        values << valueAt(u);
    const QStringList labels = tickLabels(values);
    QVector<QPair<double, QString>> ticks;
    for (int i = 0; i < at.size(); ++i)
        ticks << qMakePair(at[i], labels[i]);
    return ticks;
}

/// "threshold 0.1", with "< Min" or "> Max" when the threshold lies outside the
/// range the bar spans (the volume is then drawn in the end colour).
inline QString thresholdCaption(double threshold, double lo, double hi)
{
    QString caption = QStringLiteral("threshold %1").arg(QString::number(threshold, 'g', 3));
    if (threshold < lo)
        caption += QStringLiteral(" < Min");
    else if (threshold > hi)
        caption += QStringLiteral(" > Max");
    return caption;
}

} // namespace visivo::colourbar
