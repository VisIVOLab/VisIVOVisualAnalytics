#pragma once
// TestLayerSelection.h
// QTest class for LayerSelection.h — the blend set, what Blink cycles and how
// Step mode moves (issue #577). Core-only; no widget.

#include <QObject>

class TestLayerSelection : public QObject
{
    Q_OBJECT

private slots:
    void removal_theSetFollowsTheLayersBelow();
    void removal_aRemovedTickIsGone();
    void move_theSetFollowsTheLayersThatMove();
    void move_stateByRowFollowsItsLayer();
    void move_aShortListIsPaddedNotShifted();
    void rebuild_reAddAndReorderKeepEachLayersOwnState();
    void listState_dragAndRemoveKeepNamesAndBase();
    void blend_sumsTheVisibleLayers();
    void blink_cyclesTheVisibleLayers();
    void blink_fewerThanTwoVisibleFallsBackToAll();
    void step_wrapsAtBothEnds();
    void step_aCurrentOutsideTheListStartsAtAnEnd();
    void step_onlyTheShownLayerIsOn();
    void saved_visibilityFollowsTheLayersNotTheRows();
    void saved_keepingOnlyOneLayerOnGivesThatLayerBack();
    void saved_theBlendSetSurvivesHidingTheLayers();
    void saved_theBoxesShowTheUsersChoiceUnderTheComposite();
    void compare_theSegmentFollowsTheSwitchThatIsOn();
    void compare_aSegmentTurnsOnlyItsOwnSwitch();
    void compare_blendComesBackWhenThePanelsEndAlone();
};
