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
