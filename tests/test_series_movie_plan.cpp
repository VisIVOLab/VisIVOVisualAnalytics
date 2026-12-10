// test_series_movie_plan.cpp
// Unit tests for SeriesMoviePlan (issue #826): a movie over a run's outputs, in the
// cube window. The stepping is the timeline's (VolumeSeries.h) and the encoding the
// movie exporter's (test_movie_plan.cpp).

#include "TestSeriesMoviePlan.h"
#include "SeriesMoviePlan.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
namespace sm = visivo::seriesmovie;
namespace vs = visivo::volseries;

namespace {

/// A run of @p n outputs numbered from @p first, time 100 * number.
vs::Series run(int n, int first)
{
    QJsonArray paths, numbers, times;
    for (int k = 0; k < n; ++k) {
        paths.append(u"/run/data.%1.dbl::pluto-var=rho"_s.arg(first + k));
        numbers.append(first + k);
        times.append(100.0 * (first + k));
    }
    return vs::parse(QJsonObject{ { u"valid"_s, true }, { u"kind"_s, u"pluto"_s },
                                  { u"paths"_s, paths }, { u"numbers"_s, numbers },
                                  { u"times"_s, times }, { u"index"_s, 0 }, { u"count"_s, n } });
}

visivo::units::PhysicalUnits physical()
{
    visivo::units::PhysicalUnits u;
    u.columns.insert(visivo::units::timeColumn(), { 2.0, u"s"_s, u"definitions"_s });
    return u;
}

}   // namespace

void TestSeriesMoviePlan::outputs_allByDefault()
{
    const QVector<int> all = sm::outputs(5, {}, 0, 4, 1);
    QCOMPARE(all, (QVector<int>{ 0, 1, 2, 3, 4 }));
}

void TestSeriesMoviePlan::outputs_aRangeAndAStride()
{
    QCOMPARE(sm::outputs(20, {}, 3, 12, 3), (QVector<int>{ 3, 6, 9, 12 }));
    // The last output is included only when the stride lands on it.
    QCOMPARE(sm::outputs(20, {}, 0, 10, 4), (QVector<int>{ 0, 4, 8 }));
    // A stride below one is one.
    QCOMPARE(sm::outputs(4, {}, 0, 3, 0), (QVector<int>{ 0, 1, 2, 3 }));
}

void TestSeriesMoviePlan::outputs_eitherWayRoundAndClamped()
{
    QCOMPARE(sm::outputs(10, {}, 6, 2, 2), (QVector<int>{ 2, 4, 6 }));
    QCOMPARE(sm::outputs(5, {}, -3, 99, 2), (QVector<int>{ 0, 2, 4 }));
    QCOMPARE(sm::outputs(5, {}, 7, 9, 1), (QVector<int>{ 4 }));
}

void TestSeriesMoviePlan::outputs_leaveOutTheOnesThatDoNotOpen()
{
    const QVector<bool> available{ true, false, true, true, false, true };
    QCOMPARE(sm::outputs(6, available, 0, 5, 1), (QVector<int>{ 0, 2, 3, 5 }));
    // The stride counts positions in the run, not the outputs that opened.
    QCOMPARE(sm::outputs(6, available, 0, 5, 2), (QVector<int>{ 0, 2 }));
    // An output the timeline has no mark for is taken as available.
    QCOMPARE(sm::outputs(8, available, 5, 7, 1), (QVector<int>{ 5, 6, 7 }));
}

void TestSeriesMoviePlan::outputs_ofNoSeriesAreNone()
{
    QVERIFY(sm::outputs(0, {}, 0, 0, 1).isEmpty());
    QVERIFY(sm::outputs(3, { false, false, false }, 0, 2, 1).isEmpty());
}

void TestSeriesMoviePlan::range_fixedLocksWhatIsShown()
{
    vs::View v;
    v.volumeRange = { 1e-3, 5.0 };
    v.sliceRange = { 0.0, 2.0 };
    v.volumeRangeFixed = false;   // the data's own range at the start, not typed
    v.sliceRangeLocked = false;
    sm::applyRangePolicy(v, sm::RangePolicy::Fixed);
    QVERIFY(v.volumeRangeFixed);
    QVERIFY(v.sliceRangeLocked);
    // The carry of a step then keeps both, and the threshold with the fixed range.
    QVERIFY(vs::carriesVolumeRange(v));
    QVERIFY(vs::carriesSliceRange(v));
    v.hasThreshold = true;
    QVERIFY(vs::carriesThreshold(v));
}

