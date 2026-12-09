// test_field_overlay.cpp
// See TestFieldOverlay.h.

#include "TestFieldOverlay.h"

#include "FieldOverlay.h"

#include <QtTest>

#include <array>
#include <cmath>
#include <vector>

using namespace visivo::fields;
using visivo::blend::Rgba8;

namespace {

using Px = std::array<std::uint8_t, 4>;

Rgba8 over(std::initializer_list<std::pair<Px, double>> layers, Layout layout = Layout::Layered)
{
    std::vector<Px> store;
    for (const auto &l : layers)
        store.push_back(l.first);
    std::vector<ColourLayer> v;
    std::size_t i = 0;
    for (const auto &l : layers)
        v.push_back({ store[i++].data(), l.second });
    Rgba8 out;
    compose(layout, v, 1, &out);
    return out;
}

bool same(const Rgba8 &c, int r, int g, int b, int a, int tol = 1)
{
    return std::abs(c.r - r) <= tol && std::abs(c.g - g) <= tol && std::abs(c.b - b) <= tol
            && std::abs(c.a - a) <= tol;
}

}   // namespace

void TestFieldOverlay::aPositiveFieldOverThreeDecadesPrefersLog()
{
    QVERIFY(prefersLog(1e-12, 1e-3));
    QVERIFY(prefersLog(2.0, 2000.0));
    QVERIFY(!prefersLog(1.0, 999.0));   // under three decades
}

void TestFieldOverlay::aSignedOrNarrowFieldStaysLinear()
{
    QVERIFY(!prefersLog(-1.0, 1e6));    // noise around zero: a radio cube
    QVERIFY(!prefersLog(0.0, 1e6));     // zero is not positive
    QVERIFY(!prefersLog(1.0, std::nan("")));
}

void TestFieldOverlay::aCubeThroughItsLineMaskOpensOnSqrt()
{
    // A radio line cube (noise around zero) drawn through its default mask.
    QCOMPARE(defaultScale(-0.01, 0.5, true), LutScale::Mode::Sqrt);
    // No mask (continuum, a non-line cube): unchanged, linear.
    QCOMPARE(defaultScale(-0.01, 0.5, false), LutScale::Mode::Linear);
    // Positive data over three decades is Log whatever the mask says.
    QCOMPARE(defaultScale(1e-9, 1.0, true), LutScale::Mode::Log);
    QCOMPARE(defaultScale(1e-9, 1.0, false), LutScale::Mode::Log);
}

void TestFieldOverlay::everyStretchOfTheWindowIsOfferedToAnAddedField()
{
    // The combo lists LutScale's modes in order: its index is the mode.
    QCOMPARE(scaleFromIndex(0), LutScale::Mode::Linear);
    QCOMPARE(scaleFromIndex(1), LutScale::Mode::Log);
    QCOMPARE(scaleFromIndex(2), LutScale::Mode::Sqrt);
    QCOMPARE(scaleFromIndex(3), LutScale::Mode::Square);
    QCOMPARE(scaleFromIndex(4), LutScale::Mode::Power);
    for (int i = 0; i <= static_cast<int>(LutScale::Mode::Power); ++i)
        QCOMPARE(static_cast<int>(scaleFromIndex(i)), i);
    // A stray index (no selection is -1) leaves the field linear.
    QCOMPARE(scaleFromIndex(-1), LutScale::Mode::Linear);
    QCOMPARE(scaleFromIndex(99), LutScale::Mode::Linear);
}

void TestFieldOverlay::onlyThePowerStretchTakesAnExponent()
{
    QVERIFY(usesGamma(LutScale::Mode::Power));
    for (auto m : { LutScale::Mode::Linear, LutScale::Mode::Log, LutScale::Mode::Sqrt,
                    LutScale::Mode::Square })
        QVERIFY(!usesGamma(m));
    // The exponents the stretches resample the colours with.
    QCOMPARE(LutScale::exponent(LutScale::Mode::Sqrt, 3.0), 0.5);
    QCOMPARE(LutScale::exponent(LutScale::Mode::Square, 3.0), 2.0);
    QCOMPARE(LutScale::exponent(LutScale::Mode::Power, 3.0), 3.0);
    QVERIFY(LutScale::isResampled(LutScale::Mode::Sqrt));
    QVERIFY(!LutScale::isResampled(LutScale::Mode::Log));
}

