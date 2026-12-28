// test_default_mask.cpp
// See TestDefaultMask.h.

#include "TestDefaultMask.h"

#include "BackendClient.h"
#include "ColourBarLayout.h"
#include "DefaultMask.h"
#include "LutLogFloor.h"
#include "LutScale.h"
#include "RemoteLevels.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTest>

#include <algorithm>
#include <limits>

using namespace Qt::StringLiterals;
using namespace visivo::defmask;
using CubeLodGeometry::Sampling;

namespace {
QJsonValue value(const char *text)
{
    return QJsonDocument::fromJson(QByteArray("[") + text + "]").array().at(0);
}

Info infoWith(bool plainThreshold = true, bool plainRange = true)
{
    Info i;
    i.voxels = 10;
    i.threshold = 0.5;
    i.range = Range{ 0.5, 4.0 };
    if (plainThreshold)
        i.plainThreshold = 7.0;
    if (plainRange)
        i.plainRange = Range{ -1.0, 20.0 };
    return i;
}
} // namespace

void TestDefaultMask::theMasksNumbersAreRead()
{
    const auto i = parseInfo(value(R"({"voxels": 120, "threshold": 0.4, "range": [0.4, 3.5],
        "plain_threshold": 6.5, "plain_range": [-2, 30], "compression": "qt-zlib"})"));
    QVERIFY(i);
    QCOMPARE(i->voxels, 120);
    QCOMPARE(i->threshold, 0.4);
    QVERIFY(i->range);
    QCOMPARE(i->range->second, 3.5);
    QCOMPARE(*i->plainThreshold, 6.5);
    QCOMPARE(i->plainRange->first, -2.0);
    QVERIFY(!i->enabled);
    // A range that is empty or reversed is the data's: dropped.
    const auto j = parseInfo(value(R"({"voxels": 1, "threshold": 1, "range": [5, 2],
        "plain_range": null})"));
    QVERIFY(j && !j->range && !j->plainRange && !j->plainThreshold);
}

void TestDefaultMask::noMaskWhereTheAnswerHasNone()
{
    // A simulation volume, a cube without a spectral axis, an older backend.
    QVERIFY(!parseInfo(value("null")));
    QVERIFY(!parseInfo(QJsonValue()));
    QVERIFY(!parseInfo(value(R"({"voxels": 5})")));
    QVERIFY(!parseInfo(value(R"({"voxels": 0, "threshold": 1})")));
    QVERIFY(!parseInfo(value(R"({"voxels": 5, "threshold": "a"})")));
}

void TestDefaultMask::aSessionAnswerCarriesTheMask()
{
    const QJsonObject o = QJsonDocument::fromJson(R"({"threshold": 6.5, "data_min": -3,
        "data_max": 90, "default_mask": {"enabled": true, "voxels": 900, "threshold": 0.3,
        "range": [0.3, 4], "plain_threshold": 6.5, "plain_range": null}, "pending": false})")
                                  .object();
    const auto l = visivo::parseRemoteLevels(o);
    QVERIFY(l.defaultMask);
    QVERIFY(l.defaultMask->enabled);
    QCOMPARE(l.defaultMask->threshold, 0.3);
    QVERIFY(!l.defaultMask->plainRange);
    // None: a chunked or out-of-core session, a cube without a spectral axis.
    QVERIFY(!visivo::parseRemoteLevels(
                     QJsonDocument::fromJson(R"({"threshold": 1, "default_mask": null})").object())
                     .defaultMask);
    QVERIFY(!visivo::parseRemoteLevels(QJsonDocument::fromJson(R"({"threshold": 1})").object())
                     .defaultMask);
}

void TestDefaultMask::theStartViewIsTheMasksAndTheSwitchGoesBackToThePlainOne()
{
    const Info i = infoWith();
    const auto on = adopt(i, true, false, false);
    QCOMPARE(*on.threshold, 0.5);
    QCOMPARE(on.range->first, 0.5);
    QVERIFY(!on.rangeToData);
    const auto off = adopt(i, false, false, false);
    QCOMPARE(*off.threshold, 7.0);
    QCOMPARE(off.range->second, 20.0);
    QVERIFY(!off.rangeToData);
}

void TestDefaultMask::aTypedThresholdOrRangeSurvivesTheSwitch()
{
    const Info i = infoWith();
    for (bool through : { true, false }) {
        auto a = adopt(i, through, /*thresholdTyped=*/true, false);
        QVERIFY(!a.threshold);
        QVERIFY(a.range);
        a = adopt(i, through, false, /*rangeTyped=*/true);
        QVERIFY(a.threshold);
        QVERIFY(!a.range && !a.rangeToData);
        a = adopt(i, through, true, true);
        QVERIFY(!a.threshold && !a.range && !a.rangeToData);
    }
}

void TestDefaultMask::aPlainViewWithoutItsOwnRangeGoesBackToTheDataRange()
{
    // The plain view of a Gaussian cube has no default range: the colour map
    // returns to the data's min..max, unless the user typed a range.
    const Info i = infoWith(true, false);
    const auto off = adopt(i, false, false, false);
    QVERIFY(!off.range);
    QVERIFY(off.rangeToData);
    QVERIFY(!adopt(i, false, false, true).rangeToData);
    // No plain threshold from the backend: the threshold in the field stays.
    QVERIFY(!adopt(infoWith(false, false), false, false, false).threshold);
}