void TestSeriesMoviePlan::range_perOutputLocksNothing()
{
    vs::View v;
    v.volumeRange = { 1e-3, 5.0 };
    v.sliceRange = { 0.0, 2.0 };
    // Even a range the user fixed before the movie is each output's own for it.
    v.volumeRangeFixed = true;
    v.sliceRangeLocked = true;
    sm::applyRangePolicy(v, sm::RangePolicy::PerOutput);
    QVERIFY(!v.volumeRangeFixed);
    QVERIFY(!v.sliceRangeLocked);
    QVERIFY(!vs::carriesVolumeRange(v));
    QVERIFY(!vs::carriesSliceRange(v));
}

void TestSeriesMoviePlan::range_thatIsNoRangeIsLeftToTheOutput()
{
    vs::View v;   // nothing loaded: 0..0
    sm::applyRangePolicy(v, sm::RangePolicy::Fixed);
    QVERIFY(!v.volumeRangeFixed);
    QVERIFY(!v.sliceRangeLocked);
    v.volumeRange = { 3.0, 1.0 };   // inverted
    sm::applyRangePolicy(v, sm::RangePolicy::Fixed);
    QVERIFY(!v.volumeRangeFixed);
    // One of the two is enough for that one only.
    v.volumeRange = { 1.0, 3.0 };
    sm::applyRangePolicy(v, sm::RangePolicy::Fixed);
    QVERIFY(v.volumeRangeFixed);
    QVERIFY(!v.sliceRangeLocked);
}

void TestSeriesMoviePlan::variableRange_fixedKeepsWhatThePaneShows()
{
    visivo::panevars::Looks looks;
    visivo::panevars::Look vx;
    vx.colourMap = u"Plasma"_s;
    vx.scale = 1;
    looks.remember(u"vx2"_s, vx);   // a look with no range: the pane followed each plane
    sm::applyVariableRange(looks, u"vx2"_s, -3.0, 4.5, sm::RangePolicy::Fixed);
    const auto got = looks.lookOf(u"vx2"_s);
    QVERIFY(got && got->hasRange);
    QCOMPARE(got->lo, -3.0);
    QCOMPARE(got->hi, 4.5);
    // The rest of the look is the user's, untouched.
    QCOMPARE(got->colourMap, u"Plasma"_s);
    QCOMPARE(got->scale, 1);
    // A variable that had no look yet gets one with the range.
    sm::applyVariableRange(looks, u"prs"_s, 0.0, 2.0, sm::RangePolicy::Fixed);
    QVERIFY(looks.lookOf(u"prs"_s) && looks.lookOf(u"prs"_s)->hasRange);
}

void TestSeriesMoviePlan::variableRange_perOutputDropsIt()
{
    visivo::panevars::Looks looks;
    visivo::panevars::Look prs;
    prs.colourMap = u"Viridis"_s;
    prs.hasRange = true;
    prs.lo = 1.0;
    prs.hi = 2.0;
    looks.remember(u"prs"_s, prs);   // typed by the user before the movie
    sm::applyVariableRange(looks, u"prs"_s, 5.0, 9.0, sm::RangePolicy::PerOutput);
    QVERIFY(!looks.lookOf(u"prs"_s)->hasRange);
    QCOMPARE(looks.lookOf(u"prs"_s)->colourMap, u"Viridis"_s);
}

void TestSeriesMoviePlan::variableRange_thatIsNoRangeChangesNothing()
{
    visivo::panevars::Looks looks;
    sm::applyVariableRange(looks, u"vx2"_s, 3.0, 1.0, sm::RangePolicy::Fixed);   // inverted
    sm::applyVariableRange(looks, QString(), 0.0, 1.0, sm::RangePolicy::Fixed);   // no variable
    QCOMPARE(looks.size(), 0);
}

