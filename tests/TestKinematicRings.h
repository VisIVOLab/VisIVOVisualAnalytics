#ifndef TestKinematicRings_h
#define TestKinematicRings_h

#include <QObject>

/// The ring table of the Kinematic Model tool: what a typed table is taken to mean, and the
/// velocities the tool starts from on a cube.
class TestKinematicRings : public QObject
{
    Q_OBJECT
private slots:
    void aValidTableReadsAsRings();
    void aCellThatIsNotANumberIsAnErrorNotAZero();
    void radiusAndInclinationAreRangeChecked();
    void radiiMustBeDistinct();
    void seedAndNextRingFollowTheDisc();
    void aTableSurvivesBeingSavedAsText();
    void theWireKeepsAFewPlanesAtAnyModelSize();
    void theCubesAxisIsReadInTheModelsUnit();
    void theStartVelocitiesLandOnTheBand();
    void aNarrowOrCoarseBandScalesTheStartVelocities();
    void anUnreadableBandKeepsThePlainValues();
    void aVsysOutsideTheBandIsNamed();
};

#endif  // TestKinematicRings_h
