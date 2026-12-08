// test_remote_levels.cpp
// See TestRemoteLevels.h.

#include "TestRemoteLevels.h"

#include "RemoteLevels.h"

#include <QJsonDocument>
#include <QTest>
#include <QVariantMap>

#include <limits>

using visivo::parseRemoteLevels;
using visivo::ThresholdBounds;

namespace {
QJsonObject json(const char *text)
{
    return QJsonDocument::fromJson(QByteArray(text)).object();
}
} // namespace

void TestRemoteLevels::createSessionAnswerIsRead()
{
    const auto l = parseRemoteLevels(json(R"({"valid": true, "session_id": "s",
        "threshold": 2.5, "data_min": -1.0, "data_max": 40.0, "levels_pending": false})"));
    QVERIFY(l.threshold && l.dataMin && l.dataMax);
    QCOMPARE(*l.threshold, 2.5);
    QCOMPARE(*l.dataMin, -1.0);
    QCOMPARE(*l.dataMax, 40.0);
    QVERIFY(!l.pending);
}

void TestRemoteLevels::levelsAnswerIsRead()
{
    const auto l = parseRemoteLevels(json(R"({"threshold": 3, "data_min": 0,
        "data_max": 9, "pending": true})"));
    QCOMPARE(*l.threshold, 3.0);
    QVERIFY(l.pending);
}

void TestRemoteLevels::unknownValuesStayUnknown()
{
    // A cube still streaming in: nothing known yet, ask again.
    auto l = parseRemoteLevels(json(R"({"threshold": null, "data_min": null,
        "data_max": null, "levels_pending": true})"));
    QVERIFY(!l.threshold && !l.dataMin && !l.dataMax);
    QVERIFY(l.pending);
    // An older backend says nothing: nothing to adopt, nothing to ask.
    l = parseRemoteLevels(json(R"({"valid": true, "session_id": "s"})"));
    QVERIFY(!l.threshold && !l.dataMin && !l.pending);
    // A flat cube has no range to put the slider on.
    l = parseRemoteLevels(json(R"({"threshold": 1, "data_min": 1, "data_max": 1})"));
    QVERIFY(l.threshold && !l.dataMin && !l.dataMax);
}

void TestRemoteLevels::theDefaultColourRangeIsReadOnlyWhenItIsAProperRange()
{
    // Where spikes would stretch the data's range (issue #755).
    auto l = parseRemoteLevels(json(R"({"threshold": 3, "data_min": -9, "data_max": 90,
        "default_range": [-2.5, 20], "pending": false})"));
    QVERIFY(l.defaultLow && l.defaultHigh);
    QCOMPARE(*l.defaultLow, -2.5);
    QCOMPARE(*l.defaultHigh, 20.0);
    // Absent (the data's range stands), null, reversed, empty or of the wrong size.
    for (const char *text : { R"({"threshold": 3})", R"({"default_range": null})",
                              R"({"default_range": [5, 1]})", R"({"default_range": [4, 4]})",
                              R"({"default_range": [1]})", R"({"default_range": ["a", "b"]})" }) {
        l = parseRemoteLevels(json(text));
        QVERIFY2(!l.defaultLow && !l.defaultHigh, text);
    }
}

void TestRemoteLevels::theRemoteRangeWidensThePreviewsBounds()
{
    const ThresholdBounds remote = visivo::boundsFromRange(-10.0, 90.0);
    QCOMPARE(remote.lower, -7.f);
    QCOMPARE(remote.upper, 90.f);
    // The averaged preview is narrower than the full-resolution cube.
    const ThresholdBounds b = visivo::unite({ -2.f, 30.f }, remote);
    QCOMPARE(b.lower, -7.f);
    QCOMPARE(b.upper, 90.f);
}

