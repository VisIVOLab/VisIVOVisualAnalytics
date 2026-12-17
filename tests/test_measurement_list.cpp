// test_measurement_list.cpp
// See TestMeasurementList.h.

#include "TestMeasurementList.h"

#include "MeasurementList.h"
#include "PickTarget.h"

#include <limits>

#include <QJsonObject>
#include <QTest>

using namespace Qt::StringLiterals;
namespace vm = visivo::meas;

namespace {
std::vector<vm::Point> twoPoints() { return { { 0., 0. }, { 3., 4. } }; }
std::vector<vm::Point> threePoints() { return { { 1., 0. }, { 0., 0. }, { 0., 1. } }; }
}   // namespace

void TestMeasurementList::severalMeasurementsExistAtOnceAndAreNumberedPerKind()
{
    vm::MeasurementList list;
    const int r1 = list.add(vm::Kind::Ruler, twoPoints(), u"20.5\u2032"_s).id;
    const int a1 = list.add(vm::Kind::Angle, threePoints(), u"90.0\u00b0"_s).id;
    const int r2 = list.add(vm::Kind::Ruler, twoPoints(), u"1.0\u2033"_s).id;
    QCOMPARE(list.size(), 3);
    QVERIFY(r1 != a1 && a1 != r2 && r1 != r2);
    QCOMPARE(list.find(r1)->number, 1);
    QCOMPARE(list.find(a1)->number, 1);   // angles are counted apart from rulers
    QCOMPARE(list.find(r2)->number, 2);
}

void TestMeasurementList::aRemovedNumberIsNotGivenToAnotherMeasurement()
{
    vm::MeasurementList list;
    list.add(vm::Kind::Ruler, twoPoints(), QString());
    const int second = list.add(vm::Kind::Ruler, twoPoints(), QString()).id;
    const int third = list.add(vm::Kind::Ruler, twoPoints(), QString()).id;
    QCOMPARE(list.find(third)->number, 3);
    QVERIFY(list.remove(second));
    // "Ruler 3" is still there: the next one is Ruler 4, never a second "Ruler 3".
    const auto &next = list.add(vm::Kind::Ruler, twoPoints(), QString());
    QCOMPARE(next.number, 4);
    QVERIFY(next.id != second);   // an id is not reused either
}

void TestMeasurementList::removingOneLeavesTheOthers()
{
    vm::MeasurementList list;
    const int a = list.add(vm::Kind::Ruler, twoPoints(), QString()).id;
    const int b = list.add(vm::Kind::Angle, threePoints(), QString()).id;
    QVERIFY(list.remove(a));
    QVERIFY(!list.remove(a));   // already gone
    QVERIFY(list.find(a) == nullptr);
    QVERIFY(list.find(b) != nullptr);
    QCOMPARE(list.size(), 1);
    list.clear();
    QVERIFY(list.empty());
}

void TestMeasurementList::aRowReadsNameAndValue()
{
    vm::MeasurementList list;
    const auto &r = list.add(vm::Kind::Ruler, twoPoints(), u"20.5\u2032"_s);
    QCOMPARE(vm::rowText(r), u"Ruler 1 \u00b7 20.5\u2032"_s);
    const auto &a = list.add(vm::Kind::Angle, threePoints(), vm::angleSummary(91.234));
    QCOMPARE(vm::rowText(a), u"Angle 1 \u00b7 91.2\u00b0"_s);
    // No value yet: the name alone.
    vm::Measurement bare;
    bare.number = 3;
    QCOMPARE(vm::rowText(bare), u"Ruler 3"_s);
}

void TestMeasurementList::anAngleIsTheOneAtTheVertex()
{
    // Arms along +x and +y from the vertex: a right angle, whichever arm comes first.
    QVERIFY(qAbs(vm::angleDegrees({ 1., 0. }, { 0., 0. }, { 0., 1. }) - 90.0) < 1e-9);
    QVERIFY(qAbs(vm::angleDegrees({ 0., 1. }, { 0., 0. }, { 1., 0. }) - 90.0) < 1e-9);
    QVERIFY(qAbs(vm::angleDegrees({ 1., 0. }, { 0., 0. }, { -1., 0. }) - 180.0) < 1e-9);
    QVERIFY(qAbs(vm::angleDegrees({ 1., 0. }, { 0., 0. }, { 1., 1. }) - 45.0) < 1e-9);
    // An arm without length has no direction.
    QCOMPARE(vm::angleDegrees({ 0., 0. }, { 0., 0. }, { 1., 0. }), 0.0);
}

void TestMeasurementList::aRulerReadsInPixelsWhenThereIsNoSkyScale()
{
    QCOMPARE(vm::rulerSummary(130.04, QString()), u"130.0 px"_s);
    QCOMPARE(vm::rulerSummary(130.04, u"15.6\u2032"_s), u"15.6\u2032"_s);
}

