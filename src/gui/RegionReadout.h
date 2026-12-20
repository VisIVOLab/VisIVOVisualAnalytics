#ifndef RegionReadout_h
#define RegionReadout_h

// RegionReadout.h
// The live numbers shown while a region is being dragged.
//
// Until now the statistics of a region appeared only when the drag ended, in a
// dialog: you chose the region blind, read the numbers, closed the dialog and
// dragged again. The readout puts the sum and the mean under the cursor while
// the region is still being drawn — which is what makes the *choice* of region
// something you can aim.
//
// That has a cost the final dialog does not have: it runs on every mouse move.
// The full statistics sort the pixels (for the median and the MAD), which on a
// megapixel region is a tenth of a second per move — so the readout computes
// only what one pass can give, over at most a fixed budget of pixels, and says
// when it sampled rather than pretending the number is exact.

#include "RegionFullRes.h"
#include "RegionModel.h"

#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace visivo {

/// How many pixels the live readout is willing to touch per mouse move.
///
/// Measured on this budget (8192² float image, -O2, Apple M-series): a circular
/// region costs 0.16–0.26 ms and a 12-vertex polygon 0.75–1.2 ms, and — this is
/// the point of the stride — those figures are flat from 1 Mpx to 64 Mpx. A
/// mouse move at 60 Hz has 16 ms, so the readout spends at most ~7% of it.
/// The final statistics, computed once on release, use every pixel.
inline constexpr long long kRegionReadoutBudget = 200000;

/// Step between sampled pixels along each axis, so that a region of
/// ``pixels`` costs at most ``budget``. Always ≥ 1.
inline int regionSampleStride(long long pixels, long long budget = kRegionReadoutBudget)
{
    if (pixels <= 0 || budget <= 0)
        return 1;
    if (pixels <= budget)
        return 1;
    // The stride applies to both axes, so the cost falls as its square.
    const double ratio = static_cast<double>(pixels) / static_cast<double>(budget);
    return std::max(1, static_cast<int>(std::ceil(std::sqrt(ratio))));
}

/// The text of the readout: what the region is, which layer it was measured on, then Σ and μ.
///
/// `≈` marks a sampled figure. It is not decoration: a sampled sum is an
/// estimate scaled from a fraction of the pixels, and a reader who takes it for
/// the real integrated flux has been misled by a number that looked exact.
///
/// `layer` is given when the window holds more than one layer: the numbers are those of one
/// of them, and the others sit under the same region with other values (#948). `unit` is the
/// one the numbers are shown in; both are optional.
inline QString regionReadoutText(const QString &shape, double sum, double mean,
                                 long long validPixels, bool sampled,
                                 const QString &layer = QString(),
                                 const QString &unit = QString())
{
    QString head = shape;
    if (!layer.isEmpty())
        head = head.isEmpty() ? layer : head + QStringLiteral("  ·  ") + layer;
    if (validPixels <= 0)
        return head.isEmpty() ? QStringLiteral("no valid pixels")
                              : head + QStringLiteral("  ·  no valid pixels");
    const QString mark = sampled ? QStringLiteral("≈ ") : QString();
    const QString suffix = unit.trimmed().isEmpty() ? QString() : QLatin1Char(' ') + unit.trimmed();
    const QString numbers = QStringLiteral("Σ %1%2%3  ·  μ %4%5%6")
                                    .arg(mark)
                                    .arg(sum, 0, 'g', 4)
                                    .arg(suffix)
                                    .arg(mark)
                                    .arg(mean, 0, 'g', 4)
                                    .arg(suffix);
    return head.isEmpty() ? numbers : head + QStringLiteral("  ·  ") + numbers;
}

/// A long name cut in the middle, so both its start and its end (a band, a unit) stay.
inline QString elideMiddleChars(const QString &text, int maxChars)
{
    if (maxChars < 5 || text.size() <= maxChars)
        return text;
    const int keep = maxChars - 1;   // one character for the ellipsis
    const int head = (keep + 1) / 2;
    return text.left(head) + QChar(0x2026) + text.right(keep - head);
}

/// The layer's name as the readout writes it: a file's extension dropped (".fits", ".fit",
/// ".fts", with ".gz"). A cutout the backend cached is named "<label>_l000.219_b+00.219__<hash>"
/// (the label made file-safe, the position, a hash of the request): the position and the hash
/// are dropped and the label gets its spaces back, so it reads as the survey's own name
/// ("Hi-GAL Mosaic 160 um"). Then cut in the middle to @p maxChars so its start and its end stay.
inline QString readoutLayerName(const QString &name, int maxChars = 34)
{
    QString n = name.trimmed();
    if (n.endsWith(QLatin1String(".gz"), Qt::CaseInsensitive))
        n.chop(3);
    for (const char *ext : { ".fits", ".fit", ".fts" })
        if (n.endsWith(QLatin1String(ext), Qt::CaseInsensitive)) {
            n.chop(static_cast<qsizetype>(std::strlen(ext)));
            break;
        }
    static const QRegularExpression hash(QStringLiteral("__[0-9a-f]{8}$"));
    static const QRegularExpression position(
            QStringLiteral("_l\\d+\\.\\d+_b[+-]?\\d+\\.\\d+$"));
    const qsizetype hashAt = n.indexOf(hash);
    if (hashAt > 0) {
        n.truncate(hashAt);
        const qsizetype posAt = n.indexOf(position);
        if (posAt > 0)
            n.truncate(posAt);
        n.replace(QLatin1Char('_'), QLatin1Char(' '));
    }
    return elideMiddleChars(n, maxChars);
}

