#pragma once
// TestCommandGate.h
// QTest class for CommandGate: when the linked-cube and polarisation commands of
// the image window can run (issue #858). Header-only pure logic; no GUI link.

#include <QObject>

class TestCommandGate : public QObject
{
    Q_OBJECT

private slots:
    void sendingRegionsNeedsACubeInTheGroup();
    void sendAllIsGreyWithoutRegionsAndSelectedWithoutSelection();
    void pvInLinkedCubeNeedsACubeAndALine();
    void polarisationToolsNeedQAndU();
    void fractionalPolarisationAlsoNeedsI();
    void faradayRmNeedsThreePairs();
    void spectralIndexNeedsTwoFrequencies();
    void applyingAGateKeepsTheOwnTooltip();
    void aToggleThatIsOnStaysClickable();
    void dataNeedsSaySkyBackendAndLayers();
    void lteNeedsTwoInputsAndSaysWhichOnes();
};
