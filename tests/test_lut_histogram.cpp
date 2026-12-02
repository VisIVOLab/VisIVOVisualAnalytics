// test_lut_histogram.cpp
// See TestLutHistogram.h.

#include "TestLutHistogram.h"

#include "HistogramCounts.h"
#include "LutHistogram.h"

#include <QJsonDocument>
#include <QTest>

using visivo::backendVolumeHistogram;
using visivo::LutHistogram;

namespace {
QJsonObject json(const char *text)
{
    return QJsonDocument::fromJson(QByteArray(text)).object();
}
const std::optional<std::pair<double, double>> noLevels;
} // namespace

void TestLutHistogram::countsOfAnAnswerAreRead()
{
    const auto c = visivo::parseHistogramCounts(
            json(R"({"valid": true, "min": 0, "max": 4, "histogram_counts": [5, 0, 12, 3]})"));
    QCOMPARE(c.size(), std::size_t(4));
    QCOMPARE(c[0], 5.0);
    QCOMPARE(c[2], 12.0);
}

void TestLutHistogram::anAnswerWithoutCountsGivesNone()
{
    // An older backend, or a cube whose values are all the same.
    QVERIFY(visivo::parseHistogramCounts(json(R"({"valid": true, "min": 1, "max": 1})")).empty());
}

void TestLutHistogram::aMalformedCountIsDropped()
{
    QVERIFY(visivo::parseHistogramCounts(json(R"({"histogram_counts": [1, "x", 3]})")).empty());
}

void TestLutHistogram::beforeAnyAnswerTheEditorSaysLoading()
{
    const LutHistogram h = backendVolumeHistogram(false, false, 0.0, 0.0, {}, 0.0, noLevels);
    QVERIFY(h.pending);
    QVERIFY(!h.hasRange());
    QVERIFY(!h.hasCounts());
}

void TestLutHistogram::theSessionsRangeSetsTheAxisWhileLoading()
{
    const LutHistogram h =
            backendVolumeHistogram(false, false, 0.0, 0.0, {}, 0.0, std::make_pair(-1.0, 8.0));
    QVERIFY(h.pending);
    QVERIFY(h.hasRange());
    QCOMPARE(h.lo, -1.0);
    QCOMPARE(h.hi, 8.0);
    QVERIFY(!h.hasCounts());
}

void TestLutHistogram::theAnswersCountsAreTheHistogram()
{
    // The bins sit over the range they were counted in, not the session's.
    const LutHistogram h = backendVolumeHistogram(true, false, 0.0, 10.0, { 1, 2, 3, 4 }, 0.4,
                                                  std::make_pair(-1.0, 12.0));
    QVERIFY(!h.pending);
    QVERIFY(h.hasCounts());
    QCOMPARE(h.lo, 0.0);
    QCOMPARE(h.hi, 10.0);
    QCOMPARE(h.counts.size(), std::size_t(4));
}

void TestLutHistogram::aFailedAnswerStopsSayingLoading()
{
    const LutHistogram h =
            backendVolumeHistogram(false, true, 0.0, 0.0, {}, 0.0, std::make_pair(0.0, 5.0));
    QVERIFY(!h.pending);
    QVERIFY(!h.hasCounts());
    QVERIFY(h.hasRange());
}

void TestLutHistogram::anAnswerWithoutCountsIsNotLoading()
{
    const LutHistogram h = backendVolumeHistogram(true, false, 0.0, 10.0, {}, 0.0, noLevels);
    QVERIFY(!h.pending);
    QVERIFY(!h.hasCounts());
    QCOMPARE(h.hi, 10.0);   // the answer's own range still sets the axis
}

void TestLutHistogram::aConstantCubeHasNoCounts()
{
    const LutHistogram h = backendVolumeHistogram(true, false, 3.0, 3.0, { 100 }, 0.0, noLevels);
    QVERIFY(!h.hasCounts());
    QVERIFY(!h.hasRange());
    QVERIFY(!h.pending);
}

void TestLutHistogram::theLogFloorComesFromThePositivePercentile()
{
    // Data over 0..1e9 with most values near 1: the floor is the sample's own
    // percentile, not a coarse bin's centre (about 2e6).
    const LutHistogram h = backendVolumeHistogram(true, false, 0.0, 1e9, std::vector<double>(256, 1.0),
                                                  1.2, noLevels);
    QCOMPARE(h.positiveFloor(), 1.2);
    QCOMPARE(h.positiveP1, 1.2);
}

void TestLutHistogram::theLogFloorNeverReachesAboveTwelveDecadesBelowThePeak()
{
    // The shared rule (LutScale::logFloor): a residual near zero does not set it.
    const LutHistogram h = backendVolumeHistogram(true, false, 0.0, 1e9, std::vector<double>(4, 1.0),
                                                  1e-30, noLevels);
    QCOMPARE(h.positiveFloor(), 1e9 * LutScale::logFloorRatio);
}

void TestLutHistogram::noPositiveValueGivesNoLogFloor()
{
    const LutHistogram h = backendVolumeHistogram(true, false, -10.0, -1.0, { 3, 4 }, 0.0, noLevels);
    QCOMPARE(h.positiveFloor(), 0.0);
}
