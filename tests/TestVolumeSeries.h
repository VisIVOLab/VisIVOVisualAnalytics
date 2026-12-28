#pragma once
// TestVolumeSeries.h
// QTest class for VolumeSeries.h (issue #586): the reply of the volume series
// route, the line of the timeline card (the output's time in code or physical
// units), whether the next output can take the open one's place, which output
// is read ahead, and what a replacement window keeps. Header-only pure logic;
// no GUI/VTK link.

#include <QObject>

class TestVolumeSeries : public QObject
{
    Q_OBJECT

private slots:
    void reply_ofAPlutoRun_carriesTheTimesAndTheOpenOutput();
    void reply_withoutTimes_hasUnknownTimes();
    void reply_thatDoesNotLineUp_isNoSeries();
    void reply_ofOneOutput_hasNoTimeline();
    void line_saysTheOutputAndItsTimeInCodeUnits();
    void line_saysTheTimeInPhysicalUnitsWhenOn();
    void line_withoutATime_saysTheOutputOnly();
    void grid_sameWithinRounding_isTheSame();
    void grid_otherSizeSpacingOrOrigin_isNot();
    void prefetch_goesTheWayTheUserIsStepping();
    void prefetch_skipsOutputsThatDoNotOpen();
    void prefetch_endsAtTheEndOfTheSeries();
    void field_isFoundByNameInTheNextOutput();
    void carry_rangesOnlyWhenTheUserFixedThem();
    void carry_thresholdWhenTheUserSetItOrASurfaceOrAFixedRange();
    void carry_aDefaultRangeIsTheOutputsOwn();
    void carry_thresholdKeepsTheChosenLevelThroughAnOutputThatClampsIt();
    void show_replacementWaitsForItsFirstPlaneAndItsCarry();
    void carry_switchesStartAsTheWindowDoes();
    void run_of20Outputs_stepsThroughAllOfThem();
    void stepFreesTheOldOutputsDatasetUnlessAnotherUserHoldsIt();
};
