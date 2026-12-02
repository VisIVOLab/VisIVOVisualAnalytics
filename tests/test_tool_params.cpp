// test_tool_params.cpp
// Unit tests for the parameters of the analysis tools whose blocks sit in the
// right Inspector (issue #685). The blocks themselves are widgets; what they
// read and remember is pure, and is checked here.

#include "TestToolParams.h"

#include "ChannelMapsLayout.h"
#include "MomentParams.h"

#include <QTest>

using namespace Qt::StringLiterals;
using namespace visivo::moment;

void TestToolParams::momentSaved_roundTrips()
{
    Config c;
    c.order = 2;
    c.channelStart = 10;
    c.channelEnd = 80;
    c.maskEnabled = false;
    c.thresholdAuto = false;
    c.thresholdValue = 0.0125;
    bool restored = false;
    const Config back = fromSaved(Config{}, toSaved(c), /*depth=*/128, &restored);
    QVERIFY(restored);
    QCOMPARE(back.channelStart, 10);
    QCOMPARE(back.channelEnd, 80);
    QCOMPARE(back.maskEnabled, false);
    QCOMPARE(back.thresholdAuto, false);
    QCOMPARE(back.thresholdValue, 0.0125);
}

void TestToolParams::momentSaved_keepsTheThresholdInTheFilesUnit()
{
    // The window shows mJy (x1000 on the file's Jy): 2.5 mJy is saved as 0.0025 Jy,
    // and comes back as 2.5 whatever unit the next session shows it in (issue #582).
    Config c;
    c.thresholdValue = 2.5;
    const QVariantMap saved = toSaved(c, 1000.0);
    QCOMPARE(saved.value(u"thresholdValue"_s).toDouble(), 0.0025);
    QCOMPARE(fromSaved(Config{}, saved, 64, nullptr, 1000.0).thresholdValue, 2.5);
    QCOMPARE(fromSaved(Config{}, saved, 64, nullptr, 1.0).thresholdValue, 0.0025);
    // No scale given: the value as it is.
    QCOMPARE(toSaved(c).value(u"thresholdValue"_s).toDouble(), 2.5);
}

void TestToolParams::momentSaved_neverKeepsTheOrder()
{
    // The order comes from the menu entry that opened the tool, not from the
    // last session: the stored map has no key for it.
    Config c;
    c.order = 3;
    QVERIFY(!toSaved(c).contains(u"order"_s));
    Config base;
    base.order = 1;
    QCOMPARE(fromSaved(base, toSaved(c), 64).order, 1);
}

void TestToolParams::momentSaved_emptyMeansDefaultsAndFullCube()
{
    bool restored = true;
    const Config c = fromSaved(Config{}, {}, /*depth=*/50, &restored);
    QVERIFY(!restored);
    QCOMPARE(c.channelStart, 0);
    QCOMPARE(c.channelEnd, 49);
    QVERIFY(c.maskEnabled);     // masked by default
    QVERIFY(c.thresholdAuto);   // with the automatic threshold
}

void TestToolParams::momentSaved_clampsToTheCubeDepth()
{
    // A settings file from a longer cube, or edited by hand.
    const QVariantMap saved{ { u"channelStart"_s, 5 }, { u"channelEnd"_s, 900 } };
    const Config c = fromSaved(Config{}, saved, /*depth=*/100);
    QCOMPARE(c.channelStart, 5);
    QCOMPARE(c.channelEnd, 99);
    const QVariantMap negative{ { u"channelStart"_s, -7 }, { u"channelEnd"_s, 20 } };
    QCOMPARE(fromSaved(Config{}, negative, 100).channelStart, 0);
}

void TestToolParams::momentSaved_invertedRangeMeansFullCube()
{
    const QVariantMap saved{ { u"channelStart"_s, 60 }, { u"channelEnd"_s, 10 } };
    const Config c = fromSaved(Config{}, saved, /*depth=*/80);
    QCOMPARE(c.channelStart, 0);
    QCOMPARE(c.channelEnd, 79);
    // One channel: nothing to widen.
    const Config one = fromSaved(Config{}, {}, 1);
    QCOMPARE(one.channelStart, 0);
    QCOMPARE(one.channelEnd, 0);
}

void TestToolParams::momentRange_validity()
{
    QVERIFY(validChannelRange(0, 0));
    QVERIFY(validChannelRange(3, 9));
    QVERIFY(!validChannelRange(9, 3));
}

void TestToolParams::momentThreshold_decimalsShowASmallSigma()
{
    QCOMPARE(thresholdDecimals(0.0), 6);
    QCOMPARE(thresholdDecimals(-1.0), 6);
    QCOMPARE(thresholdDecimals(0.5), 6);
    // 3 sigma = 4.5e-7: seven places to the first digit, four more.
    QVERIFY(thresholdDecimals(4.5e-7) >= 10);
    QCOMPARE(thresholdDecimals(1e-30), 15);   // capped
}

void TestToolParams::channelMaps_panelCountAndRows()
{
    namespace cm = visivo::cmlayout;
    QCOMPARE(cm::panelCount(1, 64, 1), 64);
    QCOMPARE(cm::panelCount(1, 64, 5), 13);   // 1, 6, ..., 61
    QCOMPARE(cm::panelCount(7, 7, 3), 1);
    QCOMPARE(cm::panelCount(9, 3, 1), 0);     // inverted
    QCOMPARE(cm::panelCount(1, 10, 0), 10);   // a zero stride counts as one
    QCOMPARE(cm::rowCount(64, 8), 8);
    QCOMPARE(cm::rowCount(13, 8), 2);
    QCOMPARE(cm::rowCount(0, 8), 0);
    QCOMPARE(cm::rowCount(5, 0), 5);
}