void TestMeasurementList::aRowIsKnownByItsKey()
{
    QCOMPARE(vm::keyOf(7), u"meas:7"_s);
    QVERIFY(vm::isKey(vm::keyOf(7)));
    QCOMPARE(vm::idOfKey(vm::keyOf(7)), 7);
    QCOMPARE(vm::idOfKey(u"catalogue"_s), 0);
    QCOMPARE(vm::idOfKey(u"meas:x"_s), 0);
    QCOMPARE(vm::idOfKey(u"meas:0"_s), 0);
}

void TestMeasurementList::hidingKeepsTheMeasurementInTheList()
{
    vm::MeasurementList list;
    const int id = list.add(vm::Kind::Ruler, twoPoints(), QString()).id;
    QVERIFY(list.find(id)->visible);
    QVERIFY(list.setVisible(id, false));
    QVERIFY(!list.find(id)->visible);
    QCOMPARE(list.size(), 1);
    QVERIFY(!list.setVisible(id + 1, false));
}

void TestMeasurementList::aClickOnALinePicksThatMeasurement()
{
    // Right-click ▸ Remove on the image (#947) finds the ruler or angle under the pointer.
    vm::MeasurementList list;
    const int ruler = list.add(vm::Kind::Ruler, { { 0, 0 }, { 100, 0 } }, QString()).id;
    const int angle = list.add(vm::Kind::Angle, { { 0, 50 }, { 50, 50 }, { 50, 100 } }, QString()).id;
    QCOMPARE(list.idNear({ 40, 2 }, 3.0), ruler);          // beside the ruler
    QCOMPARE(list.idNear({ 40, 8 }, 3.0), 0);              // too far from every line
    QCOMPARE(list.idNear({ 20, 49 }, 3.0), angle);         // on the first arm
    QCOMPARE(list.idNear({ 51, 80 }, 3.0), angle);         // on the second arm
    QCOMPARE(list.idNear({ 120, 0 }, 3.0), 0);             // past the end of the segment
    QVERIFY(qFuzzyCompare(vm::distanceToSegment({ 5, 4 }, { 0, 0 }, { 10, 0 }) + 1.0, 5.0));
    // Where two lines meet the nearer one wins.
    QCOMPARE(list.idNear({ 50, 52 }, 10.0), angle);
    // A hidden measurement is not there to be picked.
    list.setVisible(ruler, false);
    QCOMPARE(list.idNear({ 40, 2 }, 3.0), 0);
}


// -- The look of a ruler or an angle (#964) -------------------------------------

namespace {
vm::MeasurementStyle styled()
{
    vm::MeasurementStyle s;
    s.look.color = u"red"_s;
    s.look.lineWidth = 3.5;
    s.look.lineStyle = visivo::regions::LineStyle::Dashed;
    s.look.labelSize = 20;
    s.bold = false;
    s.halo = false;
    return s;
}
}   // namespace

void TestMeasurementList::aMeasurementWithNoStyleHasTodaysLook()
{
    vm::MeasurementList list;
    const auto &m = list.add(vm::Kind::Ruler, { { 0, 0 }, { 10, 0 } }, QString());
    QCOMPARE(vm::lineColour(m.style), u"#ffa600"_s);     // the orange line
    QCOMPARE(vm::labelColour(m.style), u"#ffd91a"_s);    // the yellow reading
    QCOMPARE(vm::lineWidth(m.style), 2.0);
    QCOMPARE(vm::fontSize(m.style), 14);
    QVERIFY(m.style.bold && m.style.halo);
    QCOMPARE(vm::dashesInImagePixels(m.style, 3.0)[0], 0.0);   // solid
}

void TestMeasurementList::aStyleSurvivesItsJson()
{
    QVERIFY(vm::fromJson(vm::toJson(styled())) == styled());
    QVERIFY(vm::fromJson(vm::toJson(vm::MeasurementStyle())) == vm::MeasurementStyle());
    // No region-only field leaks into the file.
    QVERIFY(!vm::toJson(styled()).contains(u"show_label"_s));
}

void TestMeasurementList::aMalformedOrOldStyleKeepsTheDefaults()
{
    // Data from before the style existed: an empty object is today's look.
    QVERIFY(vm::fromJson(QJsonObject()) == vm::MeasurementStyle());
    const vm::MeasurementStyle bad = vm::fromJson(
            QJsonObject{ { u"width"_s, u"wide"_s }, { u"label_size"_s, 99999 },
                         { u"bold"_s, u"yes"_s }, { u"style"_s, u"zigzag"_s } });
    QCOMPARE(bad.look.lineWidth, 0.0);
    QCOMPARE(bad.look.labelSize, visivo::regions::kMaxLabelSize);   // clamped, not kept
    QVERIFY(bad.bold);
    QVERIFY(bad.look.lineStyle == visivo::regions::LineStyle::Solid);
}

