// test_layer_selection.cpp
// See TestLayerSelection.h.

#include "TestLayerSelection.h"

#include "LayerSelection.h"

#include <QTest>

#include <array>
#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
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

void TestLayerSelection::move_stateByRowFollowsItsLayer()
{
    // Names kept by row (as LayerListModel does): the layer dragged from row 3 to
    // row 0 takes its name with it, and 0..2 are one row down.
    const QHash<int, QString> names{ { 0, u"160"_s }, { 1, u"250"_s }, { 2, u"350"_s },
                                     { 3, u"70"_s } };
    const auto after = movedByRow(names, 3, 0);
    QCOMPARE(after.value(0), u"70"_s);
    QCOMPARE(after.value(1), u"160"_s);
    QCOMPARE(after.value(2), u"250"_s);
    QCOMPARE(after.value(3), u"350"_s);
    // Dragged to the end: the others close up.
    const auto toEnd = movedByRow(names, 0, 3);
    QCOMPARE(toEnd.value(3), u"160"_s);
    QCOMPARE(toEnd.value(0), u"250"_s);
    // A row with no entry stays without one.
    const QHash<int, int> sparse{ { 2, 7 } };
    QCOMPARE(movedByRow(sparse, 3, 0), (QHash<int, int>{ { 3, 7 } }));
}

void TestLayerSelection::move_aShortListIsPaddedNotShifted()
{
    // The window keeps saved ranges lazily: a list shorter than the move still
    // puts the moved layer's entry (here empty) where the layer went.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    using Range = std::array<double, 2>;
    const std::vector<Range> ranges{ { 1., 10. }, { 100., 200. } };
    const auto moved = movedVector(ranges, 1, 3, Range{ nan, nan });
    QCOMPARE(moved.size(), std::size_t(4));
    QCOMPARE(moved[0][1], 10.);
    QVERIFY(std::isnan(moved[1][0]));      // the entry of what was row 2
    QCOMPARE(moved[3][0], 100.);               // the moved layer's own range
    // Nothing recorded yet: nothing invented.
    QVERIFY(movedVector(std::vector<Range>{}, 1, 0, Range{ nan, nan }).empty());
}

void TestLayerSelection::rebuild_reAddAndReorderKeepEachLayersOwnState()
{
    // The window of issue #879: base 70 with layers 160, 250, 350 whose values
    // differ by orders of magnitude. The base goes (the window is rebuilt on
    // 160), 70 is added back, then dragged to the top.
    using visivo::removal::LayerDisplay;
    using visivo::removal::LayerEntry;
    const auto display = [](const QString &name, double lo, double hi) {
        LayerDisplay d;
        d.valid = true;
        d.name = name;
        d.lo = lo;
        d.hi = hi;
        return d;
    };
    const QList<LayerEntry> entries{
        { u"/d/70.fits"_s, u"70"_s, true, false, display(u"70"_s, 1., 10.) },
        { u"/d/160.fits"_s, u"160"_s, true, false, display(u"160"_s, 100., 200.) },
        { u"/d/250.fits"_s, u"250"_s, true, false, display(u"250"_s, 1000., 2000.) },
        { u"/d/350.fits"_s, u"350"_s, true, false, display(u"350"_s, 5000., 9000.) } };
    const auto plan = visivo::removal::rebuildPlan(entries, /*master=*/0, /*next=*/1);
    // The new base carries 160's own range; each layer put back carries its own.
    QCOMPARE(plan.base.hi, 200.);
    QCOMPARE(plan.paths, (QStringList{ u"/d/250.fits"_s, u"/d/350.fits"_s }));
    QCOMPARE(plan.displays.at(0).hi, 2000.);
    QCOMPARE(plan.displays.at(1).hi, 9000.);

    // The rebuilt window: rows 0..2 are 160, 250, 350; 70 is added as row 3.
    QHash<int, QString> names{ { 0, u"160"_s }, { 1, u"250"_s }, { 2, u"350"_s },
                               { 3, u"70"_s } };
    QHash<int, double> highs{ { 0, 200. }, { 1, 2000. }, { 2, 9000. }, { 3, 10. } };
    // 70 dragged above 160 (insert index 0).
    names = movedByRow(names, 3, 0);
    highs = movedByRow(highs, 3, 0);
    for (int row = 0; row < 4; ++row) {
        const QString name = names.value(row);
        const double hi = name == u"70"_s ? 10. : name == u"160"_s ? 200.
                : name == u"250"_s ? 2000. : 9000.;
        QCOMPARE(highs.value(row), hi);
    }
}

void TestLayerSelection::listState_dragAndRemoveKeepNamesAndBase()
{
    // What LayerListModel does on a drop and on a removal, on the state it holds
    // (RowState) and the base row (ImageLayerSet uses rowAfterMove for it too):
    // five layers, only some named, the base on row 1.
    RowState state;
    state.names = { { 0, u"160"_s }, { 1, u"250"_s }, { 3, u"70"_s } };
    int base = 1;
    const auto nameAt = [&](int row, const QString &fileName) {
        return state.names.value(row, fileName);   // the model falls back to the file's
    };
    const QStringList files{ u"a"_s, u"b"_s, u"c"_s, u"d"_s, u"e"_s };

    // Layer 3 ("70") dragged to the top: dropMimeData's destination 0, insert index 0.
    state.afterMove(3, 0);
    base = rowAfterMove(base, 3, 0);
    QCOMPARE(nameAt(0, u"d"_s), u"70"_s);
    QCOMPARE(nameAt(1, u"a"_s), u"160"_s);
    QCOMPARE(nameAt(2, u"b"_s), u"250"_s);
    QCOMPARE(nameAt(3, u"c"_s), u"c"_s);        // never named: no name moves onto it
    QCOMPARE(base, 2);                           // "250" was the base and is now row 2

    // The base itself dragged to the end (destination 5, insert index 4).
    state.afterMove(2, 4);
    base = rowAfterMove(base, 2, 4);
    QCOMPARE(base, 4);
    QCOMPARE(nameAt(4, u"c"_s), u"250"_s);

    // A layer above it removed: names and base move up together.
    state.afterRemoval(0);
    base = base - 1;
    QCOMPARE(nameAt(0, u"a"_s), u"160"_s);
    QCOMPARE(nameAt(3, u"c"_s), u"250"_s);
    QCOMPARE(base, 3);
    QCOMPARE(files.size(), 5);
}

