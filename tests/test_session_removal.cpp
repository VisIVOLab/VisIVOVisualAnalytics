// test_session_removal.cpp
// What a request to remove products from Session Data comes to: which of them
// can go, what has to be asked first, and which file is a temporary one to
// delete. A permanent copy the user saved must never be a candidate.

#include "TestSessionRemoval.h"

#include "SessionRemoval.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

namespace {

AnalysisProduct product(const QString &id, const QString &label = QString(),
                        const QStringList &dependsOn = {})
{
    AnalysisProduct p;
    p.productId = id;
    p.label = label.isEmpty() ? id : label;
    p.kind = u"moment"_s;
    p.dependsOn = dependsOn;
    return p;
}

AnalysisProduct saved(const QString &id, const QStringList &dependsOn = {})
{
    AnalysisProduct p = product(id, QString(), dependsOn);
    p.params.insert(u"Storage"_s, u"Workspace Exports"_s);
    return p;
}

bool touch(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write("x") == 1;
}

} // namespace

void TestSessionRemoval::savedPermanently_onlyAWorkspaceExportCounts()
{
    AnalysisProduct p = product(u"a"_s);
    QVERIFY(!visivo::removal::savedPermanently(p));   // held in memory only
    p.params.insert(u"Storage"_s, u"temporary file on the backend, export to keep it"_s);
    QVERIFY(!visivo::removal::savedPermanently(p));
    p.params.insert(u"Storage"_s, u"kept in the session cache"_s);
    QVERIFY(!visivo::removal::savedPermanently(p));   // unknown wording: ask
    p.params.insert(u"Storage"_s, u"Workspace Exports"_s);
    QVERIFY(visivo::removal::savedPermanently(p));
}

void TestSessionRemoval::rowOfIdentity_followsTheLayerNotTheRow()
{
    int a = 0, b = 0, c = 0;   // three layers' identities
    const void *none = nullptr;
    QList<const void *> rows{ &a, &b, &c };
    QCOMPARE(visivo::removal::rowOfIdentity(rows, &b), 1);
    QCOMPARE(visivo::removal::rowOfIdentity(rows, none), -1);

    // A tool run twice: two layers, one name. Each product keeps the identity
    // of ITS layer, so removing the newer one removes row 2, not the older row 1.
    const void *olderProduct = &b, *newerProduct = &c;
    QCOMPARE(visivo::removal::rowOfIdentity(rows, newerProduct), 2);
    rows.removeAt(visivo::removal::rowOfIdentity(rows, newerProduct));
    QCOMPARE(rows, (QList<const void *>{ &a, &b }));
    QCOMPARE(visivo::removal::rowOfIdentity(rows, olderProduct), 1);   // untouched
    QCOMPARE(visivo::removal::rowOfIdentity(rows, newerProduct), -1);  // gone

    // Reordered by drag and drop: the row moves, the identity does not.
    rows.move(1, 0);
    QCOMPARE(visivo::removal::rowOfIdentity(rows, olderProduct), 0);
}

void TestSessionRemoval::aQueuedRemoval_isLookedUpAgainWhenItRuns()
{
    int a = 0, b = 0, c = 0;
    QList<const void *> rows{ &a, &b, &c };
    // Two Delete presses land before the first request runs: both carry the
    // identity of the layer that was current, not its row.
    const void *current = &b;
    const QList<const void *> queued{ current, current };
    int removals = 0;
    for (const void *identity : queued) {
        const int row = visivo::removal::rowOfIdentity(rows, identity);
        if (row < 0)
            continue;   // already gone: the neighbour is not taken instead
        rows.removeAt(row);
        ++removals;
    }
    QCOMPARE(removals, 1);
    QCOMPARE(rows, (QList<const void *>{ &a, &c }));
}

void TestSessionRemoval::plan_dropsUnknownAndRepeatedIds()
{
    const QList<AnalysisProduct> all{ product(u"a"_s), product(u"b"_s) };
    const auto plan = visivo::removal::planRemoval(
            all, { u"b"_s, u"ghost"_s, u"a"_s, u"b"_s });
    QCOMPARE(plan.ids, (QStringList{ u"b"_s, u"a"_s }));   // the order asked, once each
    QCOMPARE(plan.unsaved, plan.ids);
    QVERIFY(plan.refused.isEmpty());
}

