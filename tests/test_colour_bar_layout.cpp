#include "TestColourBarLayout.h"

#include "gui/ColourBarLayout.h"

#include <QtTest>

#include <cmath>

using namespace Qt::Literals::StringLiterals;
namespace cb = visivo::colourbar;

void TestColourBarLayout::barIsAsWideAsItsWidestText()
{
    const int reserve = 100;
    // Labels wider than the title: the strip, the tick and the labels.
    QCOMPARE(cb::barWidth(60, 20, 0, 0, reserve),
             std::max(cb::kPad + cb::kSwatchWidth + cb::kTickLength + 4 + 60 + cb::kPad,
                      cb::kPad + reserve + cb::kPad));
    // A long title widens the bar past the reserved caption.
    QCOMPARE(cb::barWidth(10, 400, 0, 0, reserve), cb::kPad + 400 + cb::kPad);
    // So does a note.
    QCOMPARE(cb::barWidth(10, 20, 300, 0, reserve), cb::kPad + 300 + cb::kPad);
}

void TestColourBarLayout::barKeepsRoomForTheLongestCaption()
{
    // The width does not change with the caption's own text, as long as that is
    // shorter than the reserve: the bar does not shift as the threshold moves.
    QCOMPARE(cb::barWidth(30, 10, 0, 40, 120), cb::barWidth(30, 10, 0, 90, 120));
    QCOMPARE(cb::barWidth(30, 10, 0, 0, 120), cb::barWidth(30, 10, 0, 90, 120));
}

void TestColourBarLayout::columnIsEmptyWithoutBars()
{
    // No bar, no strip: the data has the whole view.
    QCOMPARE(cb::columnWidth({}), 0);
}

void TestColourBarLayout::columnHoldsBarsSideBySide()
{
    const int one = cb::columnWidth({ 90 });
    QCOMPARE(one, cb::kDataGap + 90 + cb::kColumnMargin);
    // Two bars: both widths and one gap between them.
    const int two = cb::columnWidth({ 90, 110 });
    QCOMPARE(two, cb::kDataGap + 90 + cb::kBarGap + 110 + cb::kColumnMargin);
    QVERIFY(two > one);
    // Three, as the main bar and two fields.
    QCOMPARE(cb::columnWidth({ 90, 90, 90 }),
             cb::kDataGap + 270 + 2 * cb::kBarGap + cb::kColumnMargin);
}

void TestColourBarLayout::offsetsStartAtTheEdge()
{
    const QVector<int> widths{ 90, 110, 80 };
    const QVector<int> offsets = cb::offsetsFromRight(widths);
    QCOMPARE(offsets.size(), 3);
    QCOMPARE(offsets[0], 0);
    QCOMPARE(offsets[1], 90 + cb::kBarGap);
    QCOMPARE(offsets[2], 90 + cb::kBarGap + 110 + cb::kBarGap);
    // The last bar's reach is what the column is as wide as (less its gaps to
    // the data and the margin).
    QCOMPARE(cb::columnWidth(widths), cb::kDataGap + offsets[2] + 80 + cb::kColumnMargin);
}

void TestColourBarLayout::ticksAreFiveLabelledQuarters()
{
    const auto ticks = cb::scaleTicks([](double u) { return 10.0 * u; });
    QCOMPARE(ticks.size(), 5);
    QCOMPARE(ticks[0].first, 0.0);
    QCOMPARE(ticks[2].first, 0.5);
    QCOMPARE(ticks[4].first, 1.0);
    QCOMPARE(ticks[0].second, u"0"_s);
    QCOMPARE(ticks[2].second, u"5"_s);
    QCOMPARE(ticks[4].second, u"10"_s);
}

void TestColourBarLayout::ticksFollowTheScale()
{
    // A log bar over 1..10000: each label is its value, the position is the
    // quarter of the bar, and the labels are the one notation of tickLabels().
    const auto ticks = cb::scaleTicks([](double u) { return std::pow(10.0, 4.0 * u); });
    QCOMPARE(ticks.size(), 5);
    QVector<double> values;
    for (const auto &tick : ticks)
        values << std::pow(10.0, 4.0 * tick.first);
    QStringList expected = visivo::tickLabels(values);
    for (int i = 0; i < 5; ++i)
        QCOMPARE(ticks[i].second, expected[i]);
    QCOMPARE(ticks[0].second.toDouble(), 1.0);
    QCOMPARE(ticks[4].second.toDouble(), 10000.0);
    // A power scale (the bar's colours at t^2): the value at the middle is a quarter
    // of the way, not the half.
    const auto power = cb::scaleTicks([](double u) { return u * u * 8.0; });
    QCOMPARE(power[2].second.toDouble(), 2.0);
}

void TestColourBarLayout::thresholdCaptionSaysWhenOutsideTheRange()
{
    QCOMPARE(cb::thresholdCaption(0.25, 0.0, 1.0), u"threshold 0.25"_s);
    QCOMPARE(cb::thresholdCaption(-2.0, 0.0, 1.0), u"threshold -2 < Min"_s);
    QCOMPARE(cb::thresholdCaption(3.0, 0.0, 1.0), u"threshold 3 > Max"_s);
}
