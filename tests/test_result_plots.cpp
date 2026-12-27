// test_result_plots.cpp
// Unit tests for the pure rules of the image window's result plots (#862): ResultPlotRowModel.h,
// ProfileSkyAxis.h, HistogramModel.h.

#include "TestResultPlots.h"

#include "HistogramModel.h"
#include "ProfileSkyAxis.h"
#include "ResultGridPlan.h"
#include "ResultPlotRowModel.h"
#include "ToolResultRecord.h"

#include <QTest>

#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
namespace rr = visivo::resultrow;
namespace pa = visivo::profileaxis;
namespace hist = visivo::histogram;

void TestResultPlots::title_isKeptWhenFree()
{
    QCOMPARE(rr::uniqueTitle({ u"Histogram"_s }, u"Row / column profile"_s), u"Row / column profile"_s);
}

void TestResultPlots::title_isNumberedWhenTaken()
{
    QCOMPARE(rr::uniqueTitle({ u"Profile"_s }, u"Profile"_s), u"Profile (2)"_s);
    QCOMPARE(rr::uniqueTitle({ u"Profile"_s, u"Profile (2)"_s }, u"Profile"_s), u"Profile (3)"_s);
}

void TestResultPlots::title_emptyBecomesPlot()
{
    QCOMPARE(rr::uniqueTitle({}, u"  "_s), u"Plot"_s);
}

void TestResultPlots::offers_openPlotsAreNotOfferedAgain()
{
    rr::PlotOffer hist;
    hist.title = u"Pixel histogram"_s;
    hist.openKey = u"histogram"_s;
    rr::PlotOffer power;
    power.title = u"Angular power spectrum"_s;
    power.openKey = u"power-spectrum:"_s;
    const QList<rr::PlotOffer> all{ hist, power };
    QCOMPARE(rr::offersToList(all, {}).size(), 2);
    // An exact key, and a key with a subject after the prefix.
    QCOMPARE(rr::offersToList(all, { u"histogram"_s }).size(), 1);
    QCOMPARE(rr::offersToList(all, { u"histogram"_s }).first().title, u"Angular power spectrum"_s);
    QCOMPARE(rr::offersToList(all, { u"power-spectrum:abc"_s }).first().title, u"Pixel histogram"_s);
    // A key that merely starts with the same letters is another plot.
    QCOMPARE(rr::offersToList(all, { u"histogram-extra"_s }).size(), 2);
}

void TestResultPlots::offers_severalAndGreyedStayListed()
{
    rr::PlotOffer spectrum;
    spectrum.title = u"Extracted spectrum"_s;
    spectrum.openKey = u"spectrum:"_s;
    spectrum.several = true;
    rr::PlotOffer grey;
    grey.title = u"Pixel histogram"_s;
    grey.openKey = u"histogram"_s;
    grey.reason = u"no image"_s;
    const QList<rr::PlotOffer> shown =
            rr::offersToList({ spectrum, grey }, { u"spectrum:one"_s });
    QCOMPARE(shown.size(), 2);
    QVERIFY(shown.first().possible());
    QVERIFY(!shown.last().possible());
}

void TestResultPlots::offers_textCarriesTheReason()
{
    rr::PlotOffer o;
    o.title = u"Pulse profile"_s;
    QCOMPARE(rr::offerText(o), u"Pulse profile"_s);
    o.reason = u"set a period first"_s;
    QCOMPARE(rr::offerText(o), u"Pulse profile (set a period first)"_s);
}

void TestResultPlots::arrangement_tokenRoundTrips()
{
    for (const auto a : { rr::Arrangement::SideBySide, rr::Arrangement::Stacked })
        QCOMPARE(rr::arrangementFromToken(rr::arrangementToken(a)), a);
    QCOMPARE(rr::arrangementFromToken({}), rr::Arrangement::Auto);
    QCOMPARE(rr::arrangementFromToken(u"nonsense"_s), rr::Arrangement::Auto);
    QVERIFY(rr::arrangementToken(rr::Arrangement::Auto).isEmpty());
}

void TestResultPlots::arrangement_choiceWinsElseTheShapeDecides()
{
    // The user's choice, whatever the shape.
    QVERIFY(rr::stackedFor(rr::Arrangement::Stacked, 1200, 250));
    QVERIFY(!rr::stackedFor(rr::Arrangement::SideBySide, 500, 800));
    // No choice: the row (wide, short) is side by side, a window dragged tall is stacked.
    QVERIFY(!rr::stackedFor(rr::Arrangement::Auto, 1200, 250));
    QVERIFY(!rr::stackedFor(rr::Arrangement::Auto, 640, 380));
    QVERIFY(rr::stackedFor(rr::Arrangement::Auto, 500, 700));
    QVERIFY(!rr::stackedFor(rr::Arrangement::Auto, 0, 0));
}

void TestResultPlots::regionStatisticsKey_isOnePerRegion()
{
    QCOMPARE(rr::regionStatisticsKey(3), u"region-stats:3"_s);
    QVERIFY(rr::regionStatisticsKey(3) != rr::regionStatisticsKey(4));
    QCOMPARE(rr::regionIdOfStatisticsKey(rr::regionStatisticsKey(12)), 12);
    QCOMPARE(rr::regionIdOfStatisticsKey(u"histogram"_s), -1);
    QCOMPARE(rr::regionIdOfStatisticsKey(u"region-stats:x"_s), -1);
}

void TestResultPlots::sample_smallRowIsTakenWhole()
{
    const QVector<int> at = pa::sampleIndices(10);
    QCOMPARE(at.size(), 10);
    QCOMPARE(at.first(), 0);
    QCOMPARE(at.last(), 9);
    QVERIFY(pa::sampleIndices(0).isEmpty());
}

