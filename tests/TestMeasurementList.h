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
};
