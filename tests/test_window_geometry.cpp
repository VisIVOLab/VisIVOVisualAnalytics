// test_window_geometry.cpp
// See TestWindowGeometry.h.

#include "TestWindowGeometry.h"

#include "app/WindowGeometry.h"

#include <QtTest>

using namespace visivo::windowgeom;

namespace {
// A laptop screen's available area, menu bar and dock taken off.
const QRect kScreen(0, 25, 1728, 1050);
}   // namespace

void TestWindowGeometry::aWindowThatFitsStaysWhereItIs()
{
    const QRect w(100, 100, 1280, 800);
    QCOMPARE(fitInside(w, kScreen), w);
}

void TestWindowGeometry::aHugeWindowIsCutToTheScreen()
{
    QCOMPARE(fitInside(QRect(0, 25, 9000, 7000), kScreen), kScreen);
}

void TestWindowGeometry::theWindowOfTheReportFitsTheScreenItOpenedOn()
{
    // 3440 pt wide at x = -838, y = -1410: on the screen it opens on it is that
    // screen's size and inside it, whatever the image.
    const QRect fitted = fitInside(QRect(-838, -1410, 3440, 2800), kScreen);
    QVERIFY(kScreen.contains(fitted));
    QCOMPARE(fitted.size(), kScreen.size());
}

void TestWindowGeometry::aWindowOutsideTheScreenIsMovedIn()
{
    QCOMPARE(fitInside(QRect(-500, -300, 800, 600), kScreen), QRect(0, 25, 800, 600));
    QCOMPARE(fitInside(QRect(1500, 900, 800, 600), kScreen),
             QRect(1728 - 800, 25 + 1050 - 600, 800, 600));
}

void TestWindowGeometry::noScreenLeavesTheWindowAlone()
{
    const QRect w(-838, -1410, 3440, 1440);
    QCOMPARE(fitInside(w, QRect()), w);
    QCOMPARE(minimumOn(QSize(1280, 720), QRect()), QSize(1280, 720));
}

void TestWindowGeometry::aMinimumLargerThanTheScreenIsLoweredToIt()
{
    QCOMPARE(minimumOn(QSize(1280, 720), kScreen), QSize(1280, 720));
    QCOMPARE(minimumOn(QSize(3440, 1440), kScreen), QSize(1728, 1050));
}
