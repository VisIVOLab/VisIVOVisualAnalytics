#include "TestSolidSplats.h"

#include "gui/SolidSplats.h"
#include "gui/ParticleSplatDefaults.h"

#include <QtTest/QtTest>

#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace {

// The calls SolidSplats makes on vtkDoubleArray and vtkLookupTable.
struct FakeArray {
    std::vector<double> v;
    int modified = 0;
    long long GetNumberOfTuples() const { return static_cast<long long>(v.size()); }
    void SetValue(long long i, double x) { v[static_cast<std::size_t>(i)] = x; }
    void Modified() { ++modified; }
};

struct FakeLut {
    std::vector<std::array<double, 4>> table;
    std::array<double, 2> range{ 0.0, 0.0 };
    std::array<double, 4> nan{ 0.5, 0.0, 0.0, 1.0 };   // VTK's default: dark red
    void SetNumberOfTableValues(int n) { table.assign(static_cast<std::size_t>(n), { 0, 0, 0, 0 }); }
    void SetTableRange(double a, double b) { range = { a, b }; }
    void SetTableValue(int i, double r, double g, double b, double a)
    {
        table[static_cast<std::size_t>(i)] = { r, g, b, a };
    }
    void SetNanColor(double r, double g, double b, double a) { nan = { r, g, b, a }; }
};

} // namespace

void TestSolidSplats::staleNaNScalarsAreClearedWhenGoingSolid()
{
    // A column with NaN coloured the splats; then "none": the scalars the
    // mapper keeps must not hold NaN (undefined opacity, NaN colour).
    FakeArray scalars;
    scalars.v = { 1.0, std::numeric_limits<double>::quiet_NaN(), 3.5, -2.0,
                  std::numeric_limits<double>::infinity() };
    SolidSplats::clearScalars(&scalars);
    for (double x : scalars.v)
        QCOMPARE(x, 0.0);
    QCOMPARE(scalars.modified, 1);
}

void TestSolidSplats::theTableMapsEverythingNaNIncludedToTheSolidColour()
{
    FakeLut lut;
    SolidSplats::configureTable(&lut);
    QCOMPARE(int(lut.table.size()), 2);
    for (const auto &c : lut.table) {
        QCOMPARE(c[0], SolidSplats::kRed);
        QCOMPARE(c[1], SolidSplats::kGreen);
        QCOMPARE(c[2], SolidSplats::kBlue);
        QCOMPARE(c[3], 1.0);
    }
    QCOMPARE(lut.nan[0], SolidSplats::kRed);
    QCOMPARE(lut.nan[1], SolidSplats::kGreen);
    QCOMPARE(lut.nan[2], SolidSplats::kBlue);
    QVERIFY(lut.range[0] <= -1.0e15 && lut.range[1] >= 1.0e15);
}

void TestSolidSplats::gaussianDefaultsAvoidImmediateSaturation()
{
    QCOMPARE(ParticleSplatDefaults::initialSliderValue(), 25);
    QCOMPARE(3.0 * ParticleSplatDefaults::initialSliderValue() / 100.0, 0.75);
}

void TestSolidSplats::theVr8BitRuleKeepsItsSteps()
{
    using namespace ParticleSplatDefaults;
    // Whole 8-bit steps of 1.5 / depth, half up, from 8 to 64.
    QCOMPARE(alphaStepsForDepth(1.0), kMaxAlphaSteps);
    QCOMPARE(alphaStepsForDepth(30.0), 13);    // 12.75 steps
    QCOMPARE(alphaStepsForDepth(0.0), kMaxAlphaSteps);
    QCOMPARE(alphaStepsForDepth(std::numeric_limits<double>::quiet_NaN()), kMaxAlphaSteps);
    QCOMPARE(alphaStepsForDepth(100.0), kMinAlphaSteps);
    QCOMPARE(alphaStepsForDepth(1000.0), kMinAlphaSteps);
    // A hair from a step's boundary: the same steps as point_splat.py
    // (test_point_splat.py) and the VR page (layers.test.mjs).
    QCOMPARE(alphaStepsForDepth(12.966), 30);
    QCOMPARE(alphaStepsForDepth(6.4286), 59);
    QCOMPARE(alphaStepsForDepth(6.3223), 61);
    QCOMPARE(alphaStepsForDepth(6.0236), 64);
    QCOMPARE(alphaStepsForDepth(40.0, 70.0), 19);   // 19.125 steps
}

