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
    void listState_dragAndRemoveKeepNamesTicksAndBase();
    void blend_theTickedSetWinsOverVisibility();
    void blend_nothingTickedUsesTheVisibleLayers();
    void blend_aStaleTickBeyondTheLayersIsIgnored();
    void blink_twoOrMoreTickedAreCycled();
    void blink_fewerThanTwoTickedFallsBackToVisibleThenAll();
    void step_wrapsAtBothEnds();
    void step_aCurrentOutsideTheListStartsAtAnEnd();
    void step_onlyTheShownLayerIsOn();
    void saved_visibilityFollowsTheLayersNotTheRows();
    void saved_theBlendSetSurvivesHidingTheLayers();
    void saved_theBoxesShowTheUsersChoiceUnderTheComposite();
    void compare_theSegmentFollowsTheSwitchThatIsOn();
    void compare_aSegmentTurnsOnlyItsOwnSwitch();
};
