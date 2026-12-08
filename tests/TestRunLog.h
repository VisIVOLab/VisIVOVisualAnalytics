#ifndef TestRunLog_h
#define TestRunLog_h

// TestRunLog.h
// The run-log plots (issue #595): the request and answer of app/RunLog.h, the log that grows
// as a run goes on, the plots offered, the curves and the CSV, and what the shared plot is
// given (app/XyPlotData.h). The route against a mock backend is in TestParticleProfiles.

#include <QObject>

class TestRunLog : public QObject
{
    Q_OBJECT

private slots:
    void theRequestCarriesTheOffsetTheNamesAndOnlyTheCosmologyTyped();
    void anAnswerIsParsedWithHolesAsNaN();
    void aRefusedAnswerKeepsItsReason();
    void anEmptyLogDoesNotFixTheTimeKind();
    void linesAfterTheOffsetAreAppendedAndAFreshReadReplaces();
    void aReplacedFileStartsTheLogOver();
    void aRowTakenWithoutItsNewlineIsReplacedByTheFinishedLine();
    void theSuggestedPlotsAreOnlyThoseTheLogCanDraw();
    void withoutSuggestionsTheTimeIsDrawnAgainstTheNextColumn();
    void aLogLacksTheColumnItIsNamedInAndIsSaidSo();
    void aLogAxisKeepsOnlyWhatItCanHold();
    void aLongLegendNameIsWrappedNotCut();
    void theAxisLabelsCarryTheUnitsAndSeveralColumnsShareOne();
    void theCsvHasABlockPerLogWithUnitsAndEmptyHoles();
    void theColumnsNamedOnceRoundTrip();
    void logsOfTheSameNameAreToldApartByTheirFolder();
    void theSummaryTellsHowFarTheRunHasGot();
};

#endif