void TestResultPlots::sample_longRowKeepsBothEnds()
{
    const QVector<int> at = pa::sampleIndices(4000, 65);
    QCOMPARE(at.size(), 65);
    QCOMPARE(at.first(), 0);
    QCOMPARE(at.last(), 3999);
    for (int i = 1; i < at.size(); ++i)
        QVERIFY(at[i] > at[i - 1]);
}

void TestResultPlots::unwrap_acrossZeroIsContinuous()
{
    QVector<double> lon{ 359.0, 359.5, 0.5, 1.0 };
    pa::unwrapDegrees(lon);
    QCOMPARE(lon, (QVector<double>{ 359.0, 359.5, 360.5, 361.0 }));
}

void TestResultPlots::unwrap_otherDirection()
{
    QVector<double> lon{ 1.0, 0.5, 359.5, 359.0 };
    pa::unwrapDegrees(lon);
    QCOMPARE(lon, (QVector<double>{ 1.0, 0.5, -0.5, -1.0 }));
}

void TestResultPlots::centre_rowAcrossZeroReadsNegativeToPositive()
{
    QVector<double> lon{ 358.0, 359.0, 360.0, 361.0, 362.0 };
    const double shift = pa::centreOnFirstTurn(lon);
    QCOMPARE(shift, -360.0);
    QCOMPARE(lon.first(), -2.0);
    QCOMPARE(lon.last(), 2.0);
}

void TestResultPlots::centre_rowAwayFromZeroIsUntouched()
{
    QVector<double> lon{ 120.2, 120.1, 120.0 };
    QCOMPARE(pa::centreOnFirstTurn(lon), 0.0);
    QCOMPARE(lon.first(), 120.2);
}

void TestResultPlots::turn_probeLongitudeJoinsTheRow()
{
    // The row reads -2..2; the probe, as the WCS says it, is 359.5.
    const QVector<double> keys{ -2.0, 0.0, 2.0 };
    QVERIFY(qFuzzyCompare(pa::onTurnOf(359.5, keys) + 1.0, -0.5 + 1.0));
    // A row at 120: a probe at 120.5 stays.
    const QVector<double> far{ 121.0, 120.0 };
    QCOMPARE(pa::onTurnOf(120.5, far), 120.5);
}

void TestResultPlots::interpolate_isLinearBetweenSamples()
{
    const QVector<int> at{ 0, 4, 8 };
    const QVector<double> v{ 10.0, 14.0, 10.0 };
    const QVector<double> out = pa::interpolate(9, at, v);
    QCOMPARE(out.size(), 9);
    QCOMPARE(out[0], 10.0);
    QCOMPARE(out[2], 12.0);
    QCOMPARE(out[4], 14.0);
    QCOMPARE(out[6], 12.0);
    QCOMPARE(out[8], 10.0);
}

void TestResultPlots::interpolate_noSamplesNoKeys()
{
    QVERIFY(pa::interpolate(5, {}, {}).isEmpty());
    QVERIFY(pa::interpolate(0, { 0 }, { 1.0 }).isEmpty());
    QVERIFY(pa::interpolate(3, { 0, 2 }, { 1.0 }).isEmpty());   // mismatched
}

void TestResultPlots::backwards_whenTheCoordinateFalls()
{
    QVERIFY(pa::runsBackwards({ 2.0, 1.0, 0.0 }));
    QVERIFY(!pa::runsBackwards({ 0.0, 1.0 }));
    QVERIFY(!pa::runsBackwards({ 1.0 }));
}

namespace {
/// A synthetic row of @p n samples from (lon0, lat0) in steps (dLon, dLat).
void row(int n, double lon0, double lat0, double dLon, double dLat, QVector<int> &at,
         QVector<double> &lon, QVector<double> &lat)
{
    for (int i = 0; i < n; ++i) {
        at.push_back(i * 10);
        lon.push_back(lon0 + i * dLon);
        lat.push_back(lat0 + i * dLat);
    }
}
}   // namespace

void TestResultPlots::axis_alignedRowIsLongitude()
{
    QVector<int> at;
    QVector<double> lon, lat;
    row(11, 120.0, 30.0, -0.01, 0.0, at, lon, lat);   // l falls with the pixel
    const pa::Choice c = pa::chooseAxis(at, lon, lat, 50, lon[5], lat[5]);
    QCOMPARE(c.kind, pa::Kind::Longitude);
    QVERIFY(pa::runsBackwards(c.sampled));
    QCOMPARE(c.probe, lon[5]);
}

void TestResultPlots::axis_alignedColumnIsLatitude()
{
    QVector<int> at;
    QVector<double> lon, lat;
    row(11, 120.0, 30.0, 0.0, 0.02, at, lon, lat);
    const pa::Choice c = pa::chooseAxis(at, lon, lat, 50, lon[5], lat[5]);
    QCOMPARE(c.kind, pa::Kind::Latitude);
    QCOMPARE(c.probe, lat[5]);
}

void TestResultPlots::axis_longitudeAcrossZeroIsContinuous()
{
    QVector<int> at;
    QVector<double> lon, lat;
    row(11, 359.9, 0.0, 0.02, 0.0, at, lon, lat);
    for (double &l : lon)
        l = std::fmod(l, 360.0);
    const pa::Choice c = pa::chooseAxis(at, lon, lat, 50, lon[5], lat[5]);
    QCOMPARE(c.kind, pa::Kind::Longitude);
    QVERIFY(pa::monotone(c.sampled));
    QVERIFY(c.sampled.first() < 0.0 && c.sampled.last() > 0.0);   // reads -0.1 .. 0.1
    QVERIFY(std::fabs(c.probe - c.sampled[5]) < 1e-9);
}