void TestSolidSplats::gaussianOpacityIsUnquantisedWithNoFloor()
{
    using namespace ParticleSplatDefaults;
    // point_splat.splat_opacity(depth, intensity, steps=False).
    QCOMPARE(opacityForDepth(30.0), 1.5 / 30.0);
    QCOMPARE(opacityForDepth(1000.0), 1.5 / 1000.0);
    QCOMPARE(opacityForDepth(1.0e6), 1.5 / 1.0e6);   // the former floors were 8 / 255 and 0.005
    QCOMPARE(opacityForDepth(1.0), kMaxOpacity);
    QCOMPARE(opacityForDepth(0.0), kMaxOpacity);
    QCOMPARE(opacityForDepth(std::numeric_limits<double>::quiet_NaN()), kMaxOpacity);
    QCOMPARE(opacityForDepth(40.0, 70.0), 1.5 * 70.0 / (35.0 * 40.0));
    QCOMPARE(kIntensity, 35.0);
    QCOMPARE(kMaxOpacity, 0.25);
}

void TestSolidSplats::theSplatShaderMatchesThePointSession()
{
    using namespace ParticleSplatDefaults;
    // The literal the backend pins for point_splat.vtk_splat_shader(1.5 / 35 /
    // 1000) in test_point_render.py (issue #457).
    const std::string code = splatShaderCode(1.5 / 35.0 / 1000.0);
    QCOMPARE(QString::fromStdString(code),
             QStringLiteral("//VTK::Color::Impl\n"
                            "  float dist2 = dot(offsetVCVSOutput.xy, offsetVCVSOutput.xy);\n"
                            "  float splatLight = opacity * exp(-0.5 * dist2) * 4.285714286e-05;\n"
                            "  opacity = 1.0e-4;\n"
                            "  ambientColor *= splatLight / 1.0e-4;\n"
                            "  diffuseColor *= splatLight / 1.0e-4;\n"));
    QVERIFY(splatShaderCode(0.25).find("* 2.500000000e-01;") != std::string::npos);
    QVERIFY(splatShaderCode(0.0).find("* 0.000000000e+00;") != std::string::npos);
    for (double bad : { -1.0e-3, std::numeric_limits<double>::quiet_NaN(),
                        std::numeric_limits<double>::infinity() })
        QVERIFY(splatShaderCode(bad).empty());
}

void TestSolidSplats::theRenderStrideKeepsTheBudget()
{
    using namespace ParticleSplatDefaults;
    QCOMPARE(renderStride(999, 1000), 1LL);
    QCOMPARE(renderStride(1000, 1000), 1LL);
    QCOMPARE(renderStride(1001, 1000), 2LL);
    QCOMPARE(renderStride(3660000, 1000000), 4LL);
    QCOMPARE(renderStride(30000000, 1000000), 30LL);
    QCOMPARE(renderStride(30000000, 0), 1LL);
    for (long long n : { 1500000LL, 3660000LL, 10000000LL, 29999999LL }) {
        const long long stride = renderStride(n, 1000000);
        QVERIFY((n + stride - 1) / stride <= 1000000);
    }
}

