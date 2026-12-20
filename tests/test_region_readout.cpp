// test_region_readout.cpp
// See TestRegionReadout.h.

#include "TestRegionReadout.h"

#include "RegionReadout.h"

#include <QTest>

#include <array>
#include <limits>

using visivo::DisplayGrid;
using visivo::kRegionReadoutBudget;
using visivo::regionQuickStats;
using visivo::regionReadoutText;
using visivo::regionSampleStride;
using visivo::regionScaledByBlock;
using visivo::regionSurfaceLabel;
using visivo::regionSurfaceProductId;
using visivo::regionSurfaceUnit;

void TestRegionReadout::aSmallRegionIsReadWhole()
{
    // Anything inside the budget is exact: no stride, no "≈".
    QCOMPARE(regionSampleStride(1), 1);
    QCOMPARE(regionSampleStride(kRegionReadoutBudget), 1);
}

void TestRegionReadout::aLargeRegionIsSampledWithinTheBudget()
{
    // The readout runs on every mouse move, so the cost has to be bounded: a
    // megapixel region must not be read pixel by pixel while the user drags.
    for (long long pixels : { 400000LL, 1000000LL, 16000000LL, 250000000LL }) {
        const int stride = regionSampleStride(pixels);
        QVERIFY(stride > 1);
        const long long touched = pixels / (static_cast<long long>(stride) * stride);
        QVERIFY2(touched <= kRegionReadoutBudget,
                 qPrintable(QStringLiteral("%1 pixels, stride %2 → %3 touched")
                                    .arg(pixels).arg(stride).arg(touched)));
    }
}

void TestRegionReadout::theStrideIsNeverZero()
{
    // A zero stride is an infinite loop in the sampler.
    QCOMPARE(regionSampleStride(0), 1);
    QCOMPARE(regionSampleStride(-5), 1);
    QCOMPARE(regionSampleStride(1000000, 0), 1);
}

void TestRegionReadout::theTextCarriesBothNumbers()
{
    const QString text = regionReadoutText(QStringLiteral("Circle"), 3410.0, 1.88, 1813, false);
    QVERIFY(text.contains(QStringLiteral("Circle")));
    QVERIFY(text.contains(QStringLiteral("Σ")));
    QVERIFY(text.contains(QStringLiteral("μ")));
    QVERIFY(!text.contains(QStringLiteral("≈")));
}

void TestRegionReadout::sampledFiguresAreMarkedAsEstimates()
{
    // A sampled sum is scaled up from a fraction of the pixels. Printed bare it
    // reads as the integrated flux, which it is not.
    const QString text = regionReadoutText(QStringLiteral("Box"), 3410.0, 1.88, 1000000, true);
    QVERIFY(text.contains(QStringLiteral("≈")));
}

void TestRegionReadout::anEmptyRegionSaysSoInsteadOfShowingZero()
{
    // Σ 0 over a region of blanked pixels is a measurement; "no valid pixels"
    // is the truth.
    const QString text = regionReadoutText(QStringLiteral("Box"), 0.0, 0.0, 0, false);
    QVERIFY(text.contains(QStringLiteral("no valid pixels")));
    QVERIFY(!text.contains(QStringLiteral("Σ")));
}

void TestRegionReadout::theTextNamesTheLayerAndTheUnit()
{
    const QString text = regionReadoutText(QStringLiteral("Box 1"), 3.67e8, 3527.0, 100, false,
                                           QStringLiteral("Hi-GAL Mosaic 160 um (base)"),
                                           QStringLiteral("MJy/sr"));
    QCOMPARE(text,
             QStringLiteral("Box 1  ·  Hi-GAL Mosaic 160 um (base)  ·  Σ 3.67e+08 MJy/sr"
                            "  ·  μ 3527 MJy/sr"));
    // Without them it reads as before.
    QCOMPARE(regionReadoutText(QStringLiteral("Box 1"), 3.67e8, 3527.0, 100, false),
             QStringLiteral("Box 1  ·  Σ 3.67e+08  ·  μ 3527"));
    // A layer and no unit, a unit and no layer.
    QVERIFY(regionReadoutText(QStringLiteral("Box"), 1.0, 1.0, 4, false, QStringLiteral("L"))
                    .contains(QStringLiteral("Box  ·  L  ·  Σ")));
    QVERIFY(regionReadoutText(QStringLiteral("Box"), 1.0, 1.0, 4, false, {}, QStringLiteral("Jy"))
                    .contains(QStringLiteral("Σ 1 Jy  ·  μ 1 Jy")));
    // An empty region still names its layer.
    QVERIFY(regionReadoutText(QStringLiteral("Box"), 0.0, 0.0, 0, false, QStringLiteral("L"),
                              QStringLiteral("Jy"))
                    .contains(QStringLiteral("Box  ·  L  ·  no valid pixels")));
}