void TestResultPlots::axis_rotatedRowIsAnOffset()
{
    // A header rotated by 45 degrees: both coordinates change along the row. The title must
    // not claim a constant latitude, so the axis is the offset from the pointer.
    QVector<int> at;
    QVector<double> lon, lat;
    row(11, 10.0, 10.0, 0.01, 0.01, at, lon, lat);
    const pa::Choice c = pa::chooseAxis(at, lon, lat, 50, lon[5], lat[5]);
    QCOMPARE(c.kind, pa::Kind::Offset);
    QCOMPARE(c.probe, 0.0);
    QCOMPARE(c.sampled[5], 0.0);
    QVERIFY(c.sampled.first() < 0.0 && c.sampled.last() > 0.0);
    QVERIFY(pa::monotone(c.sampled));
    // About 0.05 deg * sqrt(2) either side (flat sky).
    QVERIFY(std::fabs(c.sampled.last() - 0.0707) < 0.002);
}

void TestResultPlots::axis_otherFrameRowIsAnOffset()
{
    // An equatorial image shown in galactic: rows cut across l and b at a steep angle.
    QVector<int> at;
    QVector<double> lon, lat;
    row(11, 100.0, 20.0, 0.1, 0.07, at, lon, lat);
    QCOMPARE(pa::chooseAxis(at, lon, lat, 0, lon[0], lat[0]).kind, pa::Kind::Offset);
    // A small tilt (3 %) stays a longitude axis.
    QVector<int> at2;
    QVector<double> lon2, lat2;
    row(11, 100.0, 20.0, 0.1, 0.003, at2, lon2, lat2);
    QCOMPARE(pa::chooseAxis(at2, lon2, lat2, 50, lon2[5], lat2[5]).kind, pa::Kind::Longitude);
}

void TestResultPlots::axis_rowOverThePoleIsAnOffsetAndMonotone()
{
    // A column over the pole: latitude rises to 89.5 and falls, longitude jumps by 180. Sorted
    // by latitude (what a plot of the keys would do) it would scramble.
    const QVector<int> at{ 0, 10, 20, 30 };
    const QVector<double> lon{ 0.0, 0.0, 180.0, 180.0 };
    const QVector<double> lat{ 85.0, 89.5, 89.5, 85.0 };
    const pa::Choice c = pa::chooseAxis(at, lon, lat, 10, lon[1], lat[1]);
    QCOMPARE(c.kind, pa::Kind::Offset);
    QVERIFY(pa::monotone(c.sampled));
    QVERIFY(c.sampled[0] < 0.0 && c.sampled[3] > 0.0);
}

void TestResultPlots::axis_noExtentOrBadSkyIsPixels()
{
    QVector<int> at;
    QVector<double> lon, lat;
    row(5, 10.0, 10.0, 0.0, 0.0, at, lon, lat);
    QCOMPARE(pa::chooseAxis(at, lon, lat, 20, 10.0, 10.0).kind, pa::Kind::Pixels);
    row(0, 0, 0, 0, 0, at, lon, lat);
    QCOMPARE(pa::chooseAxis({ 0 }, { 1.0 }, { 1.0 }, 0, 1.0, 1.0).kind, pa::Kind::Pixels);
    QVector<int> at2;
    QVector<double> lon2, lat2;
    row(5, 10.0, 10.0, 0.01, 0.0, at2, lon2, lat2);
    lon2[2] = std::numeric_limits<double>::quiet_NaN();
    QCOMPARE(pa::chooseAxis(at2, lon2, lat2, 20, 10.0, 10.0).kind, pa::Kind::Pixels);
    // Mismatched sizes.
    QCOMPARE(pa::chooseAxis({ 0, 1 }, { 1.0 }, { 1.0, 2.0 }, 0, 1.0, 1.0).kind, pa::Kind::Pixels);
}

void TestResultPlots::axis_offsetIsSignedBySideOfThePointer()
{
    QVector<int> at;
    QVector<double> lon, lat;
    row(5, 10.0, 10.0, 0.01, 0.01, at, lon, lat);
    const pa::Choice c = pa::chooseAxis(at, lon, lat, 20, lon[2], lat[2]);
    QCOMPARE(c.kind, pa::Kind::Offset);
    QVERIFY(c.sampled[0] < 0.0);
    QCOMPARE(c.sampled[2], 0.0);
    QVERIFY(c.sampled[4] > 0.0);
    QVERIFY(std::fabs(c.sampled[0] + c.sampled[4]) < 1e-6);
}

void TestResultPlots::axis_offsetUnits()
{
    QCOMPARE(pa::offsetUnitFor(2.0).name, u"deg"_s);
    QCOMPARE(pa::offsetUnitFor(0.1).name, u"arcmin"_s);
    QCOMPARE(pa::offsetUnitFor(0.1).perDegree, 60.0);
    QCOMPARE(pa::offsetUnitFor(0.001).name, u"arcsec"_s);
}

void TestResultPlots::separation_knownValues()
{
    QVERIFY(std::fabs(pa::separationDeg(0, 0, 90, 0) - 90.0) < 1e-9);
    QVERIFY(std::fabs(pa::separationDeg(10, 89, 190, 89) - 2.0) < 1e-9);
    QVERIFY(std::fabs(pa::separationDeg(359.5, 0, 0.5, 0) - 1.0) < 1e-9);
    QCOMPARE(pa::separationDeg(5, 5, 5, 5), 0.0);
}

