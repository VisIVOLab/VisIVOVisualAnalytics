#pragma once
// TestImageFitRequest.h
// QTest class for the client side of the 2-D Gaussian component fit (issue #493):
//
//   * ImageFitRequest.h: the request body against the backend's own request
//     model, the answer's parser (a map of the wrong size is refused), the
//     components a refit starts from, and the CSV with its provenance;
//   * ImageFitRegions.h: the fit region, the components named by point
//     regions, and the ellipses a run draws in the region list (replaced by
//     the next run, kept as ordinary regions on request, erased with their
//     product);
//   * ImageFitReplay.h: the recorded step, against the backend's model.

#include <QObject>

class TestImageFitRequest : public QObject
{
    Q_OBJECT

private slots:
    void bodyUsesTheRoutesFieldNames();
    void bodyOmitsUnsetValuesAndSendsTheFlags();
    void bodyAsksForPeaksWhenNoComponentIsListed();
    void replayStepUsesTheRoutesFieldNames();
    void parseResultReadsComponentsAndDeconvolution();
    void parseResultRefusesMapsOfTheWrongSize();
    void parseResultReadsARefusal();
    void refitStartsFromTheFittedValuesAndKeepsFixedFlags();
    void csvCarriesProvenanceAndLeavesMissingCellsEmpty();
    void parametersOnAFitLimitReachTheCsvAndTheText();
    void fitRegionIsTheSelectedRegionWithAnArea();
    void pointRegionsBecomeComponents();
    void aRunDrawsOneEllipsePerComponent();
    void aNewRunReplacesTheEllipsesNotKept();
    void drawingARunKeepsTheFitRegionSelected();
    void aUnitChangeKeepsTheTypedBrightnessesPhysical();
    void brightnessesFollowTheUnitTheWindowShows();
    void keptEllipsesAreOrdinaryRegions();
    void erasingARunTakesOnlyItsEllipses();
};