void TestFieldOverlay::quantileIgnoresBlanksAndClamps()
{
    std::vector<float> v{ 5, NAN, 1, 3, INFINITY, 2, 4 };
    QCOMPARE(quantile(v, 0.0), 1.0);
    std::vector<float> w{ 5, NAN, 1, 3, INFINITY, 2, 4 };
    QCOMPARE(quantile(w, 1.0), 5.0);
    std::vector<float> m{ 5, 1, 3, 2, 4 };
    QCOMPARE(quantile(m, 0.5), 3.0);
    std::vector<float> high{ 5, 1, 3 };
    QCOMPARE(quantile(high, 7.0), 5.0);     // q clamped to 1
    std::vector<float> none{ NAN };
    QVERIFY(std::isnan(quantile(none, 0.5)));
}

void TestFieldOverlay::layeredOpaqueTopHidesTheBottom()
{
    const Rgba8 c = over({ { { 255, 0, 0, 255 }, 1.0 }, { { 0, 0, 255, 255 }, 1.0 } });
    QVERIFY(same(c, 0, 0, 255, 255));
}

void TestFieldOverlay::layeredOpacityMixesTheLayers()
{
    // Half-opaque blue over opaque red: an even mix, fully opaque.
    const Rgba8 c = over({ { { 255, 0, 0, 255 }, 1.0 }, { { 0, 0, 255, 255 }, 0.5 } });
    QVERIFY(same(c, 128, 0, 128, 255));
    // The same over nothing: the colour of the layer at half alpha.
    const Rgba8 d = over({ { { 0, 0, 255, 255 }, 0.5 } });
    QVERIFY(same(d, 0, 0, 255, 128));
}

void TestFieldOverlay::layeredBlankTopLeavesTheBottom()
{
    const Rgba8 c = over({ { { 255, 0, 0, 255 }, 1.0 }, { { 0, 0, 255, 0 }, 1.0 } });
    QVERIFY(same(c, 255, 0, 0, 255));
}

void TestFieldOverlay::layeredNothingIsTransparent()
{
    QVERIFY(same(over({ { { 9, 9, 9, 0 }, 1.0 } }), 0, 0, 0, 0));
    QVERIFY(same(over({ { { 9, 9, 9, 255 }, 0.0 } }), 0, 0, 0, 0));
}

void TestFieldOverlay::quietPixelsOfAnUpperLayerLetTheOneBelowShow()
{
    // The top field is black at its floor and bright in a clump: over a red
    // bottom, the floor must not hide it.
    const Px red{ 255, 0, 0, 255 };
    std::array<std::uint8_t, 8> top{ 0, 0, 0, 255, 255, 255, 255, 255 };
    const std::array<float, 2> values{ 0.0f, 5.0f };
    clearBelowLimit(top.data(), values.data(), 2, /*lowerLimit=*/0.0, false, 0.0);
    QCOMPARE(int(top[3]), 0);     // at the limit: transparent
    QCOMPARE(int(top[7]), 255);   // above it: kept
    const Px quiet{ top[0], top[1], top[2], top[3] };
    QVERIFY(same(over({ { red, 1.0 }, { quiet, 1.0 } }), 255, 0, 0, 255));
    const Px bright{ top[4], top[5], top[6], top[7] };
    QVERIFY(same(over({ { red, 1.0 }, { bright, 1.0 } }), 255, 255, 255, 255));
}

void TestFieldOverlay::thresholdTypedClearsBelowIt()
{
    std::array<std::uint8_t, 12> rgba{ 9, 9, 9, 255, 9, 9, 9, 255, 9, 9, 9, 255 };
    const std::array<float, 3> values{ 1.0f, 2.0f, 3.0f };
    // Limit 0 (nothing at it), threshold 2: below 2 goes, 2 stays.
    clearBelowLimit(rgba.data(), values.data(), 3, 0.0, true, 2.0);
    QCOMPARE(int(rgba[3]), 0);
    QCOMPARE(int(rgba[7]), 255);
    QCOMPARE(int(rgba[11]), 255);
}

void TestFieldOverlay::additiveSumsAndClips()
{
    QVERIFY(same(over({ { { 255, 0, 0, 255 }, 1.0 }, { { 0, 255, 0, 255 }, 1.0 } },
                      Layout::Additive),
                 255, 255, 0, 255));
    QVERIFY(same(over({ { { 200, 0, 0, 255 }, 1.0 }, { { 200, 0, 0, 255 }, 1.0 } },
                      Layout::Additive),
                 255, 0, 0, 255));    // 400 clips at 255
    // Opacity is the weight in the sum.
    QVERIFY(same(over({ { { 200, 0, 0, 255 }, 0.5 }, { { 100, 0, 0, 255 }, 1.0 } },
                      Layout::Additive),
                 200, 0, 0, 255));
}

