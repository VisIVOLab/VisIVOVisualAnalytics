// test_moment_range.cpp
// See TestMomentRange.h.

#include "TestMomentRange.h"

#include "MomentDisplayRange.h"

#include <QTest>

#include <algorithm>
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
    s.seeded(0.0, 3.0e5);
    s.chosen();                 // the user clipped it
    QVERIFY(s.userSet);
    s.seeded(0.0, 2.5e4);       // Reset puts the product's default back
    QVERIFY(!s.userSet);        // so a recompute takes the next default
}

void TestMomentRange::aChosenRangeEqualToTheCurrentOneIsStillChosen()
{
    // Clicking a percentile whose range is the one in force changes nothing, so no
    // range signal is emitted; the button says so itself.
    mr::PaneRangeState s;
    s.seeded(0.0, 100.0);
    s.chosen();
    QVERIFY(s.userSet);
}

void TestMomentRange::theEditorReadsMinAlsoOnALogStretch()
{
    mr::PaneRangeState s;
    s.seeded(0.5, 100.0);                 // a log stretch needs no floor: Min is the data's
    s.editorApplied(2.0, 100.0);          // only Min was typed
    QVERIFY(s.userSet);
}

void TestMomentRange::theEditorsRoundingIsNotATypedClip()
{
    mr::PaneRangeState s;
    s.seeded(-1.23456789, 24.5437218);
    // A colour-map-only edit writes back what the editor shows, six digits.
    s.editorApplied(-1.23457, 24.5437);
    QVERIFY(!s.userSet);
    // A real change is seen.
    s.editorApplied(-1.23457, 24.5);
    QVERIFY(s.userSet);
    QVERIFY(mr::sameAtDisplayedPrecision(24.5437218, 24.5437));
    QVERIFY(!mr::sameAtDisplayedPrecision(24.5, 25.0));
}

void TestMomentRange::aStretchOnADefaultPaneMovesItsSeed()
{
    mr::PaneRangeState s;
    s.seeded(-3.0, 50.0);
    s.followedStretch(0.2, 50.0);         // log floors the low end
    s.editorApplied(0.2, 50.0);           // an edit that keeps the floored range
    QVERIFY(!s.userSet);
    // A switch to log floors the low end in the table: not a typed clip.
    mr::PaneRangeState f;
    f.seeded(-3.0, 50.0);
    f.editorApplied(0.2, 50.0, 0.2, 50.0);
    QVERIFY(!f.userSet);
    f.editorApplied(0.5, 50.0, 0.2, 50.0);
    QVERIFY(f.userSet);
    // On a chosen range the seed stays: the user's clip is not a default.
    mr::PaneRangeState c;
    c.seeded(0.0, 10.0);
    c.chosen();
    c.followedStretch(1.0, 10.0);
    QCOMPARE(c.seedLo, 0.0);
}