void TestLayerSelection::blend_sumsTheVisibleLayers()
{
    // The visibility box is the only selector (#881).
    const QList<bool> visible{ true, false, true };
    QCOMPARE(blendRows(visible), (QList<int>{ 0, 2 }));
    // Nothing shown: nothing to blend.
    QVERIFY(blendRows({ false, false }).isEmpty());
}

void TestLayerSelection::blink_cyclesTheVisibleLayers()
{
    const QList<bool> visible{ true, true, false, true, false };
    QCOMPARE(blinkRows(visible), (QList<int>{ 0, 1, 3 }));
}

void TestLayerSelection::blink_fewerThanTwoVisibleFallsBackToAll()
{
    // One visible layer is not a cycle: every layer is, as layers 0 and 1 were.
    QCOMPARE(blinkRows({ false, true, false }), (QList<int>{ 0, 1, 2 }));
    // A window with one layer has nothing to cycle.
    QCOMPARE(blinkRows({ true }).size(), 1);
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

void TestLayerSelection::saved_keepingOnlyOneLayerOnGivesThatLayerBack()
{
    // The panels end with the maximised panel's layer (row 2) as the one on screen, whatever
    // the user had ticked before they started.
    const QList<int> layers{ 7, 8, 9 };
    const QHash<int, bool> saved = savedKeepingOnly(layers, 2);
    QCOMPARE(visibilityFromSaved(layers, saved), (QList<bool>{ false, false, true }));
    // A layer that joined meanwhile counts as on, as for any saved visibility.
    QCOMPARE(visibilityFromSaved(QList<int>{ 7, 8, 9, 10 }, saved),
             (QList<bool>{ false, false, true, true }));
    // No such row: nothing stays on (the caller then keeps what the user had).
    QCOMPARE(visibilityFromSaved(layers, savedKeepingOnly(layers, -1)),
             (QList<bool>{ false, false, false }));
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
    // The blend image hides every layer actor; the set it sums must still come
    // from what the user had on, not from the actors, which are all off by then.
    const QHash<int, bool> saved{ { 1, true }, { 2, false }, { 3, true } };
    const QList<bool> user = visibilityFromSaved(QList<int>{ 1, 2, 3 }, saved);
    QCOMPARE(blendRows(user), (QList<int>{ 0, 2 }));
    QCOMPARE(blendRows(QList<bool>(3, false)), QList<int>());
}

void TestLayerSelection::compare_theSegmentFollowsTheSwitchThatIsOn()
{
    // Issue #860: Overlay is "none of the three".
    QCOMPARE(compareModeOf(false, false, false), CompareMode::Overlay);
    QCOMPARE(compareModeOf(true, false, false), CompareMode::Blend);
    QCOMPARE(compareModeOf(false, true, false), CompareMode::Swipe);
    QCOMPARE(compareModeOf(false, false, true), CompareMode::Step);
    // They exclude each other; if a state ever said two, the one that shows least wins.
    QCOMPARE(compareModeOf(true, true, true), CompareMode::Step);
    QCOMPARE(compareModeOf(true, true, false), CompareMode::Swipe);
}

void TestLayerSelection::compare_aSegmentTurnsOnlyItsOwnSwitch()
{
    for (CompareMode mode : { CompareMode::Overlay, CompareMode::Blend, CompareMode::Swipe,
                              CompareMode::Step }) {
        const CompareSwitches s = compareSwitchesFor(mode);
        // What the segment asks for reads back as the same segment.
        QCOMPARE(compareModeOf(s.blend, s.swipe, s.step), mode);
        QCOMPARE(int(s.blend) + int(s.swipe) + int(s.step), mode == CompareMode::Overlay ? 0 : 1);
    }
}

void TestLayerSelection::compare_blendComesBackWhenThePanelsEndAlone()
{
    // Issue #916: Blend was on, the panels started and turned it off; ending them gives it back.
    QVERIFY(blendReturnsAfterPanels(true, false, false, false, false, false, 3));
    // Blend was not on: nothing to give back.
    QVERIFY(!blendReturnsAfterPanels(false, false, false, false, false, false, 3));
    // Another way of showing several layers began as the panels ended: it keeps the window.
    QVERIFY(!blendReturnsAfterPanels(true, true, false, false, false, false, 3));
    QVERIFY(!blendReturnsAfterPanels(true, false, true, false, false, false, 3));
    QVERIFY(!blendReturnsAfterPanels(true, false, false, true, false, false, 3));
    // Blend asked for again by hand, or the panels are on again.
    QVERIFY(!blendReturnsAfterPanels(true, false, false, false, true, false, 3));
    QVERIFY(!blendReturnsAfterPanels(true, false, false, false, false, true, 3));
    // A sum of one layer is no blend: layers were removed meanwhile.
    QVERIFY(!blendReturnsAfterPanels(true, false, false, false, false, false, 1));
}
