#pragma once
// TestExternalMap.h
// QTest class for a 2-D map added to a cube's Session Data (issue #584): the
// placement of a map on the cube's sky grid, where its contours sit on each
// pane, the record a Session Data row carries and reads back, and how the
// file is resampled (ExternalMap.h). Header-only logic; no window.

#include <QObject>

class TestExternalMap : public QObject
{
    Q_OBJECT

private slots:
    void aMapOfTheCubesSizeIsOnItsGrid();
    void aMapOfAnotherSizeHasNoPlacement();
    void aRegionPixelLandsOnTheSamePixelOfTheMap();
    void contoursOnTheSliceAreTheIdentity();
    void contoursOnAMapPaneFollowItsOriginAndSpacing();
    void contoursOnAStridedSliceStillSitOnCubePixels();
    void theRecordRoundTripsThroughTheRowsParameters();
    void theRecordSurvivesTheProductRegistry();
    void otherParametersAreNotAMap();
    void theKeyIsStableAndPerFile();
    void aFinerImageIsAveraged();
    void coverageIsWordedAndAMapOfOtherSkyIsRefused();
    void aCubeIsNotAMapAndIsRefusedWithThatSaid();
    void blankPixelsAreWordedOnlyWhenThereAreSome();
};