void TestDefaultMask::aMaskOnTheViewsOwnGridMapsToItself()
{
    const Sampling s = Sampling::strided(4);
    QCOMPARE(axisIndex(5, 0., s, s, 5), (std::vector<int>{ 0, 1, 2, 3, 4 }));
}

void TestDefaultMask::aFullResolutionCubeRepeatsEachMaskVoxel()
{
    // Preview of every 2nd voxel (sample k = cube voxel 2k), full cube of 7.
    const auto map = axisIndex(7, 0., Sampling{}, Sampling::strided(2), 4);
    QCOMPARE(map, (std::vector<int>{ 0, 1, 1, 2, 2, 3, 3 }));
}

void TestDefaultMask::aBlockMeanPreviewMapsEachCubeVoxelToItsBlock()
{
    // Blocks of 3 (sample k = mean of voxels 3k..3k+2), full cube of 8.
    const auto map = axisIndex(8, 0., Sampling{}, Sampling::blockMean(3), 3);
    QCOMPARE(map, (std::vector<int>{ 0, 0, 0, 1, 1, 1, 2, 2 }));
}

void TestDefaultMask::aRegionMapsFromItsOwnOrigin()
{
    // A region of the cube starting at voxel 4, shown in the cube's own voxels.
    const auto map = axisIndex(4, 4., Sampling{}, Sampling::strided(2), 10);
    QCOMPARE(map, (std::vector<int>{ 2, 3, 3, 4 }));
}

void TestDefaultMask::aGridPastTheMasksLastSampleIsClamped()
{
    const auto map = axisIndex(10, 0., Sampling{}, Sampling::strided(4), 2);
    QCOMPARE(map.back(), 1);
    QCOMPARE(map.front(), 0);
    // Before the first sample too.
    QCOMPARE(axisIndex(1, -3., Sampling{}, Sampling::strided(2), 2).front(), 0);
}

void TestDefaultMask::theShareThroughTheMaskCountsOnlyTheVoxelsDrawn()
{
    // The 4 x 2 x 1 cube above: columns 1 to 3 are in the mask (2, 3, 4, 6, 7, 8).
    const std::array<int, 3> dims{ 4, 2, 1 };
    const std::array<int, 3> maskDims{ 2, 1, 1 };
    const std::vector<float> src{ 1, 2, 3, 4, 5, 6, 7, 8 };
    const std::uint8_t mask[2] = { 0, 1 };
    const Sampling grid = Sampling::strided(2);
    const auto xs = axisIndex(4, 0., Sampling{}, grid, 2);
    const auto ys = axisIndex(2, 0., Sampling{}, grid, 1);
    const auto zs = axisIndex(1, 0., Sampling{}, grid, 1);
    // Above 3.5: 4, 5, 6, 7, 8 of the eight; the 5 is outside the mask, so 4 of 8
    // are drawn (the share of ALL the voxels, not of the kept ones).
    const auto share = shareAboveMasked(src.data(), dims, mask, maskDims, xs, ys, zs, 3.5, -9.0);
    QVERIFY(share);
    QCOMPARE(*share, 0.5);
    // Nothing drawn above the top; no voxel at all: none.
    QCOMPARE(*shareAboveMasked(src.data(), dims, mask, maskDims, xs, ys, zs, 100.0, -9.0), 0.0);
    QVERIFY(!shareAboveMasked(src.data(), dims, mask, maskDims, xs, ys, zs, 0.0, 100.0));
    QVERIFY(!shareAboveMasked(nullptr, dims, mask, maskDims, xs, ys, zs, 0.0, -9.0));
    // Only a voxel outside the mask is above the threshold: nothing is drawn.
    bool any = true;
    QCOMPARE(*shareAboveMasked(src.data(), dims, mask, maskDims, xs, ys, zs, 4.5, -9.0, 1u << 21, &any),
             3.0 / 8.0);
    QVERIFY(any);
    // MinIP draws the voxels below the threshold, inside the mask: the share is of the voxels
    // the mask keeps (2, 3, 4, 6, 7, 8), not of all eight. Below 3.5: 2 and 3 of the six; at
    // the top, all of them (a share against all the voxels would read 6 of 8, the mask's own).
    QCOMPARE(*shareAboveMasked(src.data(), dims, mask, maskDims, xs, ys, zs, 3.5, -9.0, 1u << 21, nullptr,
                               true),
             2.0 / 6.0);
    QCOMPARE(*shareAboveMasked(src.data(), dims, mask, maskDims, xs, ys, zs, 100.0, -9.0, 1u << 21, nullptr,
                               true),
             1.0);
    QCOMPARE(*shareAboveMasked(src.data(), dims, mask, maskDims, xs, ys, zs, 0.0, -9.0, 1u << 21, nullptr,
                               true),
             0.0);
    std::vector<float> excludedOnly{ 9, 0, 0, 0, 9, 0, 0, 0 };   // 9 in column 0 only
    any = true;
    QCOMPARE(*shareAboveMasked(excludedOnly.data(), dims, mask, maskDims, xs, ys, zs, 5.0, -9.0, 1u << 21,
                               &any),
             0.0);
    QVERIFY(!any);
}

