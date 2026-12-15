#pragma once
// ImageLayerContext.h
// What the image viewer shows ABOUT the selected layer (its FITS header, its
// intensity unit) and how the Inspector words an axis. Plain string logic, no
// widgets and no VTK, so it is unit-tested.
//
// Layers stack in one window, and the window's own file is only the first of
// them: the header, the title and the unit are those of the layer the user
// selected, not of the base image.

#include "FitsHeaderCard.h"

#include <QString>
#include <QStringList>

#include <cmath>
#include <limits>

namespace visivo::layerctx {

/// The file of the layer at \a row of \a layerPaths, or \a basePath when the row
/// is out of range (nothing selected) or its path is empty.
inline QString pathOfLayer(const QStringList &layerPaths, int row, const QString &basePath)
{
    if (row < 0 || row >= layerPaths.size() || layerPaths.at(row).isEmpty())
        return basePath;
    return layerPaths.at(row);
}

/// The value of keyword \a key among FITS header \a cards (80-column images), or
/// an empty string. A value is read as the card parser reads it, so a BUNIT of
/// 'Jy/beam' keeps its slash. Commentary cards never carry a value.
inline QString headerKeyword(const QStringList &cards, const QString &key)
{
    for (const QString &raw : cards) {
        const FitsHeaderCard card = parseFitsHeaderCard(raw);
        if (!card.commentary && card.key.compare(key, Qt::CaseInsensitive) == 0)
            return card.value.trimmed();
    }
    return {};
}

/// Metres in one @p unit of a wavelength or length (um, micron, nm, Angstrom, mm, cm, m...);
/// 0 when the unit is not one of these.
inline double lengthUnitMetres(const QString &unit)
{
    const QString u = unit.trimmed().toLower();
    if (u == QLatin1String("m") || u == QLatin1String("meter") || u == QLatin1String("metre"))
        return 1.0;
    if (u == QLatin1String("um") || u == QLatin1String("micron") || u == QLatin1String("microns")
        || u == QStringLiteral("\u00b5m") || u == QStringLiteral("\u03bcm"))
        return 1e-6;
    if (u == QLatin1String("nm"))
        return 1e-9;
    if (u == QLatin1String("angstrom") || u == QStringLiteral("\u00e5") || u == QLatin1String("a"))
        return 1e-10;
    if (u == QLatin1String("mm"))
        return 1e-3;
    if (u == QLatin1String("cm"))
        return 1e-2;
    return 0.0;
}

/// Hz in one @p unit of frequency; 0 when it is not one.
inline double frequencyUnitHz(const QString &unit)
{
    const QString u = unit.trimmed().toLower();
    if (u == QLatin1String("hz"))
        return 1.0;
    if (u == QLatin1String("khz"))
        return 1e3;
    if (u == QLatin1String("mhz"))
        return 1e6;
    if (u == QLatin1String("ghz"))
        return 1e9;
    return 0.0;
}

/// The wavelength of an image in metres from its header cards, NaN when it has none: a
/// WAVELENG / WAVELEN / WAVELNTH card, or the FREQ / WAVE spectral axis of a 2-D image.
/// The card has no standard unit: a WAVEUNIT (or the card's own unit) names it, and without
/// one a value of 1 or more is taken in micrometres (Herschel, Spitzer, WISE, JCMT: 70, 160,
/// 500) and a smaller one in metres (a radio 0.21), the two conventions in use. A spectral
/// axis is in the FITS default (Hz, m) unless its CUNIT says otherwise.
inline double wavelengthMetres(const QStringList &cards)
{
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    const auto number = [&cards](const QString &key) {
        bool ok = false;
        const double v = headerKeyword(cards, key).toDouble(&ok);
        return ok && std::isfinite(v) && v > 0.0 ? v : kNaN;
    };
    for (const char *key : { "WAVELENG", "WAVELEN", "WAVELNTH" }) {
        const double v = number(QLatin1String(key));
        if (!std::isfinite(v))
            continue;
        double unit = 0.0;
        for (const char *unitKey : { "WAVEUNIT", "WAVELUNI", "WAVUNIT" }) {
            unit = lengthUnitMetres(headerKeyword(cards, QLatin1String(unitKey)));
            if (unit > 0.0)
                break;
        }
        if (unit <= 0.0)
            unit = v >= 1.0 ? 1e-6 : 1.0;
        return v * unit;
    }
    for (int axis = 3; axis <= 4; ++axis) {
        const QString ctype = headerKeyword(cards, QStringLiteral("CTYPE%1").arg(axis)).trimmed().toUpper();
        const double crval = number(QStringLiteral("CRVAL%1").arg(axis));
        if (!std::isfinite(crval))
            continue;
        const QString cunit = headerKeyword(cards, QStringLiteral("CUNIT%1").arg(axis));
        if (ctype.startsWith(QLatin1String("FREQ"))) {
            const double hz = frequencyUnitHz(cunit);
            return 299792458.0 / (crval * (hz > 0.0 ? hz : 1.0));
        }
        if (ctype.startsWith(QLatin1String("WAVE"))) {
            const double m = lengthUnitMetres(cunit);
            return crval * (m > 0.0 ? m : 1.0);
        }
    }
    return kNaN;
}

/// An axis of the Inspector's axis table: its type, its unit, and whether the
/// image is collapsed along it. The third axis of a 2-D image (a velocity of
/// 'VRAD [m s-1]' in a continuum plane) is a coordinate of the plane, not a
/// unit of the values, and reads like one without the word.
inline QString axisTypeLabel(const QString &ctype, const QString &cunit, bool collapsed)
{
    const QString type = ctype.trimmed();
    const QString unit = cunit.trimmed();
    QStringList detail;
    if (!unit.isEmpty())
        detail << unit;
    if (collapsed)
        detail << QStringLiteral("collapsed");
    return detail.isEmpty() ? type : QStringLiteral("%1 (%2)").arg(type, detail.join(QStringLiteral(", ")));
}

/// The tooltip of an axis row: "Axis 3: VRAD (m s-1, collapsed)".
inline QString axisRowText(int axis, const QString &ctype, const QString &cunit, bool collapsed)
{
    return QStringLiteral("Axis %1: %2").arg(axis).arg(axisTypeLabel(ctype, cunit, collapsed));
}

} // namespace visivo::layerctx