void TestSeriesMoviePlan::stampLine_isOneLine()
{
    const vs::Series s = run(3, 5);
    const auto st = sm::stampFor(s, 1, visivo::units::PhysicalUnits(), false, true, true);
    QCOMPARE(sm::stampLine(st), u"Output 6   t = 600 (code units)"_s);
    QCOMPARE(sm::stampLine(sm::stampFor(s, 1, visivo::units::PhysicalUnits(), false, false, true)),
             u"Output 6"_s);
    QVERIFY(sm::stampLine(sm::stampFor(s, 1, visivo::units::PhysicalUnits(), false, false, false)).isEmpty());
}

void TestSeriesMoviePlan::band_holdsOneLineOfTheStampAndNothingWithout()
{
    QCOMPARE(sm::bandHeight(1080, false), 0);
    QCOMPARE(sm::bandHeight(0, true), 0);
    // 1080 / 36 = 30 px text; the band holds the line and its margin and is even.
    const int band = sm::bandHeight(1080, true);
    QVERIFY(band >= 2 * 30 && band <= 3 * 30);
    QCOMPARE(band % 2, 0);
    // A small frame keeps the text's floor of 8 px.
    QVERIFY(sm::bandHeight(100, true) >= 20);
    // The picture under the band is still most of the frame.
    QVERIFY(sm::bandHeight(2160, true) < 2160 / 8);
}

void TestSeriesMoviePlan::band_neverTakesTheWholeOfASmallFrame()
{
    // The smallest frame a custom size allows (16 px high) keeps a picture under the band.
    for (int h : { 16, 18, 20, 32, 64 }) {
        const int band = sm::bandHeight(h, true);
        QVERIFY2(h - band >= h * 3 / 4, qPrintable(QString::number(h)));
        QCOMPARE(band % 2, 0);
    }
}

void TestSeriesMoviePlan::paneKey_isTheVariableOrTheView()
{
    QCOMPARE(sm::paneKey(u"3d"_s, QString()), u"3d"_s);
    QCOMPARE(sm::paneKey(QString(), u"prs"_s), u"var:prs"_s);
    // A variable wins over the view name; a pane with neither has no key.
    QCOMPARE(sm::paneKey(u"product"_s, u"vx2"_s), u"var:vx2"_s);
    QVERIFY(sm::paneKey(QString(), QString()).isEmpty());
}

void TestSeriesMoviePlan::stamp_saysTheTimeAndTheOutput()
{
    const vs::Series s = run(7, 61);
    const auto st = sm::stampFor(s, 2, visivo::units::PhysicalUnits(), false, true, true);
    QCOMPARE(st.title, u"Output 63"_s);
    QCOMPARE(st.date, u"t = 6300 (code units)"_s);
    QVERIFY(st.showDate);
    // The frame of another output says that output's.
    QCOMPARE(sm::stampFor(s, 6, visivo::units::PhysicalUnits(), false, true, true).title,
             u"Output 67"_s);
}

void TestSeriesMoviePlan::stamp_followsThePhysicalUnits()
{
    const vs::Series s = run(7, 61);
    const auto st = sm::stampFor(s, 2, physical(), true, true, true);
    QCOMPARE(st.date, u"t = 12600 s"_s);
    // Off: the code time, whatever units the run has.
    QVERIFY(sm::stampFor(s, 2, physical(), false, true, true).date.endsWith(u"(code units)"_s));
}

void TestSeriesMoviePlan::stamp_leavesOutWhatIsNotAsked()
{
    const vs::Series s = run(3, 0);
    const auto none = sm::stampFor(s, 1, physical(), true, false, false);
    QVERIFY(none.title.isEmpty() && none.date.isEmpty() && !none.showDate);
    const auto timeOnly = sm::stampFor(s, 1, physical(), true, true, false);
    QVERIFY(timeOnly.title.isEmpty());
    QVERIFY(!timeOnly.date.isEmpty());
    const auto numberOnly = sm::stampFor(s, 1, physical(), true, false, true);
    QCOMPARE(numberOnly.title, u"Output 1"_s);
    QVERIFY(numberOnly.date.isEmpty());
    // An output that is not in the series says nothing.
    const auto outside = sm::stampFor(s, 9, physical(), true, true, true);
    QVERIFY(outside.title.isEmpty() && outside.date.isEmpty());
}