void TestFieldOverlay::additiveBlankLayerAddsNothing()
{
    QVERIFY(same(over({ { { 255, 0, 0, 255 }, 1.0 }, { { 0, 255, 0, 0 }, 1.0 } },
                      Layout::Additive),
                 255, 0, 0, 255));
    // Blank everywhere: transparent, not an opaque black.
    QVERIFY(same(over({ { { 0, 255, 0, 0 }, 1.0 } }, Layout::Additive), 0, 0, 0, 0));
}

void TestFieldOverlay::additiveMatchesTheImageViewerBlend()
{
    // One rule for the image viewer's Additive and this one.
    const std::uint8_t a[4] = { 120, 30, 10, 255 }, b[4] = { 40, 200, 90, 255 };
    visivo::blend::Accum acc;
    visivo::blend::accumulate(acc, a, 0.7);
    visivo::blend::accumulate(acc, b, 1.0);
    const Rgba8 viewer = visivo::blend::finish(acc);
    const Rgba8 ours = over({ { { 120, 30, 10, 255 }, 0.7 }, { { 40, 200, 90, 255 }, 1.0 } },
                            Layout::Additive);
    QVERIFY(same(ours, viewer.r, viewer.g, viewer.b, viewer.a, 0));
}

void TestFieldOverlay::splitTakesLeftFromAAndRightFromB()
{
    const SplitLayout s = splitLayout(10, 4, false);
    QCOMPARE(s.outWidth, 10);
    QCOMPARE(s.indexOffset, 0);
    for (int x = 0; x < 10; ++x) {
        const SplitSource src = splitSource(s, x);
        QCOMPARE(src.field, x < 4 ? 0 : 1);
        QCOMPARE(src.column, x);
    }
    QCOMPARE(splitSource(s, 10).column, -1);
    QCOMPARE(splitSource(s, -1).column, -1);
}

void TestFieldOverlay::splitSeamIsClampedToTheSlice()
{
    QCOMPARE(splitLayout(10, -5, false).seam, 0);
    QCOMPARE(splitLayout(10, 99, false).seam, 10);
    // All of the slice on one side: every column of A.
    const SplitLayout all = splitLayout(10, 99, false);
    for (int x = 0; x < 10; ++x)
        QCOMPARE(splitSource(all, x).field, 0);
}

void TestFieldOverlay::mirroredReflectsAAndKeepsB()
{
    // Axis at column 3 of 10: seven columns to its right.
    const SplitLayout s = splitLayout(10, 3, true);
    QCOMPARE(s.outWidth, 14);
    // Right half: B, from the axis outward, as it is.
    QCOMPARE(splitSource(s, 7).field, 1);
    QCOMPARE(splitSource(s, 7).column, 3);
    QCOMPARE(splitSource(s, 13).column, 9);
    // Left half: A, reflected: the column next to the axis is the axis' own.
    QCOMPARE(splitSource(s, 6).field, 0);
    QCOMPARE(splitSource(s, 6).column, 3);
    QCOMPARE(splitSource(s, 0).column, 9);   // the farthest
    // Mirror symmetry: output columns k and 13 - k read the same slice column.
    for (int k = 0; k < 7; ++k)
        QCOMPARE(splitSource(s, k).column, splitSource(s, 13 - k).column);
}

void TestFieldOverlay::mirroredAxisAtTheEdgeDoublesTheWidth()
{
    // An axisymmetric run: the grid starts on the axis.
    const SplitLayout s = splitLayout(8, 0, true);
    QCOMPARE(s.outWidth, 16);
    QCOMPARE(s.indexOffset, -8);
    // An axis at the far edge leaves nothing to draw.
    QCOMPARE(splitLayout(8, 8, true).outWidth, 0);
}

void TestFieldOverlay::mirroredRightHalfKeepsItsPlace()
{
    // Output column k sits at slice column k + indexOffset: the right half's
    // columns coincide with the slice's own.
    const SplitLayout s = splitLayout(10, 3, true);
    for (int k = s.seam; k < s.outWidth; ++k)
        QCOMPARE(k + s.indexOffset, splitSource(s, k).column);
}

void TestFieldOverlay::composeSplitPaintsEachHalfWithItsOwnColours()
{
    // Two 4 x 1 slices: A all red, B all blue.
    std::vector<std::uint8_t> a, b;
    for (int i = 0; i < 4; ++i) {
        a.insert(a.end(), { 255, 0, 0, 255 });
        b.insert(b.end(), { 0, 0, 255, 255 });
    }
    std::vector<Rgba8> out(4);
    composeSplit(splitLayout(4, 2, false), a.data(), b.data(), 1.0, 1.0, 1, out.data());
    QVERIFY(same(out[0], 255, 0, 0, 255));
    QVERIFY(same(out[1], 255, 0, 0, 255));
    QVERIFY(same(out[2], 0, 0, 255, 255));
    QVERIFY(same(out[3], 0, 0, 255, 255));

    // Mirrored about column 2: A reflected to the left, B to the right.
    std::vector<Rgba8> mirror(4);
    composeSplit(splitLayout(4, 2, true), a.data(), b.data(), 1.0, 0.5, 1, mirror.data());
    QVERIFY(same(mirror[0], 255, 0, 0, 255));
    QVERIFY(same(mirror[1], 255, 0, 0, 255));
    QVERIFY(same(mirror[2], 0, 0, 255, 128));   // B at its own opacity
    QVERIFY(same(mirror[3], 0, 0, 255, 128));
}