void TestSessionRemoval::plan_aRunningOrLiveProductStays()
{
    AnalysisProduct running = product(u"r"_s, u"Moment 0"_s);
    running.status = u"running"_s;
    AnalysisProduct live = product(u"l"_s, u"Spectrum (live)"_s);
    live.status = u"live"_s;
    const auto plan = visivo::removal::planRemoval(
            { running, live, product(u"ok"_s) }, { u"r"_s, u"l"_s, u"ok"_s });
    QCOMPARE(plan.ids, (QStringList{ u"ok"_s }));
    QCOMPARE(plan.refused.size(), 2);
    QVERIFY(plan.refused.at(0).startsWith(u"Moment 0: "_s));
    QVERIFY(plan.refused.at(1).contains(u"live preview"_s));
}

void TestSessionRemoval::plan_aToolThatNamesItselfRunningInItsParametersStays()
{
    // The baseline registers its row when it starts and only sets the status
    // when it is done: its parameters are what say it is running.
    AnalysisProduct baseline = product(u"base"_s, u"Baseline-subtracted cube"_s);
    baseline.params.insert(u"Status"_s, u"running…"_s);
    const auto plan = visivo::removal::planRemoval({ baseline }, { u"base"_s });
    QVERIFY(plan.ids.isEmpty());
    QCOMPARE(plan.refused.size(), 1);
}

void TestSessionRemoval::plan_theWindowCanRefuseAProduct()
{
    const auto refuse = [](const AnalysisProduct &p) {
        return p.productId == u"master"_s ? u"it is the image the window opened on"_s : QString();
    };
    const auto plan = visivo::removal::planRemoval(
            { product(u"master"_s, u"Layer 1"_s), product(u"x"_s) }, { u"master"_s, u"x"_s },
            refuse);
    QCOMPARE(plan.ids, (QStringList{ u"x"_s }));
    QCOMPARE(plan.refused, (QStringList{ u"Layer 1: it is the image the window opened on"_s }));
}

void TestSessionRemoval::plan_listsWhatWasMadeFromTheProductsThatGo()
{
    // c is made from b, b from a: asking for a reaches both, however far down.
    const QList<AnalysisProduct> all{ product(u"a"_s), product(u"b"_s, {}, { u"a"_s }),
                                      product(u"c"_s, {}, { u"b"_s }), product(u"other"_s) };
    const auto plan = visivo::removal::planRemoval(all, { u"a"_s });
    QCOMPARE(plan.ids, (QStringList{ u"a"_s }));
    QCOMPARE(plan.dependants.size(), 2);
    QVERIFY(plan.dependants.contains(u"b"_s));
    QVERIFY(plan.dependants.contains(u"c"_s));
    QVERIFY(!plan.dependants.contains(u"other"_s));
    QVERIFY(plan.needsConfirmation());
}

void TestSessionRemoval::plan_aDependantAskedForIsNotListedTwice()
{
    const QList<AnalysisProduct> all{ product(u"a"_s), product(u"b"_s, {}, { u"a"_s }) };
    const auto plan = visivo::removal::planRemoval(all, { u"a"_s, u"b"_s });
    QCOMPARE(plan.ids, (QStringList{ u"a"_s, u"b"_s }));
    QVERIFY(plan.dependants.isEmpty());
}

void TestSessionRemoval::plan_aDependantThatCannotGoIsLeftOut()
{
    AnalysisProduct busy = product(u"b"_s, {}, { u"a"_s });
    busy.status = u"running"_s;
    const auto plan = visivo::removal::planRemoval(
            { saved(u"a"_s), busy, product(u"c"_s, {}, { u"b"_s }) }, { u"a"_s });
    QVERIFY(plan.dependants.isEmpty());   // and c, behind it, is not reached either
}

void TestSessionRemoval::settle_whatWasShownGoesWhenNothingChanged()
{
    const QList<AnalysisProduct> all{ product(u"a"_s), product(u"b"_s, {}, { u"a"_s }) };
    const QStringList asked{ u"a"_s };
    const auto shown = visivo::removal::planRemoval(all, asked);
    const auto prints = visivo::removal::printsOf(all, shown.ids + shown.dependants);
    auto settled = visivo::removal::settleAfterQuestion(all, asked, shown, prints, true);
    QCOMPARE(settled.ids, (QStringList{ u"a"_s, u"b"_s }));
    QVERIFY(!settled.askAgain);
    settled = visivo::removal::settleAfterQuestion(all, asked, shown, prints, false);
    QCOMPARE(settled.ids, (QStringList{ u"a"_s }));
}

