#pragma once
// LayerBlend.h
// The arithmetic of the image viewer's Blend mode: how the colours of the
// visible layers add up, which single-hue colour map "Colour by wavelength"
// gives each layer (and how the hues are balanced when there are more than
// three), and how a layer is resampled onto the base image's grid.
// Standard C++ only (no Qt, no VTK), so it is unit-tested; the window feeds it
// the colours its layers' lookup tables produce.
//
// Normal blending draws each layer over the one below it, weighted by its
// opacity, so a red, a green and a blue layer wash each other out and an
// overlap never reaches white. Blend mode SUMS the layers' colours per
// pixel and clips at 1, which is how a three-colour composite is made: each
// layer is mapped black -> its hue, and the sum is the picture. A layer's
// opacity is its weight in the sum.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace visivo::blend {

struct Rgba8
{
    std::uint8_t r{ 0 }, g{ 0 }, b{ 0 }, a{ 0 };
};

/// The running sum for one pixel. \a any stays false while no layer had data
/// there, which is what keeps the picture transparent outside the inputs.
struct Accum
{
    float r{ 0 }, g{ 0 }, b{ 0 };
    bool any{ false };
};

/// The factor each colour channel of a layer is multiplied by before it joins the
/// sum: {1, 1, 1} for a layer on its own colour map, the hue balance (hueBalance)
/// for a layer of "Colour by wavelength".
using ChannelGain = std::array<float, 3>;

/// A colour (components 0..1) as the blend adds it: each channel times its gain. The colour
/// bars use the same call, so a bar's top colour is what the picture shows at that value.
inline void applyGain(double rgb[3], const ChannelGain &gain)
{
    for (int c = 0; c < 3; ++c)
        rgb[c] *= gain[static_cast<std::size_t>(c)];
}

/// Adds a layer's colour (the lookup table's 8-bit RGBA) to \a acc, scaled by
/// the layer's \a weight (its opacity), by the colour's own alpha and, per
/// channel, by \a gain.
inline void accumulate(Accum &acc, const std::uint8_t rgba[4], double weight,
                       const ChannelGain &gain = { 1.f, 1.f, 1.f })
{
    acc.any = true;
    const float k = static_cast<float>(std::max(0.0, weight) * rgba[3] / (255.0 * 255.0));
    acc.r += k * gain[0] * rgba[0];
    acc.g += k * gain[1] * rgba[1];
    acc.b += k * gain[2] * rgba[2];
}

/// The pixel \a acc adds up to: each component clipped at 1. Opaque whenever a
/// layer had data (even if it sums to black), transparent otherwise.
inline Rgba8 finish(const Accum &acc)
{
    if (!acc.any)
        return {};
    const auto to8 = [](float v) {
        return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255.f));
    };
    return { to8(acc.r), to8(acc.g), to8(acc.b), 255 };
}

/// The six hues "Colour by wavelength" hands out, with the colour each map has at
/// the top of its range (every map runs black -> this, see ColorMaps.cpp).
struct Hue
{
    const char *map;
    std::array<double, 3> rgb;
};

inline const std::array<Hue, 6> &hueTable()
{
    static const std::array<Hue, 6> kHues = { {
            { "PureRed", { 1, 0, 0 } },
            { "PureYellow", { 1, 1, 0 } },
            { "PureGreen", { 0, 1, 0 } },
            { "PureCyan", { 0, 1, 1 } },
            { "PureBlue", { 0, 0, 1 } },
            { "PureMagenta", { 1, 0, 1 } },
    } };
    return kHues;
}

/// Index into hueTable() of the hue map \a hueIndex of \a count layers gets:
/// three layers are exactly red, green, blue; two are red and blue; four or five
/// are spread over the same red -> blue run (red, yellow, green, cyan, blue:
/// longest wavelength red, as in a false-colour picture); more than five cycle
/// through those hues and magenta, one per layer.
inline int hueIndex(int index, int count)
{
    if (count < 2)
        return 0;
    index = std::clamp(index, 0, count - 1);
    if (count > 5)
        return index % 6;
    return static_cast<int>(std::lround(4.0 * index / (count - 1)));
}