void TestResultPlots::nearest_indexOfTheProbe()
{
    const QVector<double> keys{ 100.0, 101.0, 102.0, 103.0 };
    QCOMPARE(pa::nearestIndex(keys, 101.4), 1);
    QCOMPARE(pa::nearestIndex(keys, 50.0), 0);
    QCOMPARE(pa::nearestIndex(keys, 900.0), 3);
    QCOMPARE(pa::nearestIndex({ 5.0 }, 5.0), 0);
}

void TestResultPlots::bins_everyValueCountedOnce()
{
    const std::vector<double> v{ 0.0, 0.1, 0.5, 0.9, 1.0 };
    const hist::Bins b = hist::binValues(v, 0.0, 1.0, 4);
    QCOMPARE(b.counts.size(), 4);
    double total = 0.0;
    for (double c : b.counts)
        total += c;
    QCOMPARE(total, 5.0);
    QCOMPARE(b.binWidth, 0.25);
    QCOMPARE(b.centers[0], 0.125);
}

void TestResultPlots::bins_outliersGoToTheEndBins()
{
    const std::vector<double> v{ -100.0, 0.5, 100.0 };
    const hist::Bins b = hist::binValues(v, 0.0, 1.0, 4);
    QCOMPARE(b.counts.first(), 1.0);
    QCOMPARE(b.counts.last(), 1.0);
}

void TestResultPlots::bins_hugeOutlierDoesNotOverflow()
{
    const std::vector<double> v{ 1e300, -1e300, std::numeric_limits<double>::max() };
    const hist::Bins b = hist::binValues(v, 0.0, 1.0, 8);
    QCOMPARE(b.counts.last(), 2.0);
    QCOMPARE(b.counts.first(), 1.0);
}

void TestResultPlots::percentile_picksTheRank()
{
    std::vector<double> v;
    for (int i = 0; i <= 100; ++i)
        v.push_back(i);
    QCOMPARE(hist::percentile(v, 0.0), 0.0);
    QCOMPARE(hist::percentile(v, 0.5), 50.0);
    QCOMPARE(hist::percentile(v, 1.0), 100.0);
    QCOMPARE(hist::percentile({}, 0.5), 0.0);
}

void TestResultPlots::marker_nearestWithinReachIsPicked()
{
    QCOMPARE(hist::markerAt(1.1, 1.0, 9.0, 0.5), hist::Marker::Low);
    QCOMPARE(hist::markerAt(8.8, 1.0, 9.0, 0.5), hist::Marker::High);
}

void TestResultPlots::marker_nothingOutsideReach()
{
    QCOMPARE(hist::markerAt(5.0, 1.0, 9.0, 0.5), hist::Marker::None);
    QVERIFY(hist::pickTolerance(0.0) > 0.0);
}

void TestResultPlots::marker_markersOnEachOtherSplitByThePress()
{
    // Both in reach and equally near: the side of the press says which to take, so either
    // can be pulled away from the other.
    QCOMPARE(hist::markerAt(4.9, 5.0, 5.0, 0.5), hist::Marker::Low);
    QCOMPARE(hist::markerAt(5.1, 5.0, 5.0, 0.5), hist::Marker::High);
    // Not equally near: the nearer.
    QCOMPARE(hist::markerAt(5.2, 5.0, 5.3, 0.5), hist::Marker::High);
}

void TestResultPlots::drag_staysInsideTheData()
{
    const hist::Range now{ 2.0, 8.0 };
    QCOMPARE(hist::draggedRange(hist::Marker::Low, -50.0, now, 0.0, 10.0, 0.01).low, 0.0);
    QCOMPARE(hist::draggedRange(hist::Marker::High, 50.0, now, 0.0, 10.0, 0.01).high, 10.0);
}

void TestResultPlots::drag_neverCrossesTheOtherMarker()
{
    const hist::Range now{ 2.0, 8.0 };
    const hist::Range low = hist::draggedRange(hist::Marker::Low, 9.0, now, 0.0, 10.0, 0.5);
    QCOMPARE(low.low, 7.5);
    QCOMPARE(low.high, 8.0);
    const hist::Range high = hist::draggedRange(hist::Marker::High, 1.0, now, 0.0, 10.0, 0.5);
    QCOMPARE(high.high, 2.5);
    QCOMPARE(high.low, 2.0);
    QVERIFY(low.high > low.low && high.high > high.low);
}

void TestResultPlots::drag_edgeMarkerMovesOnlyInward()
{
    // Clip on: the view is [2, 8], the High marker is the data's end (100), drawn at the edge.
    const hist::Range now{ 0.0, 100.0 };
    const auto drag = [&](hist::Marker m, double x) {
        return hist::draggedRangeInView(m, x, now, 0.0, 100.0, 0.1, 2.0, 8.0);
    };
    // A press with jitter at or beyond the edge changes nothing: not 100 -> 8.
    QCOMPARE(drag(hist::Marker::High, 8.0).high, 100.0);
    QCOMPARE(drag(hist::Marker::High, 8.4).high, 100.0);
    QCOMPARE(drag(hist::Marker::High, 50.0).high, 100.0);
    // Brought inside the view, it moves there.
    QCOMPARE(drag(hist::Marker::High, 6.0).high, 6.0);
    // The same for the Low marker at the other edge.
    QCOMPARE(drag(hist::Marker::Low, 2.0).low, 0.0);
    QCOMPARE(drag(hist::Marker::Low, -3.0).low, 0.0);
    QCOMPARE(drag(hist::Marker::Low, 4.0).low, 4.0);
    // A marker that is in view drags as before, held inside the view.
    const hist::Range inView{ 3.0, 7.0 };
    QCOMPARE(hist::draggedRangeInView(hist::Marker::High, 20.0, inView, 0.0, 100.0, 0.1, 2.0, 8.0).high, 8.0);
    QVERIFY(hist::kDragStartPx >= 2);
    QVERIFY(hist::markerOffView(hist::Marker::High, now, 2.0, 8.0));
    QVERIFY(!hist::markerOffView(hist::Marker::High, inView, 2.0, 8.0));
}

