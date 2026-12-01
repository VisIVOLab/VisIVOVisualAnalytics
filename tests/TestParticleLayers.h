#ifndef TestParticleLayers_h
#define TestParticleLayers_h

#include <QObject>

class TestParticleLayers : public QObject
{
    Q_OBJECT

private slots:
    void aReferenceNamesItsParticles();
    void blackHolesStartAsMarkers();
    void presetsAreParsedAndAppliedAsALook();
    void theListAddsRemovesAndMoves();
    void theRequestFollowsTheListOrderAndTheSample();
    void aSampleBudgetIsSharedAndBounded();
    void windowsMeasuredOnASampleAreMeasuredAgainOnTheFullPicture();
    void aStaleFrameDoesNotSetWindows();
    void aNewScaleOrQuantityForgetsItsWindow();
    void theSessionKeepsTheLayers();
    void aDamagedSessionIsReadAsFarAsItGoes();
    void componentsAreOfferedForSnapshotsOnly();
};

#endif
