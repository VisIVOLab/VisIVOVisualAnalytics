#ifndef TestParticleSmooth_h
#define TestParticleSmooth_h

// TestParticleSmooth.h
// The requests and answers of the SPH-smoothed slices and cubes (issue #599):
// app/ParticleSmooth.h. The client running them against a mock backend is in
// TestParticleProfiles, which has the mock.

#include <QObject>

class TestParticleSmooth : public QObject
{
    Q_OBJECT

private slots:
    void anAxisPlaneNamesItsAxisAndCentre();
    void theCameraPlaneSendsNormalAndUp();
    void aSliceBodyCarriesTheWindowAndItsPixels();
    void aCubeBodyCarriesTheBoxAndItsResolution();
    void aMassWeightingSendsNoNormalisation();
    void thePeriodIsTheDatasetsUnlessChosen();
    void theRowPagingOfTheTabularBodyIsDropped();
    void positionFieldsAreSentOnlyAsATriple();
    void theVoxelLimitIsInMebiValues();
    void theCameraNormalIsMinusTheDirectionOfProjection();
    void aPerspectiveCameraWindowIsTheViewAtTheFocalPoint();
    void aParallelCameraWindowIsTwiceItsScale();
    void aDegenerateCameraGivesNoPlane();
    void theCameraPlaneIsReadFromTheViewsJson();
    void aSphereAndABoxGiveTheirBoundingBoxes();
    void severalRegionsGiveTheirIntersection();
    void aBoxAroundATargetKeepsTheCurrentSize();
    void noRegionOrDisjointRegionsGiveNoBounds();
    void lengthBoxesShareOneShortSuffixFromTheTablesUnit();
    void aRunNoParticleReachedIsNotOpenedAsAnImage();
    void theShepardBoxSaysWhyItIsLockedForTheMassWeightedMean();
    void theEntryIsOfferedForGasWithASmoothingLength();
    void theEntryIsRefusedForOtherTablesAndComponents();
    void aPlainTableIsOfferedWithoutASmoothingLength();
    void aPlanIsParsedAndWorded();
    void aRefusedPlanSaysWhy();
    void aResultNeedsAFileToOpen();
    void theRoutesAreTheBackends();
    void aReplyIsUsedOnlyWhileItsAskIsTheLatest();
    void aClickOnMakeIsNeverDropped();
    void aRefusedGridSaysWhyInTheStatus();
    void aClickWaitsForCameraReadsStillOnTheirWay();
    void aRunKeptByAnEarlierReadStartsOnlyOnTheGridAfterIt();
    void everyEarlierReadMustBeAppliedBeforeTheRun();
    void aReadAskedAfterTheClickCancelsAtOnce();
    void aFailedReadOfEitherKindCancelsTheRun();
    void anEditCancelsTheRunAndARefusedGridEndsIt();
    void typingEndsTheWaitAndTheGridDoesNotRearmIt();
    void aLongFileNameCanBreakAfterItsSeparators();
    void aVelocityFieldIsACubeOfTheThreeComponents();
    void aVelocityFieldIsOfferedWhereTheParticlesHaveVelocities();
};

#endif
