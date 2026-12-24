// test_lut_log_floor.cpp
// See TestLutLogFloor.h.

#include "TestLutLogFloor.h"

#include "LutLogFloor.h"

#include <QTest>

using visivo::LutLogFloor;

namespace {
constexpr double kFloor = 4.09e-05;   // the data's smallest positive value, as the field shows it
}

void TestLutLogFloor::aFlooredMinComesBackWhenTheScaleLeavesLog()
{
    // Mask off: Min was the data's minimum, below zero; mask on: the mask's low end.
    for (const double typed : { -0.0153, 0.0 }) {
        LutLogFloor f;
        f.applied(typed, kFloor);
        const auto back = f.restore(kFloor);
        QVERIFY(back.has_value());
        QCOMPARE(*back, typed);
    }
}

void TestLutLogFloor::aMinTheUserTypedAfterTheFloorStays()
{
    LutLogFloor f;
    f.applied(-0.0153, kFloor);
    QVERIFY(!f.restore(0.002).has_value());     // typed over the floor: theirs
    QVERIFY(!f.restore(kFloor).has_value());    // and the memory is gone
}

void TestLutLogFloor::aLogApplyWithoutFloorRemembersNothing()
{
    LutLogFloor f;
    f.applied(0.3, 0.3);    // the floor did not replace it
    QVERIFY(!f.restore(0.3).has_value());
}

void TestLutLogFloor::theFloorSurvivesRepeatedLogApplies()
{
    // A live editor applies at every change (a gamma, the colour map): the field
    // now shows the floor, so the next apply "types" it.
    LutLogFloor f;
    f.applied(-0.0153, kFloor);
    f.applied(kFloor, kFloor);
    f.applied(kFloor, kFloor);
    const auto back = f.restore(kFloor);
    QVERIFY(back.has_value());
    QCOMPARE(*back, -0.0153);
}

void TestLutLogFloor::aMinTheUserTypedOnLogReplacesTheMemory()
{
    LutLogFloor f;
    f.applied(-0.0153, kFloor);
    f.applied(0.5, 0.5);        // a Min above the floor, typed on the Log scale
    QVERIFY(!f.restore(0.5).has_value());
    QVERIFY(!f.restore(kFloor).has_value());
}

void TestLutLogFloor::aSecondTripBackRestoresNothingNew()
{
    LutLogFloor f;
    f.applied(0.0, kFloor);
    QVERIFY(f.restore(kFloor).has_value());
    QVERIFY(!f.restore(0.0).has_value());       // linear Min is 0 now, nothing to give
    // Linear again, then Log again: remembered afresh from the restored Min.
    f.applied(0.0, kFloor);
    QCOMPARE(*f.restore(kFloor), 0.0);
}

void TestLutLogFloor::zeroOrNegativeIsRaisedToThePositiveFloor()
{
    // The editor's Apply and a typed Clip field (#1050) follow the same rule.
    QCOMPARE(visivo::raisedToLogFloor(0.0, 3.1e-8), 3.1e-8);
    QCOMPARE(visivo::raisedToLogFloor(-4.0, 3.1e-8), 3.1e-8);
    QCOMPARE(visivo::raisedToLogFloor(2.0e-3, 3.1e-8), 2.0e-3);
    // No positive sample to ask: left as typed, for LutScale to floor.
    QCOMPARE(visivo::raisedToLogFloor(0.0, 0.0), 0.0);
}
