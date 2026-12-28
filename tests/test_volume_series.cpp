// test_volume_series.cpp
// Unit tests for VolumeSeries (issue #586): the client side of a PLUTO run's
// timeline in the cube window. The stepping rules it shares with the particle
// window's timeline are SnapshotTimelineSteps.h.

#include "TestVolumeSeries.h"
#include "DatasetUsers.h"
#include "SnapshotTimelineSteps.h"
#include "VolumeSeries.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include <cmath>

using namespace Qt::StringLiterals;
namespace vs = visivo::volseries;
namespace Steps = SnapshotTimelineSteps;

namespace {

/// What the route answers for a run of @p n outputs numbered from @p first,
/// time 100 * number, the open one at @p index.
QJsonObject reply(int n, int first, int index, bool withTimes = true)
{
    QJsonArray paths, numbers, times;
    for (int k = 0; k < n; ++k) {
        paths.append(u"/run/data.%1.dbl::pluto-var=rho"_s.arg(first + k, 4, 10, QChar(u'0')));
        numbers.append(first + k);
        times.append(100.0 * (first + k));
    }
    QJsonObject o{ { u"valid"_s, true }, { u"kind"_s, u"pluto"_s }, { u"paths"_s, paths },
                   { u"numbers"_s, numbers }, { u"time_unit"_s, u"code"_s },
                   { u"index"_s, index }, { u"count"_s, n } };
    if (withTimes)
        o.insert(u"times"_s, times);
    return o;
}

visivo::units::PhysicalUnits physical()
{
    visivo::units::PhysicalUnits u;
    u.columns.insert(visivo::units::timeColumn(), { 2.0, u"s"_s, u"definitions"_s });
    return u;
}

}   // namespace

void TestVolumeSeries::reply_ofAPlutoRun_carriesTheTimesAndTheOpenOutput()
{
    const vs::Series s = vs::parse(reply(7, 61, 2));
    QVERIFY(s.valid);
    QCOMPARE(s.kind, u"pluto"_s);
    QCOMPARE(s.paths.size(), 7);
    QCOMPARE(s.numbers.first(), 61);
    QCOMPARE(s.index, 2);
    QCOMPARE(s.count, 7);
    QCOMPARE(s.times.at(2), 6300.0);
    QVERIFY(vs::hasTimeline(s));
}

void TestVolumeSeries::reply_withoutTimes_hasUnknownTimes()
{
    const vs::Series s = vs::parse(reply(3, 0, 0, /*withTimes=*/false));
    QVERIFY(s.valid);
    QCOMPARE(s.times.size(), 3);
    for (double t : s.times)
        QVERIFY(std::isnan(t));
    // A null among the times (an output of a series by file name) is unknown too.
    QJsonObject o = reply(2, 0, 0);
    o.insert(u"times"_s, QJsonArray{ QJsonValue(QJsonValue::Null), 5.0 });
    const vs::Series withNull = vs::parse(o);
    QVERIFY(std::isnan(withNull.times.at(0)));
    QCOMPARE(withNull.times.at(1), 5.0);
}

void TestVolumeSeries::reply_thatDoesNotLineUp_isNoSeries()
{
    QJsonObject o = reply(3, 0, 1);
    o.insert(u"numbers"_s, QJsonArray{ 0, 1 });   // two numbers for three paths
    QVERIFY(!vs::parse(o).valid);
    o = reply(3, 0, 5);                           // the open output is not in the list
    QVERIFY(!vs::parse(o).valid);
    o = reply(3, 0, 1);
    o.insert(u"valid"_s, false);
    QVERIFY(!vs::parse(o).valid);
    QVERIFY(!vs::parse(QJsonObject()).valid);
}

void TestVolumeSeries::reply_ofOneOutput_hasNoTimeline()
{
    const vs::Series s = vs::parse(reply(1, 7, 0));
    QVERIFY(s.valid);
    QVERIFY(!vs::hasTimeline(s));
}

void TestVolumeSeries::line_saysTheOutputAndItsTimeInCodeUnits()
{
    const vs::Series s = vs::parse(reply(7, 61, 2));
    const QString text = vs::outputText(s, 2, visivo::units::PhysicalUnits(), /*physical=*/false);
    QCOMPARE(text, u"Output 63 · 3 of 7 · t = 6300 (code units)"_s);
    // The label follows the output asked for, not the open one.
    QVERIFY(vs::outputText(s, 0, visivo::units::PhysicalUnits(), false).contains(u"Output 61 · 1 of 7"_s));
}