void TestSessionRemoval::settle_aProductThatBecameBusyOrWasReplacedStays()
{
    const QList<AnalysisProduct> all{ product(u"a"_s), product(u"b"_s), product(u"c"_s),
                                      product(u"d"_s, {}, { u"a"_s }) };
    const QStringList asked{ u"a"_s, u"b"_s, u"c"_s };
    const auto shown = visivo::removal::planRemoval(all, asked);
    const auto prints = visivo::removal::printsOf(all, shown.ids + shown.dependants);

    QList<AnalysisProduct> now = all;
    now[0].status = u"running"_s;                               // a started running
    now[1].taskId = u"another-task"_s;                           // b was replaced
    now.removeAt(2);                                             // c is gone already
    const auto settled = visivo::removal::settleAfterQuestion(now, asked, shown, prints, true);
    QVERIFY(settled.ids.isEmpty());
    // d was made from a, which stays: it does not go alone.
    QVERIFY(!settled.askAgain);

    QList<AnalysisProduct> replaced = all;
    replaced[1].params.insert(u"Storage"_s, u"Workspace Exports"_s);   // b is another recipe now
    const auto partly = visivo::removal::settleAfterQuestion(replaced, asked, shown, prints, true);
    QCOMPARE(partly.ids, (QStringList{ u"a"_s, u"c"_s, u"d"_s }));
}

void TestSessionRemoval::settle_aRewrittenOrReRegisteredProductStays()
{
    // The registry bumps a product's generation on every registration and content change
    // (a new result view, a re-registration with the same metadata): the snapshot taken
    // before the question no longer matches, so it is not removed against what was shown.
    QList<AnalysisProduct> all{ product(u"a"_s), product(u"b"_s) };
    all[0].generation = 3;
    all[1].generation = 4;
    const QStringList asked{ u"a"_s, u"b"_s };
    const auto shown = visivo::removal::planRemoval(all, asked);
    const auto prints = visivo::removal::printsOf(all, shown.ids + shown.dependants);
    QList<AnalysisProduct> now = all;
    now[0].generation = 7;                                       // same metadata, rewritten
    const auto settled = visivo::removal::settleAfterQuestion(now, asked, shown, prints, true);
    QCOMPARE(settled.ids, (QStringList{ u"b"_s }));
}

void TestSessionRemoval::settle_aProductNotShownStays()
{
    // m was running when asked about (refused); it has finished since.
    AnalysisProduct busy = product(u"m"_s);
    busy.status = u"running"_s;
    const QList<AnalysisProduct> before{ product(u"a"_s), busy };
    const QStringList asked{ u"a"_s, u"m"_s };
    const auto shown = visivo::removal::planRemoval(before, asked);
    QCOMPARE(shown.ids, (QStringList{ u"a"_s }));
    const auto prints = visivo::removal::printsOf(before, shown.ids);
    const QList<AnalysisProduct> now{ product(u"a"_s), product(u"m"_s) };
    const auto settled = visivo::removal::settleAfterQuestion(now, asked, shown, prints, false);
    QCOMPARE(settled.ids, (QStringList{ u"a"_s }));
}

void TestSessionRemoval::settle_aNewDependantIsAskedAboutOrLeftAlone()
{
    const QList<AnalysisProduct> before{ product(u"a"_s), product(u"b"_s, {}, { u"a"_s }) };
    const QStringList asked{ u"a"_s };
    const auto shown = visivo::removal::planRemoval(before, asked);
    const auto prints = visivo::removal::printsOf(before, shown.ids + shown.dependants);
    QList<AnalysisProduct> now = before;
    now << product(u"late"_s, {}, { u"b"_s });   // made from b while the question was open

    // "With what was made from them": not removed unseen, asked again.
    auto settled = visivo::removal::settleAfterQuestion(now, asked, shown, prints, true);
    QVERIFY(settled.askAgain);
    QVERIFY(!settled.ids.contains(u"late"_s));
    // "Only these": only a, as listed; nothing to ask.
    settled = visivo::removal::settleAfterQuestion(now, asked, shown, prints, false);
    QVERIFY(!settled.askAgain);
    QCOMPARE(settled.ids, (QStringList{ u"a"_s }));
    // A new product made from nothing that goes asks nothing.
    now.last().dependsOn = { u"other"_s };
    now << product(u"other"_s);
    settled = visivo::removal::settleAfterQuestion(now, asked, shown, prints, true);
    QVERIFY(!settled.askAgain);
    QCOMPARE(settled.ids, (QStringList{ u"a"_s, u"b"_s }));
}

