// test_measurement_list.cpp
// See TestMeasurementList.h.

#include "TestMeasurementList.h"

#include "MeasurementList.h"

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