void TestSolidSplats::splatLightDoesNotDependOnTheRows()
{
    using namespace ParticleSplatDefaults;
    // The light of a cloud is rows x gain x radius^2 (the kernel's integral):
    // for one box it must not change with the rows, nor with a level of
    // detail that draws table / stride of them, while no splat reaches the
    // opacity cap.
    const double box[6] = { -10.0, 10.0, -10.0, 10.0, -10.0, 10.0 };
    const auto light = [&](double rows) {
        const SplatStyle s = splatStyle(box, rows, 0.75);
        return rows * s.gain * s.radius * s.radius;
    };
    const double reference = light(1.0e5);
    for (double rows : { 1.0e6, 3.66e6, 1.0e7, 3.0e7, 3.0e7 / 30.0, 3.66e6 / 4.0, 1.0e9 })
        QVERIFY2(std::abs(light(rows) / reference - 1.0) < 1.0e-9,
                 qPrintable(QString::number(rows)));
    // The point session's rule: spacing cbrt(volume / rows), depth longest / spacing.
    const SplatStyle s = splatStyle(box, 1.0e6, 0.75);
    QVERIFY(std::abs(s.depth - 100.0) < 1.0e-9);
    QVERIFY(std::abs(s.radius - 0.2 * 0.75 / 8.0) < 1.0e-12);
    QCOMPARE(s.gain, 1.5 / s.depth);
    // A flat cloud counts its thin axis as a thousandth of the longest.
    const double flat[6] = { 0.0, 10.0, 0.0, 10.0, 0.0, 0.0 };
    QVERIFY(std::abs(splatStyle(flat, 1.0e3, 8.0).radius - std::cbrt(1.0e-2 * 1.0e2 / 1.0e3))
            < 1.0e-12);
}

void TestSolidSplats::splatSizeDefaultDoesNotCarryOverToPoints()
{
    using namespace ParticleSplatDefaults;
    // The automatic Gaussian size leaves with the splats and comes back with them.
    QCOMPARE(automaticSliderValue(false, initialSliderValue()), kDefaultSliderValue);
    QCOMPARE(automaticSliderValue(true, kDefaultSliderValue), initialSliderValue());
    // Already right for the shape, or another value: kept.
    QCOMPARE(automaticSliderValue(true, initialSliderValue()), initialSliderValue());
    QCOMPARE(automaticSliderValue(false, kDefaultSliderValue), kDefaultSliderValue);
    QCOMPARE(automaticSliderValue(false, 60), 60);
    QCOMPARE(automaticSliderValue(true, 60), 60);
}

void TestSolidSplats::perParticleWidthsMatchThePointSession()
{
    using namespace ParticleSplatDefaults;
    // The numbers test_splat_lengths.py pins for point_splat: radii 1, 2, 4
    // against a uniform 1 keep weights 1, 1/4, 1/16.
    const AdaptiveSplats a = adaptiveSplats({ 1.0f, 2.0f, 4.0f }, 1.0, kAdaptiveReferenceSize,
                                            100.0, 100.0);
    QCOMPARE(a.radius, (std::vector<float>{ 1.0f, 2.0f, 4.0f }));
    QCOMPARE(a.scale, 1.0);
    QVERIFY(std::abs(a.alpha[0] - 1.0009804f) < 1.0e-6f);
    QVERIFY(std::abs(a.alpha[1] - 0.70686275f) < 1.0e-6f);
    QVERIFY(std::abs(a.alpha[2] - 0.5029412f) < 1.0e-6f);
    // A row with no length (NaN, not above 0) takes the uniform width, and the
    // size step scales the lengths, 3 drawing them as the ray-traced view does.
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const AdaptiveSplats b = adaptiveSplats({ 0.1f, nan, -1.0f, 0.2f }, 0.05, 1.5, 8.0, 1.0);
    QVERIFY(std::abs(b.radius[0] - 0.1f * 0.5f * 2.0f) < 1.0e-6f);   // 1.5 / 3, cbrt(8) = 2
    QCOMPARE(b.radius[1], 0.05f);
    QCOMPARE(b.radius[2], 0.05f);
    QCOMPARE(adaptiveSplats({ 0.3f }, 0.1, kAdaptiveReferenceSize, 1.0, 1.0).radius[0], 0.3f);
    QVERIFY(adaptiveSplats({}, 0.1, 3.0, 1.0, 1.0).radius.empty());
}

