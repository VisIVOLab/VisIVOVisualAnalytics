// test_region_model.cpp
// See TestRegionModel.h.

#include "TestRegionModel.h"

#include "CubeRegionGeom.h"
#include "RegionFrameText.h"
#include "RegionCubeSampling.h"
#include "RegionFullRes.h"
#include "RegionImportResult.h"
#include "PickTarget.h"
#include "RegionModel.h"
#include "RegionPanePlacement.h"
#include "RegionPlaneDrawing.h"
#include "RegionTreeRows.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include <cmath>

using namespace visivo::regions;

namespace {

Region box(double cx, double cy, double w, double h, double angle = 0.0)
{
    Region r;
    r.shape = Shape::Box;
    r.center = { cx, cy };
    r.size = { w, h };
    r.angleDeg = angle;
    return r;
}

Region circle(double cx, double cy, double rad)
{
    Region r;
    r.shape = Shape::Circle;
    r.center = { cx, cy };
    r.radius = rad;
    return r;
}

bool near(double a, double b, double tol = 1e-9) { return std::abs(a - b) <= tol; }

/// The legacy int-voxel region, read back as a model region exactly the way the
/// viewer turns a drawn draft into one (through the backend's canonical form).
Region fromDraft(const QString &shape, std::array<int, 2> a, std::array<int, 2> c,
                 const std::vector<std::array<int, 2>> &poly = {}, double inner = 0.0)
{
    Region r;
    const QJsonObject o = visivo::regionInSourcePixels(shape, visivo::DisplayGrid{}, a, c, poly, inner);
    QString why;
    if (!fromCanonical(o, 0.0, &r, &why))
        qWarning() << "fromDraft:" << why;
    return r;
}

}   // namespace

void TestRegionModel::containsFollowsTheBackendRules()
{
    QVERIFY(contains(circle(10, 10, 3), 13, 10));     // the rim is in
    QVERIFY(!contains(circle(10, 10, 3), 13, 11));
    Region e;
    e.shape = Shape::Ellipse;
    e.center = { 0, 0 };
    e.semiAxes = { 4, 2 };
    e.angleDeg = 90;   // the major axis is now vertical
    QVERIFY(contains(e, 0, 4));
    QVERIFY(!contains(e, 4, 0));
    Region an;
    an.shape = Shape::Annulus;
    an.center = { 0, 0 };
    an.radii = { 2, 4 };
    QVERIFY(contains(an, 2, 0));    // both edges included
    QVERIFY(contains(an, 4, 0));
    QVERIFY(!contains(an, 1, 0));
    Region pt;
    pt.shape = Shape::Point;
    pt.center = { 5.2, 5.4 };
    QVERIFY(contains(pt, 5, 5));
    QVERIFY(!contains(pt, 6, 5));
    const Region rb = box(0, 0, 10, 2, 45);
    QVERIFY(contains(rb, 3, 3));
    QVERIFY(!contains(rb, 3, -3));
}

void TestRegionModel::aBoxFromCornersHoldsTheSamePixelsAsBefore()
{
    // The viewers counted pixels with CubeRegionGeom on int voxels; the model
    // must count the same ones, or every statistic would change under people.
    const std::array<int, 2> a{ 12, 30 }, c{ 4, 21 };
    const Region b = fromDraft(u"box"_qs, a, c);
    const Region ci = fromDraft(u"circle"_qs, a, c);
    const Region an = fromDraft(u"annulus"_qs, a, c, {}, 3.5);
    const std::vector<std::array<int, 2>> poly{ { 2, 2 }, { 20, 5 }, { 11, 25 }, { 6, 14 } };
    const Region pg = fromDraft(u"polygon"_qs, a, c, poly);
    QCOMPARE(b.shape, Shape::Box);
    QCOMPARE(an.shape, Shape::Annulus);
    for (int y = -5; y < 45; ++y) {
        for (int x = -5; x < 45; ++x) {
            QCOMPARE(contains(b, x, y), CubeRegionGeom::pointInBox(a, c, x, y));
            QCOMPARE(contains(ci, x, y), CubeRegionGeom::pointInCircle(a, c, x, y));
            QCOMPARE(contains(an, x, y), CubeRegionGeom::pointInAnnulus(a, c, 3.5, x, y));
            QCOMPARE(contains(pg, x, y), CubeRegionGeom::pointInPolygon(poly, x, y));
        }
    }
}

void TestRegionModel::displayedBoundsAreTheVoxelsInside()
{
    // Full resolution: a box from pixel 4 to 10 visits 4..10, not 3..11.
    const visivo::DisplayGrid full;
    const Region b = fromDraft(u"box"_qs, { 4, 20 }, { 10, 30 });
    const auto fb = visivo::displayedVoxelBounds(b, full);
    QCOMPARE(fb[0], 4);
    QCOMPARE(fb[1], 10);
    QCOMPARE(fb[2], 20);
    QCOMPARE(fb[3], 30);
    const auto cb = visivo::displayedVoxelBounds(circle(50, 50, 10), full);
    QCOMPARE(cb[0], 40);
    QCOMPARE(cb[1], 60);
    // A decimated level: voxels 2..4 at spacing 8 come back as 2..4.
    const visivo::DisplayGrid g{ 3.5, 3.5, 8.0, 8.0, 0, 0 };
    const auto r = visivo::regionFromDisplayed(u"box"_qs, g, { 2, 1 }, { 4, 3 }, {}, 0.0);
    QVERIFY(r.has_value());
    const auto db = visivo::displayedVoxelBounds(*r, g);
    QCOMPARE(db[0], 2);
    QCOMPARE(db[1], 4);
    QCOMPARE(db[2], 1);
    QCOMPARE(db[3], 3);
    // Every voxel inside lies within the bounds.
    for (int y = -2; y < 8; ++y)
        for (int x = -2; x < 8; ++x)
            if (visivo::displayedVoxelIn(*r, g, x, y))
                QVERIFY(x >= db[0] && x <= db[1] && y >= db[2] && y <= db[3]);
}

void TestRegionModel::boundsCoverRotatedShapes()
{
    const auto b = bounds(box(0, 0, 2, 2, 45));
    QVERIFY(near(b[1], std::sqrt(2.0)));
    QVERIFY(near(b[2], -std::sqrt(2.0)));
    Region e;
    e.shape = Shape::Ellipse;
    e.semiAxes = { 5, 1 };
    e.angleDeg = 90;
    const auto eb = bounds(e);
    QVERIFY(near(eb[1], 1.0));
    QVERIFY(near(eb[3], 5.0));
    // Every pixel inside lies within the bounds.
    for (int y = -6; y <= 6; ++y)
        for (int x = -6; x <= 6; ++x)
            if (contains(e, x, y))
                QVERIFY(x >= eb[0] && x <= eb[1] && y >= eb[2] && y <= eb[3]);
}

void TestRegionModel::hitSaysWhetherTheClickIsOnTheOutlineOrOnlyInside()
{
    // The Point tool places a point on a click inside a box (#947) but still lets the box
    // be grabbed by its edge: the hit has to tell the two apart.
    RegionList list;
    const int id = list.add(box(20, 20, 20, 20));
    Hit hit;
    QCOMPARE(list.regionAt({ 20, 20 }, 1.0, 5.0, &hit), id);
    QCOMPARE(hit.kind, Hit::Body);
    QVERIFY(hit.interior);
    // On the edge, and just outside it within the tolerance: the outline.
    QCOMPARE(list.regionAt({ 10, 20 }, 1.0, 5.0, &hit), id);
    QCOMPARE(hit.kind, Hit::Body);
    QVERIFY(!hit.interior);
    QCOMPARE(list.regionAt({ 30.6, 20 }, 1.0, 5.0, &hit), id);
    QVERIFY(!hit.interior);
    // The selected region is tested the same way.
    list.select(id);
    QCOMPARE(list.regionAt({ 20, 20 }, 1.0, 5.0, &hit), id);
    QVERIFY(hit.interior);
    QVERIFY(!hitTest(box(20, 20, 20, 20), { 10.3, 20 }, 1.0, 5.0, false).interior);
    QVERIFY(hitTest(box(20, 20, 20, 20), { 20, 20 }, 1.0, 5.0, false).interior);
    // A handle is not an interior hit.
    QCOMPARE(list.regionAt({ 30.2, 30.2 }, 1.0, 5.0, &hit), id);
    QCOMPARE(hit.kind, Hit::OnHandle);
    QVERIFY(!hit.interior);
}

void TestRegionModel::hitTestPrefersSelectedHandlesThenTopmostBody()
{
    RegionList list;
    const int low = list.add(box(10, 10, 20, 20));
    const int top = list.add(circle(15, 15, 4));
    Hit hit;
    // Inside both: the topmost (last drawn) wins.
    QCOMPARE(list.regionAt({ 15, 15 }, 1.0, 5.0, &hit), top);
    QCOMPARE(hit.kind, Hit::Body);
    // Only inside the box.
    QCOMPARE(list.regionAt({ 2, 2 }, 1.0, 5.0, &hit), low);
    // Nowhere.
    QCOMPARE(list.regionAt({ 50, 50 }, 1.0, 5.0, &hit), -1);
    QCOMPARE(hit.kind, Hit::None);
    // The selected box's corner handle beats the circle drawn over it.
    list.select(low);
    QCOMPARE(list.regionAt({ 20.4, 20.3 }, 1.0, 5.0, &hit), low);
    QCOMPARE(hit.kind, Hit::OnHandle);
    QCOMPARE(hit.handle.kind, HandleKind::Corner);
    QCOMPARE(hit.handle.index, 2);
    // A small region drawn BEFORE a large one around it stays reachable.
    RegionList nested;
    const int small = nested.add(circle(50, 50, 3));
    const int large = nested.add(box(50, 50, 60, 60));
    QCOMPARE(nested.regionAt({ 50, 50 }, 1.0, 5.0, &hit), small);
    QCOMPARE(nested.regionAt({ 70, 70 }, 1.0, 5.0, &hit), large);
    QCOMPARE(nested.regionAt({ 79.6, 50 }, 1.0, 5.0, &hit), large);   // its outline
    // Near the outline of a thin box counts as the body.
    Region thin = box(0, 0, 10, 0.2);
    QCOMPARE(hitTest(thin, { 2, 0.9 }, 1.0, 5.0, false).kind, Hit::Body);
    QCOMPARE(hitTest(thin, { 2, 1.5 }, 1.0, 5.0, false).kind, Hit::None);
}

void TestRegionModel::movingShiftsEveryPosition()
{
    Region p;
    p.shape = Shape::Polygon;
    p.points = { { 0, 0 }, { 4, 0 }, { 0, 4 } };
    const Region m = moved(p, 1.5, -2);
    QCOMPARE(m.points[1][0], 5.5);
    QCOMPARE(m.points[2][1], 2.0);
    const Region c = moved(circle(1, 1, 2), 3, 4);
    QCOMPARE(c.center[0], 4.0);
    QCOMPARE(c.radius, 2.0);
}