void TestSessionRemoval::confirmation_onlyWhenSomethingWouldBeLost()
{
    // A permanent copy on disk, nothing made from it: nothing to ask.
    auto plan = visivo::removal::planRemoval({ saved(u"a"_s) }, { u"a"_s });
    QVERIFY(!plan.needsConfirmation());
    QVERIFY(visivo::removal::confirmationText({ saved(u"a"_s) }, plan).isEmpty());

    // The same with something made from it: asked.
    plan = visivo::removal::planRemoval({ saved(u"a"_s), saved(u"b"_s, { u"a"_s }) }, { u"a"_s });
    QVERIFY(plan.needsConfirmation());

    // Held only in memory: asked.
    plan = visivo::removal::planRemoval({ product(u"m"_s) }, { u"m"_s });
    QVERIFY(plan.needsConfirmation());
}

void TestSessionRemoval::confirmationText_namesTheProductsAndWhatWasMadeFromThem()
{
    const QList<AnalysisProduct> all{ product(u"m"_s, u"Moment 0"_s),
                                      product(u"r"_s, u"Residual"_s, { u"m"_s }) };
    auto plan = visivo::removal::planRemoval(all, { u"m"_s });
    const QString one = visivo::removal::confirmationText(all, plan);
    QVERIFY(one.contains(u"“Moment 0”"_s));
    QVERIFY(one.contains(u"permanent copy"_s));
    QVERIFY(one.contains(u"“Residual”"_s));

    const QList<AnalysisProduct> two{ product(u"a"_s), product(u"b"_s) };
    plan = visivo::removal::planRemoval(two, { u"a"_s, u"b"_s });
    QVERIFY(visivo::removal::confirmationText(two, plan).contains(u"Remove 2 items"_s));
}

void TestSessionRemoval::layerRowState_followsTheLayersBelowTheRemovedOne()
{
    QHash<int, QString> byRow{ { 0, u"I"_s }, { 1, u"Q"_s }, { 2, u"U"_s }, { 4, u"V"_s } };
    const QHash<int, QString> after = visivo::removal::shiftedAfterRemoval(byRow, 1);
    // The removed row's entry is gone, the one above stays, those below move up.
    QCOMPARE(after.size(), 3);
    QCOMPARE(after.value(0), u"I"_s);
    QCOMPARE(after.value(1), u"U"_s);
    QCOMPARE(after.value(3), u"V"_s);
    QVERIFY(!after.contains(2));
    QVERIFY(!after.contains(4));
    // A row with no entry only moves the ones below it.
    QCOMPARE(visivo::removal::shiftedAfterRemoval(byRow, 3).value(3), u"V"_s);
    QVERIFY(visivo::removal::shiftedAfterRemoval(QHash<int, QString>{}, 0).isEmpty());
}

void TestSessionRemoval::replacementMaster_theNextUsableLayerThenTheNearestBefore()
{
    const auto all = [](int) { return true; };
    // The layer after the master takes its place.
    QCOMPARE(visivo::removal::replacementMasterRow(0, 3, all), 1);
    QCOMPARE(visivo::removal::replacementMasterRow(1, 3, all), 2);
    // The master is the last row: the one before it.
    QCOMPARE(visivo::removal::replacementMasterRow(2, 3, all), 1);
    // A derived map (not usable) is passed over, after then before.
    const auto notRow1 = [](int row) { return row != 1; };
    QCOMPARE(visivo::removal::replacementMasterRow(0, 3, notRow1), 2);
    QCOMPARE(visivo::removal::replacementMasterRow(2, 3, notRow1), 0);
    // Nothing else, or nothing usable: no replacement.
    QCOMPARE(visivo::removal::replacementMasterRow(0, 1, all), -1);
    QCOMPARE(visivo::removal::replacementMasterRow(1, 3, [](int row) { return row == 1; }), -1);
}

