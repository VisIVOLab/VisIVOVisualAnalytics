// test_layer_swipe.cpp
// See TestLayerSwipe.h.

#include "TestLayerSwipe.h"

#include "LayerSwipe.h"

#include <QtTest>

using namespace visivo::swipe;
using visivo::blend::Affine2D;

namespace {

Affine2D grid(double ex, double ax, double fy, double dy)
{
    Affine2D m;
    m.a = ax;
    m.e = ex;
    m.d = dy;
    m.f = fy;
    return m;
}

}   // namespace

void TestLayerSwipe::sides_ofOneGridArePartition()
{
    // 10 pixels with centres at 0..9: for every divider the two sides cover each
    // pixel once.
    for (double d = -2.0; d <= 12.0; d += 0.25) {
        const PixelRange low = keptPixels(0.0, 1.0, 10, d, true);
        const PixelRange high = keptPixels(0.0, 1.0, 10, d, false);
        int covered = 0;
        for (int i = 0; i < 10; ++i) {
            const bool inLow = !low.empty() && i >= low.lo && i <= low.hi;
            const bool inHigh = !high.empty() && i >= high.lo && i <= high.hi;
            QVERIFY2(inLow != inHigh,
                     qPrintable(QStringLiteral("pixel %1, divider %2").arg(i).arg(d)));
            covered += inLow + inHigh;
        }
        QCOMPARE(covered, 10);
    }
}

void TestLayerSwipe::sides_aNegativeSpacingKeepsThePartition()
{
    // An RA axis runs backwards: centres at 9, 8, ... 0 for i = 0..9 (e = 9, s = -1).
    for (double d = -2.0; d <= 12.0; d += 0.25) {
        const PixelRange low = keptPixels(9.0, -1.0, 10, d, true);
        const PixelRange high = keptPixels(9.0, -1.0, 10, d, false);
        for (int i = 0; i < 10; ++i) {
            const double centre = 9.0 - i;
            const bool inLow = !low.empty() && i >= low.lo && i <= low.hi;
            const bool inHigh = !high.empty() && i >= high.lo && i <= high.hi;
            QCOMPARE(inLow, centre < d);
            QCOMPARE(inHigh, centre >= d);
        }
    }
}

void TestLayerSwipe::sides_theDividerBeyondTheLayerLeavesOneSideEmpty()
{
    QVERIFY(keptPixels(0.0, 1.0, 10, -5.0, true).empty());
    QCOMPARE(keptPixels(0.0, 1.0, 10, -5.0, false), (PixelRange{ 0, 9 }));
    QCOMPARE(keptPixels(0.0, 1.0, 10, 50.0, true), (PixelRange{ 0, 9 }));
    QVERIFY(keptPixels(0.0, 1.0, 10, 50.0, false).empty());
    // A broken grid keeps nothing.
    QVERIFY(keptPixels(0.0, 0.0, 10, 3.0, true).empty());
    QVERIFY(keptPixels(0.0, 1.0, 0, 3.0, true).empty());
}

void TestLayerSwipe::sides_theDividerOnAPixelCentreGoesToTheHighSide()
{
    QCOMPARE(keptPixels(0.0, 1.0, 10, 4.0, true), (PixelRange{ 0, 3 }));
    QCOMPARE(keptPixels(0.0, 1.0, 10, 4.0, false), (PixelRange{ 4, 9 }));
    QCOMPARE(keptPixels(0.0, 1.0, 10, 4.4, true), (PixelRange{ 0, 4 }));
    QCOMPARE(keptPixels(0.0, 1.0, 10, 4.6, false), (PixelRange{ 5, 9 }));
}

