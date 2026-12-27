#pragma once
// TestWcsAxisTicks.h
// QTest class for where a 2-D view's WCS axis ticks are read (WcsAxisTicks.h):
// each axis along its own edge, not on the image diagonal.

#include <QObject>

class TestWcsAxisTicks : public QObject
{
    Q_OBJECT

private slots:
    void theXAxisIsReadAlongTheBottomEdge();
    void theYAxisIsReadAlongTheLeftEdge();
    void aRotatedFrameLabelsTheLeftEdgeNotTheDiagonal();
    void aSmallFieldKeepsEveryTickLabelDistinct();
    void aSpanAcrossZeroIsTheShortWayRound();
    void theYTitleClearsLongLabels();
    void theGutterGrowsToTheLabelsAndTheTitle();
    void theGutterFollowsTheViewport();
    void theRightMarginHoldsHalfTheLastXLabel();
    void oneMeasuringPassSettlesBothGutters();
    void aLinearAxisPrintsZeroNotRoundingNoise();
    void aLinearWcsIsNotNamedAfterASkyFrame();
    void aLinearAxisReadsAsTheImagesOwnXOrY();
    void anAxisFollowsTheImageOnScreenAndReadsItsEnds();
    void aDecimatedImageLabelsItsAxisInFullResolutionPixels();
    void tickLabelsAreThinnedToTheRoomTheyHave();
    void theFrameComesFromTheCtypeAndTheSystemCards();
    void aWindowOpensInTheFilesOwnFrame();
    void theFrameRowNamesTheFrameTheAxesAreDrawnIn();
    void aLatitudeFirstCubeIsNotCalledNonCelestial();
    void theAxesRunPastTheImageWithTheWorldUnderThem();
    void outlinesAreClippedToTheFrameOfTheAxes();
    void yLabelsThinOutInAShortView();
    void sexagesimalDecimalsGrowWithTheZoom();
    void aLinearAxisZoomedFarFromTheOriginKeepsLabelsDistinct();
    void onlyALongitudeSpanWraps();
    void theEndsOfAShortXAxisDoNotBothFit();
    void theLastXLabelStopsShortOfTheColourBar();
};