void TestDefaultMask::aSampledShareVisitsEveryColumn()
{
    // 3 x 3 x 3, only the middle column kept: a stride of 3 would read column 0.
    const std::array<int, 3> dims{ 3, 3, 3 };
    const std::vector<float> src(27, 1.f);
    std::vector<std::uint8_t> mask(27, 0);
    for (std::size_t i = 0; i < mask.size(); ++i)
        mask[i] = (i % 3 == 1) ? 1 : 0;
    const auto ids = axisIndex(3, 0., Sampling{}, Sampling{}, 3);
    const auto share = shareAboveMasked(src.data(), dims, mask.data(), dims, ids, ids, ids, 0.0, -1.0, 9);
    QVERIFY(share);
    QVERIFY(*share > 0.2 && *share < 0.5);   // 1/3, read from a sample
    // The drawn voxels are only between the sample's steps: found by the scan.
    std::vector<std::uint8_t> one(27, 0);
    one[13] = 1;
    bool any = false;
    shareAboveMasked(src.data(), dims, one.data(), dims, ids, ids, ids, 0.0, -1.0, 9, &any);
    QVERIFY(any);
}

void TestDefaultMask::voxelsOutsideTheMaskTakeTheInvisibleValue()
{
    // A 4 x 2 x 1 cube from a 2 x 1 x 1 mask on a stride-2 grid.
    const std::array<int, 3> dims{ 4, 2, 1 };
    const std::array<int, 3> maskDims{ 2, 1, 1 };
    const std::vector<float> src{ 1, 2, 3, 4, 5, 6, 7, 8 };
    std::vector<float> dst(src.size(), 0.f);
    const std::uint8_t mask[2] = { 0, 1 };
    const Sampling grid = Sampling::strided(2);
    const auto xs = axisIndex(4, 0., Sampling{}, grid, 2);
    const auto ys = axisIndex(2, 0., Sampling{}, grid, 1);
    const auto zs = axisIndex(1, 0., Sampling{}, grid, 1);
    const auto kept = applyMask(src.data(), dst.data(), dims, mask, maskDims, xs, ys, zs, -9.f);
    // Column 0 maps to mask voxel 0 (out); columns 1 to 3 to voxel 1 (in).
    QCOMPARE(kept, std::size_t(6));
    QCOMPARE(dst[0], -9.f);
    QCOMPARE(dst[1], 2.f);
    QCOMPARE(dst[3], 4.f);
    QCOMPARE(dst[4], -9.f);
    QCOMPARE(dst[7], 8.f);
}

void TestDefaultMask::aRefinedBlockKeepsTheVoxelsThePreviewKeeps()
{
    // A cube of 8 voxels along x; the mask sits on a block-mean preview of
    // stride 2 (4 samples, voxels 2 and 3 are the one it keeps).
    const std::array<int, 3> maskDims{ 4, 1, 1 };
    const std::uint8_t mask[4] = { 0, 1, 0, 0 };
    const Sampling grid = Sampling::blockMean(2);
    // The finest level: voxels 2..7 as a block with ghosts would read them.
    const std::vector<float> fine{ 1, 2, 3, 4, 5, 6 };
    std::vector<float> out(fine.size(), 0.f);
    const auto kept = applyMaskToBlock(fine.data(), out.data(), { 6, 1, 1 }, { 2, 0, 0 },
                                       Sampling::strided(1), grid, mask, maskDims, -9.f);
    QCOMPARE(kept, std::size_t(2));
    const std::vector<float> expected{ 1, 2, -9, -9, -9, -9 };
    QCOMPARE(out, expected);
    // A level that is the preview's own grid keeps exactly the mask's voxels.
    const std::vector<float> same{ 10, 20, 30, 40 };
    std::vector<float> same2(4, 0.f);
    QCOMPARE(applyMaskToBlock(same.data(), same2.data(), { 4, 1, 1 }, { 0, 0, 0 }, grid, grid, mask,
                              maskDims, -9.f),
             std::size_t(1));
    QCOMPARE(same2, (std::vector<float>{ -9, 20, -9, -9 }));
    // A block that starts partway (ghost-first samples of a node) reads from its own origin.
    std::vector<float> node(3, 0.f);
    applyMaskToBlock(same.data() + 1, node.data(), { 3, 1, 1 }, { 1, 0, 0 }, grid, grid, mask, maskDims,
                     -9.f);
    QCOMPARE(node, (std::vector<float>{ 20, -9, -9 }));
}