void TestRemoteLevels::theBackendsThresholdIsNeverClamped()
{
    // p99 of full-resolution noise can lie above an averaged preview's maximum.
    const ThresholdBounds b = visivo::including({ -0.5f, 2.f }, 2.3f);
    QCOMPARE(b.lower, -0.5f);
    QCOMPARE(b.upper, 2.3f);
    QCOMPARE(visivo::including({ 0.f, 1.f }, -4.f).lower, -4.f);
}

void TestRemoteLevels::sliderPositionStaysInRange()
{
    QCOMPARE(visivo::thresholdSliderPosition({ 0.f, 10.f }, 2.5f), 25);
    QCOMPARE(visivo::thresholdSliderPosition({ 0.f, 10.f }, 20.f), 100);
    QCOMPARE(visivo::thresholdSliderPosition({ 0.f, 10.f }, -3.f), 0);
    QCOMPARE(visivo::thresholdSliderPosition({ 5.f, 5.f }, 5.f), 0);
}

void TestRemoteLevels::theThresholdFieldShowsTheFloatItHolds()
{
    // The float's own shortest text, not that of its widening to double.
    QCOMPARE(visivo::thresholdText(0.1f), QStringLiteral("0.1"));
    QCOMPARE(visivo::thresholdText(1.2f), QStringLiteral("1.2"));
    QCOMPARE(visivo::thresholdText(-3.5e-7f), QStringLiteral("-3.5e-07"));
    for (const float v : { 0.1f, 1.2f, 123456.79f, -3.5e-7f, 7.0f })
        QCOMPARE(visivo::thresholdText(v).toFloat(), v);
}

void TestRemoteLevels::theSessionsLevelsComeInTheUnitShown()
{
    // A session reports the file's unit; the window shows scale times it, so the
    // threshold sits inside Min..Max in the one unit (the bug: a threshold of 17.9
    // against a Max already in physical units).
    visivo::RemoteLevels raw;
    raw.threshold = 17.9;
    raw.dataMin = 1.0;
    raw.dataMax = 40.0;
    raw.defaultLow = 2.0;
    raw.defaultHigh = 30.0;
    raw.pending = true;
    visivo::defmask::Info mask;
    mask.voxels = 9;
    mask.threshold = 5.0;
    mask.range = visivo::defmask::Range{ 4.0, 20.0 };
    mask.plainThreshold = 17.9;
    mask.plainRange = visivo::defmask::Range{ 2.0, 30.0 };
    raw.defaultMask = mask;
    const double scale = 3.0e-24;
    const auto l = visivo::scaled(raw, scale);
    QCOMPARE(*l.threshold, 17.9 * scale);
    QCOMPARE(*l.dataMin, 1.0 * scale);
    QCOMPARE(*l.dataMax, 40.0 * scale);
    QCOMPARE(*l.defaultLow, 2.0 * scale);
    QCOMPARE(*l.defaultHigh, 30.0 * scale);
    QVERIFY(*l.threshold >= *l.dataMin && *l.threshold <= *l.dataMax);
    QVERIFY(l.defaultMask);
    QCOMPARE(l.defaultMask->threshold, 5.0 * scale);
    QCOMPARE(l.defaultMask->range->second, 20.0 * scale);
    QCOMPARE(*l.defaultMask->plainThreshold, 17.9 * scale);
    // What is not a value of the data is left alone.
    QCOMPARE(l.defaultMask->voxels, 9);
    QVERIFY(l.pending);
    // Unknown stays unknown.
    const auto none = visivo::scaled(visivo::RemoteLevels{}, scale);
    QVERIFY(!none.threshold && !none.dataMin && !none.defaultMask);
}

void TestRemoteLevels::aScaleThatCannotBeAppliedChangesNothing()
{
    visivo::RemoteLevels raw;
    raw.threshold = 2.5;
    raw.dataMax = 40.0;
    for (const double bad : { 1.0, 0.0, -2.0, std::numeric_limits<double>::infinity(),
                              std::numeric_limits<double>::quiet_NaN() }) {
        const auto l = visivo::scaled(raw, bad);
        QCOMPARE(*l.threshold, 2.5);
        QCOMPARE(*l.dataMax, 40.0);
        const QVariantMap cmd{ { QStringLiteral("type"), QStringLiteral("set_threshold") },
                               { QStringLiteral("value"), 7.0 } };
        QCOMPARE(visivo::toSessionUnits(cmd, bad), cmd);
    }
}

