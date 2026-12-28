// test_cube_region_geom.cpp
// Unit tests for CubeRegionGeom's pure ROI hit-testers, made inline in the
// header (E-04) so they can be tested without linking VTK. These drive region
// selection in both the cube and image viewers and were previously untested.

#include "TestCubeRegionGeom.h"
#include "CubeRegionGeom.h"

#include <QTest>

using namespace CubeRegionGeom;

namespace {
using P = std::array<int, 2>;
using Poly = std::vector<std::array<int, 2>>;
}  // namespace

// ── pointInBox ───────────────────────────────────────────────────────────────
void TestCubeRegionGeom::bounds_circleCoversTheWholeDisc()
{
    // The regression this exists for: a circle is a CENTRE plus a rim point, so
    // the box between those two corners is one quadrant. Every pixel of the disc
    // has to be inside the bounds, or the statistics silently cover a quarter of
    // the shape in whichever direction the user dragged.
    const std::array<int, 2> centre{ 100, 100 };
    const std::array<int, 2> rim{ 120, 100 };   // radius 20, dragged right
    const auto b = CubeRegionGeom::circleBounds(centre, rim);
    QCOMPARE(b[0], 80);
    QCOMPARE(b[1], 120);
    QCOMPARE(b[2], 80);
    QCOMPARE(b[3], 120);
    // And every pixel the hit-tester accepts lies within them. Scanned WIDER
    // than the bounds on purpose: a loop over the bounds themselves could never
    // find a pixel outside them, which is the thing being asserted.
    for (int y = b[2] - 5; y <= b[3] + 5; ++y) {
        for (int x = b[0] - 5; x <= b[1] + 5; ++x) {
            if (CubeRegionGeom::pointInCircle(centre, rim, x, y)) {
                QVERIFY(x >= b[0] && x <= b[1]);
                QVERIFY(y >= b[2] && y <= b[3]);
            }
        }
    }
    QVERIFY(CubeRegionGeom::pointInCircle(centre, rim, 85, 100));   // the half a
    QVERIFY(CubeRegionGeom::pointInCircle(centre, rim, 100, 88));   // quadrant box lost
}

void TestCubeRegionGeom::bounds_annulusUsesTheOuterRadius()
{
    // A non-integer radius must round OUT: truncating cuts the rim pixels off.
    const std::array<int, 2> centre{ 10, 10 };
    const std::array<int, 2> rim{ 13, 14 };   // radius 5
    const auto b = CubeRegionGeom::circleBounds(centre, rim);
    QCOMPARE(b[0], 5);
    QCOMPARE(b[1], 15);
    const auto frac = CubeRegionGeom::circleBounds({ 0, 0 }, { 2, 2 });   // r = 2.83
    QCOMPARE(frac[1], 3);
}

void TestCubeRegionGeom::bounds_boxAndPolygonSpanTheirCorners()
{
    const auto box = CubeRegionGeom::boxBounds({ 30, 40 }, { 10, 20 });   // dragged up-left
    QCOMPARE(box[0], 10);
    QCOMPARE(box[1], 30);
    QCOMPARE(box[2], 20);
    QCOMPARE(box[3], 40);

    const std::vector<std::array<int, 2>> poly{ { 5, 5 }, { 9, 7 }, { 3, 11 } };
    const auto pb = CubeRegionGeom::polygonBounds(poly);
    QCOMPARE(pb[0], 3);
    QCOMPARE(pb[1], 9);
    QCOMPARE(pb[2], 5);
    QCOMPARE(pb[3], 11);
    // No vertices: a degenerate box rather than reading front() of an empty list.
    const auto empty = CubeRegionGeom::polygonBounds({});
    QCOMPARE(empty[1], 0);
}

