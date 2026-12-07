#pragma once
// StokesUnits.h
// The maps of one polarisation computation can be shown in different units: the
// image window rescales only the base layer when its brightness unit changes
// (mJy/beam for Jy/beam, issue #582), while a companion layer stays as read. A
// ratio or an angle that mixes them (P/I, a position angle, a spectral index)
// must first bring every layer to ONE unit, the one the base is shown in; the
// factor is pure arithmetic, so it is pinned by tests here.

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

}   // namespace visivo::stokes
