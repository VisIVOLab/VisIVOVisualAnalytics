#pragma once
// TestOverlayTreeRows.h
// QTest class for OverlayTreeRows.h — the Overlays node of Session Data in the
// image window (issue #861). Core-only; no widget.

#include <QObject>

class TestOverlayTreeRows : public QObject
{
    Q_OBJECT

private slots:
    void aCatalogueRowSaysHowManySourcesAndWhatColour();
    void aCatalogueColouredByBandHasNoSingleColour();
    void aContourSetIsKnownByItsLayerNotByItsPlace();
    void aContourSetsSwatchIsTheColoursOfItsLines();
    void theViewIsUpdatedInPlaceWhenTheRowsAreTheSame();
    void severalCataloguesAreKnownByTheirOwnId();
    void aMeasurementAndAnAnnotationAreRowsKnownByTheirKeys();
    void annotationRowsFollowTheAnnotationsSwitch();
    void annotationIdsAreNeverGivenTwice();
    void annotationNumbersAreCountedPerKind();
};