void TestFieldOverlay::seamColumnFollowsStrideAndOrigin()
{
    QCOMPARE(seamColumnFromIndex(32.0, 0.0, 1.0), 32);
    QCOMPARE(seamColumnFromIndex(31.5, 0.0, 1.0), 32);   // between 31 and 32
    // A slice read every 4th pixel, starting at 2: column i at 2 + 4 i.
    QCOMPARE(seamColumnFromIndex(18.0, 2.0, 4.0), 4);
    QCOMPARE(seamColumnFromIndex(10.0, 0.0, 0.0), 0);    // no stride: nothing
}

void TestFieldOverlay::opacityNodesScale()
{
    std::vector<std::pair<double, double>> nodes{ { 0.0, 0.0 }, { 1.0, 0.6 }, { 2.0, 1.0 } };
    scaleOpacityNodes(nodes, 0.5);
    QCOMPARE(nodes[0].second, 0.0);
    QVERIFY(std::abs(nodes[1].second - 0.3) < 1e-12);
    QVERIFY(std::abs(nodes[2].second - 0.5) < 1e-12);
    scaleOpacityNodes(nodes, 9.0);          // clamped to 1: nothing grows past 1
    QVERIFY(std::abs(nodes[2].second - 0.5) < 1e-12);
}

namespace {

OpacityRamp rampOf(LutScale::Mode shape, bool reversed = false, double gamma = 2.0)
{
    OpacityRamp r;
    r.shape = shape;
    r.reversed = reversed;
    r.gamma = gamma;
    return r;
}

/// A one-pixel layer of \a colour whose value is \a value, after the ramp.
Px rampedPixel(Px colour, float value, const OpacityRamp &ramp, double lo, double hi,
               bool hasThreshold = false, double threshold = 0.0)
{
    applyOpacityRamp(colour.data(), &value, 1, ramp, lo, hi, hasThreshold, threshold);
    return colour;
}

const Px kWhite{ 255, 255, 255, 255 };
const Px kRed{ 255, 0, 0, 255 };

/// White at \a value on \a ramp (range 0..1), drawn over red.
Rgba8 whiteOverRed(float value, const OpacityRamp &ramp, double opacity = 1.0)
{
    const Px top = rampedPixel(kWhite, value, ramp, 0.0, 1.0);
    return over({ { kRed, 1.0 }, { top, opacity } });
}

}   // namespace

void TestFieldOverlay::rampRunsFromZeroAtMinToOneAtMax()
{
    const OpacityRamp r = rampOf(LutScale::Mode::Linear);
    QCOMPARE(rampAt(r, 2.0, 2.0, 4.0), 0.0);
    QCOMPARE(rampAt(r, 4.0, 2.0, 4.0), 1.0);
    QVERIFY(std::abs(rampAt(r, 2.5, 2.0, 4.0) - 0.25) < 1e-12);
    QCOMPARE(rampAt(r, 0.0, 2.0, 4.0), 0.0);    // below Min: Min's
    QCOMPARE(rampAt(r, 9.0, 2.0, 4.0), 1.0);    // above Max: Max's
}

void TestFieldOverlay::rampShapesBendTheBlend()
{
    // Halfway up 0..10: linear 0.5, sqrt 0.707, square 0.25, power 3 0.125; the
    // log shape puts 100 midway between 10 and 1000.
    QVERIFY(std::abs(rampAt(rampOf(LutScale::Mode::Linear), 5.0, 0.0, 10.0) - 0.5) < 1e-12);
    QVERIFY(std::abs(rampAt(rampOf(LutScale::Mode::Sqrt), 5.0, 0.0, 10.0) - std::sqrt(0.5)) < 1e-12);
    QVERIFY(std::abs(rampAt(rampOf(LutScale::Mode::Square), 5.0, 0.0, 10.0) - 0.25) < 1e-12);
    QVERIFY(std::abs(rampAt(rampOf(LutScale::Mode::Power, false, 3.0), 5.0, 0.0, 10.0) - 0.125)
            < 1e-12);
    QVERIFY(std::abs(rampAt(rampOf(LutScale::Mode::Log), 100.0, 10.0, 1000.0) - 0.5) < 1e-12);
}