void TestRegionReadout::aCubeRegionNamesItsChannelAndSpectralValue()
{
    // The channel is 0-based inside, 1-based for the reader; the cube's own spectral text follows.
    QCOMPARE(regionSurfaceLabel(122, QStringLiteral("1420.4 MHz"), {}),
             QStringLiteral("channel 123 (1420.4 MHz)"));
    QCOMPARE(regionSurfaceLabel(0, QStringLiteral("-120.5 km/s LSRK"), {}),
             QStringLiteral("channel 1 (-120.5 km/s LSRK)"));
    // A cube with no physical axis gives no spectral text: the channel's number alone.
    QCOMPARE(regionSurfaceLabel(4, {}, {}), QStringLiteral("channel 5"));
    // A slice cut along another axis is not a channel.
    QCOMPARE(regionSurfaceLabel(7, QString(), {}, QStringLiteral("x")),
             QStringLiteral("slice 8 along x"));
    // Nothing known of the plane: the older wording.
    QCOMPARE(regionSurfaceLabel(-1, {}, {}), QStringLiteral("current 2D slice"));
}

void TestRegionReadout::aCubeRegionNamesTheMomentMapItWasMeasuredOn()
{
    // A map wins over the channel, and its name reads as the layer's does.
    QCOMPARE(regionSurfaceLabel(12, QStringLiteral("1420.4 MHz"), QStringLiteral("Moment 0 (HI)")),
             QStringLiteral("Moment 0 (HI)"));
    QCOMPARE(regionSurfaceLabel(-1, {}, QStringLiteral("cube_moment0.fits.gz")),
             QStringLiteral("cube_moment0"));
    // A long name is cut in the middle, not at its unit.
    const QString longName = QStringLiteral("Moment 0 of NGC 1234 between 1000 and 2000 km/s [Jy/beam km/s]");
    const QString shown = regionSurfaceLabel(-1, {}, longName);
    QVERIFY(shown.size() <= 40);
    QVERIFY(shown.startsWith(QStringLiteral("Moment 0")));
    QVERIFY(shown.endsWith(QStringLiteral("km/s]")));
}

void TestRegionReadout::aCubeReadoutCarriesTheChannelAndTheUnit()
{
    // The status line of Analyse Region: shape, what was measured, then Σ and μ in the unit.
    const QString text = regionReadoutText(
            QStringLiteral("Region 1"), 12.5, 0.25, 50, false,
            regionSurfaceLabel(122, QStringLiteral("1420.4 MHz"), {}),
            QStringLiteral("Jy/beam"));
    QCOMPARE(text,
             QStringLiteral("Region 1  ·  channel 123 (1420.4 MHz)  ·  Σ 12.5 Jy/beam"
                            "  ·  μ 0.25 Jy/beam"));
    // On a moment 0 the unit has the velocity in it, and is kept whole.
    QVERIFY(regionReadoutText(QStringLiteral("Region 1"), 1.0, 1.0, 4, false,
                              QStringLiteral("Moment 0"), QStringLiteral("Jy/beam km/s"))
                    .endsWith(QStringLiteral("μ 1 Jy/beam km/s")));
}

