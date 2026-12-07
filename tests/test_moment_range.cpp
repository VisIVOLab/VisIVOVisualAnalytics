// test_moment_range.cpp
// See TestMomentRange.h.

#include "TestMomentRange.h"

#include "MomentDisplayRange.h"

#include <QTest>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <random>
#include <vector>

namespace mr = visivo::momentrange;

namespace {
// A velocity map with a skewed, bounded spread: values between 6.4 and 24.2.
std::vector<double> boundedVelocities()
{
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> u(6.4, 24.2);
    std::vector<double> v(5000);
    for (double &x : v)
        x = u(rng);
    v[0] = 6.4;
    v[1] = 24.2;
    return v;
}
} // namespace

void TestMomentRange::aBoundedVelocityMapIsNotShownOnAWiderBar()
{
    const auto v = boundedVelocities();
    double lo = 0., hi = 0.;
    QVERIFY(mr::robustSymmetricRange(v, lo, hi));
    // Symmetric about the median, and no wider than the farthest pixel from it:
    // 4 robust sigmas of this spread would reach far past both ends. Every
    // pixel is inside (out-of-range pixels are hidden in a velocity pane).
    std::vector<double> s = v;
    std::sort(s.begin(), s.end());
    const double med = s[s.size() / 2];
    QVERIFY(std::abs((lo + hi) / 2.0 - med) < 0.05);
    QVERIFY2(lo <= 6.4 + 1e-9 && hi >= 24.2 - 1e-9, "a pixel would be hidden");
    const double reach = std::max(med - 6.4, 24.2 - med);
    QVERIFY2(hi - lo <= 2.0 * reach + 0.1, qPrintable(QString::number(hi - lo)));
}

void TestMomentRange::noiseSpikesDoNotSetTheVelocityRange()
{
    std::mt19937 rng(3);
    std::normal_distribution<double> g(15.0, 2.0);
    std::vector<double> v(20000);
    for (double &x : v)
        x = g(rng);
    for (int i = 0; i < 30; ++i)
        v[i] = (i % 2 ? 1.0 : -1.0) * 3.0e5;   // channel-velocity garbage
    double lo = 0., hi = 0.;
    QVERIFY(mr::robustSymmetricRange(v, lo, hi));
    QVERIFY(hi - lo < 30.0);
    QVERIFY(lo < 15.0 && hi > 15.0);
    // NaN pixels are ignored.
    v.push_back(std::numeric_limits<double>::quiet_NaN());
    double lo2 = 0., hi2 = 0.;
    QVERIFY(mr::robustSymmetricRange(v, lo2, hi2));
    QCOMPARE(lo2, lo);
    QCOMPARE(hi2, hi);
}

void TestMomentRange::aDegenerateMapKeepsItsTrueRange()
{
    double lo = 0., hi = 0.;
    QVERIFY(!mr::robustSymmetricRange(std::vector<double>(100, 3.0), lo, hi));   // no spread
    QVERIFY(!mr::robustSymmetricRange(std::vector<double>{ 1, 2, 3 }, lo, hi));  // too few
}

void TestMomentRange::aResetClipIsADefaultAgain()
{
    mr::PaneRangeState s;
    s.seeded();
    s.chosen();                 // the user clipped it
    QVERIFY(s.userSet);
    s.seeded();                 // Reset puts the product's default back
    QVERIFY(!s.userSet);        // so a recompute takes the next default
}

void TestMomentRange::aChosenRangeEqualToTheCurrentOneIsStillChosen()
{
    // Clicking a percentile whose range is the one in force changes nothing, so no
    // range signal is emitted; the button says so itself.
    mr::PaneRangeState s;
    s.seeded();
    s.chosen();
    QVERIFY(s.userSet);
}

void TestMomentRange::aColourMapOrScaleEditInTheEditorIsNoChoice()
{
    // The editor rewrites the whole table on every apply (a log stretch floors the low end
    // with its own dataset-derived floor, the fields round to six digits): none of that is
    // a clip, whatever range it ends on.
    mr::PaneRangeState s;
    s.seeded();
    mr::editorApplied(s, /*rangeEdited=*/false);
    QVERIFY(!s.userSet);
}

void TestMomentRange::aTypedMinOrMaxInTheEditorIsAChoice()
{
    mr::PaneRangeState s;
    s.seeded();
    mr::editorApplied(s, /*rangeEdited=*/true);
    QVERIFY(s.userSet);
}

void TestMomentRange::aRefusedRangeIsNoChoice()
{
    std::array<mr::PaneRangeState, 4> st{};
    const double nan = std::numeric_limits<double>::quiet_NaN();
    QVERIFY(!mr::rangeActionApplied(st, 0, { 1 }, 5.0, 5.0));    // Min == Max
    QVERIFY(!mr::rangeActionApplied(st, 0, { 1 }, 7.0, 2.0));    // Min > Max
    QVERIFY(!mr::rangeActionApplied(st, 0, { 1 }, nan, 2.0));
    QVERIFY(!st[0].userSet);
    QVERIFY(!st[1].userSet);
    QVERIFY(mr::rangeActionApplied(st, 0, { 1 }, 2.0, 7.0));
    QVERIFY(st[0].userSet);
}

void TestMomentRange::aLinkedPeerAlreadyOnTheRangeIsMarkedToo()
{
    // Two linked panes on the full range, 100% clicked: the range does not change, so no
    // change reaches the peer; the action marks it as it marks the pane it came from.
    std::array<mr::PaneRangeState, 4> st{};
    QVERIFY(mr::rangeActionApplied(st, 1, { 3 }, 0.0, 10.0));
    QVERIFY(st[1].userSet);
    QVERIFY(st[3].userSet);
    QVERIFY(!st[0].userSet);
    QVERIFY(!st[2].userSet);
}
