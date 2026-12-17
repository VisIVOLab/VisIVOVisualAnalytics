// test_contour_sets.cpp
// See TestContourSets.h.

#include "TestContourSets.h"

#include "ContourSets.h"

#include <QTest>

namespace vc = visivo::contours;

using namespace Qt::StringLiterals;

namespace {

// Stand-ins for the layers' actors: only their addresses matter.
int actorA, actorB, actorC, fileSet1, fileSet2;

QVector<vc::LayerInfo> threeLayers()
{
    return { { &actorA, u"a.fits"_s, true },
             { &actorB, u"b.fits"_s, false },
             { &actorC, u"c.fits"_s, false } };
}

vc::SetInfo layerSet(const void *layer, const QString &label, bool visible = true)
{
    vc::SetInfo s;
    s.fromLayer = true;
    s.layerKey = layer;
    s.label = label;
    s.visible = visible;
    return s;
}

vc::SetInfo fileSet(const void *key, const QString &label, bool visible = true)
{
    vc::SetInfo s;
    s.setKey = key;
    s.label = label;
    s.visible = visible;
    return s;
}

}   // namespace

void TestContourSets::everyLayerIsListedMasterFirstAsThisImage()
{
    const auto targets = vc::contourTargets(threeLayers(), {}, false, false);
    QCOMPARE(targets.size(), 3);
    QCOMPARE(targets.at(0).label, u"This image"_s);
    QVERIFY(targets.at(0).master);
    QCOMPARE(targets.at(1).label, u"b.fits"_s);
    QCOMPARE(targets.at(2).label, u"c.fits"_s);
    for (int i = 0; i < 3; ++i)
        QCOMPARE(targets.at(i).layerRow, i);
}

void TestContourSets::aLayerWithoutASetIsStillListed()
{
    const auto targets = vc::contourTargets(threeLayers(), { layerSet(&actorC, u"c.fits"_s) },
                                            false, false);
    QVERIFY(!targets.at(1).hasSet);
    QCOMPARE(targets.at(1).setIndex, -1);
    QVERIFY(targets.at(2).hasSet);
    QCOMPARE(targets.at(2).setIndex, 0);
    // No set, nothing to call hidden.
    QCOMPARE(targets.at(1).label, u"b.fits"_s);
}

void TestContourSets::aLayerFindsItsSetByIdentityNotByRow()
{
    const QVector<vc::SetInfo> sets{ layerSet(&actorC, u"c"_s), layerSet(&actorB, u"b"_s) };
    QCOMPARE(vc::setOfLayer(sets, &actorB), 1);
    QCOMPARE(vc::setOfLayer(sets, &actorC), 0);
    QCOMPARE(vc::setOfLayer(sets, &actorA), -1);
    QCOMPARE(vc::setOfLayer(sets, nullptr), -1);
    // A file's set is no layer's, whatever its key.
    QCOMPARE(vc::setOfLayer({ fileSet(&actorB, u"f"_s) }, &actorB), -1);
}

void TestContourSets::filesFollowTheLayers()
{
    const QVector<vc::SetInfo> sets{ fileSet(&fileSet1, u"moment0.fits"_s),
                                     layerSet(&actorB, u"b"_s),
                                     fileSet(&fileSet2, u"cont.fits"_s) };
    const auto targets = vc::contourTargets(threeLayers(), sets, false, false);
    QCOMPARE(targets.size(), 5);
    QCOMPARE(int(targets.at(3).kind), int(vc::Target::Kind::File));
    QCOMPARE(targets.at(3).label, u"moment0.fits"_s);
    QCOMPARE(targets.at(3).setIndex, 0);
    QCOMPARE(targets.at(4).label, u"cont.fits"_s);
    QCOMPARE(targets.at(4).setIndex, 2);
    // The layer's set is on the layer's line, not listed again.
    QCOMPARE(targets.at(1).setIndex, 1);
}

void TestContourSets::aHiddenSetSaysSo()
{
    const QVector<vc::SetInfo> sets{ layerSet(&actorB, u"b"_s, false),
                                     fileSet(&fileSet1, u"f.fits"_s, false) };
    const auto targets = vc::contourTargets(threeLayers(), sets, false, false);
    QCOMPARE(targets.at(1).label, u"b.fits (hidden)"_s);
    QVERIFY(!targets.at(1).visible);
    QCOMPARE(targets.at(3).label, u"f.fits (hidden)"_s);
}