void TestRegionModel::boxCornerDragKeepsTheOppositeCorner()
{
    const Region b = box(10, 10, 4, 2, 30);
    const auto before = boxCorners(b);
    Handle corner{ HandleKind::Corner, 2, before[2] };
    const Region d = withHandleAt(b, corner, { before[2][0] + 3, before[2][1] + 1 });
    const auto after = boxCorners(d);
    QVERIFY(near(after[0][0], before[0][0], 1e-9));
    QVERIFY(near(after[0][1], before[0][1], 1e-9));
    QCOMPARE(d.angleDeg, 30.0);
    // The dragged corner lands under the cursor.
    QVERIFY(near(after[2][0], before[2][0] + 3, 1e-9));
    QVERIFY(near(after[2][1], before[2][1] + 1, 1e-9));
    // Dragged across the opposite corner, the box flips instead of going negative.
    const Region f = withHandleAt(b, corner, { before[0][0] - 2, before[0][1] - 2 });
    QVERIFY(f.size[0] > 0 && f.size[1] > 0);
}

void TestRegionModel::radiiAxesAndRotationFollowTheCursor()
{
    const Region c = withHandleAt(circle(0, 0, 2), { HandleKind::Radius, 0, { 2, 0 } }, { 0, 7 });
    QCOMPARE(c.radius, 7.0);

    Region an;
    an.shape = Shape::Annulus;
    an.radii = { 2, 5 };
    QCOMPARE(withHandleAt(an, { HandleKind::InnerRadius, 0, {} }, { 3, 0 }).radii[0], 3.0);
    QCOMPARE(withHandleAt(an, { HandleKind::Radius, 0, {} }, { 0, 9 }).radii[1], 9.0);
    // The inner ring cannot pass the outer one, nor the outer the inner.
    QVERIFY(withHandleAt(an, { HandleKind::InnerRadius, 0, {} }, { 8, 0 }).radii[0] < 5.0);
    QVERIFY(withHandleAt(an, { HandleKind::Radius, 0, {} }, { 1, 0 }).radii[1] > 2.0);

    Region e;
    e.shape = Shape::Ellipse;
    e.semiAxes = { 4, 2 };
    e.angleDeg = 90;
    const Region major = withHandleAt(e, { HandleKind::MajorAxis, 0, {} }, { 0.3, 6 });
    QVERIFY(near(major.semiAxes[0], 6.0));
    QCOMPARE(major.semiAxes[1], 2.0);

    // The knob sits on +y: dragging it to +x turns the shape by -90 (= 270).
    const auto knob = handles(box(0, 0, 4, 2), 3.0).back();
    QCOMPARE(knob.kind, HandleKind::Rotate);
    QVERIFY(near(knob.pos[1], 4.0));
    const Region turned = withHandleAt(box(0, 0, 4, 2), knob, { 5, 0 });
    QVERIFY(near(turned.angleDeg, 270.0));
}

void TestRegionModel::polygonVertexDrag()
{
    Region p;
    p.shape = Shape::Polygon;
    p.points = { { 0, 0 }, { 4, 0 }, { 0, 4 } };
    const auto hs = handles(p, 0);
    QCOMPARE(int(hs.size()), 3);
    const Region d = withHandleAt(p, hs[1], { 6.5, 1 });
    QCOMPARE(d.points[1][0], 6.5);
    QCOMPARE(d.points[0][0], 0.0);
}

void TestRegionModel::sizesNeverCollapse()
{
    const Region c = withHandleAt(circle(0, 0, 2), { HandleKind::Radius, 0, {} }, { 0, 0 });
    QVERIFY(c.radius > 0);
    QVERIFY(isUsable(c));
    const Region b = box(0, 0, 4, 2);
    const Region z = withHandleAt(b, { HandleKind::Corner, 2, boxCorners(b)[2] }, boxCorners(b)[0]);
    QVERIFY(isUsable(z));
}

void TestRegionModel::listAddsNamesAndSelects()
{
    RegionList list;
    const int a = list.add(box(0, 0, 1, 1));
    const int b = list.add(circle(0, 0, 1));
    const int c = list.add(box(0, 0, 1, 1));
    QVERIFY(a != b && b != c);
    QCOMPARE(list.find(a)->name, u"Box 1"_qs);
    QCOMPARE(list.find(b)->name, u"Circle 1"_qs);
    QCOMPARE(list.find(c)->name, u"Box 2"_qs);
    QCOMPARE(list.selectedId(), c);
    QVERIFY(list.select(-1));
    QVERIFY(!list.select(999));
    QVERIFY(list.remove(b));
    QVERIFY(!list.find(b));
    QCOMPARE(list.count(), 2);
}

void TestRegionModel::undoAndRedoRestoreTheList()
{
    RegionList list;
    QVERIFY(!list.canUndo());
    const int a = list.add(box(0, 0, 1, 1));
    const int b = list.add(circle(0, 0, 1));
    QVERIFY(list.remove(a));
    QVERIFY(list.undo());               // the box is back, the circle still selected
    QVERIFY(list.find(a));
    QCOMPARE(list.selectedId(), b);
    QVERIFY(list.undo());               // before the circle
    QVERIFY(!list.find(b));
    QCOMPARE(list.selectedId(), a);
    QVERIFY(list.redo());
    QVERIFY(list.find(b));
    // A new change forgets what could be redone.
    list.add(box(1, 1, 1, 1));
    QVERIFY(!list.canRedo());
    // Bounded.
    for (int i = 0; i < RegionList::kUndoDepth + 20; ++i)
        list.add(circle(i, i, 1));
    int steps = 0;
    while (list.undo())
        ++steps;
    QCOMPARE(steps, RegionList::kUndoDepth);
}

void TestRegionModel::aDragIsOneUndoStep()
{
    RegionList list;
    const int id = list.add(circle(0, 0, 1));
    list.beginGesture();
    Region r = *list.find(id);
    for (int i = 1; i <= 10; ++i) {
        r = moved(r, 1, 0);
        QVERIFY(list.replace(r));
    }
    QVERIFY(list.endGesture());
    QCOMPARE(list.find(id)->center[0], 10.0);
    QVERIFY(list.undo());
    QCOMPARE(list.find(id)->center[0], 0.0);
    // A click without a move leaves nothing to undo.
    list.beginGesture();
    QVERIFY(!list.endGesture());
}

void TestRegionModel::canonicalRoundTripEveryShape()
{
    Region e;
    e.shape = Shape::Ellipse;
    e.center = { 3.25, 4.5 };
    e.semiAxes = { 5, 2 };
    e.angleDeg = 33;
    e.name = u"Source A"_qs;
    e.color = u"#ff8800"_qs;
    Region an;
    an.shape = Shape::Annulus;
    an.center = { 1, 2 };
    an.radii = { 0, 3 };
    Region pg;
    pg.shape = Shape::Polygon;
    pg.points = { { 0, 0 }, { 4.5, 0 }, { 0, 4 } };
    Region pt;
    pt.shape = Shape::Point;
    pt.center = { 7, 8 };
    for (const Region &r : { e, an, pg, pt, box(1, 2, 3, 4, 10), circle(5, 6, 7) }) {
        for (double origin : { 0.0, 1.0 }) {
            const QJsonObject o = toCanonical(r, origin);
            QCOMPARE(o[u"frame"_qs].toString(), u"image"_qs);
            Region back;
            QString why;
            QVERIFY2(fromCanonical(o, origin, &back, &why), qPrintable(why));
            QVERIFY(sameGeometry(back, r));
            QCOMPARE(back.name, r.name);
            QCOMPARE(back.color, r.color);
        }
    }
    // The 1-based form is what ds9 shows: pixel 0 is 1.
    QCOMPARE(toCanonical(circle(0, 9, 1), 1.0)[u"center"_qs].toArray()[0].toDouble(), 1.0);
}

void TestRegionModel::canonicalRejectsSkyAndDegenerateRegions()
{
    Region out;
    QString why;
    QJsonObject sky{ { u"shape"_qs, u"circle"_qs }, { u"frame"_qs, u"icrs"_qs },
                     { u"center"_qs, QJsonArray{ 10, 20 } }, { u"radius"_qs, 2 },
                     { u"unit"_qs, u"arcsec"_qs } };
    QVERIFY(!fromCanonical(sky, 0, &out, &why));
    QVERIFY(why.contains(u"icrs"_qs));
    QJsonObject flat{ { u"shape"_qs, u"box"_qs }, { u"frame"_qs, u"image"_qs },
                      { u"center"_qs, QJsonArray{ 10, 20 } }, { u"size"_qs, QJsonArray{ 0, 4 } } };
    QVERIFY(!fromCanonical(flat, 0, &out, &why));
    QJsonObject twoPoints{ { u"shape"_qs, u"polygon"_qs },
                           { u"points"_qs, QJsonArray{ QJsonArray{ 0, 0 }, QJsonArray{ 1, 1 } } } };
    QVERIFY(!fromCanonical(twoPoints, 0, &out, &why));
    QJsonObject line{ { u"shape"_qs, u"line"_qs }, { u"center"_qs, QJsonArray{ 1, 1 } } };
    QVERIFY(!fromCanonical(line, 0, &out, &why));
    QVERIFY(why.contains(u"line"_qs));
}

void TestRegionModel::sexagesimalFormatting()
{
    // M51: 13h29m52.698s +47d11m42.93s.
    const double ra = (13 + 29 / 60.0 + 52.698 / 3600.0) * 15.0;
    const double dec = 47 + 11 / 60.0 + 42.93 / 3600.0;
    QCOMPARE(formatSexagesimal(ra, true, 4), u"13:29:52.6980"_qs);
    QCOMPARE(formatSexagesimal(dec, false, 3), u"+47:11:42.930"_qs);
    QCOMPARE(formatSexagesimal(-0.5, false, 2), u"-00:30:00.00"_qs);
    // Rounding carries: 59.99996 s of time is the next minute, never ":60".
    QCOMPARE(formatSexagesimal((1 + 59.99996 / 3600.0) * 15.0, true, 4), u"01:01:00.0000"_qs);
    QCOMPARE(formatSexagesimal(359.9999999999, true, 4), u"00:00:00.0000"_qs);
}