void TestResultPlots::drag_ignoresNonFinite()
{
    const hist::Range now{ 2.0, 8.0 };
    const hist::Range r = hist::draggedRange(hist::Marker::Low,
                                             std::numeric_limits<double>::quiet_NaN(), now, 0.0,
                                             10.0, 0.1);
    QCOMPARE(r.low, 2.0);
    QCOMPARE(hist::draggedRange(hist::Marker::None, 5.0, now, 0.0, 10.0, 0.1).low, 2.0);
}

void TestResultPlots::label_runsInwardFromBothEdges()
{
    // The "High:" of the old window sat at the right edge and was cut; the low label at the
    // left edge likewise.
    QCOMPARE(hist::labelSide(0.0, 0.0, 10.0), hist::LabelSide::RunsRight);
    QCOMPARE(hist::labelSide(10.0, 0.0, 10.0), hist::LabelSide::RunsLeft);
    QCOMPARE(hist::labelSide(4.9, 0.0, 10.0), hist::LabelSide::RunsRight);
    QCOMPARE(hist::labelSide(5.1, 0.0, 10.0), hist::LabelSide::RunsLeft);
}

void TestResultPlots::label_closeMarkersGetTwoRows()
{
    // Texts 2 wide. Both in the left half and close: the second goes under the first.
    QCOMPARE(hist::labelRows(1.0, 1.5, 2.0, 2.0, 0.0, 10.0), (std::pair<int, int>{ 0, 1 }));
    // Far apart: one row each.
    QCOMPARE(hist::labelRows(1.0, 9.0, 2.0, 2.0, 0.0, 10.0), (std::pair<int, int>{ 0, 0 }));
    // Either side of the middle they run toward each other: close enough to meet, two rows.
    QCOMPARE(hist::labelRows(4.5, 5.5, 2.0, 2.0, 0.0, 10.0), (std::pair<int, int>{ 0, 1 }));
    // ...but far enough that the texts end before they meet: one row.
    QCOMPARE(hist::labelRows(3.0, 7.0, 0.5, 0.5, 0.0, 10.0), (std::pair<int, int>{ 0, 0 }));
    // Both in the right half, close: both run left, the second goes under the first.
    QCOMPARE(hist::labelRows(6.0, 6.2, 1.0, 1.0, 0.0, 10.0), (std::pair<int, int>{ 0, 1 }));
    // A long text (the log-floor note) meets a neighbour a short one would clear.
    QCOMPARE(hist::labelRows(1.0, 4.0, 5.0, 1.0, 0.0, 10.0), (std::pair<int, int>{ 0, 1 }));
    QCOMPARE(hist::labelRows(1.0, 4.0, 1.0, 1.0, 0.0, 10.0), (std::pair<int, int>{ 0, 0 }));
}

void TestResultPlots::label_text()
{
    QCOMPARE(hist::markerLabel(hist::Marker::High, 12.5), u"High: 12.5"_s);
    QCOMPARE(hist::markerLabel(hist::Marker::Low, 0.0012345678), u"Low: 0.0012346"_s);
}

void TestResultPlots::axis_titleNamesTheUnit()
{
    QCOMPARE(hist::axisTitle(u"Jy/beam"_s), u"Pixel value (Jy/beam)"_s);
    QCOMPARE(hist::axisTitle(u"  "_s), u"Pixel value"_s);
}

void TestResultPlots::info_namesWhatTheSliceShows()
{
    // A channel has its number; a map on the slice has its name (#1099).
    QCOMPARE(hist::sliceInfo(QString(), 3, 40, -1.0, 2.5, 100, 1),
             u"Slice 3 of 40  ·  range -1, 2.5  ·  100 valid pixels"_s);
    QCOMPARE(hist::sliceInfo(u"Moment 0"_s, 3, 40, 0.0, 2.5, 100, 1),
             u"Moment 0  ·  range 0, 2.5  ·  100 valid pixels"_s);
    QCOMPARE(hist::sliceInfo(u"a %1 map"_s, 3, 40, 0.0, 1.0, 9, 2),
             u"a %1 map  ·  range 0, 1  ·  9 valid pixels  ·  sampled every 2 px"_s);
}

// ── Histogram range with the clip on (#948) ──────────────────────────────────

void TestResultPlots::binning_unclippedIsTheWholeData()
{
    const auto r = hist::binningRange(false, 2.0, 8.0, 0.0, 10.0, { 1.0, 9.0 });
    QCOMPARE(r.low, 0.0);
    QCOMPARE(r.high, 10.0);
}

void TestResultPlots::binning_clipKeepsBothMarkersOnThePlot()
{
    // The High marker (colour range) lies above the 99.5 % value, inside the data: the view
    // widens to take it in, the far outliers above it stay out.
    const auto r = hist::binningRange(true, 2.0, 8.0, 0.0, 100.0, { 3.0, 40.0 });
    QCOMPARE(r.low, 2.0);
    QCOMPARE(r.high, 40.0);
    QVERIFY(r.high < 100.0);
    // A Low marker below the robust range too.
    const auto both = hist::binningRange(true, 2.0, 8.0, 0.0, 100.0, { 0.5, 40.0 });
    QCOMPARE(both.low, 0.5);
}