void TestRegionReadout::theSurfaceIsOneChoiceForReadoutAndFlux()
{
    const QString none;
    // A channel: a Channels pane, or the slice with no map on it.
    QVERIFY(regionSurfaceProductId({}, true, true, none, QStringLiteral("moment1"), none).isEmpty());
    QVERIFY(regionSurfaceProductId({}, false, true, none, QStringLiteral("moment1"), none).isEmpty());
    // The slice wearing a moment map is that map, not a channel.
    QCOMPARE(regionSurfaceProductId({}, false, true, QStringLiteral("moment0"),
                                    QStringLiteral("moment1"), none),
             QStringLiteral("moment0"));
    // A product pane is its product, even beside a backdrop.
    QCOMPARE(regionSurfaceProductId(QStringLiteral("moment2"), false, true,
                                    QStringLiteral("moment0"), none, none),
             QStringLiteral("moment2"));
    // The moment view: the pipeline's map, else the one computed last.
    QCOMPARE(regionSurfaceProductId({}, false, false, none, QStringLiteral("moment1"),
                                    QStringLiteral("moment0")),
             QStringLiteral("moment1"));
    QCOMPARE(regionSurfaceProductId({}, false, false, none, none, QStringLiteral("moment0")),
             QStringLiteral("moment0"));
    // The unit follows the surface: the map's own on a map, the shown brightness on a channel.
    QCOMPARE(regionSurfaceUnit(QStringLiteral("moment0"), QStringLiteral("Jy/beam m/s"),
                               QStringLiteral("Jy/beam")),
             QStringLiteral("Jy/beam m/s"));
    QCOMPARE(regionSurfaceUnit({}, QStringLiteral("Jy/beam m/s"), QStringLiteral("Jy/beam")),
             QStringLiteral("Jy/beam"));
    QVERIFY(regionSurfaceUnit(QStringLiteral("moment0"), QStringLiteral("-"), QStringLiteral("K"))
                    .isEmpty());
}

void TestRegionReadout::aReducedMapScalesTheSumAndTheCountsOnOneBasis()
{
    const auto full = regionScaledByBlock(10.0, 20, 25, 4.0, 4.0, false);
    QCOMPARE(full.sum, 10.0);
    QCOMPARE(full.validCount, 20LL);
    QVERIFY(!full.estimate);
    const auto reduced = regionScaledByBlock(10.0, 20, 25, 2.0, 3.0, true);
    QCOMPARE(reduced.sum, 60.0);
    QCOMPARE(reduced.validCount, 120LL);
    QCOMPARE(reduced.totalCount, 150LL);
    QVERIFY(reduced.estimate);
    // A spacing below 1 never shrinks the block.
    QCOMPARE(regionScaledByBlock(10.0, 20, 25, 0.5, 0.5, true).sum, 10.0);
}

void TestRegionReadout::theUnitIsKeptOnSampledFigures()
{
    const QString text = regionReadoutText(QStringLiteral("Box"), 10.0, 2.0, 100, true, {},
                                           QStringLiteral("K"));
    QVERIFY(text.contains(QStringLiteral("Σ ≈ 10 K")));
    QVERIFY(text.contains(QStringLiteral("μ ≈ 2 K")));
}

void TestRegionReadout::aLongNameIsCutInTheMiddle()
{
    const QString name = QStringLiteral("Hi-GAL_Mosaic_160um_l030_cutout_v2.fits");
    const QString cut = visivo::elideMiddleChars(name, 20);
    QCOMPARE(cut.size(), 20);
    QVERIFY(cut.startsWith(QStringLiteral("Hi-GAL_Mos")));
    QVERIFY(cut.endsWith(QStringLiteral("v2.fits")));
    QVERIFY(cut.contains(QChar(0x2026)));
    QCOMPARE(visivo::elideMiddleChars(QStringLiteral("short"), 20), QStringLiteral("short"));
}