void TestFieldOverlay::rampReversedMirrorsIt()
{
    const OpacityRamp up = rampOf(LutScale::Mode::Sqrt);
    const OpacityRamp down = rampOf(LutScale::Mode::Sqrt, true);
    for (double v : { 0.0, 1.0, 3.5, 10.0 })
        QVERIFY(std::abs(rampAt(up, v, 0.0, 10.0) + rampAt(down, v, 0.0, 10.0) - 1.0) < 1e-12);
    QCOMPARE(rampAt(down, 0.0, 0.0, 10.0), 1.0);
    QCOMPARE(rampAt(down, 10.0, 0.0, 10.0), 0.0);
}

void TestFieldOverlay::rampIsNothingWithoutData()
{
    const OpacityRamp rev = rampOf(LutScale::Mode::Linear, true);
    QCOMPARE(rampAt(rev, std::nan(""), 0.0, 1.0), 0.0);   // even reversed
    // A blank pixel (alpha 0) stays blank; the table's own alpha is kept in the product.
    QCOMPARE(int(rampedPixel({ 9, 9, 9, 0 }, 0.0f, rev, 0.0, 1.0)[3]), 0);
    QCOMPARE(int(rampedPixel({ 9, 9, 9, 200 }, 0.5f, rampOf(LutScale::Mode::Linear), 0.0, 1.0)[3]),
             100);
}

void TestFieldOverlay::rampFadesAnUpperLayerWithoutAnEdge()
{
    // A white field over a red base: at its Min it lets the base through, at
    // its Max it covers it, and in between the blend moves a little at a time.
    const OpacityRamp lin = rampOf(LutScale::Mode::Linear);
    QVERIFY(same(whiteOverRed(0.0f, lin), 255, 0, 0, 255));
    QVERIFY(same(whiteOverRed(1.0f, lin), 255, 255, 255, 255));
    int previous = -1;
    for (float v = 0.0f; v <= 1.0f; v += 0.05f) {
        const int g = whiteOverRed(v, lin).g;
        QVERIFY(g >= previous);
        QVERIFY(g - previous <= 14);   // no jump: 1/20 of the range is 13 grey levels
        previous = g;
    }
    const Rgba8 mid = whiteOverRed(0.5f, lin);
    QVERIFY(mid.g > 120 && mid.g < 135);
    // The overall opacity multiplies the ramp.
    QVERIFY(whiteOverRed(0.5f, lin, 0.5).g < mid.g);
    // Sqrt shows a faint pixel more than linear.
    QVERIFY(whiteOverRed(0.1f, rampOf(LutScale::Mode::Sqrt)).g > whiteOverRed(0.1f, lin).g);
    // Reversed: the field covers the base at Min and fades towards Max.
    const OpacityRamp rev = rampOf(LutScale::Mode::Linear, true);
    QVERIFY(same(whiteOverRed(0.0f, rev), 255, 255, 255, 255));
    QVERIFY(same(whiteOverRed(1.0f, rev), 255, 0, 0, 255));
}

void TestFieldOverlay::rampAdditiveWeighsByIt()
{
    // Added to a dim green, a grey pixel at half ramp adds half its colour.
    const Px green{ 0, 100, 0, 255 };
    const Px half = rampedPixel({ 200, 200, 200, 255 }, 0.5f, rampOf(LutScale::Mode::Linear), 0.0, 1.0);
    const Rgba8 sum = over({ { green, 1.0 }, { half, 1.0 } }, Layout::Additive);
    QVERIFY(std::abs(int(sum.r) - 100) <= 1);
    QVERIFY(std::abs(int(sum.g) - 200) <= 1);
    // At Min it adds nothing.
    const Px none = rampedPixel({ 200, 200, 200, 255 }, 0.0f, rampOf(LutScale::Mode::Linear), 0.0, 1.0);
    QVERIFY(same(over({ { green, 1.0 }, { none, 1.0 } }, Layout::Additive), 0, 100, 0, 255));
}

void TestFieldOverlay::rampThresholdCutsLikeTheBox()
{
    const OpacityRamp lin = rampOf(LutScale::Mode::Linear);
    QCOMPARE(int(rampedPixel({ 9, 9, 9, 255 }, 0.4f, lin, 0.0, 1.0, true, 0.5)[3]), 0);
    QCOMPARE(int(rampedPixel({ 9, 9, 9, 255 }, 0.5f, lin, 0.0, 1.0, true, 0.5)[3]), 128);
    // A reversed ramp is opaque at Min: nothing clears it without a threshold.
    const OpacityRamp rev = rampOf(LutScale::Mode::Linear, true);
    QCOMPARE(int(rampedPixel({ 9, 9, 9, 255 }, 0.0f, rev, 0.0, 1.0)[3]), 255);
}