void TestCubeRegionGeom::box_insideEdgesInclusive()
{
    const P a{ 0, 0 }, c{ 10, 6 };
    QVERIFY(pointInBox(a, c, 5, 3));     // interior
    QVERIFY(pointInBox(a, c, 0, 0));     // corner (inclusive)
    QVERIFY(pointInBox(a, c, 10, 6));    // opposite corner
    QVERIFY(pointInBox(a, c, 0, 3));     // on an edge
}

void TestCubeRegionGeom::box_outside()
{
    const P a{ 0, 0 }, c{ 10, 6 };
    QVERIFY(!pointInBox(a, c, 11, 3));
    QVERIFY(!pointInBox(a, c, 5, 7));
    QVERIFY(!pointInBox(a, c, -1, -1));
}

void TestCubeRegionGeom::box_anchorCurrentOrderIndependent()
{
    // The box normalises min/max, so swapping anchor/current is identical.
    const P a{ 10, 6 }, c{ 0, 0 };
    QVERIFY(pointInBox(a, c, 5, 3));
    QVERIFY(!pointInBox(a, c, 11, 3));
}

// ── pointInCircle ────────────────────────────────────────────────────────────
void TestCubeRegionGeom::circle_insideAndBoundary()
{
    const P anchor{ 0, 0 }, current{ 5, 0 };   // radius = 5
    QVERIFY(pointInCircle(anchor, current, 0, 0));    // centre
    QVERIFY(pointInCircle(anchor, current, 3, 4));    // on the circle (3-4-5)
    QVERIFY(pointInCircle(anchor, current, 2, 2));    // interior
}

void TestCubeRegionGeom::circle_outside()
{
    const P anchor{ 0, 0 }, current{ 5, 0 };   // radius = 5
    QVERIFY(!pointInCircle(anchor, current, 4, 4));   // dist ~5.66 > 5
    QVERIFY(!pointInCircle(anchor, current, 6, 0));
}

void TestCubeRegionGeom::circle_degenerateRadiusOnlyCentre()
{
    const P anchor{ 3, 3 }, current{ 3, 3 };   // radius 0
    QVERIFY(pointInCircle(anchor, current, 3, 3));
    QVERIFY(!pointInCircle(anchor, current, 4, 3));
}

// ── pointInPolygon ───────────────────────────────────────────────────────────
void TestCubeRegionGeom::polygon_insideSquare()
{
    const Poly sq{ { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } };
    QVERIFY(pointInPolygon(sq, 5, 5));
    QVERIFY(pointInPolygon(sq, 1, 1));
    QVERIFY(pointInPolygon(sq, 8, 2));
}

void TestCubeRegionGeom::polygon_outsideSquare()
{
    const Poly sq{ { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } };
    QVERIFY(!pointInPolygon(sq, 15, 5));
    QVERIFY(!pointInPolygon(sq, 5, -3));
    QVERIFY(!pointInPolygon(sq, -1, -1));
}

void TestCubeRegionGeom::polygon_fewerThan3VerticesIsFalse()
{
    QVERIFY(!pointInPolygon(Poly{}, 0, 0));
    QVERIFY(!pointInPolygon(Poly{ { 0, 0 } }, 0, 0));
    QVERIFY(!pointInPolygon(Poly{ { 0, 0 }, { 5, 5 } }, 2, 2));
}

void TestCubeRegionGeom::polygon_pixelCentreSampling()
{
    // Right triangle (0,0)-(10,0)-(0,10). Sampled at the pixel centre (+0.5), the
    // hypotenuse is x+y = 11, so (4,4)→sum 9 is inside and (6,6)→sum 13 is out.
    const Poly tri{ { 0, 0 }, { 10, 0 }, { 0, 10 } };
    QVERIFY(pointInPolygon(tri, 4, 4));
    QVERIFY(!pointInPolygon(tri, 6, 6));
    QVERIFY(pointInPolygon(tri, 1, 1));
    QVERIFY(!pointInPolygon(tri, 9, 9));
}

