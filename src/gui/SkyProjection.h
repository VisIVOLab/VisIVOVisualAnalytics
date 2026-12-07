#ifndef SkyProjection_h
#define SkyProjection_h

// SkyProjection.h
// The sky position of a pixel of the image or cube windows, and back (issues
// #575, #741). The file's own projection and rotation, read from its header
// into AstroUtils (LinkedDatasetSky), places a pixel exactly, whatever the
// projection; until that header has arrived (or when it could not be read)
// the linear plane about CRPIX the open response describes stands in:
//
//     world = CRVAL + (pixel + 1 - CRPIX) * CDELT      on each axis,
//
// which is right at the reference pixel and on a CAR grid with its reference
// on the equator, and tens of pixels wrong at the corners of a SFL or SIN cube.
//
// Pixels are 0-based (the viewers' worlds); positions are degrees in the
// file's own frame (no conversion to the displayed one). Plain logic on
// AstroUtils: unit-tested in tests/test_cube_sky.cpp.

#include "AstroUtils.h"

#include <array>
#include <cmath>

namespace visivo::skyproj {

/// The two sky axes of a dataset as the open response gives them.
struct LinearPlane
{
    std::array<double, 2> crval{ 0.0, 0.0 };
    std::array<double, 2> crpix{ 0.0, 0.0 };
    std::array<double, 2> cdelt{ 0.0, 0.0 };

    bool valid() const
    {
        for (std::size_t i = 0; i < 2; ++i)
            if (!std::isfinite(crval[i]) || !std::isfinite(crpix[i]) || !std::isfinite(cdelt[i])
                || std::abs(cdelt[i]) <= 1e-12)
                return false;
        return true;
    }
};

/// The fallback: the linear plane about CRPIX on each axis.
inline bool linearPixelToNative(const LinearPlane &plane, double px, double py, double &lon,
                                double &lat)
{
    if (!plane.valid())
        return false;
    lon = plane.crval[0] + (px + 1.0 - plane.crpix[0]) * plane.cdelt[0];
    lat = plane.crval[1] + (py + 1.0 - plane.crpix[1]) * plane.cdelt[1];
    return std::isfinite(lon) && std::isfinite(lat) && std::abs(lat) <= 90.0;
}

inline bool linearNativeToPixel(const LinearPlane &plane, double lon, double lat, double &px,
                                double &py)
{
    if (!plane.valid() || !std::isfinite(lon) || !std::isfinite(lat))
        return false;
    px = (lon - plane.crval[0]) / plane.cdelt[0] + plane.crpix[0] - 1.0;
    py = (lat - plane.crval[1]) / plane.cdelt[1] + plane.crpix[1] - 1.0;
    return std::isfinite(px) && std::isfinite(py);
}

/// The sky of pixel (px, py) through @p projected (the header's WCS) when there
/// is one, else through @p plane. False off the projection (outside a SIN disc,
/// beyond a pole): no coordinate is printed for a pixel that is nowhere.
inline bool pixelToNative(AstroUtils *projected, const LinearPlane &plane, double px, double py,
                          double &lon, double &lat)
{
    if (projected)
        return projected->pixelToNative(px, py, lon, lat);
    return linearPixelToNative(plane, px, py, lon, lat);
}

/// The pixel at (lon, lat), the inverse of pixelToNative. A position off the
/// image but on the projection is placed (a catalogue source past an edge).
inline bool nativeToPixel(AstroUtils *projected, const LinearPlane &plane, double lon, double lat,
                          double &px, double &py)
{
    if (projected)
        return projected->nativeToPixel(lon, lat, px, py);
    return linearNativeToPixel(plane, lon, lat, px, py);
}

}   // namespace visivo::skyproj

#endif   // SkyProjection_h