void TestContourSets::theMasterSetIsItsOwn()
{
    // Not started: nothing to delete, not hidden.
    auto targets = vc::contourTargets(threeLayers(), {}, false, false);
    QVERIFY(!targets.at(0).hasSet);
    QCOMPARE(targets.at(0).label, u"This image"_s);
    // Started and shown.
    targets = vc::contourTargets(threeLayers(), {}, true, true);
    QVERIFY(targets.at(0).hasSet);
    QVERIFY(targets.at(0).visible);
    QCOMPARE(targets.at(0).setIndex, -1);
    // Started, then hidden.
    targets = vc::contourTargets(threeLayers(), {}, true, false);
    QCOMPARE(targets.at(0).label, u"This image (hidden)"_s);
}

void TestContourSets::aRemovedLayerTakesItsSetOnly()
{
    const QVector<vc::SetInfo> sets{ layerSet(&actorB, u"b"_s), layerSet(&actorC, u"c"_s) };
    // b is gone: a and c are what is loaded.
    QCOMPARE(vc::staleSets(sets, { &actorA, &actorC }), QVector<int>({ 0 }));
    // Every layer above the master gone: highest index first.
    QCOMPARE(vc::staleSets(sets, { &actorA }), QVector<int>({ 1, 0 }));
    QVERIFY(vc::staleSets(sets, { &actorA, &actorB, &actorC }).isEmpty());
}

void TestContourSets::aFilesSetIsNeverStale()
{
    const QVector<vc::SetInfo> sets{ fileSet(&fileSet1, u"f"_s) };
    QVERIFY(vc::staleSets(sets, {}).isEmpty());
}

void TestContourSets::aSetWhoseLayerIsGoneIsStale()
{
    // The weak pointer reads null once the layer's actor is destroyed.
    const QVector<vc::SetInfo> sets{ layerSet(nullptr, u"gone"_s), layerSet(&actorB, u"b"_s) };
    QCOMPARE(vc::staleSets(sets, { &actorA, &actorB }), QVector<int>({ 0 }));
    // And it is not taken for a file's set in the box.
    const auto targets = vc::contourTargets(threeLayers(), sets, false, false);
    QCOMPARE(targets.size(), 3);
}

void TestContourSets::theBoxStaysOnWhatItStoodOn()
{
    const QVector<vc::SetInfo> sets{ fileSet(&fileSet1, u"f"_s) };
    const auto targets = vc::contourTargets(threeLayers(), sets, false, false);
    const int onFile = vc::targetOfKey(targets, &fileSet1);
    QCOMPARE(onFile, 3);
    // The layer list has layer 2 selected, but the box was on the file.
    QCOMPARE(vc::targetToShow(targets, onFile, 2), 3);
    QCOMPARE(vc::targetOfKey(targets, &actorB), 1);
}

void TestContourSets::theBoxFallsBackToTheSelectedLayer()
{
    const auto targets = vc::contourTargets(threeLayers(), {}, false, false);
    // What it stood on was deleted.
    QCOMPARE(vc::targetToShow(targets, vc::targetOfKey(targets, &fileSet1), 2), 2);
    // No selection either.
    QCOMPARE(vc::targetToShow(targets, -1, -1), 0);
    QCOMPARE(vc::targetToShow({}, -1, -1), -1);
    QCOMPARE(vc::targetOfLayerRow(targets, 1), 1);
    QCOMPARE(vc::targetOfLayerRow(targets, 7), -1);
}

void TestContourSets::rowsMovingKeepTheSetsWithTheirLayers()
{
    // b and c swap places in the layer list: the sets follow the layers.
    const QVector<vc::SetInfo> sets{ layerSet(&actorB, u"b"_s), layerSet(&actorC, u"c"_s, false) };
    const QVector<vc::LayerInfo> swapped{ { &actorA, u"a.fits"_s, true },
                                          { &actorC, u"c.fits"_s, false },
                                          { &actorB, u"b.fits"_s, false } };
    const auto targets = vc::contourTargets(swapped, sets, false, false);
    QCOMPARE(targets.at(1).name, u"c.fits"_s);
    QCOMPARE(targets.at(1).setIndex, 1);
    QVERIFY(!targets.at(1).visible);
    QCOMPARE(targets.at(2).name, u"b.fits"_s);
    QCOMPARE(targets.at(2).setIndex, 0);
    QVERIFY(targets.at(2).visible);
    // The box that stood on b follows it to row 2.
    QCOMPARE(vc::targetOfKey(targets, &actorB), 2);
}