/// The black -> hue colour map "Colour by wavelength" gives layer \a index of
/// \a count (see hueIndex for the run of hues).
inline const char *hueMapName(int index, int count)
{
    return hueTable()[static_cast<std::size_t>(hueIndex(index, count))].map;
}

/// The position of the colour map called \a name in hueTable(), -1 for any other
/// map (a layer the user coloured themselves is not part of the balance).
inline int hueIndexOfMap(const std::string &name)
{
    const auto &table = hueTable();
    for (std::size_t i = 0; i < table.size(); ++i)
        if (name == table[i].map)
            return static_cast<int>(i);
    return -1;
}

/// How much each colour channel is scaled so that a stack of hue layers does not
/// tilt towards one primary. Each hue contributes its top colour to the R, G and
/// B totals T; with three layers (red, green, blue) the totals are equal, but
/// five hues (red, yellow, green, cyan, blue) give T = (2, 3, 2): green is in
/// three of them, and where every band is bright the sum is a washed-out green
/// instead of white. The gain of channel c is
///
///     g_c = min(T_R, T_G, T_B) / T_c
///
/// so the totals become equal (every channel's total is the smallest of the
/// three: all three gains are <= 1, nothing is brightened, and the channel that
/// is already scarcest keeps its full strength). Layers at full value then sum
/// to white, as in a multi-filter composite. Equal totals already hold for
/// three, four and six hues (gain 1: nothing changes); five, seven, eight, ...
/// are the ones that are corrected. \a hueIndices are the entries of hueTable()
/// that the tool gave to the layers it coloured together (the applied set); a channel no hue touches (two layers: red and blue)
/// has nothing to balance, so the gain is 1 for all three.
inline ChannelGain hueBalance(const std::vector<int> &hueIndices)
{
    double total[3] = { 0, 0, 0 };
    const auto &table = hueTable();
    for (int i : hueIndices) {
        if (i < 0 || i >= static_cast<int>(table.size()))
            continue;
        for (int c = 0; c < 3; ++c)
            total[c] += table[static_cast<std::size_t>(i)].rgb[static_cast<std::size_t>(c)];
    }
    const double lowest = std::min({ total[0], total[1], total[2] });
    if (lowest <= 0.0)
        return { 1.f, 1.f, 1.f };
    return { static_cast<float>(lowest / total[0]), static_cast<float>(lowest / total[1]),
             static_cast<float>(lowest / total[2]) };
}

/// The order the RGB composite starts its list in: layer rows with the longest
/// wavelength first (it becomes red) when the headers of EVERY layer give one,
/// otherwise the layers' own order. \a wavelengthByRow holds NaN for a layer
/// whose header says nothing.
inline std::vector<int> rgbRowOrder(const std::vector<double> &wavelengthByRow)
{
    std::vector<int> rows(wavelengthByRow.size());
    for (std::size_t i = 0; i < rows.size(); ++i)
        rows[i] = static_cast<int>(i);
    const bool allKnown = std::all_of(wavelengthByRow.begin(), wavelengthByRow.end(),
                                      [](double w) { return std::isfinite(w); });
    if (allKnown)
        std::stable_sort(rows.begin(), rows.end(), [&](int a, int b) {
            return wavelengthByRow[static_cast<std::size_t>(a)]
                    > wavelengthByRow[static_cast<std::size_t>(b)];
        });
    return rows;
}

// ── Resampling onto the base image's grid ───────────────────────────────────

/// x' = a x + b y + e, y' = c x + d y + f: how pixel indices of one grid land
/// on another. A layer is stored with its own spacing, origin and rotation; the
/// blend needs it in the base image's pixel indices.
struct Affine2D
{
    double a{ 1 }, b{ 0 }, c{ 0 }, d{ 1 }, e{ 0 }, f{ 0 };