void TestLayerSwipe::crop_verticalCutsColumnsAndKeepsRows()
{
    const Affine2D m = grid(0.0, 1.0, 0.0, 1.0);
    const Crop left = cropFor(m, 20, 10, Orientation::Vertical, 7.5, true);
    QCOMPARE(left.x, (PixelRange{ 0, 7 }));
    QCOMPARE(left.y, (PixelRange{ 0, 9 }));
    const Crop right = cropFor(m, 20, 10, Orientation::Vertical, 7.5, false);
    QCOMPARE(right.x, (PixelRange{ 8, 19 }));
    QCOMPARE(right.y, (PixelRange{ 0, 9 }));
}

void TestLayerSwipe::crop_horizontalCutsRowsAndKeepsColumns()
{
    const Affine2D m = grid(0.0, 1.0, 0.0, 1.0);
    const Crop below = cropFor(m, 20, 10, Orientation::Horizontal, 3.5, true);
    QCOMPARE(below.x, (PixelRange{ 0, 19 }));
    QCOMPARE(below.y, (PixelRange{ 0, 3 }));
    const Crop above = cropFor(m, 20, 10, Orientation::Horizontal, 3.5, false);
    QCOMPARE(above.y, (PixelRange{ 4, 9 }));
}

void TestLayerSwipe::crop_theLayerOffsetInThePlaneIsAccountedFor()
{
    // A layer whose first pixel sits at x = 100 with 2-unit pixels.
    const Affine2D m = grid(100.0, 2.0, 0.0, 2.0);
    const Crop left = cropFor(m, 10, 10, Orientation::Vertical, 107.0, true);
    QCOMPARE(left.x, (PixelRange{ 0, 3 }));   // centres 100 102 104 106
    const Crop right = cropFor(m, 10, 10, Orientation::Vertical, 107.0, false);
    QCOMPARE(right.x, (PixelRange{ 4, 9 }));
}

void TestLayerSwipe::crop_twoLayersOfDifferentGridsMeetAtTheDivider()
{
    // A fine layer (0.5 units) on the left, a coarse one (2 units) on the right,
    // over the same stretch of sky. Each keeps its own pixels; the last fine
    // centre kept is below the divider, the first coarse one is at or above it.
    const double divider = 5.0;
    const Affine2D fine = grid(0.0, 0.5, 0.0, 0.5);
    const Affine2D coarse = grid(1.0, 2.0, 0.0, 2.0);
    const Crop a = cropFor(fine, 40, 40, Orientation::Vertical, divider, true);
    const Crop b = cropFor(coarse, 10, 10, Orientation::Vertical, divider, false);
    QVERIFY(0.5 * a.x.hi < divider);
    QVERIFY(0.5 * (a.x.hi + 1) >= divider);
    QVERIFY(1.0 + 2.0 * b.x.lo >= divider);
    QVERIFY(1.0 + 2.0 * (b.x.lo - 1) < divider);
}

void TestLayerSwipe::side_firstIsLeftOrAbove()
{
    QVERIFY(keepsLowSide(Orientation::Vertical, true));     // left
    QVERIFY(!keepsLowSide(Orientation::Vertical, false));
    QVERIFY(!keepsLowSide(Orientation::Horizontal, true));  // above: the high y
    QVERIFY(keepsLowSide(Orientation::Horizontal, false));
}

void TestLayerSwipe::rotation_isNotAxisAligned()
{
    QVERIFY(axisAligned(grid(0.0, 1.0, 0.0, 1.0)));
    QVERIFY(axisAligned(grid(0.0, -1.0, 0.0, 1.0)));   // a flipped axis is still along the axes
    Affine2D turned;
    turned.a = 0.9;
    turned.b = -0.4;
    turned.c = 0.4;
    turned.d = 0.9;
    QVERIFY(!axisAligned(turned));
    QVERIFY(!axisAligned(turned, 100, 100));
}

