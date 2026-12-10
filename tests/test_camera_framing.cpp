#include "TestCameraFraming.h"

#include "gui/CameraFraming.h"

#include <QtTest>

#include <cmath>

namespace fr = visivo::framing;

namespace {
constexpr double kAngle = 30.0;     // VTK's default vertical view angle
constexpr double kRadius = 500.0;   // half the diagonal of a 700 x 700 x 158 box
}

void TestCameraFraming::aWidePaneIsLimitedByTheVerticalAngle()
{
    QCOMPARE(fr::limitingViewAngleDeg(kAngle, 2.0), kAngle);
    QCOMPARE(fr::limitingViewAngleDeg(kAngle, 1.0), kAngle);
    // A wider pane changes nothing about the distance that fits.
    QCOMPARE(fr::fitDistance(kRadius, kAngle, 3.0), fr::fitDistance(kRadius, kAngle, 1.5));
}

void TestCameraFraming::aTallPaneIsLimitedByTheHorizontalAngle()
{
    QVERIFY(fr::limitingViewAngleDeg(kAngle, 0.5) < kAngle);
    QVERIFY(fr::fitDistance(kRadius, kAngle, 0.5) > fr::fitDistance(kRadius, kAngle, 1.0));
    // Half as wide: the horizontal half-angle has tan = tan(15 deg) * 0.5.
    const double half = std::atan(std::tan(15.0 * fr::kPi / 180.) * 0.5) * 180. / fr::kPi;
    QVERIFY(std::abs(fr::limitingViewAngleDeg(kAngle, 0.5) - 2. * half) < 1e-9);
}

void TestCameraFraming::wideToWideLeavesTheCameraAlone()
{
    QCOMPARE(fr::distanceFactor(kAngle, 2.0, 1.2), 1.0);
    QCOMPARE(fr::distanceFactor(kAngle, 1.0, 4.0), 1.0);
    QCOMPARE(fr::parallelScaleFactor(2.0, 1.2), 1.0);
}

void TestCameraFraming::aFittedBoxStaysInViewWhenThePaneTurnsTall()
{
    // Stacked panes (wide) to side by side (tall): the same camera cuts the box...
    const double wide = 2.4;
    const double tall = 0.6;
    const double distance = fr::fitDistance(kRadius, kAngle, wide);
    QVERIFY(fr::sphereInView(kRadius, distance, kAngle, wide));
    QVERIFY(!fr::sphereInView(kRadius, distance, kAngle, tall));
    // ...and the moved one holds it, in both orientations.
    const double moved = distance * fr::distanceFactor(kAngle, wide, tall);
    QVERIFY(fr::sphereInView(kRadius, moved, kAngle, tall));
    QVERIFY(std::abs(moved - fr::fitDistance(kRadius, kAngle, tall)) < 1e-9 * moved);
    const double back = moved * fr::distanceFactor(kAngle, tall, wide);
    QVERIFY(fr::sphereInView(kRadius, back, kAngle, wide));
}

void TestCameraFraming::flippingTwiceReturnsToTheSameView()
{
    const double distance = 1234.5;
    const double there = distance * fr::distanceFactor(kAngle, 2.4, 0.6);
    const double again = there * fr::distanceFactor(kAngle, 0.6, 2.4);
    QVERIFY(std::abs(again - distance) < 1e-9 * distance);
    // A chain through other shapes still closes.
    double d = distance;
    const double shapes[] = { 2.4, 0.6, 0.9, 1.7, 0.3, 2.4 };
    for (int i = 0; i + 1 < 6; ++i)
        d *= fr::distanceFactor(kAngle, shapes[i], shapes[i + 1]);
    QVERIFY(std::abs(d - distance) < 1e-9 * distance);
}

void TestCameraFraming::aZoomedCameraKeepsItsRelativeZoom()
{
    // The user dollied in to 40 % of the fitted distance: still 40 % after the flip.
    const double wide = 2.4;
    const double tall = 0.6;
    const double zoomed = 0.4 * fr::fitDistance(kRadius, kAngle, wide);
    const double moved = zoomed * fr::distanceFactor(kAngle, wide, tall);
    QVERIFY(std::abs(moved / fr::fitDistance(kRadius, kAngle, tall) - 0.4) < 1e-9);
}

void TestCameraFraming::parallelScaleFollowsTheSameRule()
{
    // A tall pane of aspect 0.5 needs twice the vertical extent to show the same width.
    QVERIFY(std::abs(fr::parallelScaleFactor(2.0, 0.5) - 2.0) < 1e-12);
    QVERIFY(std::abs(fr::parallelScaleFactor(0.5, 2.0) - 0.5) < 1e-12);
    QVERIFY(std::abs(fr::parallelScaleFactor(0.5, 0.25) - 2.0) < 1e-12);
}

void TestCameraFraming::aSliverPaneDoesNotSendTheCameraToInfinity()
{
    const double factor = fr::distanceFactor(kAngle, 2.0, 1e-6);
    QVERIFY(std::isfinite(factor));
    QVERIFY(factor < 100.0);
}