void TestDefaultMask::aMaskSwitchReplaysTheRequestOnItsWayFirst()
{
    // Set A on screen, a chosen box B still being read: B is read again, so the
    // switch does not cancel it for A; with nothing pending A is replayed.
    struct Set
    {
        int id;
        bool automatic;
    };
    const Set shown{ 1, true };
    const Set box{ 2, false };
    const Set got = setToReplay(shown, &box);
    QCOMPARE(got.id, 2);
    QVERIFY(!got.automatic);
    QCOMPARE(setToReplay(shown, static_cast<const Set *>(nullptr)).id, 1);
}

void TestDefaultMask::aSessionIsToldTheSwitchOnceItsMaskIsKnown()
{
    MaskPush push;
    Info plain = infoWith();
    plain.enabled = false;
    // No mask yet (the search still runs): nothing to send.
    QVERIFY(!push.due(std::nullopt, true, true));
    // The mask turns up with the session drawing plain: the wish goes, once.
    QVERIFY(push.due(plain, true, true));
    QVERIFY(!push.due(plain, true, true));
    // The session follows: in step, nothing owed.
    Info on = plain;
    on.enabled = true;
    QVERIFY(!push.due(on, true, true));
    // A new session draws plain again: owed again.
    QVERIFY(!push.due(std::nullopt, true, true));
    QVERIFY(push.due(plain, true, true));
    // Not live yet: kept for the next answer, not marked as sent.
    MaskPush early;
    QVERIFY(!early.due(plain, true, false));
    QVERIFY(early.due(plain, true, true));
    // The user turned it off: a session already plain owes nothing; one that
    // draws through the mask is told.
    MaskPush off;
    QVERIFY(!off.due(plain, false, true));
    QVERIFY(off.due(on, false, true));
}

void TestDefaultMask::aMaskStartBelowMinIsNotWarnedAbout()
{
    Info info = infoWith();
    info.threshold = -0.0623912345678;
    const double min = 0.00924283;
    const double max = 3.0;
    const double start = double(float(info.threshold));
    QVERIFY(atMaskStart(start, info, true));
    QVERIFY(!atMaskStart(start, info, false));
    QVERIFY(!atMaskStart(start + 1e-3, info, true));
    // The caption of the backend's start view: no "< Min"; a threshold the user
    // moved below Min still says so, and the end above still does.
    QCOMPARE(visivo::colourbar::thresholdCaption(start, min, max, atMaskStart(start, info, true)),
             u"threshold -0.0624"_s);
    QCOMPARE(visivo::colourbar::thresholdCaption(start, min, max, false),
             u"threshold -0.0624 < Min"_s);
    QVERIFY(visivo::colourbar::thresholdCaption(-0.5, min, max, atMaskStart(-0.5, info, true))
                    .endsWith(u"< Min"_s));
    QVERIFY(visivo::colourbar::thresholdCaption(4.0, min, max, false).endsWith(u"> Max"_s));
}

void TestDefaultMask::theExcludedValueIsNeutralInEveryBlendMode()
{
    // Composite and MIP: the invisible value below the data, no opacity to open.
    for (const int blend : { 0, 1 }) {
        const Excluded e = excludedValue(blend, 5.0, 5.0, -1.f);
        QCOMPARE(e.value, -1.f);
        QVERIFY(!e.aboveData);
    }
    // MinIP: above every real value, with the opacity's plateau in between.
    // (the last: a narrow range far from zero, where float steps exceed the span)
    for (const double top : { 5.0, 1.0e6, -3.0, 100000008.0 }) {
        for (const double span : { 8.0, 0.0 }) {
            const Excluded e = excludedValue(kMinIntensityBlend, top, span, -1.f);
            QVERIFY(e.aboveData);
            QVERIFY(double(e.value) > top);
            QVERIFY(e.plateau > top);
            QVERIFY(e.plateau < double(e.value));
        }
    }
}

void TestDefaultMask::aMinimumIntensityRayIgnoresTheExcludedVoxels()
{
    // One ray of four voxels; the mask keeps the middle two.
    const std::array<int, 3> dims{ 1, 1, 4 };
    const std::array<int, 3> maskDims{ 1, 1, 4 };
    const std::vector<float> src{ 0.1f, 3.f, 2.f, 0.2f };
    const std::uint8_t mask[4] = { 0, 1, 1, 0 };
    const std::vector<int> xs{ 0 }, ys{ 0 }, zs{ 0, 1, 2, 3 };
    const auto minimum = [&](float excluded) {
        std::vector<float> dst(4, 0.f);
        applyMask(src.data(), dst.data(), dims, mask, maskDims, xs, ys, zs, excluded);
        return *std::min_element(dst.begin(), dst.end());
    };
    // The value below the data wins the minimum: the emission is lost.
    QCOMPARE(minimum(-1.f), -1.f);
    // The one above the data does not: the minimum is the kept voxels'.
    const Excluded above = excludedValue(kMinIntensityBlend, 3.0, 2.9, -1.f);
    QCOMPARE(minimum(above.value), 2.f);
    // A ray with nothing kept shows the excluded value, which has no opacity.
    const std::uint8_t none[4] = { 0, 0, 0, 0 };
    std::vector<float> dst(4, 0.f);
    applyMask(src.data(), dst.data(), dims, none, maskDims, xs, ys, zs, above.value);
    QVERIFY(double(*std::min_element(dst.begin(), dst.end())) > 3.0);
}