void TestRegionModel::coordinateParsing()
{
    const double ra = (13 + 29 / 60.0 + 52.7 / 3600.0) * 15.0;
    QVERIFY(near(*parseCoordinate(u"13:29:52.7"_qs, true, true), ra, 1e-9));
    QVERIFY(near(*parseCoordinate(u"13h29m52.7s"_qs, true, true), ra, 1e-9));
    QVERIFY(near(*parseCoordinate(u"13 29 52.7"_qs, true, true), ra, 1e-9));
    QVERIFY(near(*parseCoordinate(u"202.4695"_qs, true, true), 202.4695, 1e-12));   // decimal = degrees
    QVERIFY(near(*parseCoordinate(u"202d28m10.2s"_qs, true, true), 202 + 28 / 60.0 + 10.2 / 3600.0, 1e-9));
    QVERIFY(near(*parseCoordinate(u"-5:23:10"_qs, false, true), -(5 + 23 / 60.0 + 10 / 3600.0), 1e-12));
    QVERIFY(near(*parseCoordinate(u"-5°23'10\""_qs, false, true), -(5 + 23 / 60.0 + 10 / 3600.0), 1e-12));
    QVERIFY(near(*parseCoordinate(u"-0:30:00"_qs, false, true), -0.5, 1e-12));   // the sign of a zero degree
    // Galactic longitudes are degrees even when written sexagesimal.
    QVERIFY(near(*parseCoordinate(u"10:30:00"_qs, true, false), 10.5, 1e-12));
    QVERIFY(near(*parseCoordinate(u"-10"_qs, true, false), 350.0, 1e-12));
    QVERIFY(!parseCoordinate(u"95"_qs, false, true));
    QVERIFY(!parseCoordinate(u"12:61:00"_qs, true, true));
    QVERIFY(!parseCoordinate(u"10h00m00s"_qs, false, true));   // a declination in hours
    QVERIFY(!parseCoordinate(u"abc"_qs, true, true));
    QVERIFY(!parseCoordinate(QString(), true, true));
    // What is printed reads back.
    QVERIFY(near(*parseCoordinate(formatSexagesimal(ra, true, 4), true, true), ra, 1e-6));
}

void TestRegionModel::framesOfferedFollowTheWcs()
{
    QCOMPARE(int(availableFrames(false).size()), 1);
    QCOMPARE(availableFrames(false).front(), FrameChoice::Pixels);
    QCOMPARE(int(availableFrames(true).size()), 6);
    QCOMPARE(frameChoiceFor(u"fk5"_qs), FrameChoice::Fk5Sexagesimal);
    QCOMPARE(frameChoiceFor(QString()), FrameChoice::Pixels);
    QCOMPARE(frameInfo(FrameChoice::GalacticDegrees).backendFrame, u"galactic"_qs);
    QCOMPARE(sizeUnit(FrameChoice::IcrsDegrees), u"arcsec"_qs);
    QCOMPARE(sizeUnit(FrameChoice::Pixels), u"pix"_qs);
}

void TestRegionModel::fieldsRoundTripThroughCanonical()
{
    // Pixel frame: what the editor shows is 1-based, and comes back 0-based.
    const Region b = box(9, 19, 4, 2, 15);
    const RegionFields f = fieldsFromCanonical(toCanonical(b, 1.0), FrameChoice::Pixels);
    QCOMPARE(f.center[0], u"10.000"_qs);
    QCOMPARE(f.center[1], u"20.000"_qs);
    QCOMPARE(int(f.sizes.size()), 2);
    QCOMPARE(f.angleDeg, 15.0);
    QJsonObject o;
    QString why;
    QVERIFY2(canonicalFromFields(f, FrameChoice::Pixels, &o, &why), qPrintable(why));
    Region back;
    QVERIFY2(fromCanonical(o, 1.0, &back, &why), qPrintable(why));
    QVERIFY(sameGeometry(back, b));

    // A sky region typed in sexagesimal becomes degrees in the canonical form.
    QJsonObject sky{ { u"shape"_qs, u"circle"_qs }, { u"frame"_qs, u"icrs"_qs },
                     { u"center"_qs, QJsonArray{ 202.469575, 47.195258 } }, { u"radius"_qs, 30.0 },
                     { u"unit"_qs, u"arcsec"_qs } };
    const RegionFields sf = fieldsFromCanonical(sky, FrameChoice::IcrsSexagesimal);
    QCOMPARE(sf.center[0], u"13:29:52.6980"_qs);
    QJsonObject typed;
    QVERIFY(canonicalFromFields(sf, FrameChoice::IcrsSexagesimal, &typed, &why));
    QCOMPARE(typed[u"frame"_qs].toString(), u"icrs"_qs);
    QCOMPARE(typed[u"unit"_qs].toString(), u"arcsec"_qs);
    QVERIFY(near(typed[u"center"_qs].toArray()[0].toDouble(), 202.469575, 5e-7));   // 0.1 ms of time
    QVERIFY(near(typed[u"center"_qs].toArray()[1].toDouble(), 47.195258, 5e-7));    // 1 mas

    // Polygons carry their vertices.
    Region pg;
    pg.shape = Shape::Polygon;
    pg.points = { { 0, 0 }, { 4.5, 0 }, { 0, 4 } };
    const RegionFields pf = fieldsFromCanonical(toCanonical(pg, 1.0), FrameChoice::Pixels);
    QCOMPARE(int(pf.vertices.size()), 3);
    QVERIFY(canonicalFromFields(pf, FrameChoice::Pixels, &o, &why));
    QVERIFY(fromCanonical(o, 1.0, &back, &why));
    QVERIFY(sameGeometry(back, pg));
}

void TestRegionModel::fieldsReportWhatIsWrong()
{
    RegionFields f;
    f.shape = Shape::Annulus;
    f.center = { u"13:29:52"_qs, u"+47:11:43"_qs };
    f.sizes = { 30, 10 };
    QJsonObject o;
    QString why;
    QVERIFY(!canonicalFromFields(f, FrameChoice::IcrsSexagesimal, &o, &why));
    QVERIFY(why.contains(u"inner radius"_qs));
    f.sizes = { 0, 10 };   // an annulus may have no hole
    QVERIFY(canonicalFromFields(f, FrameChoice::IcrsSexagesimal, &o, &why));
    f.center[1] = u"+97:00:00"_qs;
    QVERIFY(!canonicalFromFields(f, FrameChoice::IcrsSexagesimal, &o, &why));
    QVERIFY(why.startsWith(u"Centre"_qs));
    f.shape = Shape::Circle;
    f.center[1] = u"47"_qs;
    f.sizes = { 0 };
    QVERIFY(!canonicalFromFields(f, FrameChoice::IcrsSexagesimal, &o, &why));
    QVERIFY(why.contains(u"Radius"_qs));
}

// ── The 3-D view's samples of a region (RegionCubeSampling.h) ────────────────

void TestRegionModel::cubeSamplesFollowTheDisplaySampling()
{
    using CubeLodGeometry::Sampling;
    // A box over cube pixels 8..15 in x and 4..11 in y.
    const Region b = box(11.5, 7.5, 7.0, 7.0);
    // Full resolution (or a refined box at level 0): every pixel, 8 x 8.
    const AxisGrid full{ 0, 63, 0.0, 1.0 };
    QCOMPARE(int(samplesInRegion(b, full, full, Sampling{}).size()), 64);
    // A strided preview (stride 4, offset 0): samples at cube 0, 4, 8, 12, ...
    // The box holds cube 8 and 12 along x, and 4 and 8 along y.
    const AxisGrid preview{ 0, 15, 0.0, 1.0 };
    auto s = samplesInRegion(b, preview, preview, Sampling::strided(4));
    QCOMPARE(int(s.size()), 4);
    QCOMPARE(s.front()[0], 2);   // cube 8
    QCOMPARE(s.front()[1], 1);   // cube 4
    // A block-mean preview: sample k is the mean of 4k..4k+3, centred at
    // 4k + 1.5, so the box holds cube 9.5 and 13.5 along x, 5.5 and 9.5 along y.
    s = samplesInRegion(b, preview, preview, Sampling::blockMean(4));
    QCOMPARE(int(s.size()), 4);
    QCOMPARE(s.front()[0], 2);
    QCOMPARE(s.back()[0], 3);
    QVERIFY(near(sampleToCube(preview, Sampling::blockMean(4), 2), 9.5));
    QVERIFY(near(cubeToSample(preview, Sampling::blockMean(4), 9.5), 2.0));
    // A box read at full resolution with its origin at its corner (40, 30):
    // sample k is cube 40 + k.
    const AxisGrid roiX{ 0, 23, 40.0, 1.0 }, roiY{ 0, 23, 30.0, 1.0 };
    s = samplesInRegion(box(45.0, 32.0, 2.0, 0.0), roiX, roiY, Sampling{});
    QCOMPARE(int(s.size()), 3);
    QCOMPARE(s.front()[0], 4);   // cube 44
    QCOMPARE(s.front()[1], 2);   // cube 32
    // Smaller than the preview's spacing: the sample nearest its centre.
    s = samplesInRegion(circle(10.2, 6.1, 0.5), preview, preview, Sampling::strided(4));
    QCOMPARE(int(s.size()), 1);
    QCOMPARE(s.front()[0], 3);   // cube 12, nearest 10.2 (10.2 / 4 = 2.55)
    QCOMPARE(s.front()[1], 2);   // cube 8, nearest 6.1 (1.525 rounds to 2)
    // Off the displayed cube: nothing.
    QVERIFY(samplesInRegion(circle(500.0, 500.0, 2.0), preview, preview, Sampling::strided(4)).empty());
}

void TestRegionModel::addAllIsOneUndoStep()
{
    RegionList list;
    list.add(circle(1.0, 1.0, 1.0));
    const auto ids = list.addAll({ box(5.0, 5.0, 2.0, 2.0), circle(9.0, 9.0, 3.0) });
    QCOMPARE(int(ids.size()), 2);
    QCOMPARE(list.count(), 3);
    QCOMPARE(list.selectedId(), ids.front());
    QCOMPARE(list.find(ids.back())->name, QStringLiteral("Circle 2"));
    QVERIFY(list.undo());
    QCOMPARE(list.count(), 1);   // the whole import goes back at once
    QVERIFY(list.canRedo());
    QVERIFY(list.addAll({}).empty());
    QVERIFY(list.canRedo());     // nothing added: no undo step, redo kept
}

// ── Shapes read from region files (issue #342) ───────────────────────────────

namespace {
Region readCanonical(const char *json)
{
    Region r;
    QString why;
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (!fromCanonical(o, 1.0, &r, &why))
        qWarning() << "readCanonical:" << why;
    return r;
}
}   // namespace