void TestResultPlots::binning_clipInsideTheRobustRangeIsUnchanged()
{
    const auto r = hist::binningRange(true, 2.0, 8.0, 0.0, 100.0, { 3.0, 7.0 });
    QCOMPARE(r.low, 2.0);
    QCOMPARE(r.high, 8.0);
}

void TestResultPlots::binning_neverBeyondTheData()
{
    // A colour range that reaches past the data is not a choice either: the clip still clips.
    const auto r = hist::binningRange(true, 2.0, 8.0, 0.0, 10.0, { -3.0, 25.0 });
    QCOMPARE(r.low, 2.0);
    QCOMPARE(r.high, 8.0);
    // A marker that is not a number does not move the view.
    const auto nan = hist::binningRange(true, 2.0, 8.0, 0.0, 10.0,
                                        { std::numeric_limits<double>::quiet_NaN(), 5.0 });
    QCOMPARE(nan.low, 2.0);
    QCOMPARE(nan.high, 8.0);
}

void TestResultPlots::binning_defaultMarkersAtTheDataEndsDoNotCancelTheClip()
{
    // The colour range starts as the data's min and max: ticking the clip must narrow the view
    // to the robust range, not stay on the whole data (the cube slice histogram, #948).
    const auto r = hist::binningRange(true, 2.0, 8.0, 0.0, 100.0, { 0.0, 100.0 });
    QCOMPARE(r.low, 2.0);
    QCOMPARE(r.high, 8.0);
    // Within a thousandth of the end still counts as the end.
    const auto near = hist::binningRange(true, 2.0, 8.0, 0.0, 100.0, { 0.05, 99.95 });
    QCOMPARE(near.low, 2.0);
    QCOMPARE(near.high, 8.0);
    // A marker the clip leaves out is drawn at the edge of the view.
    QCOMPARE(hist::shownMarker(100.0, 2.0, 8.0), 8.0);
    QCOMPARE(hist::shownMarker(0.0, 2.0, 8.0), 2.0);
    QCOMPARE(hist::shownMarker(5.0, 2.0, 8.0), 5.0);
}

// ── Result rows in columns (#948) ────────────────────────────────────────────

namespace rg = visivo::resultgrid;

void TestResultPlots::grid_fillsColumnByColumn()
{
    // Seven rows in two columns: 4 down the first, 3 down the second; the order reads down.
    QCOMPARE(rg::cellFor(0, 7, 2).row, 0);
    QCOMPARE(rg::cellFor(0, 7, 2).column, 0);
    QCOMPARE(rg::cellFor(3, 7, 2).row, 3);
    QCOMPARE(rg::cellFor(3, 7, 2).column, 0);
    QCOMPARE(rg::cellFor(4, 7, 2).row, 0);
    QCOMPARE(rg::cellFor(4, 7, 2).column, 1);
    QCOMPARE(rg::cellFor(6, 7, 2).row, 2);
    QCOMPARE(rg::cellFor(6, 7, 2).column, 1);
}

void TestResultPlots::grid_everyRowHasItsOwnCell()
{
    for (int rows : { 1, 2, 5, 8, 13 }) {
        for (int cols = 1; cols <= 5; ++cols) {
            QSet<QPair<int, int>> seen;
            for (int i = 0; i < rows; ++i) {
                const auto c = rg::cellFor(i, rows, cols);
                QVERIFY(c.column >= 0 && c.column < cols);
                seen.insert({ c.row, c.column });
            }
            QCOMPARE(seen.size(), rows);
        }
    }
    QCOMPARE(rg::cellFor(5, 8, 1).row, 5);
    QCOMPARE(rg::cellFor(5, 8, 1).column, 0);
}

void TestResultPlots::grid_columnsKeepRowsWithinTheHeight()
{
    QCOMPARE(rg::columnsFor(11, 4), 3);
    QCOMPARE(rg::columnsFor(4, 4), 1);
    QCOMPARE(rg::columnsFor(5, 4), 2);
    QCOMPARE(rg::columnsFor(0, 4), 1);
    QCOMPARE(rg::columnsFor(7, 0), 7);   // no height: one row per column, never a division by zero
}

void TestResultPlots::grid_sectionsStandSideBySideWhenTheyFit()
{
    // Statistics (11 rows), Peak (4), Flux (8) in a row 4 rows high and 1200 px wide: three, one
    // and two columns of 150 px pairs: 3*150+2*22+16, 150+16, 2*150+22+16 plus gaps.
    const std::vector<rg::SectionSpec> specs{ { 11, 150 }, { 4, 150 }, { 8, 150 } };
    const auto plan = rg::planSections(specs, 1200, 4, 8, 22, 16);
    QCOMPARE(plan.size(), std::size_t(3));
    QCOMPARE(plan[0].columns, 3);
    QCOMPARE(plan[1].columns, 1);
    QCOMPARE(plan[2].columns, 2);
    for (const auto &p : plan)
        QCOMPARE(p.line, 0);
    int total = 8 * 2;
    for (const auto &p : plan)
        total += p.width;
    QVERIFY(total <= 1200);
}

void TestResultPlots::grid_aTallerStripWhenTheLineIsTooWide()
{
    // The same sections in 700 px: the rows allowed grow until the line fits, fewer columns.
    const std::vector<rg::SectionSpec> specs{ { 11, 150 }, { 4, 150 }, { 8, 150 } };
    const auto plan = rg::planSections(specs, 700, 4, 8, 22, 16);
    int total = 8 * 2;
    for (const auto &p : plan) {
        QCOMPARE(p.line, 0);
        total += p.width;
    }
    QVERIFY(total <= 700);
    QVERIFY(plan[0].columns < 3);
}