// ── Cube window ──────────────────────────────────────────────────────────────

namespace {

int momentSet, velocitySet;

vc::ProductSetInfo productSet(const QString &id, const void *key, bool visible = true)
{
    return { id, key, visible };
}

}   // namespace

void TestContourSets::cubeListsTheSliceThenEveryMap()
{
    const QVector<vc::ProductInfo> maps{ { u"m0"_s, u"Moment 0"_s, true },
                                         { u"m1"_s, u"Moment 1"_s, true } };
    const auto targets = vc::cubeContourTargets(true, false, false, maps, {});
    QCOMPARE(targets.size(), 3);
    QCOMPARE(int(targets.at(0).kind), int(vc::Target::Kind::Slice));
    QVERIFY(targets.at(0).master);
    QCOMPARE(targets.at(0).label, u"2D Slice"_s);
    QCOMPARE(int(targets.at(1).kind), int(vc::Target::Kind::Product));
    QCOMPARE(targets.at(1).label, u"Moment 0"_s);
    QCOMPARE(targets.at(2).id, u"m1"_s);
}

void TestContourSets::cubeSliceIsListedOnlyWhenShownOrStarted()
{
    const QVector<vc::ProductInfo> maps{ { u"m0"_s, u"Moment 0"_s, true } };
    // Not on screen and never started: only the map.
    auto targets = vc::cubeContourTargets(false, false, false, maps, {});
    QCOMPARE(targets.size(), 1);
    QCOMPARE(int(targets.at(0).kind), int(vc::Target::Kind::Product));
    // Started, then its pane left the screen: still listed, so it can be deleted.
    targets = vc::cubeContourTargets(false, true, true, maps, {});
    QCOMPARE(targets.size(), 2);
    QVERIFY(targets.at(0).hasSet);
    QVERIFY(targets.at(0).visible);
    // Shown but not started: nothing to delete.
    targets = vc::cubeContourTargets(true, false, true, maps, {});
    QVERIFY(!targets.at(0).hasSet);
    QVERIFY(!targets.at(0).visible);
}

void TestContourSets::cubeMapWithoutASetIsStillListed()
{
    const QVector<vc::ProductInfo> maps{ { u"m0"_s, u"Moment 0"_s, true },
                                         { u"m1"_s, u"Moment 1"_s, true } };
    const auto targets = vc::cubeContourTargets(
            true, false, false, maps, { productSet(u"m1"_s, &velocitySet) });
    QVERIFY(!targets.at(1).hasSet);
    QCOMPARE(targets.at(1).setIndex, -1);
    QCOMPARE(targets.at(1).label, u"Moment 0"_s);
    QVERIFY(targets.at(2).hasSet);
    QCOMPARE(targets.at(2).setIndex, 0);
    QCOMPARE(targets.at(2).key, static_cast<const void *>(&velocitySet));
}

void TestContourSets::cubeChannelsPaneIsAMapLikeTheOthers()
{
    // While a map is the slice's backdrop the slice's channels sit in a pane of
    // their own; it is listed and keeps its own set, so Show Contours has a
    // source there.
    const QVector<vc::ProductInfo> maps{ { u"channels"_s, u"Channels"_s, true } };
    auto targets = vc::cubeContourTargets(false, false, false, maps, {});
    QCOMPARE(targets.size(), 1);
    QCOMPARE(targets.at(0).label, u"Channels"_s);
    targets = vc::cubeContourTargets(false, false, false, maps,
                                     { productSet(u"channels"_s, &momentSet) });
    QVERIFY(targets.at(0).hasSet);
    QCOMPARE(vc::targetOfProduct(targets, u"channels"_s), 0);
}

void TestContourSets::cubeSetsAreFoundByProductId()
{
    const QVector<vc::ProductSetInfo> sets{ productSet(u"m1"_s, &velocitySet),
                                            productSet(u"m0"_s, &momentSet) };
    QCOMPARE(vc::setOfProduct(sets, u"m0"_s), 1);
    QCOMPARE(vc::setOfProduct(sets, u"m1"_s), 0);
    QCOMPARE(vc::setOfProduct(sets, u"m2"_s), -1);
    QCOMPARE(vc::setOfProduct(sets, QString()), -1);
}