void TestRegionModel::newShapesRoundTripAndGeometry()
{
    // Each new shape as the backend returns it (image frame, 1-based).
    const Region line = readCanonical(R"j({"shape":"line","frame":"image","unit":"pix",
        "points":[[11,11],[21,11]],"source_line":3})j");
    QCOMPARE(line.shape, Shape::Line);
    QCOMPARE(line.sourceLine, 3);
    QVERIFY(!contains(line, 15.0, 10.0));   // no area
    QVERIFY(near(distanceToOutline(line, { 15.0, 12.0 }), 2.0));
    QCOMPARE(int(openPaths(line).size()), 1);
    QVERIFY(outlines(line).empty());

    const Region vec = readCanonical(R"j({"shape":"vector","frame":"image","unit":"pix",
        "center":[11,11],"length":10,"angle_deg":90,"props":{"arrow":true}})j");
    QCOMPARE(vec.shape, Shape::Vector);
    QVERIFY(near(vectorEnd(vec)[0], 10.0, 1e-9) && near(vectorEnd(vec)[1], 20.0, 1e-9));
    QCOMPARE(int(openPaths(vec).size()), 2);   // shaft and head
    QVERIFY(vec.props.value(QStringLiteral("arrow")).toBool());
    const Region turned = withHandleAt(vec, handles(vec, 5.0).front(), { 20.0, 10.0 });
    QVERIFY(near(turned.length, 10.0) && near(turned.angleDeg, 0.0));

    const Region text = readCanonical(R"j({"shape":"text","frame":"image","unit":"pix",
        "center":[5,6],"text":"NGC 1"})j");
    QCOMPARE(text.text, QStringLiteral("NGC 1"));
    QVERIFY(!hasArea(text.shape));

    const Region ea = readCanonical(R"j({"shape":"ellipse_annulus","frame":"image","unit":"pix",
        "center":[51,51],"inner":[4,2],"outer":[10,5],"angle_deg":0})j");
    QVERIFY(contains(ea, 57.0, 50.0));    // between the ellipses
    QVERIFY(!contains(ea, 52.0, 50.0));   // in the hole
    QVERIFY(!contains(ea, 50.0, 56.0));   // outside
    QCOMPARE(int(outlines(ea).size()), 2);
    const Region ba = readCanonical(R"j({"shape":"box_annulus","frame":"image","unit":"pix",
        "center":[51,51],"inner":[4,4],"outer":[10,6],"angle_deg":90})j");
    // Turned by 90 degrees: the outer box is 6 wide and 10 high on the grid.
    QVERIFY(contains(ba, 50.0, 54.0));
    QVERIFY(!contains(ba, 54.0, 50.0));
    QVERIFY(!contains(ba, 51.0, 50.0));   // in the hole
    const auto b = bounds(ba);
    QVERIFY(near(b[1] - b[0], 6.0, 1e-9) && near(b[3] - b[2], 10.0, 1e-9));

    // Back to canonical: sizes, the string, the properties and the file line.
    for (const Region &r : { line, vec, text, ea, ba }) {
        Region again;
        QVERIFY(fromCanonical(toCanonical(r, 1.0), 1.0, &again));
        QVERIFY(sameGeometry(r, again));
        QCOMPARE(again.text, r.text);
        QCOMPARE(again.sourceLine, r.sourceLine);
    }
    QVERIFY(toCanonical(vec, 1.0).value(QStringLiteral("props")).toObject()
                    .value(QStringLiteral("arrow")).toBool());

    // An annulus's outer edge never crosses the inner one under a drag.
    const Handle major = handles(ea, 5.0).front();
    QCOMPARE(major.kind, HandleKind::MajorAxis);
    QVERIFY(withHandleAt(ea, major, { 51.0, 50.0 }).outer[0] > ea.inner[0]);
    // A line keeps two vertices.
    Region bad;
    QVERIFY(!fromCanonical(QJsonDocument::fromJson(
                                   R"j({"shape":"line","frame":"image","points":[[1,1]]})j")
                                   .object(),
                           1.0, &bad));
}

void TestRegionModel::importKeepsEveryRegionAndSaysWhy()
{
    // A parse response: two rings of one annulus statement, a labelled circle,
    // a region the list cannot hold, and the backend's own diagnostic.
    const QString file = QStringLiteral("# Region file format: DS9\n"
                                        "image\n"
                                        "annulus(50,50,2,4,6)\n"
                                        "circle(10,10,3) # text={src} color=red\n"
                                        "panda(10,10,0,360,4,1,2,2)\n"
                                        "fk5;circle(0,0,0\")\n");
    const QJsonArray regions = QJsonDocument::fromJson(R"j([
        {"shape":"annulus","frame":"image","unit":"pix","center":[50,50],"radii":[2,4],"source_line":3},
        {"shape":"annulus","frame":"image","unit":"pix","center":[50,50],"radii":[4,6],"source_line":3},
        {"shape":"circle","frame":"image","unit":"pix","center":[10,10],"radius":3,"source_line":4,
         "props":{"text":"src","color":"red"}},
        {"shape":"circle","frame":"image","unit":"pix","center":[10,10],"radius":0,"source_line":6}
    ])j").array();
    const QJsonArray diags = QJsonDocument::fromJson(R"j([
        {"line":5,"text":"panda(10,10,0,360,4,1,2,2)","reason":"unsupported shape 'panda'"}
    ])j").array();
    const ImportResult r = importFromParse(regions, diags, false, 1, file);
    QCOMPARE(int(r.regions.size()), 3);
    QCOMPARE(r.regions[0].name, QStringLiteral("Annulus, line 3, ring 1/2"));
    QCOMPARE(r.regions[1].name, QStringLiteral("Annulus, line 3, ring 2/2"));
    QCOMPARE(r.regions[2].name, QStringLiteral("src"));
    QCOMPARE(r.regions[2].color, QStringLiteral("red"));
    // The backend's line and the one the list refused, in file order, each
    // with its text and reason.
    QCOMPARE(int(r.diagnostics.size()), 2);
    QCOMPARE(r.diagnostics[0].line, 5);
    QCOMPARE(r.diagnostics[1].line, 6);
    QCOMPARE(r.diagnostics[1].text, QStringLiteral("fk5;circle(0,0,0\")"));
    QVERIFY(r.diagnostics[1].reason.contains(QStringLiteral("no size")));
    QVERIFY(importSummary(r).contains(QStringLiteral("2 not read")));

    // The two rings move together; the circle alone.
    RegionList list;
    const auto ids = list.addAll(r.regions);
    QCOMPARE(int(list.ringGroup(ids[0]).size()), 2);
    QCOMPARE(int(list.ringGroup(ids[2]).size()), 1);
    QCOMPARE(r.notRead(), 2);   // one by the backend, one by the list
    // The same file imported again: its rings are a group of their own.
    const auto again = list.addAll(r.regions);
    QCOMPARE(int(list.ringGroup(again[0]).size()), 2);
    QCOMPARE(int(list.ringGroup(ids[0]).size()), 2);
}

// ── Regions on the cube's cutting plane (issue #343) ─────────────────────────

void TestRegionModel::planeAndRegionsShareOnePlacement()
{
    using CubeLodGeometry::Sampling;
    const int width = 101, height = 61, channel = 37;
    for (const Sampling &s : { Sampling{}, Sampling::strided(4), Sampling::blockMean(4),
                               Sampling::pyramidLevel(2) }) {
        const PlaneRect rect = cuttingPlane(width, height, channel, s);
        // Texel i of the full-resolution slice is centred at u = (i + 0.5) / W
        // on the plane: that is exactly where a region puts cube pixel i.
        for (int i : { 0, 7, 50, width - 1 }) {
            const double u = (i + 0.5) / width;
            const double texelX = rect.x0 + u * (rect.x1 - rect.x0);
            QVERIFY(near(texelX, planePoint({ double(i), 0.0 }, channel, s)[0], 1e-9));
            QCOMPARE(int(std::lround(planeToCube(texelX, s))), i);   // the pick goes back
        }
        for (int j : { 0, 30, height - 1 }) {
            const double v = (j + 0.5) / height;
            const double texelY = rect.y0 + v * (rect.y1 - rect.y0);
            QVERIFY(near(texelY, planePoint({ 0.0, double(j) }, channel, s)[1], 1e-9));
        }
        // Plane and regions at one height: the channel's.
        QVERIFY(near(rect.z, planePoint({ 3.0, 4.0 }, channel, s)[2], 1e-12));
        // And where the volume shows that channel's samples.
        QVERIFY(near(rect.z, CubeLodGeometry::toWorld(channel, s), 1e-12));
    }
    // Strided by 4: preview sample k shows cube voxel 4k, at world k. A region
    // corner on cube pixel 40 sits on preview sample 10, and channel 36 on
    // sample 9 (the old plane, at a fraction of the preview's depth, did not).
    QVERIFY(near(planePoint({ 40.0, 20.0 }, 36, Sampling::strided(4))[0], 10.0));
    QVERIFY(near(planePoint({ 40.0, 20.0 }, 36, Sampling::strided(4))[2], 9.0));
    // Block means of 4: sample k is the mean of 4k..4k+3, centred at 4k + 1.5.
    QVERIFY(near(planePoint({ 41.5, 0.0 }, 0, Sampling::blockMean(4))[0], 10.0));
    // Full resolution: the identity.
    QVERIFY(near(planePoint({ 12.25, 7.5 }, 3, Sampling{})[0], 12.25));
}

// ── Regions on the maps of the Product panes (issue #355) ────────────────────

void TestRegionModel::momentPaneMatchesTheSlice()
{
    using CubeLodGeometry::Sampling;
    // A 120 x 90 cube: the slice and a moment map are both served at full
    // resolution, origin 0, spacing 1, whatever the 3-D view shows (a strided
    // or block-mean preview of the same cube).
    const std::array<int, 2> cube{ 120, 90 };
    const MapPlacement slice = worldIsCube({ 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 });
    const auto moment = skyMapPlacement(cube, { 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 }, cube, {});
    QVERIFY(moment.has_value());
    for (const Vec2 &p : { Vec2{ 0.0, 0.0 }, Vec2{ 17.25, 33.5 }, Vec2{ 119.0, 89.0 } }) {
        const auto a = slice.toWorld(p), b = moment->toWorld(p);
        QVERIFY(near(a[0], b[0], 1e-12) && near(a[1], b[1], 1e-12));
        const Vec2 back = moment->toCube(b[0], b[1]);
        QVERIFY(near(back[0], p[0], 1e-12) && near(back[1], p[1], 1e-12));
    }
    // A box drawn on either view from the same voxels is the same region.
    const auto onSlice = visivo::regionFromDisplayed(QStringLiteral("box"), slice.displayGrid(), { 10, 20 },
                                                     { 30, 40 }, {}, 0.0);
    const auto onMoment = visivo::regionFromDisplayed(QStringLiteral("box"), moment->displayGrid(), { 10, 20 },
                                                      { 30, 40 }, {}, 0.0);
    QVERIFY(onSlice && onMoment);
    QVERIFY(visivo::regions::sameGeometry(*onSlice, *onMoment));
    // The 3-D preview does not enter the 2-D placement: under every display
    // sampling the region lands on the plane where the slice puts it.
    for (const Sampling &s : { Sampling{}, Sampling::strided(4), Sampling::blockMean(4) }) {
        const auto a = planePoint(onSlice->center, 5, s), b = planePoint(onMoment->center, 5, s);
        QVERIFY(near(a[0], b[0], 1e-12) && near(a[1], b[1], 1e-12));
    }
    // A reduced slice (a 2 x 2 block mean, world still in cube pixels: origin
    // 0.5, spacing 2) keeps the list where it is, and measures in blocks.
    const MapPlacement reduced = worldIsCube({ 0.5, 0.5 }, { 2.0, 2.0 }, { 0, 0 });
    const auto w = reduced.toWorld({ 41.0, 7.0 });
    QVERIFY(near(w[0], 41.0, 1e-12) && near(w[1], 7.0, 1e-12));
    QVERIFY(near(reduced.displayGrid().sourceX(3), 6.5, 1e-12));
    QVERIFY(near(reduced.cubePerWorld(), 1.0, 1e-12));
}