void TestResultPlots::grid_wrapsToLinesOnlyAsALastResort()
{
    // Nothing fits one line even in a single column each: the boxes wrap, in order.
    const std::vector<rg::SectionSpec> specs{ { 5, 300 }, { 5, 300 }, { 5, 300 } };
    const auto plan = rg::planSections(specs, 700, 5, 8, 22, 16);
    QCOMPARE(plan[0].line, 0);
    QCOMPARE(plan[1].line, 0);
    QCOMPARE(plan[2].line, 1);
    // Sections of many rows asked at a low height would be several columns wide: the wrap
    // pass takes them in one column each (the narrowest), not at the low height's columns.
    const std::vector<rg::SectionSpec> tall{ { 12, 300 }, { 12, 300 }, { 12, 300 } };
    const auto wrapped = rg::planSections(tall, 700, 3, 8, 22, 16);
    for (const auto &p : wrapped) {
        QCOMPARE(p.columns, 1);
        QCOMPARE(p.width, rg::boxWidth(300, 1, 22, 16));
    }
    QCOMPARE(wrapped[0].line, 0);
    QCOMPARE(wrapped[1].line, 0);
    QCOMPARE(wrapped[2].line, 1);
    QVERIFY(rg::planSections({}, 700, 5, 8, 22, 16).empty());
}

void TestResultPlots::grid_askingForOneRowGivesTheFlattestLine()
{
    // A Box's statistics (10 rows), peak (2) and flux (8) in a wide row: one line, and the
    // fewest rows that line allows, whatever the height the row has (the height is then
    // measured and asked of the row).
    const std::vector<rg::SectionSpec> specs{ { 10, 190 }, { 2, 190 }, { 8, 210 } };
    const auto plan = rg::planSections(specs, 1400, 1, 8, 22, 16);
    int width = 0, rows = 0;
    for (std::size_t i = 0; i < plan.size(); ++i) {
        QCOMPARE(plan[i].line, 0);
        width += plan[i].width + (i ? 8 : 0);
        rows = std::max(rows, (specs[i].rows + plan[i].columns - 1) / plan[i].columns);
    }
    QVERIFY(width <= 1400);
    QVERIFY(rows <= 5);
    // One row less would not fit the line.
    const auto flatter = rg::planSections(specs, 1400, 1, 8, 22, 16);
    QCOMPARE(flatter[0].columns, plan[0].columns);
}

void TestResultPlots::grid_sentencesAreNotesNotRows()
{
    QVERIFY(rg::isNoteRow(QString(), u"Computed on valid pixels only."_s));
    QVERIFY(rg::isNoteRow(u"Note"_s, u"short"_s));
    QVERIFY(rg::isNoteRow(u"Flux note"_s, u"x"_s));
    QVERIFY(rg::isNoteRow(u"Result"_s, QString(60, QLatin1Char('x'))));
    QVERIFY(!rg::isNoteRow(u"Mean"_s, u"3527.12 MJy/sr"_s));
    QVERIFY(!rg::isNoteRow(u"Notes taken"_s, u"3"_s));
}

// ── Keys of result tabs (#948) ───────────────────────────────────────────────

void TestResultPlots::resultKey_isPerProduct()
{
    QCOMPARE(rr::resultKey(u"noise"_s), u"result:noise"_s);
    QVERIFY(rr::resultKey(u"a"_s) != rr::resultKey(u"b"_s));
    // Not the key of a region's statistics tab.
    QCOMPARE(rr::regionIdOfStatisticsKey(rr::resultKey(u"5"_s)), -1);
}

// ── Keys and reopen routing of the tool results in the Results row (#1005) ───

void TestResultPlots::productTabKey_isPerKindAndProduct()
{
    QCOMPARE(rr::productTabKey(u"lte"_s, u"win1:lte2"_s), u"lte:win1:lte2"_s);
    QVERIFY(rr::productTabKey(u"lte"_s, u"a"_s) != rr::productTabKey(u"lte"_s, u"b"_s));
    QVERIFY(rr::productTabKey(u"lte"_s, u"a"_s) != rr::productTabKey(u"imagefit"_s, u"a"_s));
    // Not the key of a region's statistics or of a recorded number result.
    QCOMPARE(rr::regionIdOfStatisticsKey(rr::productTabKey(u"lte"_s, u"5"_s)), -1);
    QVERIFY(rr::productTabKey(u"lte"_s, u"a"_s) != rr::resultKey(u"a"_s));
}

void TestResultPlots::productTabKey_roundTripsAndIgnoresOtherKinds()
{
    const QString key = rr::productTabKey(u"power-spectrum"_s, u"win3:ps1"_s);
    QCOMPARE(rr::productOfTabKey(u"power-spectrum"_s, key), u"win3:ps1"_s);
    QVERIFY(rr::productOfTabKey(u"lte"_s, key).isEmpty());
    QVERIFY(rr::productOfTabKey(u"power-spectrum"_s, u"histogram"_s).isEmpty());
    // A kind that is the start of another is not confused with it.
    QVERIFY(rr::productOfTabKey(u"bh"_s, rr::productTabKey(u"bh-history"_s, u"x"_s)).isEmpty());
}

void TestResultPlots::productTabKey_rerunFindsItsTabAndNoOtherKindDoes()
{
    // The same product again meets its tab (a re-run replaces it); another kind's tab of the
    // same product, or another product's, is left alone.
    const QStringList open{ u"histogram"_s, rr::productTabKey(u"imagefit"_s, u"p1"_s),
                            rr::productTabKey(u"lte"_s, u"p1"_s) };
    QCOMPARE(rr::indexOfKey(open, rr::productTabKey(u"lte"_s, u"p1"_s)), 2);
    QCOMPARE(rr::indexOfKey(open, rr::productTabKey(u"lte"_s, u"p2"_s)), -1);
    QCOMPARE(rr::indexOfKey(open, rr::productTabKey(u"sed"_s, u"p1"_s)), -1);
}

