#pragma once
// StokesUnits.h
// The maps of one polarisation computation can be shown in different units: each
// layer of the image window has its own brightness unit (mJy/beam for Jy/beam,
// issues #582 and #882), the base's and a companion layer's alike. A
// ratio or an angle that mixes them (P/I, a position angle, a spectral index)
// must first bring every layer to ONE unit, the one the base is shown in; the
// factor is pure arithmetic, so it is pinned by tests here.

#include <QString>

#include <cmath>

namespace visivo::stokes {

/// What a layer's values are multiplied by to be in the unit the base layer is
/// shown in: 1 for the base itself; for another layer the base's display scale over
/// the layer's own (a layer holds its file's values times its own scale, #882, 1 while
/// it is shown as read). A scale that is not a positive number leaves the values alone.
inline double toBaseUnit(bool isBase, double baseDisplayScale, double layerScale = 1.0)
{
    if (isBase || !(baseDisplayScale > 0.0) || !std::isfinite(baseDisplayScale)
        || !(layerScale > 0.0) || !std::isfinite(layerScale))
        return 1.0;
    return baseDisplayScale / layerScale;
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

/// What a layer of a polarisation set is: the base and its Stokes companions, or a map
/// computed from them. The image window keeps one per layer (vtkWindowImage::StokesRole).
enum class Role {
    None, I, Q, U, V,
    DerivedP,     ///< Linear pol intensity √(Q²+U²)
    DerivedPA,    ///< Linear pol angle ½·atan2(U,Q) in degrees
    DerivedFrac,  ///< Fractional pol P/I
    DerivedPdb,   ///< Bias-corrected P  √(max(0, P²−σ²))
    DerivedAlpha, ///< Spectral index   α = log(S₂/S₁) / log(ν₂/ν₁)
    DerivedRM,    ///< Faraday rotation measure (rad m⁻²)
};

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

/// What the values of a layer of this role measure: a brightness for the base, Q/U/V, P and
/// the debiased P; an angle, a ratio (P/I and the spectral index have no unit) or a rotation
/// measure for the other derived maps.
inline ValueKind valueKindOf(Role role)
{
    switch (role) {
    case Role::DerivedPA:
        return ValueKind::AngleDegrees;
    case Role::DerivedFrac:
    case Role::DerivedAlpha:
        return ValueKind::Dimensionless;
    case Role::DerivedRM:
        return ValueKind::RotationMeasure;
    case Role::None:
    case Role::I:
    case Role::Q:
    case Role::U:
    case Role::V:
    case Role::DerivedP:
    case Role::DerivedPdb:
        break;
    }
    return ValueKind::Brightness;
}

/// The colour-bar title of a layer of this role, given the unit the base is shown in.
inline QString roleValueTitle(Role role, const QString &brightnessUnit)
{
    return valueTitle(valueKindOf(role), brightnessUnit);
}

}   // namespace visivo::stokes