    std::array<double, 2> apply(double x, double y) const
    {
        return { a * x + b * y + e, c * x + d * y + f };
    }
    /// The inverse; \a ok is false for a singular map (spacing 0).
    Affine2D inverse(bool *ok = nullptr) const
    {
        const double det = a * d - b * c;
        const bool good = std::isfinite(det) && std::fabs(det) > 1e-300;
        if (ok)
            *ok = good;
        if (!good)
            return {};
        Affine2D r;
        r.a = d / det;
        r.b = -b / det;
        r.c = -c / det;
        r.d = a / det;
        r.e = -(r.a * e + r.b * f);
        r.f = -(r.c * e + r.d * f);
        return r;
    }
    /// The map that applies \a first, then this one.
    Affine2D after(const Affine2D &first) const
    {
        Affine2D r;
        r.a = a * first.a + b * first.c;
        r.b = a * first.b + b * first.d;
        r.c = c * first.a + d * first.c;
        r.d = c * first.b + d * first.d;
        r.e = a * first.e + b * first.f + e;
        r.f = c * first.e + d * first.f + f;
        return r;
    }
};

/// A layer coloured by "Colour by wavelength": the hue map the tool gave it and the
/// gain of the whole set the tool coloured together (hueBalance over that set, not
/// over what is visible later, so hiding a band does not recolour the others).
/// The window keeps one per such layer; it applies only while the layer still has
/// that map, so a map picked by hand, even another hue, is never balanced.
struct HueMark
{
    std::string map;
    ChannelGain gain{ 1.f, 1.f, 1.f };
};

/// Whether a layer of \a srcWidth x \a srcHeight pixels overlaps the base image
/// (\a baseWidth x \a baseHeight), \a srcToBase taking its pixel indices to the
/// base's. The test is on the bounding box of the layer's footprint, so a
/// rotated layer that only just misses the corner may still count; one of
/// another field never does. Touching edges are not an overlap.
inline bool footprintOverlapsBase(const Affine2D &srcToBase, int srcWidth, int srcHeight,
                                  int baseWidth, int baseHeight)
{
    if (srcWidth < 1 || srcHeight < 1 || baseWidth < 1 || baseHeight < 1)
        return false;
    double lowX = std::numeric_limits<double>::infinity(), highX = -lowX, lowY = lowX, highY = -lowX;
    for (int corner = 0; corner < 4; ++corner) {
        const double x = (corner & 1) ? srcWidth - 0.5 : -0.5;
        const double y = (corner & 2) ? srcHeight - 0.5 : -0.5;
        const auto p = srcToBase.apply(x, y);
        lowX = std::min(lowX, p[0]);
        highX = std::max(highX, p[0]);
        lowY = std::min(lowY, p[1]);
        highY = std::max(highY, p[1]);
    }
    if (!std::isfinite(lowX) || !std::isfinite(highX) || !std::isfinite(lowY)
        || !std::isfinite(highY))
        return false;
    return lowX < baseWidth - 0.5 && highX > -0.5 && lowY < baseHeight - 0.5 && highY > -0.5;
}

/// A read-only float image: \a data holds width * height values, row 0 first.
struct FloatImage
{
    const float *data{ nullptr };
    int width{ 0 };
    int height{ 0 };
};

/// The value of \a src at fractional pixel index (x, y): bilinear over the
/// FINITE neighbours (a blank neighbour does not darken the edge next to it),
/// NaN outside the image (but not within half a pixel of its edge, where the edge pixel's value
/// is kept) or when all four neighbours are blank. Pixel centres
/// are at integer indices, so a sample on a pixel returns that pixel exactly.
inline float sampleBilinear(const FloatImage &src, double x, double y)
{
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    // A base pixel whose centre is up to half a source pixel past the footprint still overlaps
    // the layer's edge pixel (a coarser layer's edge falls inside a finer base's last rows): it
    // takes that pixel's value instead of counting as no data, which left an edge strip with
    // the other layers' colours only (#916). Farther out is no data.
    constexpr double kEdgeReach = 0.5;
    if (!src.data || !(x > -0.5 - kEdgeReach) || !(y > -0.5 - kEdgeReach)
        || !(x < src.width - 0.5 + kEdgeReach) || !(y < src.height - 0.5 + kEdgeReach))
        return nan;
    const double fx = std::floor(x), fy = std::floor(y);
    const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
    const double tx = x - fx, ty = y - fy;
    double acc = 0, wsum = 0;
    for (int j = 0; j < 2; ++j) {
        for (int i = 0; i < 2; ++i) {
            const int xi = std::clamp(x0 + i, 0, src.width - 1);
            const int yi = std::clamp(y0 + j, 0, src.height - 1);
            const float v = src.data[static_cast<std::size_t>(yi) * static_cast<std::size_t>(src.width)
                                     + static_cast<std::size_t>(xi)];
            if (!std::isfinite(v))
                continue;
            const double w = (i ? tx : 1.0 - tx) * (j ? ty : 1.0 - ty);
            acc += w * v;
            wsum += w;
        }
    }
    return wsum > 0.0 ? static_cast<float>(acc / wsum) : nan;
}