void TestDefaultMask::theBlendModeChoosesHowTheVolumeReadsBetweenVoxels()
{
    // Only the minimum-intensity projection reads nearest; the others stay linear. The
    // view sets this on its volume property at its setup and at every blend change.
    QCOMPARE(interpolationFor(kMinIntensityBlend), Interpolation::Nearest);
    QCOMPARE(interpolationFor(0), Interpolation::Linear);
    QCOMPARE(interpolationFor(1), Interpolation::Linear);
}

void TestDefaultMask::aLinearSampleOnTheEdgeIsTheMinIpRim()
{
    // Why: a linear sample between a kept voxel and the excluded value above the
    // data takes every value in between, among them the plateau, which the
    // opacity draws opaque in the top colour. A ray that grazes the edge of the
    // footprint can see nothing else, so the edge shows as a bright rim.
    const double top = 5.0;
    const Excluded e = excludedValue(kMinIntensityBlend, top, 5.0, -1.f);
    const double kept = 1.0;
    int onPlateau = 0;
    for (int i = 0; i <= 100; ++i) {
        const double sample = kept + (double(e.value) - kept) * i / 100.0;
        if (sample > top && sample <= e.plateau)
            ++onPlateau;
    }
    QVERIFY(onPlateau > 0);
    // Read as they are, the samples are the kept voxel or the excluded one,
    // never the plateau between them.
    for (const double sample : { kept, double(e.value) })
        QVERIFY(!(sample > top && sample <= e.plateau));
}

void TestDefaultMask::theLargestFiniteValueSkipsBlanks()
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const std::vector<float> v{ nan, -1.f, 4.f, std::numeric_limits<float>::infinity(), 2.f };
    const auto m = finiteMax(v.data(), v.size());
    QVERIFY(m);
    QCOMPARE(*m, 4.0);
    const std::vector<float> blanks{ nan, nan };
    QVERIFY(!finiteMax(blanks.data(), blanks.size()));
}

void TestDefaultMask::backInLocalAnUntypedPlainViewTakesTheMasksOne()
{
    // A cube above Remote's mask size limit started on the plain threshold; the
    // preview's mask is on again in Local.
    const Info mask = infoWith();
    const Adopt untyped = adopt(mask, true, false, false);
    QVERIFY(untyped.threshold);
    QCOMPARE(*untyped.threshold, mask.threshold);
    QVERIFY(untyped.range);
    // A threshold or range the user typed survives the switch to Local.
    const Adopt typed = adopt(mask, true, true, true);
    QVERIFY(!typed.threshold);
    QVERIFY(!typed.range);
}

namespace {
QJsonObject previewAnswer(int w, int h, int d, const QByteArray &maskBytes, bool withMask = true)
{
    const QByteArray voxels(int(sizeof(float)) * w * h * d, '\0');
    QJsonObject o{ { "valid", true },
                   { "scalar_type", "float32" },
                   { "width", w },
                   { "height", h },
                   { "depth", d },
                   { "range_min", -1.0 },
                   { "range_max", 5.0 },
                   { "default_threshold", 3.0 },
                   { "compression", "qt-zlib" },
                   { "data_base64", QString::fromLatin1(qCompress(voxels).toBase64()) } };
    if (withMask)
        o.insert("default_mask",
                 QJsonObject{ { "voxels", 3 },
                              { "compression", "qt-zlib" },
                              { "data_base64", QString::fromLatin1(qCompress(maskBytes).toBase64()) },
                              { "threshold", 0.2 },
                              { "range", QJsonArray{ 0.2, 3.0 } },
                              { "plain_threshold", 3.0 },
                              { "plain_range", QJsonValue::Null } });
    return o;
}
} // namespace

void TestDefaultMask::aPreviewAnswerCarriesTheDecodedMask()
{
    QByteArray mask(2 * 2 * 3, '\0');
    mask[5] = 1;
    mask[6] = 1;
    mask[11] = 1;
    const auto r = BackendClient::parseCubePreview(previewAnswer(2, 2, 3, mask));
    QVERIFY(r.valid);
    QCOMPARE(r.defaultMaskData, mask);
    const auto info = parseInfo(r.defaultMask);
    QVERIFY(info);
    QCOMPARE(info->voxels, 3);
    QCOMPARE(info->threshold, 0.2);
    QVERIFY(!r.defaultMask.contains("data_base64"));
    // The plain view's numbers stay those of the top level.
    QVERIFY(r.hasDefaultThreshold);
    QCOMPARE(r.defaultThreshold, 3.0);
    // No mask in the answer: nothing, and the preview is as before.
    const auto plain = BackendClient::parseCubePreview(previewAnswer(2, 2, 3, mask, false));
    QVERIFY(plain.valid && plain.defaultMask.isEmpty() && plain.defaultMaskData.isEmpty());
}

void TestDefaultMask::aMaskThatDoesNotFitLeavesThePlainPreview()
{
    // One byte short: the preview is still good, the mask is not used.
    const auto r = BackendClient::parseCubePreview(previewAnswer(2, 2, 3, QByteArray(11, '\1')));
    QVERIFY(r.valid);
    QVERIFY(r.defaultMask.isEmpty() && r.defaultMaskData.isEmpty());
}

