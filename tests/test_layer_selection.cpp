// test_layer_selection.cpp
// See TestLayerSelection.h.

#include "TestLayerSelection.h"

#include "LayerSelection.h"

#include <QTest>

using namespace visivo::layersel;

void TestLayerSelection::removal_theSetFollowsTheLayersBelow()
{
    // Layers 1, 3 and 4 ticked; layer 2 goes: 3 and 4 are now 2 and 3.
    const QSet<int> after = shiftedSetAfterRemoval({ 1, 3, 4 }, 2);
    QCOMPARE(after, (QSet<int>{ 1, 2, 3 }));
}

void TestLayerSelection::removal_aRemovedTickIsGone()
{
    const QSet<int> after = shiftedSetAfterRemoval({ 0, 1, 2 }, 1);
    QCOMPARE(after, (QSet<int>{ 0, 1 }));
    QVERIFY(shiftedSetAfterRemoval({}, 0).isEmpty());
}

void TestLayerSelection::move_theSetFollowsTheLayersThatMove()
{
    // Layer 3 dragged to the top (insert index 0): 0..2 move down by one.
    QCOMPARE(movedSet({ 0, 3 }, 3, 0), (QSet<int>{ 1, 0 }));
    // Layer 0 dragged to the end of five layers (insert index 4): 1..4 move up.
    QCOMPARE(movedSet({ 0, 2, 4 }, 0, 4), (QSet<int>{ 4, 1, 3 }));
    // A layer outside the moved span stays.
    QCOMPARE(movedSet({ 4 }, 3, 0), (QSet<int>{ 4 }));
    QCOMPARE(rowAfterMove(2, 0, 4), 1);
    QCOMPARE(rowAfterMove(2, 4, 0), 3);
}

void TestLayerSelection::blend_theTickedSetWinsOverVisibility()
{
    // Layers 0 and 1 are shown, 2 and 3 are ticked: the blend is 2 and 3.
    const QList<bool> visible{ true, true, false, false };
    QCOMPARE(blendRows({ 3, 2 }, visible), (QList<int>{ 2, 3 }));
}

void TestLayerSelection::blend_nothingTickedUsesTheVisibleLayers()
{
    const QList<bool> visible{ true, false, true };
    QCOMPARE(blendRows({}, visible), (QList<int>{ 0, 2 }));
    // Nothing ticked and nothing shown: nothing to blend.
    QVERIFY(blendRows({}, { false, false }).isEmpty());
}

void TestLayerSelection::blend_aStaleTickBeyondTheLayersIsIgnored()
{
    const QList<bool> visible{ true, true };
    // Only a tick past the end: it counts for nothing, the visible ones blend.
    QCOMPARE(blendRows({ 7 }, visible), (QList<int>{ 0, 1 }));
    QCOMPARE(blendRows({ 1, 7 }, visible), (QList<int>{ 1 }));
}

void TestLayerSelection::blink_twoOrMoreTickedAreCycled()
{
    const QList<bool> visible{ true, true, false, false, false };
    QCOMPARE(blinkRows({ 4, 2 }, visible), (QList<int>{ 2, 4 }));
    QCOMPARE(blinkRows({ 1, 2, 3, 4 }, visible), (QList<int>{ 1, 2, 3, 4 }));
}

void TestLayerSelection::blink_fewerThanTwoTickedFallsBackToVisibleThenAll()
{
    // One tick is not a cycle: the visible layers are.
    QCOMPARE(blinkRows({ 3 }, { true, false, true, false }), (QList<int>{ 0, 2 }));
    // One visible layer is not a cycle either: every layer is, as layers 0 and 1 were.
    QCOMPARE(blinkRows({}, { false, true, false }), (QList<int>{ 0, 1, 2 }));
    // A window with one layer has nothing to cycle.
    QCOMPARE(blinkRows({}, { true }).size(), 1);
}

void TestLayerSelection::step_wrapsAtBothEnds()
{
    QCOMPARE(steppedPosition(0, 1, 3), 1);
    QCOMPARE(steppedPosition(2, 1, 3), 0);
    QCOMPARE(steppedPosition(0, -1, 3), 2);
    QCOMPARE(steppedPosition(1, -1, 3), 0);
    QCOMPARE(steppedPosition(0, 1, 1), 0);
    QCOMPARE(steppedPosition(0, 1, 0), -1);
}

