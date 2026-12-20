#include "TestVolumeOpacityRamp.h"

#include "CinematicGate.h"
#include "ColourBarLayout.h"
#include "ThresholdShare.h"
#include "VolumeOpacityRamp.h"

#include <QtTest>

#include <algorithm>
#include <vector>

namespace {

using LutScale::Mode;
namespace vr = visivo::volramp;

// vtkPiecewiseFunction: nodes sorted by position, a repeated position replaced by the
// last, clamped to the first and last node, linear between.
double opacityAt(const vr::Knots &knots, double x)
{
    std::vector<std::pair<double, double>> nodes;
    for (const auto &k : knots) {
        const auto same = std::find_if(nodes.begin(), nodes.end(),
                                       [&](const auto &n) { return n.first == k.first; });
        if (same != nodes.end())
            same->second = k.second;
        else
            nodes.push_back(k);
    }
    std::sort(nodes.begin(), nodes.end());
    if (x <= nodes.front().first)
        return nodes.front().second;
    if (x >= nodes.back().first)
        return nodes.back().second;
    for (std::size_t i = 1; i < nodes.size(); ++i) {
        if (x <= nodes[i].first) {
            const double t = (x - nodes[i - 1].first) / (nodes[i].first - nodes[i - 1].first);
            return nodes[i - 1].second + t * (nodes[i].second - nodes[i - 1].second);
        }
    }
    return nodes.back().second;
}

} // namespace

void TestVolumeOpacityRamp::minIpIsOpaqueLowAndTransparentAtAndAboveTheThreshold()
{
    const auto k = vr::minIntensityKnots(Mode::Linear, 2.0, 3.0, -2.0, 8.0);
    QCOMPARE(opacityAt(k, -2.0), 1.0);
    QVERIFY(opacityAt(k, 0.0) > 0.5);
    QCOMPARE(opacityAt(k, 3.0), 0.0);
    for (double x : { 3.5, 5.0, 8.0 })
        QCOMPARE(opacityAt(k, x), 0.0);
    // The mirror of the other modes' knots: 0.9, 0.6 and 0.25 at 20, 5 and 1 % of the span.
    QCOMPARE(opacityAt(k, 3.0 - 2.0), 0.9);
    QVERIFY(qAbs(opacityAt(k, 3.0 - 0.5) - 0.6) < 1e-12);
    QVERIFY(qAbs(opacityAt(k, 3.0 - 0.1) - 0.25) < 1e-12);
}

void TestVolumeOpacityRamp::minIpFollowsTheScale()
{
    // Positive data over decades, a threshold in the middle on the log scale.
    const double lower = 1e-3, upper = 1e3, threshold = 1.0;
    for (Mode mode : { Mode::Log, Mode::Sqrt, Mode::Square }) {
        const auto k = vr::minIntensityKnots(mode, 2.0, threshold, lower, upper);
        QVERIFY2(opacityAt(k, lower) > 0.0, "opaque at the lower end");
        QCOMPARE(opacityAt(k, threshold), 0.0);
        for (double x : { 2.0, 50.0, 1e3 })
            QCOMPARE(opacityAt(k, x), 0.0);
        // Falling: a value further below the threshold is at least as opaque.
        double previous = 2.0;
        for (double x = lower; x < threshold; x += (threshold - lower) / 97.0) {
            const double a = opacityAt(k, x);
            QVERIFY2(a <= previous + 1e-9, qPrintable(QStringLiteral("rises at %1").arg(x)));
            previous = a;
        }
    }
    // On a log scale the ramp is spread over the decades: a decade under the threshold
    // is not yet transparent, though it is linear-close to it.
    const auto log = vr::minIntensityKnots(Mode::Log, 2.0, 1.0, 1e-3, 1e3);
    QVERIFY(opacityAt(log, 0.1) > 0.2);
}