void TestDefaultMask::throughTheMaskTheRampStartsFromTheFloor()
{
    const RampStart plain = rampStart(false, -1.0, 9.0);
    QCOMPARE(plain.opacity, kThresholdOpacity);
    QCOMPARE(plain.opacity, 0.25);
    QCOMPARE(plain.lowest, -1.0);
    const RampStart masked = rampStart(true, -1.0, 9.0);
    QCOMPARE(masked.opacity, kMaskedOpacityFloor);
    // Above the plain start and under the ramp's next knee (0.6 at 5 % of the span).
    QVERIFY(masked.opacity > plain.opacity);
    QVERIFY(masked.opacity < 0.6);
}

void TestDefaultMask::theFloorNeverReachesTheMinimumWhereTheExcludedVoxelsSit()
{
    // The excluded voxels hold the range's minimum (Composite, MIP): a threshold
    // at it is taken a little above, where the ramp is already closed below.
    const RampStart masked = rampStart(true, -1.0, 9.0);
    QVERIFY(masked.lowest > -1.0);
    QCOMPARE(masked.lowest, -1.0 + kMaskedFillGuard * 10.0);
    // A degenerate range does not run past its top.
    QVERIFY(rampStart(true, 2.0, 2.0).lowest <= 2.0);
}

void TestDefaultMask::theFloorIsTheBackendsFloor()
{
    // Local and Remote draw alike only while the two sides hold the same numbers:
    // the backend's constants are read from its source.
    const QString path = QDir(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath())
                                 .filePath(u"../backend/app/render_session/_common.py"_s);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        QSKIP("the backend sources are not next to the tests");
    const QString text = QString::fromUtf8(file.readAll());
    const auto number = [&text](const QString &name) {
        const auto m = QRegularExpression(u"^"_s + name + u"\\s*=\\s*([0-9.e-]+)"_s,
                                          QRegularExpression::MultilineOption)
                               .match(text);
        return m.hasMatch() ? m.captured(1).toDouble() : -1.0;
    };
    QCOMPARE(number(u"MASKED_OPACITY_FLOOR"_s), kMaskedOpacityFloor);
    QCOMPARE(number(u"THRESHOLD_OPACITY"_s), kThresholdOpacity);
    QCOMPARE(number(u"MASKED_FILL_GUARD"_s), kMaskedFillGuard);
}

void TestDefaultMask::aThresholdThatIsNotTheMasksStartIsPutBack()
{
    // The mask view reads 10.2 .. 17.6 with its start at 10.2; a threshold of
    // 34.4 (another default's, in another unit) is not the start.
    Info info = infoWith();
    info.threshold = 10.2;
    info.range = Range{ 10.2, 17.6 };
    QVERIFY(startIsStale(34.437695, info, /*throughMask=*/true, /*thresholdTyped=*/false));
    // The start itself (to a float step), the user's own threshold, and the plain view are not.
    QVERIFY(!startIsStale(double(float(10.2)), info, true, false));
    QVERIFY(!startIsStale(34.437695, info, true, true));
    QVERIFY(!startIsStale(34.437695, info, false, false));
    // The decision does not depend on the blend mode: it takes none, so MIP,
    // MinIP and Composite all put the start back, and once put back it holds.
    for (int blend : { 0, 1, kMinIntensityBlend }) {
        Q_UNUSED(blend);
        const Adopt a = adopt(info, true, false, false);
        QVERIFY(a.threshold.has_value());
        QVERIFY(!startIsStale(*a.threshold, info, true, false));
    }
    // A typed threshold survives the switch: the adoption leaves it.
    QVERIFY(!adopt(info, true, true, false).threshold.has_value());
}

void TestDefaultMask::aUnitChangeRescalesTheMasksNumbers()
{
    // Jy/beam to mJy/beam: the mask's start and range follow the view, so a blend
    // switch after the change finds the start where the threshold field is.
    Info info = infoWith();
    info.threshold = 0.0102;
    info.range = Range{ 0.0102, 0.0176 };
    const Info mjy = rescaled(info, 1000.0);
    QCOMPARE(mjy.threshold, 10.2);
    QCOMPARE(mjy.range->first, 10.2);
    QCOMPARE(mjy.range->second, 17.6);
    QCOMPARE(*mjy.plainThreshold, 7000.0);
    QCOMPARE(mjy.plainRange->first, -1000.0);
    QCOMPARE(mjy.voxels, info.voxels);
    // The field was rescaled the same way: nothing is stale, so nothing is reset.
    QVERIFY(!startIsStale(0.0102 * 1000.0, mjy, true, false));
    // Without the rescale the old numbers would read the new field as stale.
    QVERIFY(startIsStale(0.0102 * 1000.0, info, true, false));
}