void TestLayerSwipe::anotherPixelScale_isAxisAlignedDespiteFitNoise()
{
    // A layer on a coarser grid placed by a fitted transform: 1.33 base pixels per
    // pixel, off-diagonal terms of fit noise. It is not rotated.
    Affine2D fitted = grid(0.0, 1.33, 0.0, 1.33);
    fitted.b = 2e-6;
    fitted.c = -3e-6;
    QVERIFY(!axisAligned(fitted));                // the exact test refuses it
    QVERIFY(axisAligned(fitted, 135, 136));       // over its size the slant is far below half a pixel
    // A small real rotation (1 degree) over a large layer slants by many pixels.
    Affine2D turned = grid(0.0, 1.33, 0.0, 1.33);
    turned.b = -1.33 * 0.017452;
    turned.c = 1.33 * 0.017452;
    QVERIFY(!axisAligned(turned, 600, 600));
}

void TestLayerSwipe::span_coversTheEdgesWhateverTheSign()
{
    double lo = 0.0, hi = 0.0;
    axisEdges(0.0, 1.0, 10, &lo, &hi);
    QCOMPARE(lo, -0.5);
    QCOMPARE(hi, 9.5);
    axisEdges(9.0, -1.0, 10, &lo, &hi);
    QCOMPARE(lo, -0.5);
    QCOMPARE(hi, 9.5);
}

void TestLayerSwipe::pair_baseAgainstTheActiveLayer()
{
    const std::vector<bool> visible{ true, true, true };
    const Pair p = defaultPair(visible, 2, 0);
    QCOMPARE(p.first, 0);
    QCOMPARE(p.second, 2);
    QVERIFY(p.valid());
    // A card dragged so that the base is row 2: it is still the first layer.
    const Pair q = defaultPair(visible, 1, 2);
    QCOMPARE(q.first, 2);
    QCOMPARE(q.second, 1);
}

void TestLayerSwipe::pair_baseActiveTakesTheNextVisible()
{
    const Pair p = defaultPair({ true, false, true }, 0, 0);
    QCOMPARE(p.first, 0);
    QCOMPARE(p.second, 2);
    // None visible besides the base: the first other layer all the same.
    const Pair q = defaultPair({ true, false, false }, 0, 0);
    QCOMPARE(q.second, 1);
    const Pair r = defaultPair({ false, false, true }, 2, 2);
    QCOMPARE(r.first, 2);
    QCOMPARE(r.second, 0);
}

void TestLayerSwipe::pair_needsTwoLayers()
{
    QVERIFY(!defaultPair({ true }, 0, 0).valid());
    QVERIFY(!defaultPair({}, -1, 0).valid());
    QVERIFY(!(Pair{ 1, 1 }).valid());
    QVERIFY(!(Pair{ -1, 0 }).valid());
}

void TestLayerSwipe::pair_choosingTheOtherSidesLayerSwaps()
{
    const Pair start{ 0, 2 };
    const Pair a = withFirst(start, 2);
    QCOMPARE(a.first, 2);
    QCOMPARE(a.second, 0);
    const Pair b = withSecond(start, 0);
    QCOMPARE(b.first, 2);
    QCOMPARE(b.second, 0);
    const Pair c = withFirst(start, 1);
    QCOMPARE(c.first, 1);
    QCOMPARE(c.second, 2);
}

void TestLayerSwipe::divider_isHeldToTheSpan()
{
    QCOMPARE(clampedDivider(-3.0, 0.0, 10.0), 0.0);
    QCOMPARE(clampedDivider(14.0, 0.0, 10.0), 10.0);
    QCOMPARE(clampedDivider(4.0, 0.0, 10.0), 4.0);
    // No span known: the divider stays where it is.
    QCOMPARE(clampedDivider(4.0, 10.0, 0.0), 4.0);
}

void TestLayerSwipe::divider_grabIsWithinTolerance()
{
    QVERIFY(nearDivider(10.0, 10.5, 1.0));
    QVERIFY(nearDivider(11.0, 10.5, 1.0));
    QVERIFY(!nearDivider(12.0, 10.5, 1.0));
}