void TestSolidSplats::perParticleSplatsKeepTheLightWhateverTheNumberDrawn()
{
    using namespace ParticleSplatDefaults;
    const double box[6] = { 0.0, 10.0, 0.0, 10.0, 0.0, 10.0 };
    // Widths spanning a factor 8, as a gas cloud's smoothing lengths do.
    for (const double drawn : { 1.0e4, 1.0e5, 1.0e6 }) {
        const SplatStyle style = splatStyle(box, drawn, 3.0);
        std::vector<float> lengths;
        for (int i = 0; i < 64; ++i)
            lengths.push_back(static_cast<float>(0.05 * std::pow(8.0, i / 63.0)));
        const AdaptiveSplats a = adaptiveSplats(lengths, style.radius, 3.0, 1.0e6, drawn);
        for (std::size_t i = 0; i < lengths.size(); ++i) {
            // What the shader draws: peak = gain x scale x alpha^power; the
            // splat's light is peak x width^2, that of a uniform splat.
            const double peak = style.gain * a.scale
                    * std::pow(std::min(1.0, double(a.alpha[i])), kWeightPower);
            const double light = peak * double(a.radius[i]) * double(a.radius[i]);
            QVERIFY2(std::abs(light / (style.gain * style.radius * style.radius) - 1.0) < 0.1,
                     qPrintable(QString::number(drawn) + u' ' + QString::number(i)));
        }
    }
}

void TestSolidSplats::perParticleSplatsKeepTheLightOverARangeWiderThanTheWeight()
{
    using namespace ParticleSplatDefaults;
    // Mirrors test_splat_lengths.py: widths a million apart, past the 65025
    // the 8-bit weight keeps apart. The narrowest is drawn at the widest over
    // that range; the others are as the lengths say.
    const AdaptiveSplats a = adaptiveSplats({ 1.0e-6f, 1.0e-4f, 1.0e-3f, 0.05f, 1.0f }, 0.05,
                                            kAdaptiveReferenceSize, 1.0, 1.0);
    QVERIFY(std::abs(a.radius[0] * kAdaptiveRadiusRange - 1.0) < 1.0e-5);
    QVERIFY(std::abs(a.radius[2] - 1.0e-3f) < 1.0e-9f);
    QCOMPARE(a.radius[4], 1.0f);
    double lightMin = 1.0e300, lightMax = 0.0;
    for (std::size_t i = 0; i < a.radius.size(); ++i) {
        // VTK keeps the alpha's 8-bit step: the nudge above it is dropped.
        const double steps = std::floor(double(a.alpha[i]) * 255.0);
        const double light = a.scale * std::pow(steps / 255.0, kWeightPower)
                * double(a.radius[i]) * double(a.radius[i]);
        // Half an 8-bit step is 2 / steps of the light.
        QVERIFY2(std::abs(light / (0.05 * 0.05) - 1.0) <= 2.2 / steps, qPrintable(QString::number(i)));
        lightMin = std::min(lightMin, light);
        lightMax = std::max(lightMax, light);
    }
    // Unclamped, the widest had 236 times the narrowest's light.
    QVERIFY(lightMax / lightMin < 2.0);
}

namespace {

// A model, not the renderer: the test binary has no VTK or OpenGL, so the real
// fragment shader and mapper are not run here. What the splat shader adds up in a
// float target, as a CPU image: each splat
// is a Gaussian of sigma = radius, integrated over the pixels (exactly, so a
// splat narrower than a pixel keeps its light). The one-colour look-up table
// of keepSplatWeights gives every row the same colour with alpha 1, so a
// pixel's light is the sum of the peaks and the colour changes nothing.
struct SplatImage {
    int size;
    std::vector<double> light;
    explicit SplatImage(int n) : size(n), light(std::size_t(n) * std::size_t(n), 0.0) {}