void TestDefaultMask::aMasksRangeThatComesAgainReplacesTheLastOne()
{
    // Remote -> Local in mJy: the switch put the old preview's range on the view
    // (applied), then the deferred preview brings the mask in the unit shown.
    QVERIFY(!takesDefaultRange(/*alreadyApplied=*/true, /*reapply=*/false, false, 10.2, 17.6));
    QVERIFY(takesDefaultRange(true, /*reapply=*/true, false, 10.2, 17.6));
    // A first default is taken; one the user typed and an empty range never.
    QVERIFY(takesDefaultRange(false, false, false, 10.2, 17.6));
    QVERIFY(!takesDefaultRange(true, true, /*userRange=*/true, 10.2, 17.6));
    QVERIFY(!takesDefaultRange(false, false, false, 17.6, 17.6));
}

void TestDefaultMask::aPreviewInAnotherUnitTakesNoRangeOfItsOwn()
{
    // A unit switch reads the same cube again (#1039): whatever the view holds, a
    // typed range, a default, or the data's min..max, the rescaled range stays,
    // though the preview brings its mask's range again.
    for (const bool ownRange : { false, true })
        for (const bool rangeIsDefault : { false, true })
            for (const bool maskRange : { false, true })
                for (const bool defaultApplied : { false, true })
                    QCOMPARE(previewRange(/*newUnit=*/true, ownRange, rangeIsDefault, maskRange,
                                          /*hasStart=*/maskRange, defaultApplied),
                             PreviewRange::OnScreen);
    // Any other preview: a typed range is kept, even over a new mask's.
    QCOMPARE(previewRange(false, true, false, true, true, true), PreviewRange::Own);
    // A default gives way to a new mask's range, and is kept without one.
    QCOMPARE(previewRange(false, true, true, true, true, true), PreviewRange::Start);
    QCOMPARE(previewRange(false, true, true, false, false, true), PreviewRange::Own);
    // No range of its own: the preview's start, else the default taken before, else the data.
    QCOMPARE(previewRange(false, false, false, false, true, false), PreviewRange::Start);
    QCOMPARE(previewRange(false, false, false, false, false, true), PreviewRange::EarlierDefault);
    QCOMPARE(previewRange(false, false, false, false, false, false), PreviewRange::Data);
}

void TestDefaultMask::aNewStretchOrMapKeepsTheRangeOnTheView()
{
    // Local open takes the mask's range and then the default scale, Remote the other
    // way round (#1041): the stretch is built over the range on the view, a default or
    // a typed one, so both end alike. A colour-map pick is built over it too (#1119).
    const Range mask{ 0.00118, 0.0125 };
    QCOMPARE(keptRange(/*ownRange=*/true, mask), std::optional<Range>(mask));
    // A typed Min below zero is kept as typed, whatever a Log table floored.
    const Range typed{ -0.002, 0.03 };
    QCOMPARE(keptRange(true, typed), std::optional<Range>(typed));
    // No range of its own (mask off, a plain cube): the data's min..max.
    QVERIFY(!keptRange(false, mask));
    QVERIFY(!keptRange(true, { 0.0125, 0.0125 }));
}

void TestDefaultMask::anEditorApplyWithoutMinOrMaxLeavesTheRangeAsItWas()
{
    // Apply in the 3-D colour editor (#1134); the last argument is the table it wrote.
    const Range mask{ 0.00118, 0.0125 };
    const Range typed{ -0.002, 0.03 };

    // A colour map or a scale on a default range: still the default, so the switch and a
    // session's range still replace it. The table (a Log floor) is not recorded.
    const HeldRange onDefault{ true, true, true, mask };
    const HeldRange a = editorApplied(onDefault, /*rangeEdited=*/false, typed);
    QVERIFY(a.own && a.isDefault && a.defaultApplied);
    QCOMPARE(a.typed, mask);
    QVERIFY(defaultRangeGivesWay(a.own, a.isDefault, a.typed, typed));

    // On the data's own range: still none of the view's, and a default may still come.
    const HeldRange b = editorApplied(HeldRange{}, false, typed);
    QVERIFY(!b.own && !b.isDefault && !b.defaultApplied);
    QVERIFY(!keptRange(b.own, b.typed));
    QVERIFY(takesDefaultRange(b.defaultApplied, false, b.own, mask.first, mask.second));

    // A range typed before stays the user's.
    const HeldRange c = editorApplied({ true, false, true, typed }, false, mask);
    QVERIFY(c.own && !c.isDefault);
    QCOMPARE(c.typed, typed);

    // Min or Max typed, dragged or reset: the user's, whatever was there.
    for (const HeldRange &before : { HeldRange{}, onDefault }) {
        const HeldRange d = editorApplied(before, /*rangeEdited=*/true, typed);
        QVERIFY(d.own && !d.isDefault && d.defaultApplied);
        QCOMPARE(d.typed, typed);
        QVERIFY(!takesDefaultRange(d.defaultApplied, true, d.own, mask.first, mask.second));
    }
}