namespace {
/// A 4x4 field sampled every 2nd pixel of a 8x8 file: displayed voxel (i, j) is source pixel
/// (2i, 2j) (origin 0, spacing 2), value 10*j + i.
struct Overview
{
    DisplayGrid grid;
    std::array<int, 4> extent{ 0, 3, 0, 3 };
    double blank{ std::numeric_limits<double>::quiet_NaN() };
    int blankX{ -1 }, blankY{ -1 };
    Overview()
    {
        grid.spacingX = grid.spacingY = 2.0;
    }
    double at(int x, int y) const
    {
        return (x == blankX && y == blankY) ? blank : 10.0 * y + x;
    }
};
}   // namespace

static visivo::regions::Region pointAt(double x, double y)
{
    visivo::regions::Region r;
    r.shape = visivo::regions::Shape::Point;
    r.center = { x, y };
    return r;
}

void TestRegionReadout::aPointOnTheOverviewReadsTheNearestPixel()
{
    const Overview ov;
    const auto value = [&ov](int x, int y) { return ov.at(x, y); };
    // Source pixel (3, 5) lies between the sampled pixels: voxel (1.5, 2.5) -> the nearest
    // is (2, 3) (halves round up), value 32.
    const auto q = regionQuickStats(pointAt(3.0, 5.0), ov.grid, ov.extent, value);
    QCOMPARE(q.validCount, 1LL);
    QCOMPARE(q.mean, 32.0);
    QCOMPARE(q.sum, 32.0);   // one pixel: the sum is its value, not a block's worth
    QVERIFY(q.sampled);      // it is the neighbour, not the pixel under the point
    // On a sampled pixel exactly.
    const auto exact = regionQuickStats(pointAt(2.0, 4.0), ov.grid, ov.extent, value);
    QCOMPARE(exact.mean, 21.0);
}

void TestRegionReadout::aPointOnFiniteDataIsNeverNoValidPixels()
{
    // Every point of the file, whatever its place between the samples, reads a value.
    const Overview ov;
    const auto value = [&ov](int x, int y) { return ov.at(x, y); };
    for (double sy = 0.0; sy <= 6.0; sy += 0.5)
        for (double sx = 0.0; sx <= 6.0; sx += 0.5) {
            const auto q = regionQuickStats(pointAt(sx, sy), ov.grid, ov.extent, value);
            QVERIFY2(q.validCount == 1, qPrintable(QStringLiteral("point %1,%2").arg(sx).arg(sy)));
        }
    // At full resolution the point is read exactly: not marked as an estimate.
    DisplayGrid full;
    const auto q = regionQuickStats(pointAt(2.0, 3.0), full, { 0, 7, 0, 7 },
                                    [](int x, int y) { return 10.0 * y + x; });
    QCOMPARE(q.mean, 32.0);
    QVERIFY(!q.sampled);
}

void TestRegionReadout::aPointOnABlankPixelHasNoValue()
{
    Overview ov;
    ov.blankX = 2;
    ov.blankY = 3;
    const auto value = [&ov](int x, int y) { return ov.at(x, y); };
    const auto q = regionQuickStats(pointAt(3.0, 5.0), ov.grid, ov.extent, value);
    QCOMPARE(q.validCount, 0LL);
    // And one beyond the pixels held says nothing.
    QCOMPARE(regionQuickStats(pointAt(40.0, 5.0), ov.grid, ov.extent, value).validCount, 0LL);
}

void TestRegionReadout::aBoxOnTheOverviewScalesTheSumByTheBlock()
{
    const Overview ov;
    const auto value = [&ov](int x, int y) { return ov.at(x, y); };
    visivo::regions::Region box;
    box.shape = visivo::regions::Shape::Box;
    box.center = { 2.0, 2.0 };   // source pixels 0..4 -> voxels 0..2 in both axes
    box.size = { 4.0, 4.0 };
    const auto q = regionQuickStats(box, ov.grid, ov.extent, value);
    QVERIFY(q.sampled);
    QVERIFY(q.validCount > 0);
    // Σ over the 3x3 voxels (value 10j+i: 99) times the block area 4.
    QCOMPARE(q.mean, 11.0);
    QCOMPARE(q.sum, 99.0 * 4.0);
}