    void add(double x, double y, double radius, double peak)
    {
        const double px = 1.0 / size;   // the box is the unit square
        const auto first = [&](double c) {
            return std::max(0, int(std::floor((c - 4.0 * radius) / px)));
        };
        const auto last = [&](double c) {
            return std::min(size - 1, int(std::floor((c + 4.0 * radius) / px)));
        };
        const double s = radius * std::sqrt(2.0);
        const auto cell = [&](double c, int i) {
            return 0.5 * (std::erf(((i + 1) * px - c) / s) - std::erf((i * px - c) / s));
        };
        // A splat's light is peak * 2 pi r^2; the cells hold their fractions of it.
        const double total = peak * 2.0 * M_PI * radius * radius / (px * px);
        for (int j = first(y); j <= last(y); ++j)
            for (int i = first(x); i <= last(x); ++i)
                light[std::size_t(j) * std::size_t(size) + std::size_t(i)] +=
                        total * cell(x, i) * cell(y, j);
    }
    double sum() const
    {
        double s = 0.0;
        for (const double v : light)
            s += v;
        return s;
    }
    double peak() const { return *std::max_element(light.begin(), light.end()); }
    std::size_t above(double level) const
    {
        return std::size_t(std::count_if(light.begin(), light.end(),
                                         [level](double v) { return v > level; }));
    }
};

} // namespace

void TestSolidSplats::adaptiveWidthsAddNoLightToAClumpyCloud()
{
    using namespace ParticleSplatDefaults;
    // A clumpy cloud: 60 % of the particles in six tight clumps, the rest
    // spread through the box (a deterministic generator).
    std::uint64_t state = 12345;
    const auto uniform01 = [&state]() {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return double(state >> 11) / double(1ULL << 53);
    };
    const auto normal = [&uniform01]() {
        return std::sqrt(-2.0 * std::log(1.0 - uniform01())) * std::cos(2.0 * M_PI * uniform01());
    };
    constexpr int kRows = 3000;
    std::vector<std::array<double, 3>> pos(kRows);
    std::array<std::array<double, 3>, 6> centres{};
    for (auto &c : centres)
        c = { 0.15 + 0.7 * uniform01(), 0.15 + 0.7 * uniform01(), 0.15 + 0.7 * uniform01() };
    for (int i = 0; i < kRows; ++i) {
        if (i % 5 < 3) {
            const auto &c = centres[std::size_t(i % 6)];
            pos[std::size_t(i)] = { c[0] + 0.01 * normal(), c[1] + 0.01 * normal(),
                                    c[2] + 0.01 * normal() };
        } else {
            pos[std::size_t(i)] = { uniform01(), uniform01(), uniform01() };
        }
    }
    // The ray-traced width: half the distance to the 32nd nearest particle.
    std::vector<float> lengths(kRows);
    std::vector<double> d2;
    for (int i = 0; i < kRows; ++i) {
        d2.clear();
        for (int j = 0; j < kRows; ++j) {
            if (j == i)
                continue;
            double s = 0.0;
            for (std::size_t k = 0; k < 3; ++k) {
                const double d = pos[std::size_t(i)][k] - pos[std::size_t(j)][k];
                s += d * d;
            }
            d2.push_back(s);
        }
        const auto nth = d2.begin() + (kDefaultNeighbours - 1);
        std::nth_element(d2.begin(), nth, d2.end());
        lengths[std::size_t(i)] = float(0.5 * std::sqrt(*nth));
    }

    const double box[6] = { 0.0, 1.0, 0.0, 1.0, 0.0, 1.0 };
    // The slider's default for splats (size 0.75), and slider 100 (size 3: the
    // ray-traced widths).
    for (const double size : { 0.75, 3.0 }) {
        const SplatStyle style = splatStyle(box, kRows, size);
        const AdaptiveSplats a = adaptiveSplats(lengths, style.radius, size, double(kRows),
                                                double(kRows));
        SplatImage flat(256), adaptive(256);
        double exact = 0.0;   // the sum of every splat's light over a uniform one's
        for (int i = 0; i < kRows; ++i) {
            const auto &p = pos[std::size_t(i)];
            flat.add(p[0], p[1], style.radius, style.gain);
            // What the weighted shader draws; VTK keeps the alpha's 8-bit step.
            const double steps = std::floor(double(a.alpha[std::size_t(i)]) * 255.0);
            const double peak = style.gain * a.scale * std::pow(steps / 255.0, kWeightPower);
            adaptive.add(p[0], p[1], double(a.radius[std::size_t(i)]), peak);
            const double r = double(a.radius[std::size_t(i)]);
            const double own = peak * r * r / (style.gain * style.radius * style.radius);
            exact += own;
            // Half an 8-bit step is 2 / steps of one splat's light.
            if (steps >= 20.0)
                QVERIFY2(std::abs(own - 1.0) < 2.2 / steps, qPrintable(QString::number(own)));
        }
        // The light the splats carry, before the image's edge cuts any off
        // (the wide ones near a face lose some there): tight, as the errors
        // of the 8-bit steps average out over the rows.
        QVERIFY2(std::abs(exact / kRows - 1.0) < 0.01, qPrintable(QString::number(exact / kRows)));
        const double ratio = adaptive.sum() / flat.sum();
        // For the report: the widths concentrate a clump's light where the
        // uniform splat spreads it, so the peak rises, the total does not.
        qInfo().noquote() << QStringLiteral(
                "size %1: total light adaptive/uniform %2, peak %3 vs %4, pixels above 1: %5 vs %6 "
                "of %7")
                                     .arg(size).arg(ratio, 0, 'f', 4)
                                     .arg(adaptive.peak(), 0, 'g', 4).arg(flat.peak(), 0, 'g', 4)
                                     .arg(adaptive.above(1.0)).arg(flat.above(1.0))
                                     .arg(flat.light.size());
        // On the image: the same, less what the box's faces cut off.
        QVERIFY2(std::abs(ratio - 1.0) < 0.05, qPrintable(QString::number(ratio)));
    }
}

