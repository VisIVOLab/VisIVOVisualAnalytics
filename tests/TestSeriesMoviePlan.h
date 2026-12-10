#pragma once
// TestSeriesMoviePlan.h
// QTest class for SeriesMoviePlan.h (issue #826): the outputs a movie over a run goes
// through, the colour-range policy, the stamp of a frame, the fit of a picture in a
// frame, and when an output is ready to be drawn. Pure logic; no GUI/VTK link.

#include <QObject>

class TestSeriesMoviePlan : public QObject
{
    Q_OBJECT

private slots:
    void outputs_allByDefault();
    void outputs_aRangeAndAStride();
    void outputs_eitherWayRoundAndClamped();
    void outputs_leaveOutTheOnesThatDoNotOpen();
    void outputs_ofNoSeriesAreNone();
    void range_fixedLocksWhatIsShown();
    void range_perOutputLocksNothing();
    void range_thatIsNoRangeIsLeftToTheOutput();
    void variableRange_fixedKeepsWhatThePaneShows();
    void variableRange_perOutputDropsIt();
    void variableRange_thatIsNoRangeChangesNothing();
    void stampLine_isOneLine();
    void band_holdsOneLineOfTheStampAndNothingWithout();
    void band_neverTakesTheWholeOfASmallFrame();
    void paneKey_isTheVariableOrTheView();
    void stamp_saysTheTimeAndTheOutput();
    void stamp_followsThePhysicalUnits();
    void stamp_leavesOutWhatIsNotAsked();
    void stamp_ofAnOutputWithoutATime_hasNoDate();
    void fit_centresAWiderPictureInATallerFrame();
    void fit_keepsTheShapeOfATallerPicture();
    void fit_ofNothingIsNothing();
    void letterbox_fillsTheBandsAndKeepsTheShape();
    void ready_needsTheWindowShownAndIdle();
    void ready_aStreamedViewWaitsUntilItIsQuiet();
    void ready_aContinuousStreamNeedsAFewFrames();
    void ready_aSettledViewThatSendsNoMoreFramesIsReady();
    void giveUp_isLongerThanASlowLoad();
    void modes_onlyTheOnesThatApplyAreOffered();
    void modes_theLastOneUsedStartsTheList();
    void close_aMovieThatIsAliveHoldsTheCloseAndStopsStepping();
    void close_everythingIsClosedOnceNothingIsGoing();
};