void TestDefaultMask::anApplyWithoutARangeEditKeepsTheViewsRangeInEveryScale()
{
    using Mode = LutScale::Mode;
    using Table = std::array<double, 2>;
    const Mode modes[] = { Mode::Linear, Mode::Log, Mode::Sqrt, Mode::Square, Mode::Power };
    // The range the view holds: a negative Min, a small positive one, the default mask's.
    const Table views[] = { { -0.5, 8.76 }, { 8.76e-6, 8.76 }, { 0.00118, 0.0448 } };
    const double editorFloor = 0.0025;   // above the Min of each, as a 1st percentile can be

    for (const Table &view : views) {
        // The table after a map-only Apply: the editor writes it over the fields (the table
        // it opened on), raised on Log, and the window then builds the view's range again.
        const auto apply = [&](const Table &fields, Mode to) {
            Table table = fields;
            if (to == Mode::Log)
                table[0] = visivo::raisedToLogFloor(table[0], editorFloor);
            if (editorRebuildsRange(/*rangeEdited=*/false))
                table = LutScale::rangeFor(to, view[0], view[1]);
            return table;
        };
        for (const Mode from : modes) {
            for (const Mode to : modes) {
                const Table before = LutScale::rangeFor(from, view[0], view[1]);
                const Table after = apply(before, to);
                QCOMPARE(after, LutScale::rangeFor(to, view[0], view[1]));
                // A second Apply, and the way back: the Min the view had, a negative one too.
                QCOMPARE(apply(after, to), after);
                QCOMPARE(apply(after, from), before);
            }
        }
    }
    QVERIFY(!editorRebuildsRange(/*rangeEdited=*/true));   // what was typed stands
}

void TestDefaultMask::theEditorsLogFloorIsNotTheViewsMin()
{
    // The view's Log table starts at its own positive Min; the editor's Apply raises that
    // Min to its floor (the 1st percentile of the positive samples), higher on such data.
    QCOMPARE(LutScale::rangeFor(LutScale::Mode::Log, 8.76e-6, 8.76)[0], 8.76e-6);
    QCOMPARE(visivo::raisedToLogFloor(8.76e-6, 0.0011), 0.0011);
    // With a Min <= 0 the view's floor is six decades under the Max.
    QCOMPARE(LutScale::rangeFor(LutScale::Mode::Log, -0.5, 8.76)[0],
             LutScale::positiveFloor(8.76));
    // The fields show the view's range again after the Apply, so the editor has no Min of
    // its own to give back when the scale next leaves Log.
    visivo::LutLogFloor floor;
    floor.applied(8.76e-6, 0.0011);
    QVERIFY(!floor.restore(8.76e-6).has_value());
}

void TestDefaultMask::aSessionsRangeReplacesTheLocalDefaultButNotATypedOne()
{
    // Local in mJy, then Remote: the session's range is in the file's unit.
    const Range local{ -0.000248, 58.3 };
    const Range session{ -2.48e-7, 5.83e-2 };
    QVERIFY(defaultRangeGivesWay(true, /*rangeIsDefault=*/true, local, session));
    // Typed by the user, or the same range again at the next poll: stays.
    QVERIFY(!defaultRangeGivesWay(true, false, local, session));
    QVERIFY(!defaultRangeGivesWay(true, true, session, session));
    // No range on the view yet: the plain first application takes it.
    QVERIFY(!defaultRangeGivesWay(false, true, local, session));
}

// The surface of the Local view is of the voxels its volume shows (#1101): the
// request takes the preview's mask, slowest axis first, with where it sits.
void TestDefaultMask::theIsosurfaceRequestCarriesTheMaskAndItsGrid()
{
    visivo::defmask::GridMask mask;
    mask.voxels = QByteArray("\1\0\0\1\1\0", 6);
    mask.dims = { 3, 2, 1 };
    mask.grid = { 4.0, 1.5 };
    const QJsonObject json = visivo::defmask::requestJson(mask);
    QCOMPARE(json.value(QStringLiteral("shape")).toArray(), (QJsonArray{ 1, 2, 3 }));
    QCOMPARE(json.value(QStringLiteral("stride")).toDouble(), 4.0);
    QCOMPARE(json.value(QStringLiteral("offset")).toDouble(), 1.5);
    const QByteArray packed = QByteArray::fromBase64(
            json.value(QStringLiteral("data_base64")).toString().toLatin1());
    QCOMPARE(qUncompress(packed), mask.voxels);
}

// A region loaded at full resolution is masked by the preview's grid, each of
// whose voxels stands for two, from the region's own origin.
void TestDefaultMask::aViewsCubeIsMaskedThroughThePreviewsGrid()
{
    visivo::defmask::GridMask mask;
    mask.voxels = QByteArray("\0\1", 2);
    mask.dims = { 2, 1, 1 };
    mask.grid = { 2.0, 0.0 };
    std::vector<float> cube{ 5.f, 6.f, 7.f };
    const std::size_t kept = visivo::defmask::applyMask(cube.data(), cube.data(), { 3, 1, 1 },
                                                        { 0., 0., 0. }, { 1.0, 0.0 }, mask, -1.f);
    // Voxel 0 is the first sample's; 1 (halfway) and 2 are the second's.
    QCOMPARE(kept, std::size_t(2));
    QCOMPARE(cube, (std::vector<float>{ -1.f, 6.f, 7.f }));
}