void TestRegionModel::croppedAndForeignMaps()
{
    const std::array<int, 2> cube{ 120, 90 };
    // RM synthesis over a box from cube pixel (40, 30), 25 x 20: map pixel k
    // is cube pixel 40 + k.
    const auto crop = skyMapPlacement({ 25, 20 }, { 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 }, cube,
                                      std::array<int, 2>{ 40, 30 });
    QVERIFY(crop.has_value());
    const auto w = crop->toWorld({ 45.0, 33.0 });
    QVERIFY(near(w[0], 5.0, 1e-12) && near(w[1], 3.0, 1e-12));
    const visivo::DisplayGrid g = crop->displayGrid();
    QVERIFY(near(g.sourceX(5), 45.0, 1e-12) && near(g.sourceY(3), 33.0, 1e-12));
    // A box over cube pixels 44..46 x 32..34 holds map pixels 4..6 x 2..4.
    Region box;
    box.shape = Shape::Box;
    box.center = { 45.0, 33.0 };
    box.size = { 3.0, 3.0 };
    const auto b = visivo::displayedVoxelBounds(box, g);
    QCOMPARE(b[0], 4);
    QCOMPARE(b[1], 6);
    QCOMPARE(b[2], 2);
    QCOMPARE(b[3], 4);
    QVERIFY(visivo::displayedVoxelIn(box, g, 4, 2));
    QVERIFY(!visivo::displayedVoxelIn(box, g, 7, 2));
    // A map whose VTK extent starts elsewhere still counts from its first voxel.
    const auto shifted = skyMapPlacement({ 25, 20 }, { 10.0, 10.0 }, { 1.0, 1.0 }, { 3, 3 }, cube,
                                         std::array<int, 2>{ 40, 30 });
    QVERIFY(shifted.has_value());
    QVERIFY(near(shifted->displayGrid().sourceX(3), 40.0, 1e-12));
    QVERIFY(near(shifted->toWorld({ 40.0, 30.0 })[0], 10.0, 1e-12));
    // Not on the sky grid: a crop running off the cube, a map of another size
    // with no crop (a fit over a selection's box), an empty map.
    QVERIFY(!skyMapPlacement({ 25, 20 }, { 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 }, cube,
                             std::array<int, 2>{ 100, 30 }));
    QVERIFY(!skyMapPlacement({ 60, 45 }, { 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 }, cube, {}));
    QVERIFY(!skyMapPlacement({ 0, 0 }, { 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 }, cube, {}));
}

void TestRegionModel::editsOnOnePaneShowOnTheOthers()
{
    // One list, three views: the slice, a full-field moment and a cropped
    // Faraday-depth map. A drag on the cropped map is read in list pixels, so
    // the slice and the moment show the region where it was dropped.
    const std::array<int, 2> cube{ 120, 90 };
    const MapPlacement slice = worldIsCube({ 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 });
    const auto moment = *skyMapPlacement(cube, { 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 }, cube, {});
    const auto crop = *skyMapPlacement({ 25, 20 }, { 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 }, cube,
                                       std::array<int, 2>{ 40, 30 });
    RegionList list;
    Region c;
    c.shape = Shape::Circle;
    c.center = { 50.0, 40.0 };
    c.radius = 4.0;
    const int id = list.add(c);
    // Picked on the cropped map: its world position goes back to the list.
    const auto at = crop.toWorld(c.center);
    const Vec2 picked = crop.toCube(at[0], at[1]);
    Hit hit;
    QCOMPARE(list.regionAt(picked, 0.5, 1.0, &hit), id);
    // Dragged by 3 map pixels right and 2 down there: 3 and 2 cube pixels.
    const Vec2 from = crop.toCube(at[0], at[1]);
    const Vec2 to = crop.toCube(at[0] + 3.0, at[1] - 2.0);
    list.beginGesture();
    list.replace(visivo::regions::moved(*list.find(id), to[0] - from[0], to[1] - from[1]));
    list.endGesture();
    const Region &now = *list.find(id);
    QVERIFY(near(now.center[0], 53.0, 1e-12) && near(now.center[1], 38.0, 1e-12));
    const auto onSlice = slice.toWorld(now.center);
    const auto onMoment = moment.toWorld(now.center);
    const auto onCrop = crop.toWorld(now.center);
    QVERIFY(near(onSlice[0], 53.0, 1e-12) && near(onSlice[1], 38.0, 1e-12));
    QVERIFY(near(onMoment[0], onSlice[0], 1e-12) && near(onMoment[1], onSlice[1], 1e-12));
    QVERIFY(near(onCrop[0], 13.0, 1e-12) && near(onCrop[1], 8.0, 1e-12));
    // One undo step puts it back on all three.
    QVERIFY(list.undo());
    QVERIFY(near(list.find(id)->center[0], 50.0, 1e-12));
}

// ── The Remote 3-D view's plane (issue #356) ─────────────────────────────────

void TestRegionModel::remotePlaneDrawingIsTheLocalOne()
{
    RegionList list;
    Region box;
    box.shape = Shape::Box;
    box.center = { 12.0, 8.0 };
    box.size = { 8.0, 8.0 };
    box.color = QStringLiteral("#00ff00");
    box.name = QStringLiteral("src A");
    box.showLabel = true;
    box.lineWidth = 3.0;
    box.lineStyle = LineStyle::Dashed;
    box.labelSize = 16;
    const int boxId = list.add(box);
    Region point;
    point.shape = Shape::Point;
    point.center = { 3.25, 4.5 };
    list.add(point);
    Region line;
    line.shape = Shape::Line;
    line.points = { { 1.0, 1.0 }, { 2.0, 3.0 } };
    list.add(line);
    list.select(boxId);
    const auto colour = [](const Region &r) {
        return r.color.isEmpty() ? std::array<unsigned char, 3>{ 51, 230, 255 }
                                 : std::array<unsigned char, 3>{ 0, 255, 0 };
    };
    const QJsonObject cmd = planeDrawingCommand(list, colour);
    QCOMPARE(cmd.value(QStringLiteral("type")).toString(), QStringLiteral("set_regions"));
    const QJsonArray regions = cmd.value(QStringLiteral("regions")).toArray();
    QCOMPARE(regions.size(), 3);
    // The box: one closed outline through its corners, in cube pixels, as
    // the local overlay draws it; selected; its file label above its middle.
    const QJsonObject b = regions[0].toObject();
    QVERIFY(b.value(QStringLiteral("selected")).toBool());
    QCOMPARE(b.value(QStringLiteral("rgb")).toArray(), (QJsonArray{ 0, 255, 0 }));
    const QJsonArray loop = b.value(QStringLiteral("loops")).toArray().at(0).toArray();
    const auto corners = outlines(box).front();
    QCOMPARE(loop.size(), int(corners.size()));
    for (int i = 0; i < loop.size(); ++i) {
        QVERIFY(near(loop[i].toArray()[0].toDouble(), corners[std::size_t(i)][0], 1e-3));
        QVERIFY(near(loop[i].toArray()[1].toDouble(), corners[std::size_t(i)][1], 1e-3));
    }
    // Its own width, line style and label size travel with it (#583); a region
    // without them says nothing, so the session draws it as before.
    QCOMPARE(b.value(QStringLiteral("width")).toDouble(), 3.0);
    QCOMPARE(b.value(QStringLiteral("style")).toString(), QStringLiteral("dashed"));
    QCOMPARE(b.value(QStringLiteral("label_size")).toInt(), 16);
    const QJsonObject label = b.value(QStringLiteral("labels")).toArray().at(0).toObject();
    QCOMPARE(label.value(QStringLiteral("text")).toString(), QStringLiteral("src A"));
    QCOMPARE(label.value(QStringLiteral("at")).toArray(), (QJsonArray{ 12.0, 12.0 }));
    // A point region is a marker, a line an open path.
    const QJsonObject p = regions[1].toObject();
    QVERIFY(!p.value(QStringLiteral("selected")).toBool());
    QCOMPARE(p.value(QStringLiteral("points")).toArray().at(0).toArray(), (QJsonArray{ 3.25, 4.5 }));
    QCOMPARE(p.value(QStringLiteral("rgb")).toArray(), (QJsonArray{ 51, 230, 255 }));
    QVERIFY(!p.contains(QStringLiteral("width")) && !p.contains(QStringLiteral("style"))
            && !p.contains(QStringLiteral("labels")));
    QCOMPARE(regions[2].toObject().value(QStringLiteral("paths")).toArray().at(0).toArray().size(), 2);
    QVERIFY(!regions[2].toObject().contains(QStringLiteral("loops")));
    // The session's world is the cube's voxels at full resolution: the local
    // placement at scale 1 puts pixel (x, y) on channel c at (x, y, c), which
    // is where the session draws the pixel it is sent.
    const auto w = planePoint({ 12.0, 4.0 }, 37, CubeLodGeometry::Sampling{});
    QVERIFY(near(w[0], 12.0, 1e-12) && near(w[1], 4.0, 1e-12) && near(w[2], 37.0, 1e-12));
    // An empty list clears the plane.
    QVERIFY(planeDrawingCommand(RegionList(), colour).value(QStringLiteral("regions")).toArray().isEmpty());
}


// ── Session Data (#388) ──────────────────────────────────────────────────────

using namespace Qt::StringLiterals;

void TestRegionModel::hiddenRegionsAreNotPickedOrDrawn()
{
    RegionList list;
    const int big = list.add(box(10.0, 10.0, 20.0, 20.0));
    const int small = list.add(circle(10.0, 10.0, 2.0));
    // Inside both: the smaller one is picked; hidden, the press reaches the box.
    QCOMPARE(list.regionAt({ 10.0, 10.0 }, 0.5, 1.0, nullptr), small);
    QVERIFY(list.setVisible(small, false));
    QCOMPARE(list.regionAt({ 10.0, 10.0 }, 0.5, 1.0, nullptr), big);
    // On its outline too, and selected: a hidden region has no handles either.
    QVERIFY(list.select(small));
    QCOMPARE(list.regionAt({ 12.0, 10.0 }, 0.5, 1.0, nullptr), big);
    QVERIFY(list.setVisible(big, false));
    QCOMPARE(list.regionAt({ 10.0, 10.0 }, 0.5, 1.0, nullptr), -1);
    // The Remote 3-D view's plane gets the visible ones only.
    const auto colour = [](const Region &) { return std::array<unsigned char, 3>{ 0, 0, 0 }; };
    QVERIFY(planeDrawingCommand(list, colour).value(QStringLiteral("regions")).toArray().isEmpty());
    QVERIFY(list.setVisible(small, true));
    QCOMPARE(planeDrawingCommand(list, colour).value(QStringLiteral("regions")).toArray().size(), 1);
    // Not written to region files.
    QVERIFY(!toCanonical(*list.find(big), 1.0).contains(QStringLiteral("visible")));
}