void TestSolidSplats::theWeightedShaderRaisesTheAlphaAgain()
{
    using namespace ParticleSplatDefaults;
    // Character for character point_splat.vtk_splat_shader(1.5 / 35 / 1000, 4).
    QCOMPARE(QString::fromStdString(splatShaderCode(1.5 / 35.0 / 1000.0, kWeightPower)),
             QStringLiteral("//VTK::Color::Impl\n"
                            "  float dist2 = dot(offsetVCVSOutput.xy, offsetVCVSOutput.xy);\n"
                            "  float splatLight = pow(opacity, 4.0) * exp(-0.5 * dist2) * 4.285714286e-05;\n"
                            "  opacity = 1.0e-4;\n"
                            "  ambientColor *= splatLight / 1.0e-4;\n"
                            "  diffuseColor *= splatLight / 1.0e-4;\n"));
    // The uniform rule is as it was.
    QCOMPARE(splatShaderCode(0.25), splatShaderCode(0.25, 1));
    QVERIFY(splatShaderCode(0.25).find("pow(") == std::string::npos);
    QVERIFY(splatShaderCode(-1.0, kWeightPower).empty());
}

void TestSolidSplats::theViewsSayWhatTheyAre()
{
    using namespace ParticleSplatDefaults;
    QCOMPARE(std::string(splatWidthCaption(SplatWidth::Uniform)),
             std::string("visual smoothing (Gaussian, uniform width)"));
    QCOMPARE(std::string(splatWidthCaption(SplatWidth::SmoothingLength)),
             std::string("visual smoothing (Gaussian, adaptive width)"));
    QCOMPARE(std::string(splatWidthCaption(SplatWidth::Neighbours)),
             std::string("visual smoothing (Gaussian, adaptive width)"));
    // The caption follows the sizes alone: a smoothing-length column is an SPH reconstruction in
    // the 3-D render as in the map (it flipped with the mode, #728); anything else is a visual
    // smoothing, whatever the mode.
    for (const bool projected : { false, true }) {
        const std::string sph = projected ? kSphReconstruction : kSphReconstructionLight;
        QCOMPARE(std::string(raytraceCaption(projected, "HSML")), sph);
        QCOMPARE(std::string(raytraceCaption(projected, "hsml")), sph);
        QCOMPARE(std::string(raytraceCaption(projected, "")), std::string(kVisualSmoothingAdaptive));
        QCOMPARE(std::string(raytraceCaption(projected, "Mass")),
                 std::string(kVisualSmoothingAdaptive));
    }
    QVERIFY(std::string(kSphReconstructionLight).rfind("SPH reconstruction", 0) == 0);
    // The kernel is stated after an SPH caption: assumed, or the run's, or the user's.
    QCOMPARE(kernelStatement("m4;assumed"), std::string("kernel: cubic spline M4 (assumed)"));
    QCOMPARE(kernelStatement("wendland_c6;run"), std::string("kernel: Wendland C6 (from the run)"));
    QCOMPARE(kernelStatement("wendland_c4;chosen"), std::string("kernel: Wendland C4"));
    QVERIFY(kernelStatement("").empty());
    QVERIFY(kernelStatement("m4").empty());
    QCOMPARE(captionWithKernel(kSphReconstructionLight, "m4;assumed"),
             std::string(kSphReconstructionLight) + " \xC2\xB7 kernel: cubic spline M4 (assumed)");
    QCOMPARE(captionWithKernel(kSphReconstruction, "wendland_c6;run"),
             std::string(kSphReconstruction) + " \xC2\xB7 kernel: Wendland C6 (from the run)");
    // The panel's own kernel is stated at once, as chosen; the automatic one waits for the backend
    // (#732), and a "chosen" answer left from an earlier choice is not the automatic kernel.
    QCOMPARE(kernelHeaderFor("wendland_c6", ""), std::string("wendland_c6;chosen"));
    QCOMPARE(kernelHeaderFor("wendland_c6", "m4;assumed"), std::string("wendland_c6;chosen"));
    QCOMPARE(kernelHeaderFor("", "m4;assumed"), std::string("m4;assumed"));
    QCOMPARE(kernelHeaderFor("auto", "wendland_c4;run"), std::string("wendland_c4;run"));
    QVERIFY(kernelHeaderFor("", "").empty());
    QVERIFY(kernelHeaderFor("", "wendland_c4;chosen").empty());
    QCOMPARE(captionWithKernel(kSphReconstructionLight, kernelHeaderFor("m4", "")),
             std::string(kSphReconstructionLight) + " \xC2\xB7 kernel: cubic spline M4");
    // Not an SPH view, or no statement: the caption as it is.
    QCOMPARE(captionWithKernel(kVisualSmoothingAdaptive, "m4;assumed"),
             std::string(kVisualSmoothingAdaptive));
    QCOMPARE(captionWithKernel(kSphReconstruction, ""), std::string(kSphReconstruction));
    // Without physical units (a generic table) the reconstruction says relative.
    QCOMPARE(unitsCaption(kSphReconstruction, false), std::string(kSphReconstructionRelative));
    QCOMPARE(unitsCaption(kSphReconstruction, true), std::string(kSphReconstruction));
    QCOMPARE(unitsCaption(kVisualSmoothingAdaptive, false), std::string(kVisualSmoothingAdaptive));
    QCOMPARE(std::string(kSphReconstructionRelative),
             std::string("SPH reconstruction (kernel, relative units)"));
    QVERIFY(isSmoothingLengthColumn("SmoothingLength"));
    QVERIFY(!isSmoothingLengthColumn("Mass"));
    for (const SplatWidth w : { SplatWidth::Uniform, SplatWidth::SmoothingLength,
                                SplatWidth::Neighbours })
        QVERIFY(splatWidthFromKey(splatWidthKey(w)) == w);
    QVERIFY(splatWidthFromKey("nonsense") == SplatWidth::Uniform);
}