void TestSessionRemoval::rebuildPlan_countsWhatIsAddedAgainAndNotACopyOfTheNewBase()
{
    using visivo::removal::LayerEntry;
    // Master A; B takes its place; a second copy of B, a derived map, C.
    const QList<LayerEntry> layers{ { u"/d/a.fits"_s, u"A"_s, true },
                                    { u"/d/b.fits"_s, u"B"_s, true },
                                    { u"/d/b.fits"_s, u"B copy"_s, true },
                                    { QString(), u"Moment 0"_s, false },
                                    { u"/d/c.fits"_s, u"C"_s, true } };
    const auto plan = visivo::removal::rebuildPlan(layers, 0, 1);
    // What the confirmation counts is what is added: C only.
    QCOMPARE(plan.paths, QStringList{ u"/d/c.fits"_s });
    QCOMPARE(plan.labels, QStringList{ u"C"_s });
    QCOMPARE(plan.duplicates, 1);
    QCOMPARE(plan.derived, 1);
    // A master in the middle: the others keep their order.
    const auto mid = visivo::removal::rebuildPlan(layers, 4, 0);
    QCOMPARE(mid.paths, (QStringList{ u"/d/b.fits"_s, u"/d/b.fits"_s }));
    QCOMPARE(mid.duplicates, 0);
    // No new base: nothing planned.
    QVERIFY(visivo::removal::rebuildPlan(layers, 0, -1).paths.isEmpty());
}

namespace {
visivo::removal::LayerDisplay display(const QString &name, const QString &map, double opacity)
{
    visivo::removal::LayerDisplay d;
    d.valid = true;
    d.name = name;
    d.colourMap = map;
    d.mode = 1;   // log
    d.lo = 0.5;
    d.hi = 40.0;
    d.opacity = opacity;
    return d;
}
}   // namespace

void TestSessionRemoval::rebuildPlan_carriesTheDisplayOfEachLayerAndOfTheNewBase()
{
    using visivo::removal::LayerEntry;
    // The base goes; B (the second layer) becomes the base; C stays a layer. Each
    // keeps what the user set: the name, colour map, stretch, range and opacity.
    LayerEntry a{ u"/d/a.fits"_s, u"A"_s, true, false, display(u"A"_s, u"Gray"_s, 1.0) };
    LayerEntry b{ u"/d/b.fits"_s, u"HI"_s, true, false, display(u"HI"_s, u"Viridis"_s, 0.6) };
    LayerEntry c{ u"/d/c.fits"_s, u"Dust"_s, true, false, display(u"Dust"_s, u"Inferno"_s, 0.35) };
    const auto plan = visivo::removal::rebuildPlan({ a, b, c }, 0, 1);
    // The new base: B's settings, not the removed one's, not the next layer's.
    QVERIFY(plan.base.valid);
    QCOMPARE(plan.base.name, u"HI"_s);
    QCOMPARE(plan.base.colourMap, u"Viridis"_s);
    QCOMPARE(plan.base.opacity, 0.6);
    QCOMPARE(plan.base.mode, 1);
    QCOMPARE(plan.base.lo, 0.5);
    QCOMPARE(plan.base.hi, 40.0);
    // The layer put back, with the settings it had; parallel to the paths.
    QCOMPARE(plan.paths, QStringList{ u"/d/c.fits"_s });
    QCOMPARE(plan.displays.size(), plan.paths.size());
    QCOMPARE(plan.displays.first().colourMap, u"Inferno"_s);
    QCOMPARE(plan.displays.first().opacity, 0.35);
    // A copy of the new base's own file is not added, and takes no settings slot.
    LayerEntry copy{ u"/d/b.fits"_s, u"HI copy"_s, true, false, display(u"HI copy"_s, u"Gray"_s, 1.0) };
    const auto withCopy = visivo::removal::rebuildPlan({ a, b, copy, c }, 0, 1);
    QCOMPARE(withCopy.displays.size(), withCopy.paths.size());
    QCOMPARE(withCopy.displays.first().name, u"Dust"_s);
}