void TestRegionModel::visibilityRenameAndDeleteAreUndoable()
{
    RegionList list;
    const int a = list.add(box(0, 0, 4, 4));
    const int b = list.add(circle(5, 5, 2));
    const int c = list.add(circle(9, 9, 1));
    QCOMPARE(list.selectedId(), c);

    // Hiding the selected region lets go of it; one undo step brings both back.
    QVERIFY(list.selectedVisible() && list.selectedVisible()->id == c);
    QCOMPARE(list.setVisible({ b, c }, false), 2);
    QCOMPARE(list.hiddenCount(), 2);
    QCOMPARE(list.selectedId(), -1);
    // Selected from its Session Data row while hidden: selected, but not
    // something the image side may delete or edit.
    QVERIFY(list.select(b));
    QVERIFY(list.selected());
    QVERIFY(!list.selectedVisible());
    QVERIFY(list.select(-1));
    QCOMPARE(list.setVisible({ b, c }, false), 0);   // nothing changes: no undo step
    QVERIFY(list.undo());
    QCOMPARE(list.hiddenCount(), 0);
    QCOMPARE(list.selectedId(), c);
    QVERIFY(list.redo());
    QCOMPARE(list.hiddenCount(), 2);
    QVERIFY(list.setVisible(b, true));
    QVERIFY(!list.setVisible(b, true));

    // Rename: trimmed, never empty, one step; a label the file drew follows.
    QVERIFY(!list.rename(a, u"   "_s));
    QVERIFY(!list.rename(999, u"x"_s));
    QVERIFY(list.rename(a, u"  core  "_s));
    QCOMPARE(list.find(a)->name, u"core"_s);
    QVERIFY(!list.rename(a, u"core"_s));
    QVERIFY(list.undo());
    QCOMPARE(list.find(a)->name, u"Box 1"_s);
    Region labelled = circle(1, 1, 1);
    labelled.name = u"NGC 3190"_s;
    labelled.props.insert(u"text"_s, u"NGC 3190"_s);
    const int l = list.add(labelled);
    QVERIFY(list.rename(l, u"NGC 3190 core"_s));
    QCOMPARE(list.find(l)->props.value(u"text"_s).toString(), u"NGC 3190 core"_s);
    QCOMPARE(toCanonical(*list.find(l), 1.0)
                     .value(u"props"_s).toObject().value(u"text"_s).toString(),
             u"NGC 3190 core"_s);
    // A drawn region has no label: renaming does not give it one on the image.
    QVERIFY(list.rename(b, u"disc"_s));
    QVERIFY(!list.find(b)->props.contains(u"text"_s));

    // Delete a group: one step, the selection goes with it.
    QVERIFY(list.select(b));
    const int before = list.count();
    QCOMPARE(list.removeAll({ a, b, 999 }), 2);
    QCOMPARE(list.count(), before - 2);
    QCOMPARE(list.selectedId(), -1);
    QCOMPARE(list.removeAll({ 999 }), 0);
    QVERIFY(list.undo());
    QCOMPARE(list.count(), before);
    QCOMPARE(list.selectedId(), b);
}

void TestRegionModel::offProjectionIsNotAConversionFailure()
{
    // What the backend says for a region off the other image, and the default
    // reason when it said nothing: left out, expected.
    QVERIFY(visivo::regions::reasonIsOffProjection(QString()));
    QVERIFY(visivo::regions::reasonIsOffProjection(
            u"The region lies outside the dataset's sky projection."_s));
    // A backend that did not answer lost the region: not "left out".
    QVERIFY(!visivo::regions::reasonIsOffProjection(u"Backend timed out"_s));
    QVERIFY(!visivo::regions::reasonIsOffProjection(u"HTTP 500"_s));
}

void TestRegionModel::importsGroupByFile()
{
    RegionList list;
    const int drawn = list.add(box(0, 0, 2, 2));
    const auto first = list.addAll({ circle(1, 1, 1), circle(2, 2, 1) }, u"hcg44.reg"_s);
    const auto second = list.addAll({ box(3, 3, 1, 1) }, u"hcg44.reg"_s);   // the same file again
    QCOMPARE(list.find(first.front())->sourceFile, u"hcg44.reg"_s);
    QVERIFY(list.find(drawn)->sourceFile.isEmpty());
    const RegionTreeView view = buildRegionTree(list);
    QCOMPARE(view.total, 4);
    QCOMPARE(int(view.entries.size()), 3);   // the box, then one group per import
    QCOMPARE(view.entries[0].batch, 0);
    QCOMPARE(view.entries[0].rows.front().id, drawn);
    QCOMPARE(view.entries[1].title, u"hcg44.reg (2)"_s);
    QCOMPARE(int(view.entries[1].rows.size()), 2);
    QCOMPARE(view.entries[2].title, u"hcg44.reg (1)"_s);
    QVERIFY(view.entries[1].batch != view.entries[2].batch);
    // The ids of a group, of every region; batch 0 is not a group.
    QCOMPARE(view.idsOf(view.entries[1].batch), first);
    QCOMPARE(int(view.idsOf(-1).size()), 4);
    QVERIFY(view.idsOf(0).empty());
    // Undo of the second import takes its group away.
    QVERIFY(list.undo());
    QCOMPARE(int(buildRegionTree(list).entries.size()), 2);
    Q_UNUSED(second);
}

void TestRegionModel::aRowCarriesWhatWasMeasuredOnItsRegion()
{
    RegionList list;
    const int measured = list.add(box(0, 0, 2, 2));
    const int plain = list.add(box(5, 5, 2, 2));
    // One row per region: what was measured is the summary of its row, none for
    // the region nobody measured (#861).
    const auto view = buildRegionTree(list, [measured](int id) {
        return id == measured ? u"Σ 12.35 Jy  μ 0.4123"_s : QString();
    });
    QCOMPARE(int(view.entries.size()), 2);
    QCOMPARE(view.entries[0].rows.front().id, measured);
    QCOMPARE(view.entries[0].rows.front().summary, u"Σ 12.35 Jy  μ 0.4123"_s);
    QVERIFY(view.entries[0].rows.front().tooltip.contains(u"statistics"_s));
    QVERIFY(view.entries[1].rows.front().summary.isEmpty());
    QVERIFY(view.entries[1].rows.front().tooltip.contains(u"measure"_s));
    QCOMPARE(view.entries[1].rows.front().id, plain);
    // The summary does not change which rows there are: the tree is updated in place.
    QCOMPARE(view.signature(), buildRegionTree(list).signature());
}

void TestRegionModel::aMovedRegionMarksItsMeasurementStale()
{
    RegionList list;
    const int id = list.add(box(10, 10, 4, 4));
    const QVariantMap measured = toCanonical(*list.find(id), 0.0).toVariantMap();
    QVERIFY(!geometryChangedSince(*list.find(id), measured));
    QVERIFY(!geometryChangedSince(*list.find(id), {}));   // no recorded shape: nothing to compare

    Region moved = *list.find(id);
    moved.center = { 11.0, 10.0 };
    QVERIFY(geometryChangedSince(moved, measured));
    Region renamed = *list.find(id);
    renamed.name = u"other"_s;
    renamed.color = u"#ff0000"_s;
    QVERIFY(!geometryChangedSince(renamed, measured));   // style is not geometry

    // The row says so, keeps the numbers, and offers to measure again.
    const auto view = buildRegionTree(
            list, [](int) { return u"Σ 1  μ 2"_s; }, [](int) { return true; });
    const RegionTreeRow &row = view.entries[0].rows.front();
    QVERIFY(row.stale);
    QVERIFY(row.summary.startsWith(u"Σ 1  μ 2"_s));
    QVERIFY(row.summary.endsWith(staleNote()));
    QVERIFY(row.tooltip.contains(u"measure it again"_s));

    // Without the measuring hooks (the cube viewer) a double-click opens the properties.
    const RegionTreeRow plain = buildRegionTree(list).entries[0].rows.front();
    QVERIFY(plain.tooltip.contains(u"properties"_s));
    QVERIFY(!plain.tooltip.contains(u"measure"_s));
}

void TestRegionModel::aPolygonIsStaleOnlyWhenItsPointsMove()
{
    // A polygon is its points: the centre is not serialised, so a recorded one holds the
    // default while the live one may hold a derived value (#920).
    Region poly;
    poly.shape = Shape::Polygon;
    poly.points = { { 0, 0 }, { 10, 0 }, { 5, 8 } };
    poly.center = { 5.0, 2.7 };
    RegionList list;
    const int id = list.add(poly);
    const QVariantMap measured = toCanonical(*list.find(id), 0.0).toVariantMap();
    QVERIFY(!geometryChangedSince(*list.find(id), measured));
    Region moved = *list.find(id);
    for (Vec2 &v : moved.points)
        v[0] += 3.0;
    QVERIFY(geometryChangedSince(moved, measured));
    // Another shape stays comparable on the fields it is made of.
    Region circ = circle(4, 4, 2);
    const QVariantMap circleMeasured = toCanonical(circ, 0.0).toVariantMap();
    QVERIFY(!geometryChangedSince(circ, circleMeasured));
    circ.radius = 3.0;
    QVERIFY(geometryChangedSince(circ, circleMeasured));
}

void TestRegionModel::treeFollowsTheList()
{
    RegionList list;
    QVERIFY(buildRegionTree(list).isEmpty());   // no Regions node for an empty list
    Region named = circle(1, 1, 1);
    named.name = u"NGC 3190"_s;
    named.color = u"#00ff00"_s;
    const auto ids = list.addAll({ named, box(2, 2, 1, 1), box(3, 3, 1, 1) }, u"hcg44.reg"_s);
    RegionTreeView view = buildRegionTree(list);
    QCOMPARE(view.check, TreeCheck::Checked);
    QCOMPARE(view.entries[0].check, TreeCheck::Checked);
    // Name and shape; a generated name already says the shape.
    QCOMPARE(view.entries[0].rows[0].text, u"NGC 3190 · Circle"_s);
    QCOMPARE(view.entries[0].rows[0].color, u"#00ff00"_s);
    QCOMPARE(view.entries[0].rows[1].text, u"Box 1"_s);
    QCOMPARE(view.selectedId, ids.front());
    QCOMPARE(view.title(), u"Regions (3)"_s);
    const QString signature = view.signature();

    // Hidden in part: the group and the node are partly ticked, the row is
    // cleared, and the rows are the same (the tree is updated in place).
    QVERIFY(list.setVisible(ids[1], false));
    view = buildRegionTree(list);
    QCOMPARE(view.entries[0].check, TreeCheck::Partial);
    QCOMPARE(view.check, TreeCheck::Partial);
    QVERIFY(!view.entries[0].rows[1].visible);
    QVERIFY(view.entries[0].rows[1].tooltip.contains(u"hidden"_s));
    QCOMPARE(view.title(), u"Regions (3, 1 hidden)"_s);
    QCOMPARE(view.entries[0].title, u"hcg44.reg (3, 1 hidden)"_s);
    QCOMPARE(view.signature(), signature);
    // All hidden: cleared.
    QCOMPARE(list.setVisible(ids, false), 2);
    QCOMPARE(buildRegionTree(list).entries[0].check, TreeCheck::Unchecked);
    QCOMPARE(buildRegionTree(list).check, TreeCheck::Unchecked);
    // Renamed: same rows, new text. Deleted: other rows.
    QVERIFY(list.rename(ids[2], u"bar"_s));
    view = buildRegionTree(list);
    QCOMPARE(view.signature(), signature);
    QCOMPARE(view.entries[0].rows[2].text, u"bar · Box"_s);
    QVERIFY(list.remove(ids[2]));
    QVERIFY(buildRegionTree(list).signature() != signature);
    // A region drawn alone is an entry of its own, ticked or not by itself.
    const int drawn = list.add(circle(9, 9, 1));
    QVERIFY(list.setVisible(drawn, false));
    view = buildRegionTree(list);
    QCOMPARE(view.entries.back().batch, 0);
    QCOMPARE(view.entries.back().check, TreeCheck::Unchecked);
    QCOMPARE(view.selectedId, -1);   // hidden while selected: let go
}