void TestSolidSplats::splatsFollowTheOccupiedVolume()
{
    using namespace ParticleSplatDefaults;
    // Issue #690: the same fixture and numbers as backend/tests/test_point_splat.py
    // (test_the_occupied_fraction_is_one_estimator). A lattice of 10 x 10 x 10
    // points fills [0, 0.5]^3 of the unit box, one more point sits at its far
    // corner: 1001 rows -> a grid of 5 cells a side; the lattice touches
    // 3 x 3 x 3 cells, the corner point one more.
    std::vector<float> xyz;
    for (int i = 0; i < 10; ++i)
        for (int j = 0; j < 10; ++j)
            for (int k = 0; k < 10; ++k)
                for (const int v : { i, j, k })
                    xyz.push_back(static_cast<float>(v) / 9.0f * 0.5f);
    for (int c = 0; c < 3; ++c)
        xyz.push_back(1.0f);
    const double unit[6] = { 0, 1, 0, 1, 0, 1 };
    const double ones[3] = { 1, 1, 1 };
    const std::array<long long, 3> grid = occupancyGrid(1001.0, ones);
    QCOMPARE(grid[0], 5LL);
    QCOMPARE(grid[1], 5LL);
    QCOMPARE(grid[2], 5LL);
    QVERIFY(std::abs(occupiedFraction(xyz.data(), 1001, unit) - 28.0 / 125.0) < 1.0e-12);
    // A row with a NaN or infinite coordinate has no cell: it is left out
    // (the VBT viewer keeps non-finite rows; casting them is undefined).
    {
        std::vector<float> withBad = xyz;
        withBad.insert(withBad.end(), { std::numeric_limits<float>::quiet_NaN(), 0.25f, 0.25f });
        withBad.insert(withBad.end(), { 0.25f, std::numeric_limits<float>::infinity(), 0.25f });
        const double f = occupiedFraction(withBad.data(), 1003, unit);
        QVERIFY(std::isfinite(f) && f > 0.0 && f <= 1.0);
        QVERIFY(std::abs(f - 28.0 / 125.0) < 1.0e-12);
    }

    // A uniform cloud keeps the box; a clump with a few far outliers keeps its own share.
    std::vector<double> uniform;
    unsigned state = 12345u;
    const auto next = [&state]() {
        state = state * 1664525u + 1013904223u;
        return static_cast<double>(state >> 8) / 16777216.0;
    };
    for (int i = 0; i < 3 * 200000; ++i)
        uniform.push_back(next());
    QVERIFY(occupiedFraction(uniform.data(), 200000, unit) > 0.99);
    std::vector<double> clump;
    for (int i = 0; i < 3 * 100000; ++i)
        clump.push_back(0.5 + 0.02 * (next() - 0.5));
    for (int i = 0; i < 3 * 10; ++i)
        clump.push_back(next());
    const double share = occupiedFraction(clump.data(), 100010, unit);
    QVERIFY(share < 0.01);
    QVERIFY(share > 0.0);

    // Splats: a box that is mostly empty gets the radius of its occupied volume;
    // the depth (and so the opacity) stays the box's.
    const double box[6] = { -10.0, 10.0, -10.0, 10.0, -10.0, 10.0 };
    const SplatStyle full = splatStyle(box, 1.0e6, 0.75);
    const SplatStyle clumpy = splatStyle(box, 1.0e6, 0.75, kIntensity, 0.125);
    QVERIFY(std::abs(clumpy.radius - 0.5 * full.radius) < 1.0e-12);
    QCOMPARE(clumpy.depth, full.depth);
    QCOMPARE(clumpy.gain, full.gain);
    // An unusable share (unknown, zero, above 1) is the box.
    QCOMPARE(splatStyle(box, 1.0e6, 0.75, kIntensity, 0.0).radius, full.radius);
    QCOMPARE(splatStyle(box, 1.0e6, 0.75, kIntensity, 2.0).radius, full.radius);
    // A plane of points is a full 2-D grid, not a 3-D one with a layer of cells.
    std::vector<double> plane;
    for (int i = 0; i < 20000; ++i) {
        plane.push_back(next());
        plane.push_back(next());
        plane.push_back(3.0);
    }
    const double flat[6] = { 0, 1, 0, 1, 3, 3 };
    QVERIFY(occupiedFraction(plane.data(), 20000, flat) > 0.98);
    // A ribbon (one axis thin, one with no extent) is full too.
    std::vector<double> ribbon;
    for (int i = 0; i < 200000; ++i) {
        ribbon.push_back(next());
        ribbon.push_back(next() * 0.001);
        ribbon.push_back(0.0);
    }
    const double strip[6] = { 0, 1, 0, 0.001, 0, 0 };
    QVERIFY(occupiedFraction(ribbon.data(), 200000, strip) > 0.97);
    // No points: the box.
    QCOMPARE(occupiedFraction(static_cast<const float *>(nullptr), 0, unit), 1.0);
}