void TestVolumeOpacityRamp::minIpThresholdAtTheEndsShowsEverythingOrNothing()
{
    const auto top = vr::minIntensityKnots(Mode::Linear, 2.0, 8.0, -2.0, 8.0);
    QCOMPARE(opacityAt(top, -2.0), 1.0);
    QVERIFY(opacityAt(top, 0.0) > 0.5);
    // The whole cube, its last fraction included.
    for (double x : { -2.0, 0.0, 7.9, 8.0 })
        QCOMPARE(opacityAt(top, x), 1.0);
    const auto past = vr::minIntensityKnots(Mode::Linear, 2.0, 80.0, -2.0, 8.0);
    QCOMPARE(opacityAt(past, 0.0), opacityAt(top, 0.0));   // above the data: taken as the top
    for (double threshold : { -2.0, -5.0 }) {
        const auto none = vr::minIntensityKnots(Mode::Linear, 2.0, threshold, -2.0, 8.0);
        for (double x : { -2.0, 0.0, 5.0, 8.0 })
            QCOMPARE(opacityAt(none, x), 0.0);
    }
    // No range: the flat ramp the other modes fall back to.
    const auto flat = vr::minIntensityKnots(Mode::Linear, 2.0, 1.0, 2.0, 2.0);
    QVERIFY(opacityAt(flat, 2.0) > 0.0);
}

void TestVolumeOpacityRamp::minIpNodesAreOrderedAndInRange()
{
    for (Mode mode : { Mode::Linear, Mode::Log, Mode::Sqrt }) {
        for (double threshold : { 0.002, 0.01, 1.0, 400.0, 1e3 }) {
            const auto k = vr::minIntensityKnots(mode, 2.0, threshold, 1e-3, 1e3);
            QVERIFY(!k.empty());
            for (std::size_t i = 0; i < k.size(); ++i) {
                QVERIFY(k[i].second >= 0.0 && k[i].second <= 1.0);
                QVERIFY(k[i].first >= 1e-3 && k[i].first <= 1e3);
                if (i > 0)
                    QVERIFY2(k[i].first > k[i - 1].first, "ascending, no repeated position");
            }
            // At the threshold nothing; at the top of the range the whole cube.
            QCOMPARE(opacityAt(k, std::min(threshold, 1e3)), threshold >= 1e3 ? 1.0 : 0.0);
        }
    }
}

void TestVolumeOpacityRamp::minIpThresholdStartsAtTheTopAndTheOthersComeBack()
{
    vr::MinIpThreshold memory;
    // Composite at 2.0: MinIP opens on the whole cube, the top of the range.
    QCOMPARE(memory.enter(2.0, 8.0), 8.0);
    // Back to Composite / MIP: the threshold they had.
    QCOMPARE(memory.leave().value(), 2.0);
    QVERIFY(!memory.leave().has_value());   // nothing left behind twice
    // The user lowers it in MinIP; the next entry starts from theirs, the others keep theirs.
    QCOMPARE(memory.enter(2.5, 8.0), 8.0);
    memory.userSet(5.0);
    QCOMPARE(memory.leave().value(), 2.5);
    QCOMPARE(memory.enter(3.0, 8.0), 5.0);
    QCOMPARE(memory.leave().value(), 3.0);
    // A unit change rescales both remembered numbers; a new cube forgets them.
    memory.enter(3.0, 8.0);
    memory.scale(10.0);
    QCOMPARE(memory.own.value(), 50.0);
    QCOMPARE(memory.leave().value(), 30.0);
    memory.enter(1.0, 2.0);
    memory.reset();
    QVERIFY(!memory.own && !memory.outside);
    QCOMPARE(memory.enter(1.0, 2.0), 2.0);   // the top again, not the last cube's own
}