void TestRegionModel::aLineGetsAndLosesVertices()
{
    using namespace visivo::regions;
    Region line;
    line.shape = Shape::Line;
    line.points = { { 0.0, 0.0 }, { 10.0, 0.0 } };
    // A vertex lands on the segment, at the foot of the point asked for.
    const Region bent = withVertexInserted(line, { 4.0, 3.0 });
    QCOMPARE(bent.points.size(), std::size_t(3));
    QCOMPARE(bent.points[1], (Vec2{ 4.0, 0.0 }));
    // Past the end it is clamped to the end rather than extending the line.
    QCOMPARE(withVertexInserted(line, { 15.0, 1.0 }).points[1], (Vec2{ 10.0, 0.0 }));
    // With two segments it goes into the nearer one, between its ends.
    const Region two = withVertexInserted(bent, { 9.0, 1.0 });
    QCOMPARE(two.points.size(), std::size_t(4));
    QCOMPARE(two.points[2], (Vec2{ 9.0, 0.0 }));
    // A polygon also has its closing segment.
    Region tri;
    tri.shape = Shape::Polygon;
    tri.points = { { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 } };
    const Region more = withVertexInserted(tri, { 4.0, 6.0 });
    QCOMPARE(more.points.size(), std::size_t(4));
    QCOMPARE(more.points[3], (Vec2{ 5.0, 5.0 }));
    // Other shapes are left alone.
    Region box;
    box.shape = Shape::Box;
    QCOMPARE(withVertexInserted(box, { 1.0, 1.0 }).points.size(), std::size_t(0));
    // Removing: a line keeps two vertices, a polygon three.
    QCOMPARE(withVertexRemoved(two, 1).points.size(), std::size_t(3));
    QCOMPARE(withVertexRemoved(line, 0).points.size(), std::size_t(2));
    QCOMPARE(withVertexRemoved(tri, 0).points.size(), std::size_t(3));
    QCOMPARE(withVertexRemoved(more, 9).points.size(), std::size_t(4));
}

void TestRegionModel::aPolylineIsDrawnAndNamedAsAPath()
{
    using namespace visivo::regions;
    // Clicked vertices of a decimated image: displayed voxels at spacing 2 are
    // source pixels 2 * v + 1 (origin 1), so the path keeps its place.
    const visivo::DisplayGrid g{ 1.0, 1.0, 2.0, 2.0, 0, 0 };
    const std::vector<std::array<int, 2>> clicks{ { 0, 0 }, { 5, 0 }, { 5, 4 } };
    const auto path = visivo::regionFromDisplayed(u"polyline"_s, g, {}, {}, clicks, 0.0);
    QVERIFY(path.has_value());
    QCOMPARE(path->shape, Shape::Line);
    QCOMPARE(path->points.size(), std::size_t(3));
    QCOMPARE(path->points[1], (Vec2{ 11.0, 1.0 }));
    QCOMPARE(path->points[2], (Vec2{ 11.0, 9.0 }));
    // Two clicks are a path, one is not yet.
    QVERIFY(visivo::regionFromDisplayed(u"polyline"_s, g, {}, {}, { { 0, 0 }, { 3, 3 } }, 0.0).has_value());
    QVERIFY(!visivo::regionFromDisplayed(u"polyline"_s, g, {}, {}, { { 0, 0 } }, 0.0).has_value());
    // The same path with a vertex too few for a polygon is still no polygon.
    QVERIFY(!visivo::regionFromDisplayed(u"polygon"_s, g, {}, {}, { { 0, 0 }, { 3, 3 } }, 0.0).has_value());

    // A line with a bend in it is listed as "Polyline n", a straight one as "Line n".
    RegionList list;
    Region straight;
    straight.shape = Shape::Line;
    straight.points = { { 0.0, 0.0 }, { 10.0, 0.0 } };
    const int a = list.add(straight);
    const int b = list.add(*path);
    const int c = list.add(*path);
    QCOMPARE(list.find(a)->name, u"Line 1"_s);
    QCOMPARE(list.find(b)->name, u"Polyline 1"_s);
    QCOMPARE(list.find(c)->name, u"Polyline 2"_s);
    // Bending the line afterwards does not rename it.
    list.replace(withVertexInserted(*list.find(a), { 5.0, 2.0 }));
    QCOMPARE(list.find(a)->name, u"Line 1"_s);
}

void TestRegionModel::theNearestVertexIsTheOneUnderTheClick()
{
    using namespace visivo::regions;
    Region path;
    path.shape = Shape::Line;
    path.points = { { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 } };
    QCOMPARE(nearestVertex(path, { 10.2, 0.1 }, 1.0), 1);
    QCOMPARE(nearestVertex(path, { 9.0, 9.5 }, 2.0), 2);
    // On a segment, away from every vertex: none, so the click adds one.
    QCOMPARE(nearestVertex(path, { 5.0, 0.0 }, 1.0), -1);
    // Two inside the reach: the nearer wins.
    QCOMPARE(nearestVertex(path, { 10.0, 4.0 }, 8.0), 1);
    Region box;
    box.shape = Shape::Box;
    QCOMPARE(nearestVertex(box, { 0.0, 0.0 }, 100.0), -1);
}


// ── Region style (#583) ──────────────────────────────────────────────────────

namespace {
QJsonObject propsOf(const Region &r)
{
    return toCanonical(r, 1.0).value(u"props"_s).toObject();
}
bool readRegion(const QJsonObject &canonical, Region *out)
{
    QString why;
    const bool ok = fromCanonical(canonical, 1.0, out, &why);
    if (!ok)
        qWarning() << why;
    return ok;
}
}   // namespace

void TestRegionModel::styleWritesTheNamesDs9AndCrtfUse()
{
    Region r = circle(20, 20, 5);
    r.color = u"red"_s;
    r.lineWidth = 3.0;
    r.lineStyle = LineStyle::Dashed;
    const QJsonObject p = propsOf(r);
    QCOMPARE(p.value(u"color"_s).toString(), u"red"_s);
    QCOMPARE(p.value(u"width"_s).toDouble(), 3.0);
    QVERIFY(p.value(u"dash"_s).toBool());
    // ds9's own default dash list is the dashed one: nothing to add.
    QVERIFY(!p.contains(u"dashlist"_s));
    // Back from the canonical form: identical.
    Region back;
    QVERIFY(readRegion(toCanonical(r, 1.0), &back));
    QCOMPARE(back.color, r.color);
    QCOMPARE(back.lineWidth, 3.0);
    QVERIFY(back.lineStyle == LineStyle::Dashed);

    // Dotted is a dash with a short dash list, which ds9 and the backend carry.
    r.lineStyle = LineStyle::Dotted;
    const QJsonObject dotted = propsOf(r);
    QVERIFY(dotted.value(u"dash"_s).toBool());
    QCOMPARE(dotted.value(u"dashlist"_s).toString(), dottedDashlist());
    QVERIFY(readRegion(toCanonical(r, 1.0), &back));
    QVERIFY(back.lineStyle == LineStyle::Dotted);

    // A default writes nothing: the file says nothing and ds9 uses its own.
    const QJsonObject plain = propsOf(circle(1, 1, 1));
    for (const char *key : { "color", "width", "dash", "dashlist", "fontsize" })
        QVERIFY2(!plain.contains(QLatin1String(key)), key);
}

void TestRegionModel::styleIsReadFromAFilesProperties()
{
    // As the backend parses `circle(10,10,3) # color=cyan width=2 dash=1
    // dashlist=1 3 font="helvetica 12 bold roman" text={src} tag={a} background`.
    const QJsonObject canonical = QJsonDocument::fromJson(R"j({"shape":"circle","frame":"image",
        "unit":"pix","center":[10,10],"radius":3,"props":{"color":"cyan","width":2,"dash":true,
        "dashlist":"1 3","font":"helvetica 12 bold roman","text":"src","tag":["a"],"source":false}})j")
                                                  .object();
    Region r;
    QVERIFY(readRegion(canonical, &r));
    QCOMPARE(r.color, u"cyan"_s);
    QCOMPARE(r.lineWidth, 2.0);
    QVERIFY(r.lineStyle == LineStyle::Dotted);
    QCOMPARE(r.labelSize, 12);
    QVERIFY(r.showLabel);   // the file gave a label, and ds9 draws it
    QCOMPARE(r.name, u"src"_s);

    // What the Region does not model passes through untouched.
    QJsonObject p = propsOf(r);
    QCOMPARE(p.value(u"tag"_s).toArray(), (QJsonArray{ u"a"_s }));
    QVERIFY(p.value(u"source"_s).isBool() && !p.value(u"source"_s).toBool());
    QCOMPARE(p.value(u"dashlist"_s).toString(), u"1 3"_s);   // the file's own list is kept
    QCOMPARE(p.value(u"font"_s).toString(), u"helvetica 12 bold roman"_s);

    // Changing the size keeps the family and the weight; changing the style
    // to dashed drops a dotted list that would still read as dotted.
    r.labelSize = 18;
    r.lineStyle = LineStyle::Dashed;
    p = propsOf(r);
    QCOMPARE(p.value(u"font"_s).toString(), u"helvetica 18 bold roman"_s);
    QCOMPARE(p.value(u"fontsize"_s).toInt(), 18);
    QVERIFY(!p.contains(u"dashlist"_s));
    // Solid takes the dash away altogether.
    r.lineStyle = LineStyle::Solid;
    QVERIFY(!propsOf(r).contains(u"dash"_s));

    // A CRTF file's `linewidth=`, `fontsize=` and no label.
    Region c;
    QVERIFY(readRegion(QJsonDocument::fromJson(R"j({"shape":"circle","frame":"image","unit":"pix",
        "center":[1,1],"radius":1,"props":{"color":"#ff8800","width":4.5,"fontsize":9}})j")
                               .object(),
                       &c));
    QCOMPARE(c.color, u"#ff8800"_s);
    QCOMPARE(c.lineWidth, 4.5);
    QCOMPARE(c.labelSize, 9);
    QVERIFY(!c.showLabel);
    QVERIFY(c.lineStyle == LineStyle::Solid);
}