void TestSessionRemoval::rebuildPlan_aCubeLayerComesBackAsALayerNeverAsTheBase()
{
    using visivo::removal::LayerEntry;
    // A cube added as a layer is a file that loads again as a layer; the window
    // chooses its new base among the layers that are not cubes, so that it is not
    // opened as a cube window.
    LayerEntry a{ u"/d/a.fits"_s, u"A"_s, true, false, {} };
    LayerEntry cube{ u"/d/cube.fits"_s, u"Cube"_s, true, true, {} };
    LayerEntry image{ u"/d/b.fits"_s, u"B"_s, true, false, {} };
    const QList<LayerEntry> layers{ a, cube, image };
    const auto usable = [&layers](int row) {
        return layers.at(row).isFile && !layers.at(row).isCube;
    };
    // Removing the base: the cube is skipped, the image takes the place.
    const int next = visivo::removal::replacementMasterRow(0, layers.size(), usable);
    QCOMPARE(next, 2);
    // …and the cube is one of the layers put back.
    const auto plan = visivo::removal::rebuildPlan(layers, 0, next);
    QCOMPARE(plan.paths, QStringList{ u"/d/cube.fits"_s });
    // Only cubes left: nothing can take the base.
    const QList<LayerEntry> onlyCubes{ a, cube };
    QCOMPARE(visivo::removal::replacementMasterRow(
                     0, onlyCubes.size(),
                     [&onlyCubes](int row) { return onlyCubes.at(row).isFile && !onlyCubes.at(row).isCube; }),
             -1);
}

void TestSessionRemoval::handover_closesTheSourceOnlyWhenEverythingMoved()
{
    using visivo::removal::Handover;
    // Regions and layers both to move: waits for both.
    Handover both(true, true);
    QCOMPARE(both.state(), Handover::State::Waiting);
    both.regionsDone(true);
    QCOMPARE(both.state(), Handover::State::Waiting);
    both.layersDone(true);
    QCOMPARE(both.state(), Handover::State::Complete);
    // Nothing to wait for on the layer side.
    Handover regionsOnly(true, false);
    regionsOnly.regionsDone(true);
    QCOMPARE(regionsOnly.state(), Handover::State::Complete);
    // A failed part fails the lot at once, even with the other still pending,
    // and a later success does not undo it.
    Handover failing(true, true);
    failing.layersDone(false);
    QCOMPARE(failing.state(), Handover::State::Failed);
    failing.regionsDone(true);
    QCOMPARE(failing.state(), Handover::State::Failed);
}

void TestSessionRemoval::temporaryFile_onlyATemporaryOneUnderTheTempRoot()
{
    QTemporaryDir root;
    QTemporaryDir elsewhere;
    QVERIFY(root.isValid() && elsewhere.isValid());
    const QString inTemp = root.path() + u"/baseline.fits"_s;
    const QString outside = elsewhere.path() + u"/mine.fits"_s;
    QVERIFY(touch(inTemp));
    QVERIFY(touch(outside));

    AnalysisProduct p = product(u"b"_s);
    p.params.insert(u"Output path"_s, inTemp);
    p.params.insert(u"Storage"_s, u"temporary file on the backend, export to keep it"_s);
    QCOMPARE(visivo::removal::temporaryFileToDelete(p, root.path()),
             QFileInfo(inTemp).canonicalFilePath());

    // The same file, once the product says it is kept: never a candidate.
    AnalysisProduct kept = p;
    kept.params.insert(u"Storage"_s, u"Workspace Exports"_s);
    QVERIFY(visivo::removal::temporaryFileToDelete(kept, root.path()).isEmpty());

    // A temporary product whose path is a user's file elsewhere: left alone.
    AnalysisProduct stray = p;
    stray.params.insert(u"Output path"_s, outside);
    QVERIFY(visivo::removal::temporaryFileToDelete(stray, root.path()).isEmpty());

    // Gone already, or no path, or no storage note: nothing to delete.
    AnalysisProduct gone = p;
    gone.params.insert(u"Output path"_s, root.path() + u"/missing.fits"_s);
    QVERIFY(visivo::removal::temporaryFileToDelete(gone, root.path()).isEmpty());
    QVERIFY(visivo::removal::temporaryFileToDelete(product(u"n"_s), root.path()).isEmpty());
}
