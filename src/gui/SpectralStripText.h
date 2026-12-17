#pragma once

// SpectralStripText.h
// The text of a channel strip's spectral value ("120.38 km/s LSRK"), for the strips of the 2-D
// slice and of the 3-D view alike (#980): one formatter, so the two never differ, and a value
// short enough to be shown whole beside the slider. The number is written to a hundredth of the
// channel's own width, which is as much as tells channels apart: a long "120.378699771" says no
// more than "120.38" does and is what a narrow strip had to cut. Widget-free, so it can be
// unit-tested.

#include <QString>

#include <algorithm>
#include <cmath>

namespace visivo::spectral {

/// The decimals that tell two neighbouring channels apart with room to spare: two more than the
/// first one the channel width `step` reaches, from 0 (a width of thousands) to 9.
inline int stripDecimals(double step)
{
    const double width = std::abs(step);
    if (!(width > 0.0) || !std::isfinite(width))
        return 2;
    return std::clamp(static_cast<int>(std::ceil(-std::log10(width))) + 2, 0, 9);
}

/// "value unit frame", the value written to stripDecimals(step) decimals. `unit` and `frame` may
/// be empty. A non-finite value gives an empty text.
inline QString stripValueText(double value, double step, const QString &unit, const QString &frame)
{
    if (!std::isfinite(value))
        return {};
    QString text = QString::number(value, 'f', stripDecimals(step));
    if (!unit.isEmpty())
        text += QLatin1Char(' ') + unit;
    if (!frame.isEmpty())
        text += QLatin1Char(' ') + frame;
    return text;
}

}   // namespace visivo::spectral