/// What a cube's region numbers were measured on, in words: the channel (with the spectral
/// value the cube formats for it, "channel 123 (1420.4 MHz)"), the slice of another axis, or
/// the map shown (a moment map, by its name). The cube's readout and its statistics say this
/// in the place the image window puts the layer's name (#970).
///
/// @p channel is 0-based, -1 when it is not known. @p spectral is the cube's own text for the
/// channel, given only when the cube's spectral axis is physical (the caller reads that from the
/// axis descriptor): empty, the label is the channel's number alone. @p mapName, when given, is
/// what was measured instead of a channel. @p sliceAxis is the letter of the axis a slice was
/// cut along when that is not the spectral one.
inline QString regionSurfaceLabel(int channel, const QString &spectral, const QString &mapName,
                                  const QString &sliceAxis = QString())
{
    if (!mapName.trimmed().isEmpty())
        return readoutLayerName(mapName, 40);
    if (channel < 0)
        return QStringLiteral("current 2D slice");
    const QString axis = sliceAxis.trimmed();
    if (!axis.isEmpty())
        return QStringLiteral("slice %1 along %2").arg(channel + 1).arg(axis);
    QString label = QStringLiteral("channel %1").arg(channel + 1);
    const QString value = spectral.trimmed();
    if (!value.isEmpty())
        label += QStringLiteral(" (%1)").arg(value);
    return label;
}

/// Which map a cube's region was measured on, when it is a map and not a channel: the product
/// id, empty for a channel. One answer for the readout, the statistics and the flux, so a slice
/// wearing a moment map is that map in all of them (#970).
///
/// A Channels pane (@p onChannels) is a channel. A product pane is its product. Otherwise the 2-D
/// view's own surface: the slice (a channel, unless it wears a map, @p backdropId) or the moment
/// the pipeline holds, else the one computed last.
inline QString regionSurfaceProductId(const QString &paneProduct, bool onChannels,
                                      bool viewingSlice, const QString &backdropId,
                                      const QString &pipelineId, const QString &lastComputedId)
{
    if (onChannels)
        return QString();
    if (!paneProduct.isEmpty())
        return paneProduct;
    if (viewingSlice)
        return backdropId;
    return pipelineId.isEmpty() ? lastComputedId : pipelineId;
}

/// The unit of a region's numbers: the map's own when a map was measured, the cube's shown
/// brightness unit for a channel; "-" (the backend's "none") reads as no unit.
inline QString regionSurfaceUnit(const QString &productId, const QString &productUnit,
                                 const QString &brightnessUnit)
{
    const QString unit = (productId.isEmpty() ? brightnessUnit : productUnit).trimmed();
    return unit == QStringLiteral("-") ? QString() : unit;
}

/// A region's sum and pixel counts on a map shown below the cube's resolution: a displayed
/// pixel stands for a block of the file's, so Σ and the counts are scaled by the block's area
/// (on one basis, as regionQuickStats does for the image window) and marked as estimates.
struct RegionBlockScaled
{
    double sum{ 0. };
    long long validCount{ 0 };
    long long totalCount{ 0 };
    bool estimate{ false };
};
inline RegionBlockScaled regionScaledByBlock(double sum, long long validCount, long long totalCount,
                                             double spacingX, double spacingY, bool reduced)
{
    if (!reduced)
        return { sum, validCount, totalCount, false };
    const double block = std::max(1.0, spacingX) * std::max(1.0, spacingY);
    return { sum * block, static_cast<long long>(std::llround(validCount * block)),
             static_cast<long long>(std::llround(totalCount * block)), true };
}

/// The readout's text for a box @p maxPx wide: @p measure gives a text's width in pixels (its
/// widest line). The numbers and their unit are never cut: when the one-line text is too wide
/// the layer's name is shortened (@p layers, from the longest to the shortest form), then the
/// name and the shape go on a line above the numbers, and last the name is left out. When even
/// the numbers are wider than the box they take a line each (the sum, the mean).
template<typename Measure>
inline QString regionReadoutFitted(const QString &shape, double sum, double mean,
                                   long long validPixels, bool sampled,
                                   const QStringList &layers, const QString &unit, int maxPx,
                                   Measure measure)
{
    const auto widest = [&](const QString &text) {
        int w = 0;
        for (const QString &line : text.split(QLatin1Char('\n')))
            w = std::max(w, static_cast<int>(measure(line)));
        return w;
    };
    const QString numbers = regionReadoutText(QString(), sum, mean, validPixels, sampled,
                                              QString(), unit);
    QStringList forms = layers;
    forms << QString();
    // One line first, then the head above the numbers.
    for (const bool twoLines : { false, true }) {
        for (const QString &layer : std::as_const(forms)) {
            QString head = shape;
            if (!layer.isEmpty())
                head = head.isEmpty() ? layer : head + QStringLiteral("  ·  ") + layer;
            const QString text = twoLines
                    ? (head.isEmpty() ? numbers : head + QLatin1Char('\n') + numbers)
                    : regionReadoutText(shape, sum, mean, validPixels, sampled, layer, unit);
            if (widest(text) <= maxPx)
                return text;
        }
    }
    // Nothing fits on one line: the sum and the mean stand on a line each, the narrowest the
    // numbers can be, so the box clips as little as it can.
    QString stacked = numbers;
    return stacked.replace(QStringLiteral("  ·  "), QStringLiteral("\n"));
}

