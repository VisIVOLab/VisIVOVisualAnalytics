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
