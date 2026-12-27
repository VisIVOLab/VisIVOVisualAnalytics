#ifndef ValueText_h
#define ValueText_h

// ValueText.h
// How a data value is written in an editable field (the cube's Threshold and
// Clip fields, the colour map editor's Min and Max), and the unit named beside
// it. A field shows a few significant digits but stands for the full number:
// only what the user types replaces it. No widgets, so it can be tested.

#include "RegionReadout.h"
#include "app/PhysicalUnits.h"

#include <QString>

#include <algorithm>
#include <cmath>

namespace visivo::valuetext {

/// Significant digits of a field.
inline constexpr int kDigits = 4;

/// ``v`` with ``digits`` significant digits, in scientific notation below 1e-3
/// and from 1e5. A large number below that keeps all its integer digits.
inline QString format(double v, int digits = kDigits)
{
    if (!std::isfinite(v))
        return QString::number(v);
    if (v == 0.0)
        return QStringLiteral("0");
    digits = std::clamp(digits, 1, 17);
    const auto trimmed = [](QString number) {
        if (number.contains(QLatin1Char('.'))) {
            while (number.endsWith(QLatin1Char('0')))
                number.chop(1);
            if (number.endsWith(QLatin1Char('.')))
                number.chop(1);
        }
        return number;
    };
    const double size = std::fabs(v);
    if (size < 1e-3 || size >= 1e5) {
        const QString text = QString::number(v, 'e', digits - 1);
        const qsizetype e = text.indexOf(QLatin1Char('e'));
        return trimmed(text.left(e)) + text.mid(e);
    }
    const int exponent = static_cast<int>(std::floor(std::log10(size)));
    return trimmed(QString::number(v, 'f', std::max(0, digits - 1 - exponent)));
}

/// The digits that keep the two ends of a narrow range apart.
inline int rangeDigits(double lo, double hi)
{
    int digits = kDigits;
    while (digits < 17 && lo < hi && !(format(lo, digits).toDouble() < format(hi, digits).toDouble()))
        ++digits;
    return digits;
}

/// The number a field stands for.
class Held
{
public:
    /// The field is given ``v``: the text to show for it.
    QString hold(double v, int digits = kDigits)
    {
        m_value = v;
        m_shown = format(v, digits);
        m_typed = false;
        return m_shown;
    }
    /// Back to the number held, dropping what was typed: the text to show for it.
    QString revert()
    {
        m_typed = false;
        return m_shown;
    }
    /// The user edited the text.
    void typed() { m_typed = true; }
    bool isTyped() const { return m_typed; }
    /// The number behind ``text``: the one held while the field still shows it,
    /// otherwise what reads in it (0, and ``ok`` false, when nothing does).
    double read(const QString &text, bool *ok = nullptr) const
    {
        if (!m_typed && !m_shown.isEmpty() && text == m_shown) {
            if (ok)
                *ok = true;
            return m_value;
        }
        return text.toDouble(ok);
    }

private:
    double m_value{ 0.0 };
    QString m_shown;
    bool m_typed{ false };
};

/// The unit beside a field holding values of a surface: a product's own unit
/// (a moment map's), or the brightness unit shown for the cube itself
/// (``productId`` empty). Empty when there is none (no BUNIT).
inline QString unitLabel(const QString &productId, const QString &productUnit,
                         const QString &brightnessUnit)
{
    return units::prettyUnit(regionSurfaceUnit(productId, productUnit, brightnessUnit));
}

/// The title of a map's colour bar, on its pane or on the slice that shows it: its unit.
inline QString mapBarTitle(const QString &mapUnit)
{
    return units::prettyUnit(mapUnit);
}

/// The title of the 2-D slice's colour bar, from what the slice shows (#1094): the cube's
/// channel (``backdropId`` empty), titled ``cubeTitle``, or a map as its background.
inline QString sliceBarTitle(const QString &backdropId, const QString &mapUnit,
                             const QString &cubeTitle)
{
    return backdropId.isEmpty() ? cubeTitle : mapBarTitle(mapUnit);
}

} // namespace visivo::valuetext

#endif // ValueText_h