void TestSeriesMoviePlan::stamp_ofAnOutputWithoutATime_hasNoDate()
{
    vs::Series s = run(3, 10);
    s.times[1] = std::numeric_limits<double>::quiet_NaN();
    const auto st = sm::stampFor(s, 1, physical(), true, true, true);
    QCOMPARE(st.title, u"Output 11"_s);
    QVERIFY(st.date.isEmpty());
    QVERIFY(!st.showDate);
}

void TestSeriesMoviePlan::fit_centresAWiderPictureInATallerFrame()
{
    // 2:1 in a 16:9 frame: the width fills, bands above and below.
    const QRect r = sm::fitRect(QSize(800, 400), QSize(1920, 1080));
    QCOMPARE(r.width(), 1920);
    QCOMPARE(r.height(), 960);
    QCOMPARE(r.x(), 0);
    QCOMPARE(r.y(), 60);
}

void TestSeriesMoviePlan::fit_keepsTheShapeOfATallerPicture()
{
    const QRect r = sm::fitRect(QSize(300, 600), QSize(1920, 1080));
    QCOMPARE(r.height(), 1080);
    QCOMPARE(r.width(), 540);
    QCOMPARE(r.y(), 0);
    QCOMPARE(r.x(), (1920 - 540) / 2);
}

void TestSeriesMoviePlan::fit_ofNothingIsNothing()
{
    QVERIFY(sm::fitRect(QSize(), QSize(1920, 1080)).isEmpty());
    QVERIFY(sm::fitRect(QSize(800, 400), QSize(0, 1080)).isEmpty());
}

void TestSeriesMoviePlan::letterbox_fillsTheBandsAndKeepsTheShape()
{
    QImage picture(200, 100, QImage::Format_RGB32);
    picture.fill(Qt::red);
    const QImage framed = sm::letterbox(picture, QSize(192, 108), QColor(Qt::black));
    QCOMPARE(framed.size(), QSize(192, 108));
    QCOMPARE(framed.pixelColor(96, 2), QColor(Qt::black));      // the band above
    QCOMPARE(framed.pixelColor(96, 54), QColor(Qt::red));       // the picture
    QCOMPARE(framed.pixelColor(96, 105), QColor(Qt::black));    // the band below
    // A picture of the frame's size is the frame.
    QCOMPARE(sm::letterbox(picture, QSize(200, 100), QColor(Qt::black)).pixelColor(0, 0),
             QColor(Qt::red));
    QVERIFY(sm::letterbox(QImage(), QSize(10, 10), QColor(Qt::black)).isNull());
}

void TestSeriesMoviePlan::ready_needsTheWindowShownAndIdle()
{
    sm::Readiness r;
    QVERIFY(!sm::readyForFrame(r));   // not shown, not idle
    r.shown = true;
    QVERIFY(!sm::readyForFrame(r));   // still loading
    r.idle = true;
    QVERIFY(sm::readyForFrame(r));
    r.shown = false;                   // still behind the window it replaces
    QVERIFY(!sm::readyForFrame(r));
}

void TestSeriesMoviePlan::ready_aStreamedViewWaitsUntilItIsQuiet()
{
    sm::Readiness r;
    r.shown = true;
    r.idle = true;
    r.streamed = true;
    QVERIFY(!sm::readyForFrame(r));    // no frame yet: the stream has not started
    r.framesSince = 1;
    r.sinceViewCommandMs = 100;        // a command just went: the picture may be the one before
    r.sinceFrameMs = 5000;
    QVERIFY(!sm::readyForFrame(r));
    r.sinceViewCommandMs = sm::kStreamQuietMs;
    QVERIFY(sm::readyForFrame(r));
    r.sinceViewCommandMs = -1;         // no command sent at all
    QVERIFY(sm::readyForFrame(r));
}

void TestSeriesMoviePlan::ready_aContinuousStreamNeedsAFewFrames()
{
    sm::Readiness r;
    r.shown = true;
    r.idle = true;
    r.streamed = true;
    r.continuous = true;
    r.sinceFrameMs = 30;               // frames keep coming: silence is not the sign
    r.sinceViewCommandMs = sm::kStreamQuietMs;
    r.framesSince = sm::kStreamFrames - 1;
    QVERIFY(!sm::readyForFrame(r));
    r.framesSince = sm::kStreamFrames;
    QVERIFY(sm::readyForFrame(r));
    r.sinceViewCommandMs = 50;
    QVERIFY(!sm::readyForFrame(r));
}