void TestContourSets::cubeHiddenAndOffScreenSetsSayso()
{
    const QVector<vc::ProductInfo> maps{ { u"m0"_s, u"Moment 0"_s, true },
                                         { u"m1"_s, u"Moment 1"_s, false } };
    const QVector<vc::ProductSetInfo> sets{ productSet(u"m0"_s, &momentSet, false),
                                            productSet(u"m1"_s, &velocitySet, true) };
    const auto targets = vc::cubeContourTargets(false, false, false, maps, sets);
    QCOMPARE(targets.at(0).label, u"Moment 0 (hidden)"_s);
    QCOMPARE(targets.at(1).label, u"Moment 1 (not on screen)"_s);
    // The name alone stays available for messages.
    QCOMPARE(targets.at(1).name, u"Moment 1"_s);
}

void TestContourSets::cubeRemovedMapTakesItsSetOnly()
{
    const QVector<vc::ProductSetInfo> sets{ productSet(u"m0"_s, &momentSet),
                                            productSet(u"m1"_s, &velocitySet) };
    QCOMPARE(vc::staleProductSets(sets, { u"m0"_s, u"m1"_s }), QVector<QString>());
    QCOMPARE(vc::staleProductSets(sets, { u"m1"_s }), QVector<QString>({ u"m0"_s }));
    QCOMPARE(vc::staleProductSets(sets, {}).size(), 2);
}

void TestContourSets::cubeBoxStaysOnItsSourceThenOnThePreferredMap()
{
    const QVector<vc::ProductInfo> maps{ { u"m0"_s, u"Moment 0"_s, true },
                                         { u"m1"_s, u"Moment 1"_s, true } };
    const auto targets = vc::cubeContourTargets(true, true, true, maps, {});
    // It stood on the second map: it stays there after the list was rebuilt.
    vc::Target before;
    before.kind = vc::Target::Kind::Product;
    before.id = u"m1"_s;
    const int stay = vc::cubeTargetOfSource(targets, before);
    QCOMPARE(stay, 2);
    QCOMPARE(vc::cubeTargetToShow(targets, stay, u"m0"_s), 2);
    // The slice is found by its kind, the map by its id.
    vc::Target slice;
    slice.kind = vc::Target::Kind::Slice;
    QCOMPARE(vc::cubeTargetOfSource(targets, slice), 0);
    // That map is gone: the active pane's map, else the first line.
    before.id = u"gone"_s;
    QCOMPARE(vc::cubeTargetOfSource(targets, before), -1);
    QCOMPARE(vc::cubeTargetToShow(targets, -1, u"m1"_s), 2);
    QCOMPARE(vc::cubeTargetToShow(targets, -1, QString()), 0);
    QCOMPARE(vc::cubeTargetToShow({}, -1, u"m1"_s), -1);
}

void TestContourSets::addedMapsAreListedAfterTheMapsWithTheirOwnKind()
{
    const QVector<vc::ProductInfo> maps{ { u"m0"_s, u"Moment 0"_s, true } };
    const QVector<vc::ProductInfo> added{ { u"hg"_s, u"hi-gal.fits"_s, true },
                                          { u"vla"_s, u"vla.fits"_s, true } };
    auto targets = vc::cubeContourTargets(true, false, false, maps, {});
    targets += vc::addedMapContourTargets(added, {});
    QCOMPARE(targets.size(), 4);   // slice, moment, two added maps
    QCOMPARE(targets.at(1).kind, vc::Target::Kind::Product);
    QCOMPARE(targets.at(2).kind, vc::Target::Kind::AddedMap);
    QCOMPARE(targets.at(2).id, u"hg"_s);
    QCOMPARE(targets.at(2).label, u"hi-gal.fits"_s);
    QCOMPARE(targets.at(3).kind, vc::Target::Kind::AddedMap);
    QVERIFY(!targets.at(2).hasSet);   // listed so that a set can be started from it
    QVERIFY(!targets.at(2).master);
}

