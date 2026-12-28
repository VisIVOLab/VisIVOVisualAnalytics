#ifndef TestKinematicRings_h
#define TestKinematicRings_h

#include <QObject>

/// The ring table of the Kinematic Model tool: what a typed table is taken to mean.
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
};

#endif  // TestKinematicRings_h