/// Where the readout box goes in a panel: the bottom-left corner of the plot, right of the
/// axis labels' gutter and above the x axis' gutter, so it never stands on a tick or a title.
/// All in the widget's pixels (y down): the plot's left and bottom edges, the gutters the axes
/// keep, the box's height and the gap to keep. The box is held inside the plot's top edge.
struct ReadoutSpot
{
    int x{ 0 };
    int y{ 0 };
};
inline ReadoutSpot readoutSpotInPlot(double plotLeft, double plotTop, double plotBottom,
                                     double gutterLeft, double gutterBottom, int boxHeight,
                                     int gap = 8)
{
    const double y = std::max(plotTop + gap, plotBottom - gutterBottom - boxHeight - gap);
    return { static_cast<int>(std::lround(plotLeft + gutterLeft + gap)), static_cast<int>(std::lround(y)) };
}

/// What the live readout can say of a region from the displayed pixels.
struct RegionQuickStats
{
    double sum{ 0. };
    double mean{ 0. };
    long long validCount{ 0 };
    bool sampled{ false };
};

/// Sum and mean only, in one pass, over at most a fixed budget of pixels.
///
/// The full statistics sort the values (median, MAD); doing that on every mouse
/// move costs a tenth of a second on a megapixel region. This is what the live
/// readout can afford, and when it has to sample it says so.
///
/// `extent` is {xmin, xmax, ymin, ymax} of the displayed pixels held; `valueAt(x, y)`
/// reads one. Below full resolution (`grid.reduced()`) a displayed pixel stands for a
/// block, so the sum is scaled by the block's area and marked as an estimate.
///
/// A Point has no area to sum: it reads the displayed pixel nearest to it. On a decimated
/// overview the point falls between sampled pixels, and the test "is a pixel centre in
/// the region" finds none, which reported "no valid pixels" for a point on finite data (#948).
template <class ValueAt>
RegionQuickStats regionQuickStats(const regions::Region &region, const DisplayGrid &grid,
                                  const std::array<int, 4> &extent, ValueAt valueAt)
{
    RegionQuickStats quick;
    if (region.shape == regions::Shape::Point) {
        const int x = static_cast<int>(std::lround(
                grid.extentX0 + (region.center[0] - grid.originX) / grid.spacingX));
        const int y = static_cast<int>(std::lround(
                grid.extentY0 + (region.center[1] - grid.originY) / grid.spacingY));
        if (x < extent[0] || x > extent[1] || y < extent[2] || y > extent[3])
            return quick;
        const double value = valueAt(x, y);
        if (!std::isfinite(value))
            return quick;
        quick.sum = quick.mean = value;
        quick.validCount = 1;
        quick.sampled = grid.reduced();   // the pixel next to it, not the one under it
        return quick;
    }

    const auto b = displayedVoxelBounds(region, grid);
    const int x0 = std::max(extent[0], b[0]), x1 = std::min(extent[1], b[1]);
    const int y0 = std::max(extent[2], b[2]), y1 = std::min(extent[3], b[3]);
    if (x1 < x0 || y1 < y0)
        return quick;

    const long long box = static_cast<long long>(x1 - x0 + 1) * (y1 - y0 + 1);
    const int stride = regionSampleStride(box);
    quick.sampled = stride > 1;

    double sum = 0.0;
    long long counted = 0;
    for (int y = y0; y <= y1; y += stride) {
        for (int x = x0; x <= x1; x += stride) {
            if (!displayedVoxelIn(region, grid, x, y))
                continue;
            const double value = valueAt(x, y);
            if (!std::isfinite(value))
                continue;
            sum += value;
            ++counted;
        }
    }
    if (counted == 0)
        return quick;

    quick.mean = sum / static_cast<double>(counted);
    // Scale the sum back to the whole region: the mean is unbiased under
    // sampling, the sum is not.
    const double scale = static_cast<double>(stride) * static_cast<double>(stride);
    quick.sum = quick.sampled ? sum * scale : sum;
    quick.validCount = quick.sampled ? static_cast<long long>(counted * scale) : counted;
    if (grid.reduced()) {
        // A displayed pixel stands for a block of the file's.
        const double block = grid.spacingX * grid.spacingY;
        quick.sum *= block;
        quick.validCount = static_cast<long long>(quick.validCount * block);
        quick.sampled = true;
    }
    return quick;
}

}   // namespace visivo

#endif   // RegionReadout_h
