#pragma once
// TestColourBarLayout.h
// QTest class for the numbers behind the one colour bar (ColourBarLayout.h):
// a bar's width, the column that holds several, the labelled ticks and the
// threshold caption. Header-only logic; no window.

#include <QObject>

class TestColourBarLayout : public QObject
{
    Q_OBJECT

private slots:
    void barIsAsWideAsItsWidestText();
    void barKeepsRoomForTheLongestCaption();
    void captionWithoutBarIsOneRowPerSentence();
    void slimCaptionWrapsAtSpaces();
    void captionGivesWayInANarrowView();
    void barWithACaptionGivesWayInANarrowView();
    void columnIsEmptyWithoutBars();
    void columnHoldsBarsSideBySide();
    void aSteadyColumnNeverShrinksWhileABarShows();
    void offsetsStartAtTheEdge();
    void ticksAreFiveLabelledQuarters();
    void ticksFollowTheScale();
    void bunchedTicksOfAStretchAreDroppedNotRewritten();
    void aBarOverNoRangeKeepsOneLabelInTheMiddle();
    void theTopOfABunchedBarKeepsItsLabel();
    void theReservedWidthCoversAStretchedBar();
    void thresholdCaptionSaysWhenOutsideTheRange();
    void aThresholdTakenFromMinIsNotBelowIt();
    void slimBarKeepsTheStripAndThreeTicks();
    void slimNamesDropThePrefixTheBarsShare();
    void ticksThinOutOnAShortBar();
    void aShortBarShedsRowsBeforeItsStrip();
    void everyBarOfAGutterSpansTheImage();
    void wideEnoughPaneKeepsTheFullBar();
    void narrowPaneKeepsAxisLabelsAndSlimsTheBar();
    void tooNarrowPaneHidesTheBar();
    void aBottomReserveKeepsTheBarClearOfTheSlider();
    void theIsoLegendKeepsTheRowsThatFit();
    void theIsoLegendNeverOverlapsTheBars();
    void theMasterBarStandsOnlyWhereNothingElseHasBars();
    void the3dBarFollowsWhatIsColoured();
    void the3dBarIsDecidedOncePerState();
    void labelReserveDoesNotFollowTheChannel();
    void labelReserveCoversTheExponentForm();
    void labelReserveOverLayersIsTheWidestOfThem();
    void widerLabelOnlyGrows();
    void longTextWrapsToTheBarsOwnWidth();
    void aWordWiderThanTheLimitStaysWhole();
    void plotBlockIsCentredWithEqualMargins();
    void plotBlockKeepsEqualMarginsWithABottomReserve();
    void plotBlockKeepsTheZoomBoxItsSize();
    void barsStandAFixedGapFromThePicture();
    void aPaneTooNarrowForItsBarsIsNotShifted();
    void theBlockIsCentredOnWhatTheOverlayDraws();
    void theAxisReachFollowsTheLabelsAsDrawn();
    void the3dBarsStandBesideTheFramedBoxInAPaneThatIsNotMuchWider();
    void the3dBarStandsAtTheEdgeOfAPaneMuchWiderThanTall();
    void the3dBarsGoToTheEdgeWhenAsideOrTheHostIsTooShort();
    void aPaneNotMuchWiderThanTallHasNoRoomToMoveAside();
    void aPaneWithNoRoomToMoveAsideGetsItsBarsBesideTheView();
    void the3dBarsMoveAsideWithHysteresis();
    void theProjectedDataRightFollowsTheCamera();
    void aStreamedPictureIsProjectedFromWhereItIsDrawn();
    void aStrayFailedCameraReadDoesNotMoveTheBars();
    void thePlateIsTheGroundOfThePageOnScreen();
    void aStripOfManyBarsStaysWithinItsShare();
    void stackedRowsShareTheBarsExtent();
};
