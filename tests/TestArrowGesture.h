#pragma once
// TestArrowGesture.h
// QTest class for ArrowGesture.h: press-drag-release and click-click both place an
// arrow (#891). Core-only; no widget.

#include <QObject>

class TestArrowGesture : public QObject
{
    Q_OBJECT

private slots:
    void aReleaseAwayFromThePressEndsADrag();
    void aReleaseOnThePressIsAClickAndTheLabelWaits();
    void aTwoPixelWobbleOfAClickIsStillAClick();
    void theTipPressIsSpentByItsFirstRelease();
    void aReleaseWithoutATipPressPlacesNothing();
    void resetForgetsThePress();
    void aDragOfAFewPixelsIsAClick();
};