void TestVolumeSeries::line_saysTheTimeInPhysicalUnitsWhenOn()
{
    const vs::Series s = vs::parse(reply(7, 61, 2));
    visivo::units::PhysicalUnits u = physical();
    QCOMPARE(vs::outputText(s, 2, u, true), u"Output 63 · 3 of 7 · t = 12600 s"_s);
    // Off: the code time again, whatever units the run has.
    QVERIFY(vs::outputText(s, 2, u, false).endsWith(u"t = 6300 (code units)"_s));
    // On with no time unit known (no definitions found): code units, as the window's own label.
    QVERIFY(vs::outputText(s, 2, visivo::units::PhysicalUnits(), true).endsWith(u"(code units)"_s));
}

void TestVolumeSeries::line_withoutATime_saysTheOutputOnly()
{
    const vs::Series s = vs::parse(reply(3, 0, 1, false));
    QCOMPARE(vs::outputText(s, 1, visivo::units::PhysicalUnits(), false), u"Output 1 · 2 of 3"_s);
}

void TestVolumeSeries::grid_sameWithinRounding_isTheSame()
{
    vs::Grid a;
    a.size = { 64, 32, 16 };
    a.spacing = { 0.1, 0.1, 0.05 };
    a.origin = { 0.05, 0.05, 0.025 };
    vs::Grid b = a;
    QVERIFY(vs::sameGrid(a, b));
    // The printed grid.out edges differ by their last digit between outputs.
    b.spacing = { 0.1 * (1 + 1e-9), 0.1, 0.05 };
    b.origin = { 0.05 + 1e-12, 0.05, 0.025 };
    QVERIFY(vs::sameGrid(a, b));
    // An origin of zero is not different from rounding noise.
    a.origin = { 0.0, 0.0, 0.0 };
    b = a;
    b.origin = { 1e-15, 0.0, 0.0 };
    QVERIFY(vs::sameGrid(a, b));
}

void TestVolumeSeries::grid_otherSizeSpacingOrOrigin_isNot()
{
    vs::Grid a;
    a.size = { 64, 32, 16 };
    a.spacing = { 0.1, 0.1, 0.05 };
    a.origin = { 0.0, 0.0, 0.0 };
    vs::Grid b = a;
    b.size = { 128, 32, 16 };
    QVERIFY(!vs::sameGrid(a, b));
    b = a;
    b.spacing = { 0.1, 0.1, 0.06 };
    QVERIFY(!vs::sameGrid(a, b));
    b = a;
    b.origin = { 0.0, 1.0, 0.0 };   // a restart on another domain
    QVERIFY(!vs::sameGrid(a, b));
}

void TestVolumeSeries::prefetch_goesTheWayTheUserIsStepping()
{
    const QVector<bool> all;   // no marks: every output opens
    QCOMPARE(vs::prefetchTarget(all, 10, 4, 1), 5);
    QCOMPARE(vs::prefetchTarget(all, 10, 4, -1), 3);
    QCOMPARE(vs::prefetchTarget(all, 10, 4, 0), 5);   // no step yet: forwards, as Play goes
}

void TestVolumeSeries::prefetch_skipsOutputsThatDoNotOpen()
{
    QVector<bool> available(6, true);
    available[3] = false;
    available[4] = false;
    QCOMPARE(vs::prefetchTarget(available, 6, 2, 1), 5);
    QCOMPARE(vs::prefetchTarget(available, 6, 5, -1), 2);
    // The step lands where the read-ahead went.
    QCOMPARE(Steps::stepTarget(available, 6, 2, 1), vs::prefetchTarget(available, 6, 2, 1));
}

void TestVolumeSeries::prefetch_endsAtTheEndOfTheSeries()
{
    const QVector<bool> all;
    QCOMPARE(vs::prefetchTarget(all, 5, 4, 1), -1);
    QCOMPARE(vs::prefetchTarget(all, 5, 0, -1), -1);
    QVector<bool> available(5, true);
    available[4] = false;
    QCOMPARE(vs::prefetchTarget(available, 5, 3, 1), -1);
}

void TestVolumeSeries::field_isFoundByNameInTheNextOutput()
{
    const QList<QPair<QString, QString>> fields{
        { u"rho"_s, u"/run/data.0003.dbl::pluto-var=rho"_s },
        { u"prs"_s, u"/run/data.0003.dbl::pluto-var=prs"_s } };
    QCOMPARE(vs::fieldReference(fields, u"prs"_s), u"/run/data.0003.dbl::pluto-var=prs"_s);
    QVERIFY(vs::fieldReference(fields, u"tr1"_s).isEmpty());   // a variable this output lacks
}