/// Rows [row0, row1) of the output, which is \a src seen on the base grid
/// decimated by \a step: output pixel (ox, oy) stands for the step x step block
/// of base pixels centred at base index ((ox + 0.5) step - 0.5, ...).
/// \a srcToBase takes a source pixel index to a base pixel index. With step > 1
/// the block is averaged over a grid of at most 4 x 4 sub-samples, so a point
/// source does not fall between samples when the image is shown reduced.
/// \a out receives (row1 - row0) * outWidth floats, NaN where \a src has no data.
inline void resampleRows(const FloatImage &src, const Affine2D &srcToBase, int step, int outWidth,
                         int row0, int row1, float *out)
{
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    bool ok = false;
    const Affine2D baseToSrc = srcToBase.inverse(&ok);
    if (!ok || step < 1) {
        const std::size_t n = static_cast<std::size_t>(std::max(0, row1 - row0))
                * static_cast<std::size_t>(std::max(0, outWidth));
        std::fill(out, out + n, nan);
        return;
    }
    const int sub = std::min(step, 4);
    for (int oy = row0; oy < row1; ++oy) {
        float *row = out + static_cast<std::size_t>(oy - row0) * static_cast<std::size_t>(outWidth);
        for (int ox = 0; ox < outWidth; ++ox) {
            double acc = 0;
            int hits = 0;
            for (int sy = 0; sy < sub; ++sy) {
                for (int sx = 0; sx < sub; ++sx) {
                    const double bx = (ox + (sx + 0.5) / sub) * step - 0.5;
                    const double by = (oy + (sy + 0.5) / sub) * step - 0.5;
                    const auto p = baseToSrc.apply(bx, by);
                    const float v = sampleBilinear(src, p[0], p[1]);
                    if (std::isfinite(v)) {
                        acc += v;
                        ++hits;
                    }
                }
            }
            row[ox] = hits > 0 ? static_cast<float>(acc / hits) : nan;
        }
    }
}

/// The decimation step that brings a width x height base grid within
/// \a pixelBudget pixels for display: 1 when it already fits.
inline int displayStep(int width, int height, long long pixelBudget)
{
    if (width <= 0 || height <= 0 || pixelBudget <= 0)
        return 1;
    int step = 1;
    while (static_cast<long long>((width + step - 1) / step)
                   * static_cast<long long>((height + step - 1) / step)
           > pixelBudget)
        ++step;
    return step;
}

// ── Values to colours: the rule the image blend and the field composite share ──

/// \a src clamped to the table's range (either order), NaN kept. A saturated
/// pixel then takes the table's top colour whatever it does outside its range.
inline void clampToRange(const float *src, std::size_t n, double rangeA, double rangeB, float *out)
{
    const float lo = static_cast<float>(std::min(rangeA, rangeB));
    const float hi = static_cast<float>(std::max(rangeA, rangeB));
    for (std::size_t i = 0; i < n; ++i)
        out[i] = std::isnan(src[i]) ? src[i] : std::clamp(src[i], lo, hi);
}

/// The no-data rule: a NaN value is a transparent pixel, whatever colour the
/// table gives NaN. \a rgba holds 4 bytes a pixel.
inline void clearNoData(const float *values, std::size_t n, std::uint8_t *rgba)
{
    for (std::size_t i = 0; i < n; ++i) {
        if (std::isnan(values[i]))
            rgba[i * 4 + 0] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = rgba[i * 4 + 3] = 0;
    }
}

}   // namespace visivo::blend
