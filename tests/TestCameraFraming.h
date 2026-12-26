#pragma once
// TestCameraFraming.h
// QTest class for the camera maths behind a pane that changes shape (CameraFraming.h):
// the box stays in view in both orientations and flipping twice returns to the same view.

#include <QObject>

class TestCameraFraming : public QObject
{
    Q_OBJECT

private slots:
    void aWidePaneIsLimitedByTheVerticalAngle();
    void aTallPaneIsLimitedByTheHorizontalAngle();
    void wideToWideLeavesTheCameraAlone();
    void aFittedBoxStaysInViewWhenThePaneTurnsTall();
    void flippingTwiceReturnsToTheSameView();
    void aZoomedCameraKeepsItsRelativeZoom();
    void parallelScaleFollowsTheSameRule();
    void aSliverPaneDoesNotSendTheCameraToInfinity();
    void aCoveredStripShrinksTheVisibleFit();
    void theBoxKeepsClearOfTheStripInAShortPane();
    void theStripRoundTripsAndKeepsRelativeZoom();
    void theStripMovesThePictureUp();
    void aViewThatCastsItsOwnRaysFramesAsTheWindowCentreDoes();
    void theBackendTwinGivesTheSameNumbers();
    void theResetKeyIsRWithoutModifiers();
    void aWheelNotchZoomsAsVtkDollies();
    void theOrientationMarkerProjectsAsVtks();
    void everyPresetHasAViewUpAcrossItsLineOfSight();
};