void TestRemoteLevels::theSessionIsToldTheFilesUnit()
{
    const double scale = 1000.0;   // Jy/beam shown as mJy/beam
    // A threshold typed in the unit shown reaches the session in the file's.
    const QVariantMap threshold{ { QStringLiteral("type"), QStringLiteral("set_threshold") },
                                 { QStringLiteral("value"), 34.4 } };
    QCOMPARE(visivo::toSessionUnits(threshold, scale).value(QStringLiteral("value")).toDouble(),
             34.4 / scale);
    // The positions of the colour and opacity functions are data values; the
    // colours and the opacities are not.
    QVariantMap tf;
    tf[QStringLiteral("type")] = QStringLiteral("set_transfer_functions");
    tf[QStringLiteral("color")] = QVariantList{ QVariantList{ 1000.0, 0.1, 0.2, 0.3 },
                                                QVariantList{ 5000.0, 0.4, 0.5, 0.6 } };
    tf[QStringLiteral("opacity")] =
            QVariantList{ QVariantList{ 1000.0, 0.0 }, QVariantList{ 5000.0, 0.9 } };
    const QVariantMap out = visivo::toSessionUnits(tf, scale);
    const QVariantList color = out.value(QStringLiteral("color")).toList();
    QCOMPARE(color.at(1).toList().at(0).toDouble(), 5.0);
    QCOMPARE(color.at(1).toList().at(3).toDouble(), 0.6);
    const QVariantList opacity = out.value(QStringLiteral("opacity")).toList();
    QCOMPARE(opacity.at(0).toList().at(0).toDouble(), 1.0);
    QCOMPARE(opacity.at(1).toList().at(1).toDouble(), 0.9);
    // A function the command does not carry is not added to it.
    QVariantMap onlyColor;
    onlyColor[QStringLiteral("type")] = QStringLiteral("set_transfer_functions");
    onlyColor[QStringLiteral("color")] = QVariantList{ QVariantList{ 1000.0, 0.1, 0.2, 0.3 } };
    const QVariantMap colourOnly = visivo::toSessionUnits(onlyColor, scale);
    QVERIFY(!colourOnly.contains(QStringLiteral("opacity")));
    QCOMPARE(colourOnly.value(QStringLiteral("color")).toList().at(0).toList().at(0).toDouble(),
             1.0);
    QVariantMap bare;
    bare[QStringLiteral("type")] = QStringLiteral("set_transfer_functions");
    QCOMPARE(visivo::toSessionUnits(bare, scale), bare);
    // Everything else goes as it came.
    const QVariantMap lut{ { QStringLiteral("type"), QStringLiteral("set_lut") },
                           { QStringLiteral("name"), QStringLiteral("Viridis") } };
    QCOMPARE(visivo::toSessionUnits(lut, scale), lut);
    const QVariantMap crop{ { QStringLiteral("type"), QStringLiteral("set_crop") },
                            { QStringLiteral("value"), 3.0 } };
    QCOMPARE(visivo::toSessionUnits(crop, scale), crop);
    // The way round: what the session reports, once shown, is what the window
    // sends back for the same number.
    visivo::RemoteLevels reported;
    reported.threshold = 12.5;
    const double shown = *visivo::scaled(reported, scale).threshold;
    const QVariantMap echo{ { QStringLiteral("type"), QStringLiteral("set_threshold") },
                            { QStringLiteral("value"), shown } };
    QCOMPARE(visivo::toSessionUnits(echo, scale).value(QStringLiteral("value")).toDouble(), 12.5);
}