void TestLayerSelection::step_aCurrentOutsideTheListStartsAtAnEnd()
{
    QCOMPARE(steppedPosition(-1, 1, 4), 0);
    QCOMPARE(steppedPosition(-1, -1, 4), 3);
    QCOMPARE(steppedPosition(9, 1, 4), 0);
}

void TestLayerSelection::step_onlyTheShownLayerIsOn()
{
    QCOMPARE(onlyShown(4, 2), (QList<bool>{ false, false, true, false }));
    QCOMPARE(onlyShown(2, -1), (QList<bool>{ false, false }));
}

void TestLayerSelection::saved_visibilityFollowsTheLayersNotTheRows()
{
    // Layers 1, 2, 3 (2 was off). The list is then reordered to 3, 1, 2 and a
    // new layer 4 joins (nothing saved for it: on).
    const QHash<int, bool> saved{ { 1, true }, { 2, false }, { 3, true } };
    QCOMPARE(visibilityFromSaved(QList<int>{ 3, 1, 2, 4 }, saved),
             (QList<bool>{ true, true, false, true }));
}

void TestLayerSelection::saved_theBoxesShowTheUsersChoiceUnderTheComposite()
{
    // Actors are all off under the composite; the boxes show what the user had.
    const QHash<int, bool> saved{ { 1, true }, { 2, false } };
    QCOMPARE(shownVisibility(saved, 1, false), true);
    QCOMPARE(shownVisibility(saved, 2, false), false);
    // The user ticks layer 2: the saved state is on, the box follows at once.
    QHash<int, bool> ticked = saved;
    ticked.insert(2, true);
    QCOMPARE(shownVisibility(ticked, 2, false), true);
    // A layer that joined after the hide is shown as it is.
    QCOMPARE(shownVisibility(saved, 9, true), true);
    QCOMPARE(shownVisibility(saved, 9, false), false);
}

void TestLayerSelection::saved_theBlendSetSurvivesHidingTheLayers()
{
    // The composite hides every layer actor; the set it sums must still come
    // from what the user had on (nothing ticked: the visible ones), not from the
    // actors, which are all off by then.
    const QHash<int, bool> saved{ { 1, true }, { 2, false }, { 3, true } };
    const QList<bool> user = visibilityFromSaved(QList<int>{ 1, 2, 3 }, saved);
    QCOMPARE(blendRows({}, user), (QList<int>{ 0, 2 }));
    QCOMPARE(blendRows({}, QList<bool>(3, false)), QList<int>());
    // Ticked layers win, hidden or not.
    QCOMPARE(blendRows({ 1 }, user), (QList<int>{ 1 }));
}

void TestLayerSelection::compare_theSegmentFollowsTheSwitchThatIsOn()
{
    // Issue #860: Overlay is "none of the three".
    QCOMPARE(compareModeOf(false, false, false), CompareMode::Overlay);
    QCOMPARE(compareModeOf(true, false, false), CompareMode::Additive);
    QCOMPARE(compareModeOf(false, true, false), CompareMode::Swipe);
    QCOMPARE(compareModeOf(false, false, true), CompareMode::Step);
    // They exclude each other; if a state ever said two, the one that shows least wins.
    QCOMPARE(compareModeOf(true, true, true), CompareMode::Step);
    QCOMPARE(compareModeOf(true, true, false), CompareMode::Swipe);
}

void TestLayerSelection::compare_aSegmentTurnsOnlyItsOwnSwitch()
{
    for (CompareMode mode : { CompareMode::Overlay, CompareMode::Additive, CompareMode::Swipe,
                              CompareMode::Step }) {
        const CompareSwitches s = compareSwitchesFor(mode);
        // What the segment asks for reads back as the same segment.
        QCOMPARE(compareModeOf(s.additive, s.swipe, s.step), mode);
        QCOMPARE(int(s.additive) + int(s.swipe) + int(s.step), mode == CompareMode::Overlay ? 0 : 1);
    }
}
