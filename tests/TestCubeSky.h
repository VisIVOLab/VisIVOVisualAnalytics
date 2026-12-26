#pragma once
// TestCubeSky.h
// QTest class for the sky of the cube window's pixels (issue #741): the
// readout, the axis ticks, the catalogue overlay and the 3-D box all place a
// pixel through visivo::skyproj (SkyProjection.h) on the AstroUtils the window
// builds from the header cards the backend serves. The headers are synthetic
// cubes (two sky axes and a velocity axis) in SFL, TAN, CAR, SIN, AIPS GLS and
// Galactic CAR; the expected numbers are astropy's on the same headers
// (tests/data/cube_sky_reference.py), to a hundredth of a pixel.

#include <QObject>

class TestCubeSky : public QObject
{
    Q_OBJECT

private slots:
    void pixelToSkyAgreesWithAstropy_data();
    void pixelToSkyAgreesWithAstropy();
    void skyToPixelAgreesWithAstropy_data();
    void skyToPixelAgreesWithAstropy();
    void theLinearPlaneWasTensOfPixelsOffOnSfl();
    void theLinearPlaneStandsInUntilTheHeaderArrives();
    void offTheProjectionHasNoSky();
    void aCatalogueSourceRejectedOnceTheHeaderArrivesLeavesTheView();
    void aGlsWithoutCdelt2IsReadAsWritten();
    void aSflWithTheGlsPvCardsIsTheGlsGrid();
    void aSflWithAnotherFiducialPointIsPassedThrough();
    void theBoxAxesOfAnNcpCubeAtDec56AreReadThroughTheProjection();
    void aFourAxisContinuumHeaderReadsAsSin();
    void aCtypeLongerThanTheFieldIsCutNotOverrun();
    void aStringValueThatDoesNotFitStillEndsInANul();
    void sexagesimalLabelsStayDistinctAtDeepZoom();
};
