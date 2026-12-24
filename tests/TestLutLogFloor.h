#pragma once
// TestLutLogFloor.h
// QTest class for the Min the colour map editor gives back when the scale
// leaves Log (the Log scale's positive floor had replaced it). Header-only
// logic; no editor widget.

#include <QObject>

class TestLutLogFloor : public QObject
{
    Q_OBJECT

private slots:
    void aFlooredMinComesBackWhenTheScaleLeavesLog();
    void aMinTheUserTypedAfterTheFloorStays();
    void aLogApplyWithoutFloorRemembersNothing();
    void theFloorSurvivesRepeatedLogApplies();
    void aMinTheUserTypedOnLogReplacesTheMemory();
    void aSecondTripBackRestoresNothingNew();
    void zeroOrNegativeIsRaisedToThePositiveFloor();
};