void TestResultPlots::powerSpectrumStem_isOnePerSource()
{
    // The same source map gives the same product id and tab key: a re-run replaces them.
    QCOMPARE(rr::powerSpectrumStem(u"moment0"_s), rr::powerSpectrumStem(u"moment0"_s));
    QCOMPARE(rr::productTabKey(u"power-spectrum"_s, rr::powerSpectrumStem(u"moment0"_s)),
             rr::productTabKey(u"power-spectrum"_s, rr::powerSpectrumStem(u"moment0"_s)));
    // Another map has its own, and the window with one image has a stem of its own.
    QVERIFY(rr::powerSpectrumStem(u"moment0"_s) != rr::powerSpectrumStem(u"moment1"_s));
    QCOMPARE(rr::powerSpectrumStem({}), u"powerspectrum"_s);
    QVERIFY(rr::powerSpectrumStem({}) != rr::powerSpectrumStem(u"moment0"_s));
}

void TestResultPlots::reopenStep_routesByWhatTheRowHolds()
{
    using S = rr::ReopenStep;
    QCOMPARE(rr::reopenStep(true, false), S::Raise);      // its tab is open
    QCOMPARE(rr::reopenStep(true, true), S::Raise);       // open wins over a stale parked copy
    QCOMPARE(rr::reopenStep(false, true), S::Restore);    // put away by its box
    QCOMPARE(rr::reopenStep(false, false), S::Recreate);  // closed with its X
}

void TestResultPlots::resultKey_replacementFindsTheSameKeyOnly()
{
    // A second run of the noise estimate meets the tab of the first; another product's does not.
    const QStringList open{ u"histogram"_s, rr::resultKey(u"noise"_s), rr::resultKey(u"quality"_s) };
    QCOMPARE(rr::indexOfKey(open, rr::resultKey(u"noise"_s)), 1);
    QCOMPARE(rr::indexOfKey(open, rr::resultKey(u"other"_s)), -1);
    // A plot without a subject is never replaced; an empty key finds nothing, even among empties.
    QCOMPARE(rr::indexOfKey({ QString(), u"histogram"_s }, QString()), -1);
}

void TestResultPlots::resultTabTitle_isTheToolsTitle()
{
    const QVariantMap record = visivo::encodeResultRecord(u"Image Noise"_s, u"sub"_s, {});
    QCOMPARE(visivo::resultTabTitle(record, u"label"_s), u"Image Noise"_s);
    QCOMPARE(visivo::resultTabTitle({}, u"label"_s), u"label"_s);
}

void TestResultPlots::cubeOffers_listHistogramAndRegionStatistics()
{
    // What the cube window's Results menu offers: the histogram (one at a time) and the numbers
    // of a region (one tab per region, so the offer stays).
    rr::PlotOffer hist;
    hist.title = u"Pixel histogram"_s;
    hist.openKey = u"histogram"_s;
    hist.reason = rr::sliceHistogramReason(true, QString());
    rr::PlotOffer stats;
    stats.title = u"Region statistics"_s;
    stats.openKey = u"result:"_s;
    stats.several = true;
    stats.reason = rr::regionStatsReason(false, QString());
    const QList<rr::PlotOffer> all{ hist, stats };

    QCOMPARE(rr::offersToList(all, {}).size(), 2);
    QVERIFY(rr::offersToList(all, {}).first().possible());
    // No region selected: greyed, with the reason, not hidden.
    QCOMPARE(rr::offersToList(all, {}).last().reason, u"select a region"_s);
    QCOMPARE(rr::offerText(rr::offersToList(all, {}).last()), u"Region statistics (select a region)"_s);
    // With the histogram open it is not offered again; a region's tab does not hide the offer.
    const auto open = rr::offersToList(all, { u"histogram"_s, rr::resultKey(u"region-1"_s) });
    QCOMPARE(open.size(), 1);
    QCOMPARE(open.first().title, u"Region statistics"_s);
    // The reasons: nothing drawn yet wins over the gate's; with a slice the gate's own is kept.
    QCOMPARE(rr::sliceHistogramReason(false, u"x"_s), u"no slice yet"_s);
    QCOMPARE(rr::sliceHistogramReason(true, u"x"_s), u"x"_s);
    QCOMPARE(rr::regionStatsReason(true, QString()), QString());
}

void TestResultPlots::staleRegionNote_saysWhatToDo()
{
    QVERIFY(rr::staleRegionNote(false).isEmpty());
    QVERIFY(rr::staleRegionNote(true).contains(u"Analyse it again"_s));
}

void TestResultPlots::staleChannelNote_namesBothChannelsAndWhatHappens()
{
    const QString waiting = rr::staleChannelNote(rr::ChannelStale::RefreshesWhenShown, 12, 40, {});
    QVERIFY(waiting.contains(u"channel 12"_s));
    QVERIFY(waiting.contains(u"channel 40"_s));
    QVERIFY(waiting.contains(u"when this tab is shown"_s));
    const QString gone = rr::staleChannelNote(rr::ChannelStale::SurfaceUnavailable, 12, 40,
                                              u"a map is shown under the slice"_s);
    QVERIFY(gone.contains(u"channel 12"_s));
    QVERIFY(gone.contains(u"a map is shown under the slice"_s));
    QVERIFY(gone.contains(u"cannot be measured"_s));
    // Never an empty note: a tab with another channel's numbers always says so.
    QVERIFY(!waiting.isEmpty() && !gone.isEmpty());
}
