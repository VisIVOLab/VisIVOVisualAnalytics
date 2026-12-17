#pragma once
// TestMeasurementList.h
// QTest class for MeasurementList.h: the rulers and angles that stay on the image
// (#884). Core-only; no widget.

#include <QObject>

class TestMeasurementList : public QObject
{
    Q_OBJECT

private slots:
    void severalMeasurementsExistAtOnceAndAreNumberedPerKind();
    void aRemovedNumberIsNotGivenToAnotherMeasurement();
    void removingOneLeavesTheOthers();
    void aRowReadsNameAndValue();
    void anAngleIsTheOneAtTheVertex();
    void aRulerReadsInPixelsWhenThereIsNoSkyScale();
    void aRowIsKnownByItsKey();
    void hidingKeepsTheMeasurementInTheList();
    void aClickOnALinePicksThatMeasurement();
    // The look of a ruler or an angle (#964)
    void aMeasurementWithNoStyleHasTodaysLook();
    void aStyleSurvivesItsJson();
    void aMalformedOrOldStyleKeepsTheDefaults();
    void aNewMeasurementStartsWithTheStyleGivenAndEditingOneLeavesTheOthers();
    void aCustomColourIsUsedForTheLineAndTheReading();
    void aLineStyleHasItsDashes();
    // Which of a note, a measurement and a region a click lands on (#964)
    void theNearestTargetWins();
    void aTieGoesToTheSmallerTarget();
    void nothingNearPicksNothing();
    void theNearestMeasurementReportsItsDistance();
};