void TestVolumeSeries::carry_rangesOnlyWhenTheUserFixedThem()
{
    vs::View v;
    v.sliceRange = { 1.0, 5.0 };
    v.volumeRange = { 1.0, 5.0 };
    // Not locked, not typed: each output finds its own.
    QVERIFY(!vs::carriesSliceRange(v));
    QVERIFY(!vs::carriesVolumeRange(v));
    v.sliceRangeLocked = true;
    v.volumeRangeFixed = true;
    QVERIFY(vs::carriesSliceRange(v));
    QVERIFY(vs::carriesVolumeRange(v));
    // A fixed range with no extent is no range.
    v.sliceRange = { 2.0, 2.0 };
    v.volumeRange = { 0.0, 0.0 };
    QVERIFY(!vs::carriesSliceRange(v));
    QVERIFY(!vs::carriesVolumeRange(v));
}

void TestVolumeSeries::carry_thresholdWhenTheUserSetItOrASurfaceOrAFixedRange()
{
    vs::View v;
    v.hasThreshold = true;
    v.threshold = 3.5;
    // Nobody touched it: the next output's default rule applies.
    QVERIFY(!vs::carriesThreshold(v));
    // Moved on the slider or typed (m_userSetThreshold): the user's.
    v.thresholdUserSet = true;
    QVERIFY(vs::carriesThreshold(v));
    v.thresholdUserSet = false;
    v.isosurface = true;
    QVERIFY(vs::carriesThreshold(v));    // a surface at a level is that level in every output
    v.isosurface = false;
    v.volumeRangeFixed = true;
    QVERIFY(vs::carriesThreshold(v));
    v.volumeRangeFixed = false;
    v.thresholdUserSet = true;
    v.hasThreshold = false;              // no readable value: nothing to carry
    QVERIFY(!vs::carriesThreshold(v));
}

void TestVolumeSeries::carry_aDefaultRangeIsTheOutputsOwn()
{
    vs::View v;
    v.hasThreshold = true;
    // The window holds its default range as a range of its own: not typed.
    vs::takeVolumeRange(v, 1.0, 5.0, /*ownRange=*/true, /*rangeIsDefault=*/true);
    QCOMPARE(v.volumeRange[0], 1.0);
    QCOMPARE(v.volumeRange[1], 5.0);
    QVERIFY(!vs::carriesVolumeRange(v));
    QVERIFY(!vs::carriesThreshold(v));   // and the next output finds its own threshold
    // Typed in the LUT editor: the user's, with the threshold over it.
    vs::takeVolumeRange(v, 1.0, 5.0, /*ownRange=*/true, /*rangeIsDefault=*/false);
    QVERIFY(vs::carriesVolumeRange(v));
    QVERIFY(vs::carriesThreshold(v));
    // The data's own min..max.
    vs::takeVolumeRange(v, 1.0, 5.0, /*ownRange=*/false, /*rangeIsDefault=*/false);
    QVERIFY(!vs::carriesVolumeRange(v));
    // A threshold set by hand goes on over a default range too.
    vs::takeVolumeRange(v, 1.0, 5.0, /*ownRange=*/true, /*rangeIsDefault=*/true);
    v.thresholdUserSet = true;
    QVERIFY(vs::carriesThreshold(v));
}

void TestVolumeSeries::carry_thresholdKeepsTheChosenLevelThroughAnOutputThatClampsIt()
{
    // Chosen 5e-6; the output that came in between only spans up to 2e-6, where
    // the window clamped it: the level handed on is still the chosen one.
    const std::optional<double> chosen = 5e-6;
    QCOMPARE(vs::thresholdToCarry(2e-6, chosen, 1e-9, 2e-6), 5e-6);
    // The user moved it there since: theirs now.
    QCOMPARE(vs::thresholdToCarry(1e-6, chosen, 1e-9, 2e-6), 1e-6);
    // A level that fits is carried as shown.
    QCOMPARE(vs::thresholdToCarry(5e-6, chosen, 1e-9, 1e-5), 5e-6);
    // None chosen before: what the window shows.
    QCOMPARE(vs::thresholdToCarry(3.0, std::nullopt, 0.0, 10.0), 3.0);
    // No usable span: what the window shows.
    QCOMPARE(vs::thresholdToCarry(3.0, chosen, 5.0, 1.0), 3.0);
}

