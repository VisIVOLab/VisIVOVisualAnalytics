#pragma once
// TestVolumeOpacityRamp.h
// QTest class for the MinIP threshold and the cinematic-lighting gate of the 3-D cube
// (issue #1002). Header-only logic; no window, no VTK.

#include <QObject>

class TestVolumeOpacityRamp : public QObject
{
    Q_OBJECT

private slots:
    void minIpIsOpaqueLowAndTransparentAtAndAboveTheThreshold();
    void minIpFollowsTheScale();
    void minIpThresholdAtTheEndsShowsEverythingOrNothing();
    void minIpNodesAreOrderedAndInRange();
    void minIpThresholdStartsAtTheTopAndTheOthersComeBack();
    void theSessionIsToldTheThresholdAcrossMinIp();
    void minIpShareCountsTheVoxelsBelow();
    void minIpCaptionAndShareSayBelow();
    void cinematicActsInCompositeAndTheIsosurfaceOnThisMachine();
    void cinematicChoiceIsKeptWhereItDoesNotAct();
};
