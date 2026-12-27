// test_arrow_gesture.cpp
// See TestArrowGesture.h.

#include "TestArrowGesture.h"

#include "ArrowGesture.h"

#include <QTest>

using visivo::annot::ArrowGesture;
using visivo::annot::kDragPixels;

void TestArrowGesture::aReleaseAwayFromThePressEndsADrag()
{
    ArrowGesture g;
    g.tipPressed(100, 100);
    QVERIFY(g.buttonHeld());
    QVERIFY(g.releaseEndsDrag(100 + 80, 100 - 30));   // press at the tip, release at the label
    QVERIFY(!g.buttonHeld());
}

void TestArrowGesture::aReleaseOnThePressIsAClickAndTheLabelWaits()
{
    ArrowGesture g;
    g.tipPressed(100, 100);
    QVERIFY(!g.releaseEndsDrag(100, 100));
    QVERIFY(!g.buttonHeld());
}

void TestArrowGesture::aTwoPixelWobbleOfAClickIsStillAClick()
{
    ArrowGesture g;
    g.tipPressed(100, 100);
    QVERIFY(!g.releaseEndsDrag(102, 99));
    g.tipPressed(100, 100);
    QVERIFY(!g.releaseEndsDrag(100 + kDragPixels - 1, 100));
    g.tipPressed(100, 100);
    QVERIFY(g.releaseEndsDrag(100, 100 + kDragPixels));   // the threshold itself is a drag
}

void TestArrowGesture::theTipPressIsSpentByItsFirstRelease()
{
    ArrowGesture g;
    g.tipPressed(10, 10);
    QVERIFY(!g.releaseEndsDrag(10, 10));
    // The second click of a click-click: its release must not place anything by itself.
    QVERIFY(!g.releaseEndsDrag(300, 300));
}

void TestArrowGesture::aReleaseWithoutATipPressPlacesNothing()
{
    ArrowGesture g;
    QVERIFY(!g.buttonHeld());
    QVERIFY(!g.releaseEndsDrag(500, 500));
}

void TestArrowGesture::resetForgetsThePress()
{
    ArrowGesture g;
    g.tipPressed(10, 10);
    g.reset();
    QVERIFY(!g.buttonHeld());
    QVERIFY(!g.releaseEndsDrag(300, 300));
}

// The smallest region a drag draws (#1108), in either direction of the drag.
void TestArrowGesture::aDragOfAFewPixelsIsAClick()
{
    using visivo::annot::isDrag;
    QVERIFY(!isDrag(100, 100, 100, 100));
    QVERIFY(!isDrag(100, 100, 100 + kDragPixels - 1, 100 - kDragPixels + 1));
    QVERIFY(isDrag(100, 100, 100 - kDragPixels, 100));
    QVERIFY(isDrag(100, 100, 100, 100 + kDragPixels));
}