void TestVolumeOpacityRamp::theSessionIsToldTheThresholdAcrossMinIp()
{
    // Not user-set, not MinIP, nothing moved by a switch: the session keeps its default.
    QVERIFY(!vr::clientOwnsThreshold(false, false, 0));
    QVERIFY(!vr::clientOwnsThreshold(false, false, 1));
    // The user's, one a blend switch put on the view, and MinIP's own start are the client's.
    QVERIFY(vr::clientOwnsThreshold(true, false, 0));
    QVERIFY(vr::clientOwnsThreshold(false, true, 0));
    QVERIFY(vr::clientOwnsThreshold(false, false, 2));
    // A switch across MinIP either way is a move; Composite <-> MIP is not.
    QVERIFY(vr::crossesMinIp(0, 2));
    QVERIFY(vr::crossesMinIp(2, 1));
    QVERIFY(!vr::crossesMinIp(0, 1));
    QVERIFY(!vr::crossesMinIp(2, 2));
}

void TestVolumeOpacityRamp::minIpShareCountsTheVoxelsBelow()
{
    const std::vector<float> v{ -2.f, -1.f, 0.f, 1.f, 2.f, 3.f, 4.f, 5.f };
    const auto above = visivo::shareAbove(v.data(), v.size(), 2.5, -100.0);
    const auto below = visivo::shareAbove(v.data(), v.size(), 2.5, -100.0, 1u << 21, true);
    QVERIFY(above && below);
    QCOMPARE(*above, 3.0 / 8.0);
    QCOMPARE(*below, 5.0 / 8.0);
    QCOMPARE(*above + *below, 1.0);
}

void TestVolumeOpacityRamp::minIpCaptionAndShareSayBelow()
{
    namespace cb = visivo::colourbar;
    QCOMPARE(cb::thresholdCaption(0.25, 0.0, 1.0), QStringLiteral("threshold 0.25"));
    QCOMPARE(cb::thresholdCaption(0.25, 0.0, 1.0, false, true),
             QStringLiteral("threshold \u2264 0.25"));
    QVERIFY(cb::thresholdCaption(3.0, 0.0, 1.0, false, true).endsWith(QStringLiteral("> Max")));
    QCOMPARE(visivo::shareAboveText(0.35), QStringLiteral("35 % of voxels above"));
    QCOMPARE(visivo::shareAboveText(0.35, false, true), QStringLiteral("35 % of voxels below"));
    QCOMPARE(visivo::shareAboveText(0.0, true, true), QStringLiteral("< 0.01 % of voxels below"));
}

void TestVolumeOpacityRamp::cinematicActsInCompositeAndTheIsosurfaceOnThisMachine()
{
    namespace ci = visivo::cinematic;
    const auto composite = ci::gate(false, false, 0);
    QVERIFY(composite.enabled);
    QVERIFY(!composite.tooltip.isEmpty());
    for (int blend : { 1, 2 }) {
        const auto g = ci::gate(false, false, blend);
        QVERIFY(!g.enabled);
        QCOMPARE(g.tooltip, QStringLiteral("Acts in Composite only"));
    }
    // The isosurface has its own lighting: the hidden volume's blend mode does not matter.
    for (int blend : { 0, 1, 2 }) {
        const auto iso = ci::gate(true, false, blend);
        QVERIFY(iso.enabled);
        QVERIFY(iso.tooltip != composite.tooltip);
    }
    // The backend's view is not lit here, whatever the mode.
    for (int blend : { 0, 1, 2 }) {
        const auto remote = ci::gate(false, true, blend);
        QVERIFY(!remote.enabled);
        QVERIFY(remote.tooltip.contains(QStringLiteral("Local")));
    }
}

void TestVolumeOpacityRamp::cinematicChoiceIsKeptWhereItDoesNotAct()
{
    namespace ci = visivo::cinematic;
    // Ticked in Composite: drawn. Off in MIP (the choice stays ticked in the box), drawn
    // again when the view comes back to Composite.
    QVERIFY(ci::applied(true, ci::gate(false, false, 0)));
    QVERIFY(!ci::applied(true, ci::gate(false, false, 1)));
    QVERIFY(!ci::applied(true, ci::gate(false, false, 2)));
    QVERIFY(ci::applied(true, ci::gate(false, false, 0)));
    // Never drawn when not wanted.
    QVERIFY(!ci::applied(false, ci::gate(false, false, 0)));
}