void TestVolumeSeries::show_replacementWaitsForItsFirstPlaneAndItsCarry()
{
    constexpr qint64 giveUp = 10000;
    // Nothing drawn yet: stays behind.
    QVERIFY(!vs::readyToShow(true, true, false, 100, giveUp));
    // The plane is there but the view's parts still wait for the preview.
    QVERIFY(!vs::readyToShow(true, true, true, 100, giveUp));
    // Everything applied.
    QVERIFY(vs::readyToShow(true, false, true, 100, giveUp));
    // A window that kept no view has no carry to wait for.
    QVERIFY(vs::readyToShow(false, true, true, 100, giveUp));
    QVERIFY(!vs::readyToShow(false, false, false, 100, giveUp));
    // A slow output is shown anyway after the give-up time.
    QVERIFY(vs::readyToShow(true, true, false, giveUp, giveUp));
}

void TestVolumeSeries::carry_switchesStartAsTheWindowDoes()
{
    // A view that was never filled in must not switch anything away from the
    // window's own start.
    const vs::Switches s;
    QVERIFY(s.rendering3d);
    QVERIFY(s.cuttingPlane);
    QCOMPARE(s.cuttingPlanePercent, 50);
    QVERIFY(!s.axes3d);
    QVERIFY(s.skyGrid);
    QVERIFY(s.colourBars);
    QVERIFY(!s.cinematic);
    QVERIFY(s.defaultMask);
    QVERIFY(!s.raytraced);
}

void TestVolumeSeries::run_of20Outputs_stepsThroughAllOfThem()
{
    // A run of 20 outputs opens as a sequence: Next from the first visits every
    // output once, and the slider lands where it is dropped.
    vs::Series s = vs::parse(reply(20, 0, 0));
    QVERIFY(vs::hasTimeline(s));
    QCOMPARE(s.count, 20);
    const QVector<bool> all;
    int at = s.index;
    int visited = 1;
    for (int target = Steps::stepTarget(all, 20, at, 1); target >= 0;
         target = Steps::stepTarget(all, 20, at, 1)) {
        QCOMPARE(target, at + 1);
        at = target;
        ++visited;
    }
    QCOMPARE(visited, 20);
    QCOMPARE(at, 19);
    QCOMPARE(Steps::sliderTarget(all, 20, 19, 7), 7);
    // The line at each step carries that output's time.
    QCOMPARE(vs::outputText(s, 7, visivo::units::PhysicalUnits(), false),
             u"Output 7 · 8 of 20 · t = 700 (code units)"_s);
}

void TestVolumeSeries::stepFreesTheOldOutputsDatasetUnlessAnotherUserHoldsIt()
{
    // A step replaces the window of an output by another; the old window holds
    // its dataset (DatasetHolds) and lets go when it is destroyed. That release
    // alone closes the dataset on the backend (#683): the step sends no close
    // of its own.
    const QString url = u"http://127.0.0.1:18903"_s, s = u"s1"_s;
    {
        visivo::DatasetHolds oldWindow;
        oldWindow.hold(url, s, u"ds_old"_s);
        const auto last = oldWindow.dropAll();
        QCOMPARE(last.size(), 1);
        QCOMPARE(last.at(0).datasetId, u"ds_old"_s);
        QVERIFY(oldWindow.dropAll().isEmpty());   // nothing is closed twice
    }
    // Another window on the same output (a second view of it) keeps it open...
    visivo::DatasetHolds oldWindow, otherWindow;
    oldWindow.hold(url, s, u"ds_old"_s);
    otherWindow.hold(url, s, u"ds_old"_s);
    QVERIFY(oldWindow.dropAll().isEmpty());
    // ...and so does a Source Finding dialog opened from the old window, until
    // it is closed: then the last one to let go closes the dataset.
    visivo::DatasetLease dialog;
    dialog.take(url, s, u"ds_old"_s);
    QVERIFY(otherWindow.dropAll().isEmpty());
    const auto last = dialog.drop();
    QVERIFY(last.has_value());
    QCOMPARE(last->datasetId, u"ds_old"_s);
    // The new output is another dataset: never touched by the old one's release.
    visivo::DatasetHolds newWindow;
    newWindow.hold(url, s, u"ds_new"_s);
    QCOMPARE(visivo::DatasetUsers::instance().users(url, s, u"ds_new"_s), 1);
    QCOMPARE(newWindow.dropAll().size(), 1);
}