void TestContourSets::addedMapSetsAreFoundByMapIdAndSayso()
{
    static int hgSet, vlaSet;
    const QVector<vc::ProductInfo> added{ { u"hg"_s, u"hi-gal.fits"_s, true },
                                          { u"vla"_s, u"vla.fits"_s, false } };
    const QVector<vc::ProductSetInfo> sets{ { u"hg"_s, &hgSet, true },
                                            { u"vla"_s, &vlaSet, false } };
    const auto targets = vc::addedMapContourTargets(added, sets);
    QCOMPARE(targets.size(), 2);
    QVERIFY(targets.at(0).hasSet);
    QVERIFY(targets.at(0).visible);
    QCOMPARE(targets.at(0).key, static_cast<const void *>(&hgSet));
    QCOMPARE(targets.at(0).setIndex, 0);
    // Hidden says so (it wins over "not on screen"), a shown set is plain.
    QCOMPARE(targets.at(1).label, u"vla.fits (hidden)"_s);
    QVERIFY(!targets.at(1).visible);
    // A visible set whose map no pane shows says that.
    const auto off = vc::addedMapContourTargets(
            { { u"hg"_s, u"hi-gal.fits"_s, false } }, { { u"hg"_s, &hgSet, true } });
    QCOMPARE(off.at(0).label, u"hi-gal.fits (not on screen)"_s);
}

void TestContourSets::addedMapIsNotAProductAndTheBoxFollowsIt()
{
    const QVector<vc::ProductInfo> maps{ { u"m0"_s, u"Moment 0"_s, true } };
    auto targets = vc::cubeContourTargets(true, false, false, maps, {});
    targets += vc::addedMapContourTargets({ { u"hg"_s, u"hi-gal.fits"_s, true } }, {});
    // It stood on the added map: it stays there after a rebuild.
    vc::Target before;
    before.kind = vc::Target::Kind::AddedMap;
    before.id = u"hg"_s;
    const int stay = vc::cubeTargetOfSource(targets, before);
    QCOMPARE(stay, 2);
    QCOMPARE(vc::cubeTargetToShow(targets, stay, u"m0"_s), 2);
    // The active pane is the added map's.
    QCOMPARE(vc::targetOfProduct(targets, u"hg"_s), 2);
    QCOMPARE(vc::cubeTargetToShow(targets, -1, u"hg"_s), 2);
    // Removed from the session: its line is gone and the box falls back.
    targets.removeLast();
    QCOMPARE(vc::cubeTargetOfSource(targets, before), -1);
    QCOMPARE(vc::cubeTargetToShow(targets, -1, u"hg"_s), 0);
}

void TestContourSets::pvIsListedWhileShownAfterTheMaps()
{
    const QVector<vc::ProductInfo> maps{ { u"m0"_s, u"Moment 0"_s, true } };
    auto targets = vc::cubeContourTargets(true, false, false, maps, {});
    targets += vc::pvContourTargets(u"pv"_s, true, true, false, false);
    QCOMPARE(targets.size(), 3);
    const vc::Target &pv = targets.at(2);
    QCOMPARE(pv.kind, vc::Target::Kind::Pv);
    QCOMPARE(pv.id, u"pv"_s);
    QCOMPARE(pv.label, u"PV diagram"_s);
    QVERIFY(!pv.hasSet);
    QVERIFY(!pv.visible);
    QVERIFY(!pv.master);
}

void TestContourSets::pvWithASetStaysListedOffScreenAndHidden()
{
    // Its pane was given to another view: the set exists but is not on screen.
    auto off = vc::pvContourTargets(u"pv"_s, true, false, true, true);
    QCOMPARE(off.size(), 1);
    QCOMPARE(off.at(0).label, u"PV diagram (not on screen)"_s);
    QVERIFY(off.at(0).hasSet);
    QVERIFY(off.at(0).visible);
    // Hidden says so, whether it is on screen or not.
    const auto hidden = vc::pvContourTargets(u"pv"_s, true, true, true, false);
    QCOMPARE(hidden.at(0).label, u"PV diagram (hidden)"_s);
    QVERIFY(!hidden.at(0).visible);
    QVERIFY(hidden.at(0).hasSet);
    const auto hiddenOff = vc::pvContourTargets(u"pv"_s, true, false, true, false);
    QCOMPARE(hiddenOff.at(0).label, u"PV diagram (hidden)"_s);
}

