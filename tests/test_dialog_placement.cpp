// test_dialog_placement.cpp
// See TestDialogPlacement.h.

#include "TestDialogPlacement.h"

#include "DialogPlacement.h"

#include <QtTest/QtTest>

using visivo::dialogs::centredOn;

void TestDialogPlacement::aDialogIsCentredOnTheWindowTheUserIsIn()
{
    const QRect screen(0, 25, 1512, 920);
    const QRect viewer(200, 100, 1000, 700);   // centre (699.5, 449.5)
    const QPoint p = centredOn(viewer, screen, QSize(300, 120));
    QCOMPARE(p, QPoint(699 - 150, 449 - 60));
}

void TestDialogPlacement::aWindowOnAScreenThatIsGoneCentresOnTheScreen()
{
    // The main window kept a position on a display that is no longer attached.
    const QRect screen(0, 25, 1512, 920);
    const QRect lost(100, -1800, 1200, 800);
    const QPoint p = centredOn(lost, screen, QSize(300, 120));
    QVERIFY(screen.contains(QRect(p, QSize(300, 120))));
    QCOMPARE(p, QPoint(screen.center().x() - 150, screen.center().y() - 60));
}

void TestDialogPlacement::aDialogNearTheEdgeStaysInsideTheScreen()
{
    const QRect screen(0, 25, 1512, 920);
    const QRect corner(1400, 850, 300, 300);   // hangs off the bottom-right
    const QSize dialog(300, 120);
    const QPoint p = centredOn(corner, screen, dialog);
    QVERIFY(screen.contains(QRect(p, dialog)));
}

void TestDialogPlacement::aDialogLargerThanTheScreenStartsAtItsCorner()
{
    const QRect screen(0, 25, 800, 600);
    const QPoint p = centredOn(QRect(100, 100, 400, 300), screen, QSize(1000, 900));
    QCOMPARE(p, screen.topLeft());
}
