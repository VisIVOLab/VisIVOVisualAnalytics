// test_default_mask.cpp
// See TestDefaultMask.h.

#include "TestDefaultMask.h"

#include "BackendClient.h"
#include "DefaultMask.h"
#include "RemoteLevels.h"

#include <QJsonDocument>
#include <QTest>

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