void TestCubeRegionGeom::polygon_horizontalEdgeNoCrash()
{
    // The square has horizontal top/bottom edges (yj == yi), which the impl guards
    // against a divide-by-zero. Must return correct results, not NaN/hang.
    const Poly sq{ { 0, 0 }, { 6, 0 }, { 6, 6 }, { 0, 6 } };
    QVERIFY(pointInPolygon(sq, 3, 3));
    QVERIFY(!pointInPolygon(sq, 3, 9));
}

// ── pointInAnnulus ───────────────────────────────────────────────────────────
void TestCubeRegionGeom::annulus_insideRing()
{
    // centre (0,0), outer point (10,0) → outer radius 10; inner radius 4.
    const P centre{ 0, 0 }, outer{ 10, 0 };
    QVERIFY(pointInAnnulus(centre, outer, 4.0, 5, 0));    // r=5 within [4,10]
    QVERIFY(pointInAnnulus(centre, outer, 4.0, 0, 8));    // r=8
    QVERIFY(pointInAnnulus(centre, outer, 4.0, 4, 0));    // r=4 == inner (inclusive)
    QVERIFY(pointInAnnulus(centre, outer, 4.0, 10, 0));   // r=10 == outer (inclusive)
}

void TestCubeRegionGeom::annulus_inHoleIsFalse()
{
    const P centre{ 0, 0 }, outer{ 10, 0 };
    QVERIFY(!pointInAnnulus(centre, outer, 4.0, 0, 0));   // centre, r=0 < inner
    QVERIFY(!pointInAnnulus(centre, outer, 4.0, 2, 0));   // r=2 < inner 4
}

void TestCubeRegionGeom::annulus_outsideOuterIsFalse()
{
    const P centre{ 0, 0 }, outer{ 10, 0 };
    QVERIFY(!pointInAnnulus(centre, outer, 4.0, 11, 0));  // r=11 > outer 10
}

void TestCubeRegionGeom::annulus_degenerateOuterIsFalse()
{
    const P centre{ 5, 5 }, outer{ 5, 5 };   // outer radius 0
    QVERIFY(!pointInAnnulus(centre, outer, 0.0, 5, 5));
}

// ── Regions drawn outside the data (#1115) ───────────────────────────────────
namespace {
/// A point of a 100 x 50 image, shown at one screen pixel per voxel.
ViewPoint at(double x, double y)
{
    return { { int(x), int(y) }, { x, y }, { 0, 99, 0, 49 } };
}
}  // namespace

void TestCubeRegionGeom::outside_placement()
{
    const std::array<int, 4> data{ 0, 99, 0, 49 };
    QCOMPARE(regionPlacement({ 10, 20, 10, 20 }, data), RegionPlacement::Inside);
    QCOMPARE(regionPlacement({ 90, 120, 10, 20 }, data), RegionPlacement::PartlyOutside);
    QCOMPARE(regionPlacement({ -20, 120, -20, 80 }, data), RegionPlacement::PartlyOutside);
    // Wholly past each of the four sides.
    QCOMPARE(regionPlacement({ -20, -5, 10, 20 }, data), RegionPlacement::WhollyOutside);
    QCOMPARE(regionPlacement({ 105, 120, 10, 20 }, data), RegionPlacement::WhollyOutside);
    QCOMPARE(regionPlacement({ 10, 20, -20, -5 }, data), RegionPlacement::WhollyOutside);
    QCOMPARE(regionPlacement({ 10, 20, 55, 60 }, data), RegionPlacement::WhollyOutside);
    // The last voxel reaches half a voxel past its index.
    QCOMPARE(regionPlacement({ 99.4, 120, 10, 20 }, data), RegionPlacement::PartlyOutside);
    QCOMPARE(regionPlacement({ 99.6, 120, 10, 20 }, data), RegionPlacement::WhollyOutside);
    QVERIFY(at(99.4, 0).inData());
    QVERIFY(!at(99.6, 0).inData());
}