void TestRegionReadout::aCachedCutoutReadsAsItsSurveyName()
{
    // What the backend caches a VLKB cutout as: label, position, hash of the request.
    QCOMPARE(visivo::readoutLayerName(
                     QStringLiteral("Hi-GAL_Mosaic_160_um_l000.219_b+00.219__620018e8.fits")),
             QStringLiteral("Hi-GAL Mosaic 160 um"));
    QCOMPARE(visivo::readoutLayerName(QStringLiteral("hgal_70um_l040__620018e8.fits")),
             QStringLiteral("hgal 70um l040"));
    // No hash: a file the user named keeps its underscores.
    QCOMPARE(visivo::readoutLayerName(QStringLiteral("my_cube_l1.fits")),
             QStringLiteral("my_cube_l1"));
}

void TestRegionReadout::theNumbersAndTheUnitAreNeverCut()
{
    const auto measure = [](const QString &t) { return t.size() * 6; };
    const QStringList layers{ QStringLiteral("Hi-GAL Mosaic 160 um (base)"),
                              QStringLiteral("Hi-GAL Mosa\u2026 (base)") };
    const QString unit = QStringLiteral("MJy/sr");
    const auto text = [&](int px) {
        return visivo::regionReadoutFitted(QStringLiteral("Box 1"), 3.67e8, 1.2e3, 100, false,
                                           layers, unit, px, measure);
    };
    // Room: one line, the whole name.
    const QString wide = text(2000);
    QVERIFY(!wide.contains(u'\n'));
    QVERIFY(wide.contains(layers[0]));
    // Less: the shorter name on one line, or the head above the numbers.
    const QString mid = text(measure(wide) - 6);
    QVERIFY(!mid.contains(layers[0]));
    // Narrow: the unit is still in both numbers, whatever was dropped.
    const QString narrow = text(40 * 6);
    QCOMPARE(narrow.count(unit), 2);
    QVERIFY(narrow.contains(QStringLiteral("\u03bc")));
    // Too narrow for any form: the numbers alone, whole.
    const QString tiny = text(10);
    QCOMPARE(tiny.count(unit), 2);
    QVERIFY(!tiny.contains(QStringLiteral("Box")));
    // ...on a line each, so the box is no wider than its widest number.
    QCOMPARE(tiny.count(u'\n'), 1);
    QVERIFY(measure(tiny.section(u'\n', 0, 0)) < measure(text(2000).section(u'\n', 0, 0)));
}

void TestRegionReadout::aFileNameLosesItsExtension()
{
    QCOMPARE(visivo::readoutLayerName(QStringLiteral("Hi-GAL Mosaic 160 um")),
             QStringLiteral("Hi-GAL Mosaic 160 um"));
    QCOMPARE(visivo::readoutLayerName(QStringLiteral("field_367d0b87.fits")),
             QStringLiteral("field_367d0b87"));
    QCOMPARE(visivo::readoutLayerName(QStringLiteral("a.FITS.gz")), QStringLiteral("a"));
    const QString cut = visivo::readoutLayerName(QStringLiteral("HIGAL_Mosaic_160um_l030_cutout_367d0b87.fits"), 20);
    QCOMPARE(cut.size(), 20);
    QVERIFY(cut.endsWith(QStringLiteral("367d0b87")));
}

void TestRegionReadout::theBoxStandsClearOfThePanelAxes()
{
    // A plot 400..900 wide, 100..500 high (y down) whose axes keep 130 px on the left and 55 at
    // the bottom: the box starts right of the left gutter and ends above the bottom gutter.
    const auto spot = visivo::readoutSpotInPlot(400.0, 100.0, 500.0, 130.0, 55.0, 40);
    QCOMPARE(spot.x, 400 + 130 + 8);
    QCOMPARE(spot.y, 500 - 55 - 40 - 8);
    QVERIFY(spot.y + 40 <= 500 - 55);
    // A plot too short for it: the box is held at the plot's top edge, not above it.
    const auto tight = visivo::readoutSpotInPlot(0.0, 100.0, 160.0, 0.0, 55.0, 40);
    QCOMPARE(tight.y, 108);
}
