#pragma once
// CubeLayerPlane.h
// Which plane of a cube an image window shows when the cube is added as a layer
// (#875), and whether it can be shown at all. One rule for both ways a layer
// is read (the local reader and the backend), so the same file gives the same
// plane everywhere. Header-only and free of VTK and widgets: tests/ covers it.

#include <QString>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace visivo::cubelayer {

/// One FITS axis as the layer code reads it (AstroUtils carries the same).
struct Axis
{
    QString type;      ///< CTYPEn
    int size{ 1 };     ///< NAXISn
    double crval{ 0. };
    double crpix{ 1. };
    double cdelt{ 1. };
};

/// An axis that names a sky direction: RA--, DEC-, or the xLON / xLAT pairs
/// (GLON, ELAT, ...), with or without a projection suffix.
inline bool isCelestialAxis(const QString &ctype)
{
    const QString t = ctype.trimmed().toUpper();
    // "RA--" and "DEC-", not any word that starts with them (RADI-LSR is a
    // radio velocity).
    if (t == QLatin1String("RA") || t == QLatin1String("DEC") || t.startsWith(QLatin1String("RA--"))
        || t.startsWith(QLatin1String("DEC-")))
        return true;
    const QString head = t.left(4);
    return head.size() == 4
            && (head.mid(1) == QLatin1String("LON") || head.mid(1) == QLatin1String("LAT")
                || head.mid(2) == QLatin1String("LN") || head.mid(2) == QLatin1String("LT"));
}

/// The axes of anything that reads a FITS header the way AstroUtils does
/// (getAxisCount, getAxisType, getDimensions, getReferenceValues,
/// getReferencePixels, getIncrements), so the local reader and the backend's
/// header go through the same check.
template<class Header>
std::vector<Axis> axesOf(const Header &h)
{
    std::vector<Axis> axes;
    const int count = std::min(h.getAxisCount(), 4);
    for (int i = 0; i < count; ++i)
        axes.push_back({ QString::fromStdString(h.getAxisType(i)), h.getDimensions()[i],
                         h.getReferenceValues()[i], h.getReferencePixels()[i],
                         h.getIncrements()[i] });
    return axes;
}

/// The name of a STOKES axis value (FITS standard codes), or the number.
inline QString stokesName(double code)
{
    switch (static_cast<int>(std::lround(code))) {
    case 1: return QStringLiteral("I");
    case 2: return QStringLiteral("Q");
    case 3: return QStringLiteral("U");
    case 4: return QStringLiteral("V");
    case -1: return QStringLiteral("RR");
    case -2: return QStringLiteral("LL");
    case -3: return QStringLiteral("RL");
    case -4: return QStringLiteral("LR");
    case -5: return QStringLiteral("XX");
    case -6: return QStringLiteral("YY");
    case -7: return QStringLiteral("XY");
    case -8: return QStringLiteral("YX");
    default: return QString::number(code, 'g', 6);
    }
}

struct PlaneCheck
{
    bool ok{ true };
    QString error;    ///< why a plane of this cube cannot be a layer; empty when ok
    QString stokes;   ///< the Stokes plane shown, when the cube has a real Stokes axis
};

/// Can the plane of this image or cube be laid over an image? A plane is x by y
/// of the file: its two first axes must be the sky, or the picture is a
/// position-velocity cut or a spectrum, and aligning it to an image through
/// its WCS means nothing. Refused only when an axis is NAMED and is not a sky
/// one, with both names in the message; a header with no axis names at all
/// goes on to the "no celestial solution" check, which says that. A real
/// Stokes axis (more than one plane) is not refused: the plane shown is its
/// first, which is named here so the layer can say so.
inline PlaneCheck checkSkyPlane(const std::vector<Axis> &axes)
{
    PlaneCheck check;
    if (axes.size() < 2)
        return check;
    const bool named = !axes[0].type.trimmed().isEmpty() || !axes[1].type.trimmed().isEmpty();
    if (named && (!isCelestialAxis(axes[0].type) || !isCelestialAxis(axes[1].type))) {
        const auto name = [](const Axis &a) {
            return a.type.trimmed().isEmpty() ? QStringLiteral("(no CTYPE)") : a.type.trimmed();
        };
        const bool cube = axes.size() >= 3 && axes[2].size > 1;
        check.ok = false;
        check.error = cube
                ? QStringLiteral("The first two axes of this cube are %1 and %2, not sky "
                                 "coordinates, so a plane of it cannot be laid over an image.")
                          .arg(name(axes[0]), name(axes[1]))
                : QStringLiteral("The axes of this image are %1 and %2, not sky coordinates, so "
                                 "it cannot be laid over another image.")
                          .arg(name(axes[0]), name(axes[1]));
        return check;
    }
    for (std::size_t i = 2; i < axes.size(); ++i) {
        if (axes[i].type.trimmed().toUpper().startsWith(QLatin1String("STOKES"))
            && axes[i].size > 1) {
            check.stokes = stokesName(axes[i].crval + (1.0 - axes[i].crpix) * axes[i].cdelt);
            break;
        }
    }
    return check;
}

/// A layer made from a cube (#861): the backend opened it as kind "cube", or the
/// local reader returned more than one plane. Both ways of loading a layer ask
/// this, so a cube layer is marked the same on either, and removing the base
/// layer never makes it the new base (a window on it would be a cube window).
inline bool isCubeLayer(const QString &backendKind, int localDepth)
{
    return backendKind == QLatin1String("cube") || localDepth > 1;
}

/// True when @p n floats from @p data hold at least one finite value.
inline bool hasFinite(const float *data, std::size_t n)
{
    for (std::size_t i = 0; i < n; ++i)
        if (std::isfinite(data[i]))
            return true;
    return false;
}

/// The first plane of @p planes contiguous planes of @p planePixels floats that
/// holds a finite value, or -1 when every one is blank.
inline int firstFinitePlane(const float *data, std::size_t planePixels, int planes)
{
    for (int k = 0; k < planes; ++k)
        if (hasFinite(data + static_cast<std::size_t>(k) * planePixels, planePixels))
            return k;
    return -1;
}

/// What the layer shows, for the status line and the layer's name: the channel
/// (1-based), how many there are, whether blank channels were skipped to reach
/// it, and the Stokes plane of a polarisation cube. Empty for an image.
inline QString describePlane(int channelIndex, int channels, const QString &stokes)
{
    if (channels < 1)
        return {};
    QString text = QStringLiteral("channel %1 of %2").arg(channelIndex + 1).arg(channels);
    if (channelIndex > 0)
        text += QStringLiteral(", the first with data");
    if (!stokes.isEmpty())
        text = QStringLiteral("Stokes %1, ").arg(stokes) + text;
    return text;
}

}   // namespace visivo::cubelayer