void TestContourSets::pvIsNotListedWhenGoneOrNeverStarted()
{
    // The diagram was removed: its set went with it, so nothing is listed.
    QVERIFY(vc::pvContourTargets(u"pv"_s, false, false, true, true).isEmpty());
    QVERIFY(vc::pvContourTargets(u"pv"_s, false, true, false, false).isEmpty());
    // Not on screen and no set to edit: nothing to choose.
    QVERIFY(vc::pvContourTargets(u"pv"_s, true, false, false, false).isEmpty());
    // No id, no source.
    QVERIFY(vc::pvContourTargets(QString(), true, true, false, false).isEmpty());
}

void TestContourSets::pvBoxStaysOnTheDiagramAndFollowsTheActivePane()
{
    const QVector<vc::ProductInfo> maps{ { u"m0"_s, u"Moment 0"_s, true } };
    auto targets = vc::cubeContourTargets(true, false, false, maps, {});
    targets += vc::pvContourTargets(u"pv"_s, true, true, true, true);
    // It stood on the diagram: it stays there after the list was rebuilt.
    vc::Target before;
    before.kind = vc::Target::Kind::Pv;
    before.id = u"pv"_s;
    const int stay = vc::cubeTargetOfSource(targets, before);
    QCOMPARE(stay, 2);
    QCOMPARE(vc::cubeTargetToShow(targets, stay, u"m0"_s), 2);
    // The diagram is the pane being worked in.
    QCOMPARE(vc::targetOfProduct(targets, u"pv"_s), 2);
    QCOMPARE(vc::cubeTargetToShow(targets, -1, u"pv"_s), 2);
    // A map and the diagram never answer to each other's id.
    QCOMPARE(vc::targetOfProduct(targets, u"m0"_s), 1);
    // A recomputed diagram (same id) is still found; a removed one is not.
    QCOMPARE(vc::cubeTargetOfSource(targets, before), 2);
    targets.removeLast();
    QCOMPARE(vc::cubeTargetOfSource(targets, before), -1);
}

void TestContourSets::showContoursStartsTheSourceInUseBeforeTurningOff()
{
    using P = vc::ShowContoursPress;
    // The tool is off: the press turns it on, whatever the source.
    QCOMPARE(vc::showContoursPress(false, true, false), P::TurnOn);
    QCOMPARE(vc::showContoursPress(false, false, false), P::TurnOn);
    // On, the slice's set shown, a map pane in use without a set: its set starts,
    // the tool stays on (the first press used to hide the slice's set).
    QCOMPARE(vc::showContoursPress(true, true, false), P::StartSource);
    // On and the source in use is shown: the press turns the tool off.
    QCOMPARE(vc::showContoursPress(true, true, true), P::TurnOff);
    // On with nothing to start (a 3-D pane only): the press turns it off.
    QCOMPARE(vc::showContoursPress(true, false, false), P::TurnOff);
}

void TestContourSets::showContoursGoesOffOnlyWithItsLastSetAndNotOverASourceBeingSetUp()
{
    using K = vc::Target::Kind;
    vc::Target slice;
    slice.kind = K::Slice;
    vc::Target map;
    map.kind = K::Product;
    map.id = u"m0"_s;

    // Sets are left (hidden ones count): the tool stays.
    QCOMPARE(vc::contoursToolGoesOffAfterRemoval(1, &slice, K::Product, u"m1"_s), false);
    // The last set went, the box is on the very line that was removed: off, with its block.
    QCOMPARE(vc::contoursToolGoesOffAfterRemoval(0, &slice, K::Slice, QString()), true);
    // An empty box: nothing to configure, off.
    QCOMPARE(vc::contoursToolGoesOffAfterRemoval(0, nullptr, K::Product, u"m1"_s), true);
    // The last set went from a map that was closed while the box sits on another source that
    // has no set yet: the user is setting it up, the block stays.
    QCOMPARE(vc::contoursToolGoesOffAfterRemoval(0, &map, K::Product, u"m1"_s), false);
    // Same id, different kind (the PV diagram and a map share the product-id space): not it.
    QCOMPARE(vc::contoursToolGoesOffAfterRemoval(0, &map, K::Pv, u"m0"_s), false);
    QCOMPARE(vc::contoursToolGoesOffAfterRemoval(0, &map, K::Product, u"m0"_s), true);
}