void TestFieldOverlay::rampNodesAgreeWithThePixelRamp()
{
    // The 3-D function, read back by linear interpolation, is the slice's ramp.
    const auto interp = [](const std::vector<std::pair<double, double>> &n, double x) {
        if (x <= n.front().first)
            return n.front().second;
        for (std::size_t i = 1; i < n.size(); ++i) {
            if (x <= n[i].first) {
                const double t = (x - n[i - 1].first) / (n[i].first - n[i - 1].first);
                return n[i - 1].second + t * (n[i].second - n[i - 1].second);
            }
        }
        return n.back().second;
    };
    const std::array<OpacityRamp, 6> ramps{ rampOf(LutScale::Mode::Linear),
                                            rampOf(LutScale::Mode::Sqrt),
                                            rampOf(LutScale::Mode::Square, true),
                                            rampOf(LutScale::Mode::Power, false, 3.0),
                                            rampOf(LutScale::Mode::Log),
                                            rampOf(LutScale::Mode::Log, true) };
    for (const OpacityRamp &r : ramps) {
        const double lo = 1.0, hi = 1000.0;
        const auto nodes = rampNodes(r, lo, hi, std::nullopt, lo);
        for (std::size_t i = 1; i < nodes.size(); ++i)
            QVERIFY(nodes[i].first > nodes[i - 1].first);   // ascending, no duplicate
        for (double x = lo; x <= hi; x += 7.3)
            QVERIFY(std::abs(interp(nodes, x) - rampAt(r, x, lo, hi)) < 0.05);
    }
    // Data below Min takes the end's opacity (reversed: opaque).
    const auto below = rampNodes(rampOf(LutScale::Mode::Linear, true), 1.0, 10.0, std::nullopt, -5.0);
    QCOMPARE(below.front().first, -5.0);
    QCOMPARE(below.front().second, 1.0);
}

void TestFieldOverlay::rampNodesStartAtTheFirstValueTheDataHas()
{
    const OpacityRamp lin = rampOf(LutScale::Mode::Linear);
    // Data [10, 20] wholly above the typed range [0, 1]: the slice gives those
    // values opacity 1, so the function must, from the first one on (a blank
    // sentinel at 9.9 sits just below it).
    auto nodes = rampNodes(lin, 0.0, 1.0, std::nullopt, 10.0);
    QCOMPARE(int(nodes.size()), 1);
    QCOMPARE(nodes.front().first, 10.0);
    QCOMPARE(nodes.front().second, 1.0);
    // Reversed, the same data is transparent.
    nodes = rampNodes(rampOf(LutScale::Mode::Linear, true), 0.0, 1.0, std::nullopt, 10.0);
    QCOMPARE(nodes.front().second, 0.0);
    // Data starting inside the range: the function starts there, at the ramp's value.
    nodes = rampNodes(lin, 0.0, 10.0, std::nullopt, 4.0);
    QCOMPARE(nodes.front().first, 4.0);
    QVERIFY(std::abs(nodes.front().second - 0.4) < 1e-12);
    for (std::size_t i = 1; i < nodes.size(); ++i)
        QVERIFY(nodes[i].first > nodes[i - 1].first);
    QCOMPARE(nodes.back().first, 10.0);
}

void TestFieldOverlay::rampNodesCutAtAThreshold()
{
    const OpacityRamp lin = rampOf(LutScale::Mode::Linear);
    auto nodes = rampNodes(lin, 0.0, 10.0, 4.0, 0.0);
    for (std::size_t i = 1; i < nodes.size(); ++i)
        QVERIFY(nodes[i].first > nodes[i - 1].first);
    bool atThreshold = false;
    for (const auto &n : nodes) {
        if (n.first < 3.99)
            QCOMPARE(n.second, 0.0);
        atThreshold = atThreshold || (n.first == 4.0 && std::abs(n.second - 0.4) < 1e-12);
    }
    QVERIFY(atThreshold);
    // A threshold above Max: nothing below it, the end's opacity from it on
    // (the slice keeps a value of 25 at 1 as well).
    nodes = rampNodes(lin, 0.0, 10.0, 20.0, 0.0);
    for (std::size_t i = 1; i < nodes.size(); ++i)
        QVERIFY(nodes[i].first > nodes[i - 1].first);
    for (const auto &n : nodes) {
        if (n.first < 19.99)
            QCOMPARE(n.second, 0.0);
    }
    QCOMPARE(nodes.back().first, 20.0);
    QCOMPARE(nodes.back().second, 1.0);
}