void TestMeasurementList::aNewMeasurementStartsWithTheStyleGivenAndEditingOneLeavesTheOthers()
{
    vm::MeasurementList list;
    // The window gives a new one the last style used.
    const int a = list.add(vm::Kind::Ruler, { { 0, 0 }, { 10, 0 } }, QString(), styled()).id;
    const int b = list.add(vm::Kind::Angle, { { 0, 0 }, { 1, 1 }, { 2, 0 } }, QString()).id;
    QVERIFY(list.find(a)->style == styled());
    QVERIFY(list.find(b)->style == vm::MeasurementStyle());
    vm::MeasurementStyle other;
    other.look.color = u"#00ff00"_s;
    QVERIFY(list.setStyle(b, other));
    QVERIFY(list.find(b)->style == other);
    QVERIFY(list.find(a)->style == styled());   // the other one is as it was
    QVERIFY(!list.setStyle(999, other));
}

void TestMeasurementList::aCustomColourIsUsedForTheLineAndTheReading()
{
    vm::MeasurementStyle s;
    s.look.color = u"cyan"_s;
    QCOMPARE(vm::lineColour(s), u"cyan"_s);
    QCOMPARE(vm::labelColour(s), u"cyan"_s);
    QCOMPARE(vm::fontSize(styled()), 20);
    QCOMPARE(vm::lineWidth(styled()), 3.5);
}

void TestMeasurementList::aLineStyleHasItsDashes()
{
    using visivo::regions::LineStyle;
    vm::MeasurementStyle s;
    // Solid: no dashes, however the window is zoomed.
    QCOMPARE(vm::dashesInImagePixels(s, 5.0)[0], 0.0);
    // Dashed and dotted: lengths that are the screen's, so they grow with the image pixels a
    // screen pixel covers; dotted is shorter than dashed.
    s.look.lineStyle = LineStyle::Dashed;
    const auto dashed1 = vm::dashesInImagePixels(s, 1.0);
    const auto dashed4 = vm::dashesInImagePixels(s, 4.0);
    QVERIFY(dashed1[0] > 0.0 && dashed1[1] > 0.0);
    QCOMPARE(dashed4[0], 4.0 * dashed1[0]);
    s.look.lineStyle = LineStyle::Dotted;
    QVERIFY(vm::dashesInImagePixels(s, 1.0)[0] < dashed1[0]);
    // A wider line has longer dashes.
    vm::MeasurementStyle wide = s;
    wide.look.lineWidth = 6.0;
    QVERIFY(vm::dashesInImagePixels(wide, 1.0)[0] > vm::dashesInImagePixels(s, 1.0)[0]);
}

namespace vp = visivo::pick;

void TestMeasurementList::theNearestTargetWins()
{
    const auto won = vp::pickTarget({ { vp::Target::Annotation, 1, 3.0 },
                                      { vp::Target::Measurement, 2, 1.0 },
                                      { vp::Target::Region, 3, 2.0 } });
    QVERIFY(won.kind == vp::Target::Measurement);
    QCOMPARE(won.id, 2);
}

void TestMeasurementList::aTieGoesToTheSmallerTarget()
{
    // Within the tie distance the kinds are ordered: a note, then a measurement, then a region.
    auto won = vp::pickTarget({ { vp::Target::Region, 3, 2.0 }, { vp::Target::Measurement, 2, 2.4 },
                                { vp::Target::Annotation, 1, 2.6 } });
    QVERIFY(won.kind == vp::Target::Annotation);
    won = vp::pickTarget({ { vp::Target::Region, 3, 2.0 }, { vp::Target::Measurement, 2, 2.4 } });
    QVERIFY(won.kind == vp::Target::Measurement);
    // Beyond the tie a farther smaller target does not win.
    won = vp::pickTarget({ { vp::Target::Region, 3, 0.0 }, { vp::Target::Annotation, 1, 3.0 } });
    QVERIFY(won.kind == vp::Target::Region);
}

void TestMeasurementList::nothingNearPicksNothing()
{
    QVERIFY(vp::pickTarget({}).kind == vp::Target::None);
    QVERIFY(vp::pickTarget({ vp::Candidate{} }).kind == vp::Target::None);   // no kind, no distance
    QVERIFY(vp::pickTarget({ { vp::Target::Region, 3, std::numeric_limits<double>::infinity() } }).kind == vp::Target::None);
}

void TestMeasurementList::theNearestMeasurementReportsItsDistance()
{
    vm::MeasurementList list;
    const int ruler = list.add(vm::Kind::Ruler, { { 0, 0 }, { 100, 0 } }, QString()).id;
    list.add(vm::Kind::Ruler, { { 0, 10 }, { 100, 10 } }, QString());
    const auto near = list.nearest({ 40, 2 }, 5.0);
    QCOMPARE(near.id, ruler);
    QCOMPARE(near.distance, 2.0);
    QCOMPARE(list.nearest({ 40, 50 }, 5.0).id, 0);
}