void TestSeriesMoviePlan::ready_aSettledViewThatSendsNoMoreFramesIsReady()
{
    // The socket's stream sends a frame only when the scene changes: one frame, then silence.
    sm::Readiness r;
    r.shown = true;
    r.idle = true;
    r.streamed = true;
    r.framesSince = 1;
    r.sinceViewCommandMs = 2000;
    r.sinceFrameMs = 100;              // the frame came a moment ago: more may follow
    QVERIFY(!sm::readyForFrame(r));
    r.sinceFrameMs = 2000;             // and then nothing
    QVERIFY(sm::readyForFrame(r));
}

void TestSeriesMoviePlan::giveUp_isLongerThanASlowLoad()
{
    // The timeline itself waits a minute for a part of the carry.
    QVERIFY(sm::kGiveUpMs > 60000);
}

void TestSeriesMoviePlan::modes_onlyTheOnesThatApplyAreOffered()
{
    using M = sm::ExportMode;
    // A spectral cube of one run: all three.
    QCOMPARE(sm::offeredModes(true, 40, true), (QVector<M>{ M::ChannelScan, M::CameraOrbit, M::TimeSeries }));
    // No outputs: no time series.
    QCOMPARE(sm::offeredModes(true, 40, false), (QVector<M>{ M::ChannelScan, M::CameraOrbit }));
    // A simulation volume (no spectral axis) or a single channel: no scan.
    QCOMPARE(sm::offeredModes(false, 64, true), (QVector<M>{ M::CameraOrbit, M::TimeSeries }));
    QCOMPARE(sm::offeredModes(true, 1, false), (QVector<M>{ M::CameraOrbit }));
}

void TestSeriesMoviePlan::modes_theLastOneUsedStartsTheList()
{
    using M = sm::ExportMode;
    const QVector<M> all{ M::ChannelScan, M::CameraOrbit, M::TimeSeries };
    QCOMPARE(sm::startModeIndex(all, M::TimeSeries), 2);
    QCOMPARE(sm::startModeIndex(all, M::CameraOrbit), 1);
    // The list of another volume has no scan: the mode used last is found where it stands.
    const QVector<M> noScan{ M::CameraOrbit, M::TimeSeries };
    QCOMPARE(sm::startModeIndex(noScan, M::TimeSeries), 1);
    // A mode that does not apply here falls back to the first one offered.
    QCOMPARE(sm::startModeIndex(noScan, M::ChannelScan), 0);
    QCOMPARE(sm::startModeIndex(QVector<M>{ M::CameraOrbit }, M::TimeSeries), 0);
}

void TestSeriesMoviePlan::close_aMovieThatIsAliveHoldsTheCloseAndStopsStepping()
{
    sm::CloseState state;
    QVERIFY(state.mayStep());
    QVERIFY(state.mayShowWindow());
    // A movie that is over (or never ran): the close is the window's own.
    QVERIFY(!state.hold(false, false));
    QVERIFY(!state.closing);
    // A window closed by its replacement's reveal is not the user's.
    QVERIFY(!state.hold(true, true));
    QVERIFY(!state.closing);
    // The user's close while it runs: held; no step, no window shown from then on.
    QVERIFY(state.hold(true, false));
    QVERIFY(state.closing);
    QVERIFY(!state.mayStep());
    QVERIFY(!state.mayShowWindow());
    // Every other close of the run, until the end, is held as well (even when it has stopped).
    QVERIFY(state.hold(false, false));
}

void TestSeriesMoviePlan::close_everythingIsClosedOnceNothingIsGoing()
{
    sm::CloseState state;
    // Nothing asked: nothing to close.
    QVERIFY(!state.readyToCloseAll(false, 0));
    QVERIFY(state.hold(true, false));
    // The exporter still ends, or a step is still being opened (it will make a window).
    QVERIFY(!state.readyToCloseAll(true, 0));
    QVERIFY(!state.readyToCloseAll(false, 1));
    QVERIFY(!state.readyToCloseAll(true, 2));
    QVERIFY(state.readyToCloseAll(false, 0));
    // Then the windows go, and their own closes are not held again.
    state.closeAll();
    QVERIFY(!state.hold(true, false));
    QVERIFY(!state.hold(false, false));
}
