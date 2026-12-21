#pragma once
// TestWindowGeometry.h
// QTest class for where a new window may sit on a screen (app/WindowGeometry.h,
// issue #637). QRect only: no window.

#include <QObject>

class TestWindowGeometry : public QObject
{
    Q_OBJECT

private slots:
    void aWindowThatFitsStaysWhereItIs();
    void aHugeWindowIsCutToTheScreen();
    void theWindowOfTheReportFitsTheScreenItOpenedOn();
    void aWindowOutsideTheScreenIsMovedIn();
    void noScreenLeavesTheWindowAlone();
    void aMinimumLargerThanTheScreenIsLoweredToIt();
    void viewerOpening_ultrawideIsNotFilled();
    void viewerOpening_savedFrameThatFitsComesBack();
    void viewerOpening_savedFrameOffTheScreenIsDropped();
    void viewerOpening_smallScreenTakesEightyPercentAndMinimumWins();
    void swapFrame_zoomedOrFullScreenWindowTakesTheNormalFrame();
    void swapKeyboard_followsTheOldWindowAndTheApplication();
};
