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

void TestWindowGeometry::swapFrame_zoomedOrFullScreenWindowTakesTheNormalFrame()
{
    const QRect zoomed(0, 33, 1512, 949), normal(116, 76, 1280, 872);
    // Zoomed or full screen: the frame to leave it for is the old window's normal one.
    QCOMPARE(visivo::windowgeom::frameBeforeShowing(zoomed, normal, true, false), normal);
    QCOMPARE(visivo::windowgeom::frameBeforeShowing(zoomed, normal, false, true), normal);
    // A plain window is where it is.
    QCOMPARE(visivo::windowgeom::frameBeforeShowing(normal, normal, false, false), normal);
    // No normal frame known: the frame as it is.
    QCOMPARE(visivo::windowgeom::frameBeforeShowing(zoomed, QRect(), true, false), zoomed);
}

void TestWindowGeometry::swapKeyboard_followsTheOldWindowAndTheApplication()
{
    using visivo::windowgeom::takesKeyboard;
    QVERIFY(takesKeyboard(true, false, true));
    // The system gave the key to another window of the application meanwhile.
    QVERIFY(takesKeyboard(false, true, true));
    // The user went to another application: it is not taken from them.
    QVERIFY(!takesKeyboard(false, true, false));
    // The user was not in the window to begin with.
    QVERIFY(!takesKeyboard(false, false, true));
}

