#pragma once
// TestLutHistogram.h
// QTest class for the histogram the colour map editor plots when a 3-D view is
// drawn only on the backend (issue #696): reading the backend's counts, which
// range and counts the editor gets at each stage of the load, and the log floor.
// Header-only logic; no editor widget.

#include <QObject>

class TestLutHistogram : public QObject
{
    Q_OBJECT

private slots:
    void countsOfAnAnswerAreRead();
    void anAnswerWithoutCountsGivesNone();
    void aMalformedCountIsDropped();
    void beforeAnyAnswerTheEditorSaysLoading();
    void theSessionsRangeSetsTheAxisWhileLoading();
    void theAnswersCountsAreTheHistogram();
    void aFailedAnswerStopsSayingLoading();
    void anAnswerWithoutCountsIsNotLoading();
    void aConstantCubeHasNoCounts();
    void theLogFloorComesFromThePositivePercentile();
    void theLogFloorNeverReachesAboveTwelveDecadesBelowThePeak();
    void noPositiveValueGivesNoLogFloor();
};