void TestCubeRegionGeom::outside_circleMissingACorner()
{
    // Centre off the corner, radius 12: the box around the circle overlaps the
    // image, the circle itself does not reach the corner (14.1 away).
    QCOMPARE(dragPlacement(RegionGesture::Circle, at(-10, -10), at(2, -10)),
             RegionPlacement::WhollyOutside);
    QCOMPARE(dragPlacement(RegionGesture::Circle, at(-10, -10), at(10, -10)),
             RegionPlacement::PartlyOutside);
    // A circle reaches back from its centre, unlike the box between the two points.
    QCOMPARE(dragPlacement(RegionGesture::Circle, at(-10, 25), at(-40, 25)),
             RegionPlacement::PartlyOutside);
    QCOMPARE(dragPlacement(RegionGesture::Box, at(-10, 25), at(-40, 25)),
             RegionPlacement::WhollyOutside);
}

void TestCubeRegionGeom::outside_lineMissingACorner()
{
    // The box around this line overlaps the image; the line itself passes the corner.
    QCOMPARE(dragPlacement(RegionGesture::Box, at(-10, 1), at(1, -10)),
             RegionPlacement::PartlyOutside);
    QCOMPARE(dragPlacement(RegionGesture::Segment, at(-10, 1), at(1, -10)),
             RegionPlacement::WhollyOutside);
    // Cutting the corner, crossing the whole image, and level along a row.
    QCOMPARE(dragPlacement(RegionGesture::Segment, at(-10, 20), at(20, -10)),
             RegionPlacement::PartlyOutside);
    QCOMPARE(dragPlacement(RegionGesture::Segment, at(-10, 25), at(120, 25)),
             RegionPlacement::PartlyOutside);
    QCOMPARE(dragPlacement(RegionGesture::Segment, at(-10, 60), at(120, 60)),
             RegionPlacement::WhollyOutside);
}

void TestCubeRegionGeom::outside_clickAndVertexPresses()
{
    OutsidePress press;
    QVERIFY(press.press(RegionGesture::Click, at(-10, 10), false));
    QVERIFY(!press.press(RegionGesture::Click, at(10, 10), false));
    QVERIFY(press.press(RegionGesture::Vertices, at(-10, 10), false));
    // With vertices already in the data, a click outside is only not one more.
    QVERIFY(!press.press(RegionGesture::Vertices, at(-10, 10), true));
    QVERIFY(!press.pending());
}

void TestCubeRegionGeom::outside_drags()
{
    OutsidePress press;
    // Wholly outside: said on the release, and only once.
    QVERIFY(!press.press(RegionGesture::Box, at(110, 10), false));
    QVERIFY(press.pending());
    QCOMPARE(press.release(at(140, 30)), outsideDataMessage());
    QVERIFY(!press.pending());
    QCOMPARE(press.release(at(140, 30)), QString());
    // Begun outside, ending on the data: nothing is added either, for another reason.
    for (const auto gesture :
         { RegionGesture::Box, RegionGesture::Segment, RegionGesture::Circle }) {
        press.press(gesture, at(110, 10), false);
        QCOMPARE(press.release(at(50, 30)), startsOutsideDataMessage());
    }
    // Both ends outside but the box covers the data: the same.
    press.press(RegionGesture::Box, at(-10, -10), false);
    QCOMPARE(press.release(at(120, 70)), startsOutsideDataMessage());
    // A click or a tiny drag: silent.
    press.press(RegionGesture::Box, at(110, 10), false);
    QCOMPARE(press.release(at(111, 10)), QString());
    // Cancelled (Esc): silent.
    press.press(RegionGesture::Box, at(110, 10), false);
    press.reset();
    QCOMPARE(press.release(at(50, 30)), QString());
    QCOMPARE(startsOutsideDataMessage(QStringLiteral("ruler")),
             QStringLiteral("The ruler starts outside the data; nothing was added."));
    // A press in the data replaces what was waiting.
    press.press(RegionGesture::Circle, at(150, 10), false);
    press.press(RegionGesture::Circle, at(10, 10), false);
    QVERIFY(!press.pending());
}