void TestFieldOverlay::autoRampRangeIsTheFieldsRobustRange()
{
    // 1..1001 and a hot voxel: the range is the median to the 99.9th percentile,
    // not the extremes, so one outlier does not stretch the ramp and the
    // commonest half of the voxels stays transparent.
    std::vector<float> sample;
    for (int i = 0; i <= 1000; ++i)
        sample.push_back(1.0f + static_cast<float>(i));
    sample.push_back(1e9f);
    sample.push_back(std::nanf(""));
    const auto r = autoRampRange(sample, { 1.0, 1e9 });
    QVERIFY(r[0] >= 495.0 && r[0] <= 505.0);
    QVERIFY(r[1] >= 990.0 && r[1] <= 1002.0);
    // A field with one value, or no valid voxel, keeps the data's range.
    std::vector<float> flat(50, 3.0f);
    QCOMPARE(autoRampRange(flat, { 3.0, 3.0 })[1], 3.0);
    std::vector<float> none{ std::nanf("") };
    QCOMPARE(autoRampRange(none, { 1.0, 2.0 })[0], 1.0);
    // A plateau: 40 % zeros, the rest ones, one outlier. The median is the top,
    // so the ramp starts at the 1st percentile, not at the outlier's range.
    std::vector<float> plateau(400, 0.0f);
    plateau.insert(plateau.end(), 600, 1.0f);
    plateau.push_back(1e9f);
    const auto pr = autoRampRange(plateau, { 0.0, 1e9 });
    QCOMPARE(pr[0], 0.0);
    QCOMPARE(pr[1], 1.0);
    std::vector<float> floorSample = { 1.f, 2.f, 3.f, 4.f, 5.f };
    QVERIFY(autoRampFloor(floorSample, -1.0) <= 1.1);
    // One range for both views: the slice's pixel ramp and the box's nodes read
    // the same bounds, so the same value gets the same opacity in each.
    const OpacityRamp lin = rampOf(LutScale::Mode::Linear);
    const float value = 750.0f;   // inside the ramp, so the comparison is not 0 against 0
    const Px px = rampedPixel(kWhite, value, lin, r[0], r[1]);
    const auto nodes = rampNodes(lin, r[0], r[1], std::nullopt, r[0]);
    const double inBox = nodes.front().second
            + (value - nodes.front().first) / (nodes.back().first - nodes.front().first)
                    * (nodes.back().second - nodes.front().second);
    QVERIFY(std::abs(px[3] / 255.0 - inBox) < 0.005);
}

void TestFieldOverlay::boxOpacityIsTheOpacityOfARayAcrossTheBox()
{
    QCOMPARE(boxOpacity(0.0), 0.0);
    QVERIFY(boxOpacity(1.0) > 0.99 && boxOpacity(1.0) < 1.0);
    QVERIFY(boxOpacity(0.2) < boxOpacity(0.5) && boxOpacity(0.5) < boxOpacity(1.0));
    // A ray crossing the box through material of ramp r, composited sample by
    // sample the way the cast does (each sample's opacity corrected from the
    // function's unit distance, the box's edge, to the step): its opacity is
    // the function's value, however many samples there are.
    for (int samples : { 50, 400 }) {
        for (double r : { 0.05, 0.3, 1.0 }) {
            const double a = boxOpacity(r);
            const double perSample = 1.0 - std::pow(1.0 - a, 1.0 / samples);
            double transmitted = 1.0;
            for (int i = 0; i < samples; ++i)
                transmitted *= 1.0 - perSample;
            QVERIFY(std::abs((1.0 - transmitted) - a) < 1e-9);
        }
    }
    // Faint material fades the ray; read as an opacity per sample (the ramp
    // itself, a hundred samples) the same material was opaque.
    QVERIFY(boxOpacity(0.05) < 0.3);
    double transmitted = 1.0;
    for (int i = 0; i < 100; ++i)
        transmitted *= 1.0 - 0.05;
    QVERIFY(1.0 - transmitted > 0.99);
}

void TestFieldOverlay::boxOpacityNodesKeepTheRampsTransparency()
{
    const OpacityRamp lin = rampOf(LutScale::Mode::Linear);
    const auto ramp = rampNodes(lin, 0.0, 10.0, 4.0, 0.0);
    const auto box = boxOpacityNodes(ramp);
    QVERIFY(box.size() > ramp.size());
    for (std::size_t i = 1; i < box.size(); ++i) {
        QVERIFY(box[i].first > box[i - 1].first);
        QVERIFY(box[i].second >= 0.0 && box[i].second <= 1.0);
    }
    // Transparent exactly where the ramp is (the slice's pixels there are blank
    // too): below the threshold; opaque-ish at Max.
    for (const auto &n : box) {
        if (n.first < 3.99)
            QCOMPARE(n.second, 0.0);
    }
    QCOMPARE(box.back().first, 10.0);
    QVERIFY(std::abs(box.back().second - boxOpacity(1.0)) < 1e-12);
    // Every node is the extinction of the ramp at its value.
    for (const auto &n : box) {
        if (n.first >= 4.0)
            QVERIFY(std::abs(n.second - boxOpacity(rampAt(lin, n.first, 0.0, 10.0))) < 1e-9);
    }
}

