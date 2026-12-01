#ifndef TestSimulationMovie_h
#define TestSimulationMovie_h

#include <QObject>

// Movies of simulations (issue #395): the camera path, the schedule of frames
// over a run's outputs, the rules that follow an object from output to output
// on a synthetic run, and the text a frame is stamped with.
class TestSimulationMovie : public QObject
{
    Q_OBJECT

private slots:
    // Camera paths
    void aPathStartsAndEndsOnItsKeyframes();
    void twoKeyframesMeetHalfWayAtTheGeometricMeanDistance();
    void aSplinePassesThroughTheMiddleKeyframe();
    void easingSlowsTheEndsOnly();
    void keyframesAreAddedListedMovedAndRemoved();
    void theViewUpStaysPerpendicularToTheView();
    void aRollBetweenTwoCamerasTurnsTheViewUpSmoothly();
    void aQuarterTurnRollKeepsTheViewAndMeetsHalfWay();
    void aFlyToEndsOnTheFramedObject();
    void anOrbitIsTheCardsOrbit();
    void aMovieWithoutAMotionHoldsTheView();
    // Frames over outputs
    void unfinishedOutputsAreLeftOut();
    void everyOutputGetsItsFrames();
    void aMovieKnowsHowFarAlongAFrameIs();
    // Following an object
    void theMostBoundParticleNamesTheObject();
    void theNearestObjectOfASimilarMassIsTheFallback();
    void aHeavierNeighbourIsNotTheObject();
    void theBoxIsPeriodic();
    void aBoxCentredOnTheOriginKeepsItsOwnRange();
    void mostBoundIdsPast2Pow53AreKeptWhole();
    void theDensityPeakIsTakenNearTheExpectedPlace();
    void aLostObjectCoastsOnItsHeading();
    void aSyntheticRunIsFollowedToItsEnd();
    // What a frame says
    void theDateIsTheRedshiftOrTheTime();
    void roundLengthsAreOneTwoOrFive();
    void theScaleBarFollowsTheCameraDistance();
    void aTableWithoutALengthUnitHasNoScaleBar();
    void lengthsAreNamedInTheUnitThatKeepsThemShort();
    void anIsolatedRunIsDatedByItsTimeNotItsHeadersRedshift();
};

#endif // TestSimulationMovie_h
