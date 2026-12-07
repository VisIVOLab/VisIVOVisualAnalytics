#pragma once
// StokesUnits.h
// The maps of one polarisation computation can be shown in different units: the
// image window rescales only the base layer when its brightness unit changes
// (mJy/beam for Jy/beam, issue #582), while a companion layer stays as read. A
// ratio or an angle that mixes them (P/I, a position angle, a spectral index)
// must first bring every layer to ONE unit, the one the base is shown in; the
// factor is pure arithmetic, so it is pinned by tests here.

#include <QString>

#include <cmath>

namespace visivo::stokes {

/// What a layer's values are multiplied by to be in the unit the base layer is
/// shown in: 1 for the base itself, the base's display scale for a layer read
/// as it is. A scale that is not a positive number leaves the values alone.
inline double toBaseUnit(bool isBase, double baseDisplayScale)
{
    if (isBase || !(baseDisplayScale > 0.0) || !std::isfinite(baseDisplayScale))
        return 1.0;
    return baseDisplayScale;
}

/// Fractional linear polarisation P/I from the values of I, Q and U as the
/// layers hold them, each with its factor to the common unit. NaN where a value
/// is not finite or I is zero.
inline double fractionalPolarisation(double i, double q, double u, double factorI, double factorQ,
                                     double factorU)
{
    const double iu = i * factorI, qu = q * factorQ, uu = u * factorU;
    if (!std::isfinite(iu) || !std::isfinite(qu) || !std::isfinite(uu) || std::abs(iu) <= 1e-30)
        return std::nan("");
    return std::sqrt(qu * qu + uu * uu) / iu;
}

/// What a layer's values measure, for the title of its colour bar.
enum class ValueKind {
    Brightness,      ///< Stokes maps and P: in the unit the base is shown in
    AngleDegrees,    ///< polarisation angle
    Dimensionless,   ///< fractional polarisation, spectral index
    RotationMeasure  ///< Faraday rotation measure
};

/// The colour-bar title of a layer: the base's shown unit only for a brightness,
/// the layer's own unit for a derived map that is not one (an empty title for a
/// ratio or an index).
inline QString valueTitle(ValueKind kind, const QString &brightnessUnit)
{
    switch (kind) {
    case ValueKind::Brightness:
        return brightnessUnit;
    case ValueKind::AngleDegrees:
        return QStringLiteral("deg");
    case ValueKind::RotationMeasure:
        return QStringLiteral("rad/m^2");
    case ValueKind::Dimensionless:
        break;
    }
    return {};
}

}   // namespace visivo::stokes