void TestFieldOverlay::boxOpacityUnitDistanceIsTheLongestEdge()
{
    QCOMPARE(boxOpacityUnitDistance(8500.0), 8500.0);
    QCOMPARE(boxOpacityUnitDistance(0.0), 1.0);
    QCOMPARE(boxOpacityUnitDistance(std::nan("")), 1.0);
    QCOMPARE(boxOpacityUnitDistance(-3.0), 1.0);
}

void TestFieldOverlay::opacityBelowVtksCorrectionFloorIsZeroed()
{
    std::vector<std::pair<double, double>> nodes{ { 0.0, 0.0 }, { 1.0, 5e-5 }, { 2.0, 1e-4 }, { 2.5, 2e-4 },
                                                   { 3.0, 0.4 } };
    zeroUncorrectedOpacity(nodes);
    QCOMPARE(nodes[1].second, 0.0);      // below the floor: gone
    QCOMPARE(nodes[2].second, 0.0);      // at it: VTK corrects only above
    QCOMPARE(nodes[3].second, 2e-4);
    QCOMPARE(nodes[4].second, 0.4);
}

void TestFieldOverlay::typedLimitsKeepTheirPhysicalValueAcrossUnits()
{
    // Shown values = file values x scale: 2.0 shown at scale 1 is 8.0 shown at scale 4.
    QCOMPARE(*rescaleLimit(2.0, 1.0, 4.0), 8.0);
    QCOMPARE(*rescaleLimit(8.0, 4.0, 1.0), 2.0);
    QCOMPARE(*rescaleLimit(-3.0, 2.0, 2.0), -3.0);            // same scale: unchanged
    QVERIFY(!rescaleLimit(std::nullopt, 1.0, 4.0));           // untyped stays untyped
    QVERIFY(!rescaleLimit(2.0, 0.0, 4.0));                    // cannot convert: dropped
    QVERIFY(!rescaleLimit(2.0, 1.0, std::nan("")));
}

void TestFieldOverlay::theBarRangeFollowsTheUnitSwitchBothWays()
{
    // A uniform AMR or PLUTO cube: the bar spans Min..Max of the values shown.
    // Physical on shows value x 6.77e-23 (g/cm^3), off shows the code values (scale 1).
    const double factor = 6.77e-23;
    const double codeLo = 1e-3, codeHi = 2e2;
    const auto physical = rescaleRange(codeLo, codeHi, 1.0, factor);
    QVERIFY(physical);
    QCOMPARE(physical->first, codeLo * factor);
    QCOMPARE(physical->second, codeHi * factor);
    // Unticking Physical (factor -> 1) brings the bar back to the code range.
    const auto code = rescaleRange(physical->first, physical->second, factor, 1.0);
    QVERIFY(code);
    QVERIFY(std::fabs(code->first / codeLo - 1.0) < 1e-12);
    QVERIFY(std::fabs(code->second / codeHi - 1.0) < 1e-12);
    // The threshold printed under the bar converts the same way.
    QVERIFY(std::fabs(*rescaleLimit(codeLo, 1.0, factor) / (codeLo * factor) - 1.0) < 1e-12);
    // A factor that cannot convert leaves the range alone (unset).
    QVERIFY(!rescaleRange(codeLo, codeHi, 0.0, factor));
    QVERIFY(!rescaleRange(codeLo, codeHi, 1.0, std::nan("")));
}

void TestFieldOverlay::aReadIsDroppedWhenItsFieldOrUnitsChanged()
{
    QVERIFY(readIsCurrent(7, 7, 1.0, 1.0));
    QVERIFY(!readIsCurrent(7, 8, 1.0, 1.0));     // removed / re-added / units switched
    QVERIFY(!readIsCurrent(7, 7, 1.0, 1e-3));    // asked in the units shown before
    QVERIFY(readIsCurrent(7, 7, 2.5, 2.5));
}

void TestFieldOverlay::theCastDrawsOnlyCompositeWithoutAClip()
{
    QVERIFY(castCanDraw(0, false));
    QVERIFY(!castCanDraw(1, false));   // MIP
    QVERIFY(!castCanDraw(2, false));   // MinIP
    QVERIFY(!castCanDraw(0, true));    // the headset's clip crops
}