void TestRegionModel::theLabelIsShownOnlyWhenAsked()
{
    Region r = box(5, 5, 4, 4);
    r.name = u"core"_s;
    // Our own key is exact in both directions, whatever text the name writes.
    QVERIFY(!propsOf(r).value(u"show_label"_s).toBool());
    QCOMPARE(propsOf(r).value(u"text"_s).toString(), u"core"_s);
    Region back;
    QVERIFY(readRegion(toCanonical(r, 1.0), &back));
    QVERIFY(!back.showLabel);
    r.showLabel = true;
    QVERIFY(readRegion(toCanonical(r, 1.0), &back));
    QVERIFY(back.showLabel);
}

void TestRegionModel::aStyleChangeIsOneUndoStepAndKeepsTheOtherFields()
{
    RegionList list;
    Region a = circle(10, 10, 3);
    a.color = u"red"_s;
    a.lineWidth = 1.0;
    const int ida = list.add(a);
    const int idb = list.add(box(30, 30, 6, 6));

    StyleChange widen;
    widen.lineWidth = 4.0;
    widen.lineStyle = LineStyle::Dotted;
    QCOMPARE(list.setStyle({ ida, idb }, widen), 2);
    QCOMPARE(list.find(ida)->lineWidth, 4.0);
    QCOMPARE(list.find(idb)->lineWidth, 4.0);
    // The colour was not in the change: each keeps its own.
    QCOMPARE(list.find(ida)->color, u"red"_s);
    QVERIFY(list.find(idb)->color.isEmpty());
    // The same change again changes nothing and adds no undo step.
    QCOMPARE(list.setStyle({ ida, idb }, widen), 0);
    QVERIFY(list.undo());
    QCOMPARE(list.find(ida)->lineWidth, 1.0);
    QVERIFY(list.find(idb)->lineStyle == LineStyle::Solid);
    // An empty change, or ids that are not listed, is nothing.
    QCOMPARE(list.setStyle({ ida }, StyleChange()), 0);
    QCOMPARE(list.setStyle({ 999 }, widen), 0);
}

void TestRegionModel::theDefaultStyleOfNewRegionsRoundTripsAndIsClamped()
{
    RegionStyle d;
    d.color = u"#00ff00"_s;
    d.lineWidth = 2.5;
    d.lineStyle = LineStyle::Dashed;
    d.labelSize = 14;
    d.showLabel = true;
    QVERIFY(styleFromText(styleToText(d)) == d);
    // Nothing set, or text that is not a style: the built-in default.
    QVERIFY(styleFromText(QString()) == RegionStyle());
    QVERIFY(styleFromText(u"not json"_s) == RegionStyle());
    // Out-of-range numbers are brought in range rather than drawn.
    const RegionStyle wild =
            styleFromText(u"{\"width\":500,\"label_size\":-4,\"style\":\"wavy\"}"_s);
    QCOMPARE(wild.lineWidth, kMaxLineWidth);
    QCOMPARE(wild.labelSize, 0);
    QVERIFY(wild.lineStyle == LineStyle::Solid);
    // A drawn region takes it; its geometry and name are its own.
    const Region made = withStyle(box(1, 2, 3, 4), d);
    QVERIFY(styleOf(made) == d);
    QCOMPARE(made.size, (Vec2{ 3, 4 }));
}

void TestRegionModel::dashesCutAnOutlineIntoPieces()
{
    // A straight line of 100 with a dash of 10 and a gap of 5: seven dashes,
    // the last one ending on the end of the line.
    const auto dashes = dashPolyline({ { 0.0, 0.0 }, { 100.0, 0.0 } }, false, 10.0, 5.0);
    QCOMPARE(int(dashes.size()), 7);
    QCOMPARE(dashes.front().front()[0], 0.0);
    QCOMPARE(dashes.front().back()[0], 10.0);
    QCOMPARE(dashes[1].front()[0], 15.0);
    QCOMPARE(dashes.back().back()[0], 100.0);
    // A closed square of side 10 (perimeter 40): the pattern runs on over the
    // corners and through the segment back to the start, so the dash that
    // starts at 6 holds the corner at 10.
    const std::vector<Vec2> square{ { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } };
    const auto around = dashPolyline(square, true, 4.0, 2.0);
    QCOMPARE(int(around.size()), 7);
    QCOMPARE(around[1].size(), std::size_t(3));
    QCOMPARE(around[1][1], (Vec2{ 10.0, 0.0 }));
    QCOMPARE(around.back().back(), (Vec2{ 0.0, 0.0 }));
    // Every piece is an open polyline; a dash pattern far finer than the line
    // is long gives the outline whole, closed again.
    const auto whole = dashPolyline(square, true, 0.0001, 0.0001);
    QCOMPARE(int(whole.size()), 1);
    QCOMPARE(whole.front().size(), std::size_t(5));
    QCOMPARE(whole.front().back(), whole.front().front());
    // Solid has no dash; a wider line has longer dashes; dots are shorter
    // than dashes.
    QCOMPARE(dashLengths(LineStyle::Solid, 2.0), (std::array<double, 2>{ 0.0, 0.0 }));
    QVERIFY(dashLengths(LineStyle::Dashed, 4.0)[0] > dashLengths(LineStyle::Dashed, 2.0)[0]);
    QVERIFY(dashLengths(LineStyle::Dotted, 2.0)[0] < dashLengths(LineStyle::Dashed, 2.0)[0]);
}

void TestRegionModel::aLateSpectrumAnswerOfAnOlderAnalyseIsDropped()
{
    QHash<int, quint64> latest;
    // Never analysed (or the region was deleted): no answer is wanted.
    QVERIFY(!spectrumAnswerIsCurrent(latest, 1, 1));
    latest.insert(1, 1);
    QVERIFY(spectrumAnswerIsCurrent(latest, 1, 1));
    // A second Analyse of the same region: the first one's answer is stale, the second's is not.
    latest.insert(1, 2);
    QVERIFY(!spectrumAnswerIsCurrent(latest, 1, 1));
    QVERIFY(spectrumAnswerIsCurrent(latest, 1, 2));
    // Another region's generation does not count.
    latest.insert(2, 3);
    QVERIFY(!spectrumAnswerIsCurrent(latest, 2, 2));
    // Deleted region.
    latest.remove(1);
    QVERIFY(!spectrumAnswerIsCurrent(latest, 1, 2));
}

void TestRegionModel::derivedRowsGoWithTheirRegion()
{
    // Two stats rows and a path profile, on regions 1 and 2.
    const QHash<QString, int> rows{ { QStringLiteral("regionstats1"), 1 },
                                    { QStringLiteral("pathprofile2"), 2 },
                                    { QStringLiteral("regionstats3"), 2 } };
    // Region 2 deleted: its two rows go, region 1's stays.
    QCOMPARE(rowsOfRemovedRegions(rows, { 1, 2 }, { 1 }),
             (QStringList{ QStringLiteral("pathprofile2"), QStringLiteral("regionstats3") }));
    // Nothing deleted, or a region added: no row goes.
    QVERIFY(rowsOfRemovedRegions(rows, { 1, 2 }, { 1, 2 }).isEmpty());
    QVERIFY(rowsOfRemovedRegions(rows, { 1, 2 }, { 1, 2, 3 }).isEmpty());
    // Undo brings region 2 back: the rows were released when it was deleted
    // (the caller forgets them), so none is named for it now.
    QHash<QString, int> after = rows;
    after.remove(QStringLiteral("pathprofile2"));
    after.remove(QStringLiteral("regionstats3"));
    QVERIFY(rowsOfRemovedRegions(after, { 1 }, { 1, 2 }).isEmpty());
    // A row of a region the list never held (a restored session) is not touched.
    QVERIFY(rowsOfRemovedRegions(rows, {}, {}).isEmpty());
}

void TestRegionModel::anAddedVertexSitsHalfwayAlongTheEdge()
{
    using Row = std::array<QString, 2>;
    const std::vector<Row> square{ { u"0"_s, u"0"_s }, { u"10"_s, u"0"_s },
                                   { u"10"_s, u"10"_s }, { u"0"_s, u"10"_s } };
    // After row 1: between (10, 0) and (10, 10).
    Row v = insertedVertex(square, 1, /*closed=*/true, FrameChoice::Pixels);
    QCOMPARE(v[0].toDouble(), 10.0);
    QCOMPARE(v[1].toDouble(), 5.0);
    // After the last row of a polygon: the closing edge, back to the first vertex.
    v = insertedVertex(square, 3, true, FrameChoice::Pixels);
    QCOMPARE(v[0].toDouble(), 0.0);
    QCOMPARE(v[1].toDouble(), 5.0);
    // A line has no edge after its last vertex: it goes on by half the last edge.
    const std::vector<Row> line{ { u"0"_s, u"0"_s }, { u"4"_s, u"0"_s } };
    v = insertedVertex(line, 1, /*closed=*/false, FrameChoice::Pixels);
    QCOMPARE(v[0].toDouble(), 6.0);
    QCOMPARE(v[1].toDouble(), 0.0);
    // Never a copy of a vertex: no zero-length edge.
    QVERIFY(v != line.back());
    // Half-typed cells: a copy of the row to edit, not nothing.
    const std::vector<Row> typing{ { u"1"_s, u"2"_s }, { u"x"_s, u"3"_s } };
    QCOMPARE(insertedVertex(typing, 0, true, FrameChoice::Pixels), typing[0]);
    // On the sky the longitude takes the short way round 0/360.
    const std::vector<Row> sky{ { u"359"_s, u"10"_s }, { u"1"_s, u"20"_s }, { u"5"_s, u"30"_s } };
    v = insertedVertex(sky, 0, true, FrameChoice::IcrsDegrees);
    QVERIFY(std::abs(v[0].toDouble() - 0.0) < 1e-6 || std::abs(v[0].toDouble() - 360.0) < 1e-6);
    QCOMPARE(v[1].toDouble(), 15.0);
}

void TestRegionModel::aHandleIsAsFarAsTheKnobNotAtZero()
{
    // A click near a corner handle grabs the handle, but a ruler that is closer to the pointer
    // must win the pick (#1016); the handle used to count as distance 0 and always won.
    RegionList list;
    const int id = list.add(box(20, 20, 20, 20));
    list.select(id);
    Hit hit;
    const Vec2 click{ 30.3, 30.4 };   // 0.5 from the corner at (30, 30)
    QCOMPARE(list.regionAt(click, 1.0, 5.0, &hit), id);
    QCOMPARE(hit.kind, Hit::OnHandle);
    const double d = hitDistance(*list.find(id), hit, click);
    QCOMPARE(d, std::hypot(click[0] - hit.handle.pos[0], click[1] - hit.handle.pos[1]));
    QVERIFY(d > 0.0);
    namespace vp = visivo::pick;
    QVERIFY(vp::pickTarget({ { vp::Target::Measurement, 2, 0.1 }, { vp::Target::Region, id, d } }).kind
            == vp::Target::Measurement);
    // A click on the body keeps the distance to the outline.
    Hit body;
    const Vec2 inside{ 20, 20 };
    QCOMPARE(list.regionAt(inside, 1.0, 5.0, &body), id);
    QCOMPARE(body.kind, Hit::Body);
    QCOMPARE(hitDistance(*list.find(id), body, inside), distanceToOutline(*list.find(id), inside));
}
