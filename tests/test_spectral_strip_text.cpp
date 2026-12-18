// test_spectral_strip_text.cpp
// The channel strip's value (#980): one formatter for the 2-D slice's strip and the 3-D view's,
// short enough to be shown whole ("120.38 km/s LSRK", not "120.378699771 km/s LSRK").

#include "TestSpectralStripText.h"
#include "SpectralStripText.h"

#include <QFontMetrics>
#include <QTest>

#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
using visivo::spectral::stripDecimals;
using visivo::spectral::stripValueText;

void TestSpectralStripText::aVelocityIsWrittenToAHundredthOfTheChannelWidth()
{
    // A 1.3 km/s channel: two decimals tell channels apart with room to spare.
    QCOMPARE(stripDecimals(1.3), 2);
    QCOMPARE(stripValueText(120.378699771, 1.3, u"km/s"_s, u"LSRK"_s), u"120.38 km/s LSRK"_s);
    // A finer axis gets the digits it needs; a coarser one needs fewer.
    QCOMPARE(stripValueText(120.378699771, 0.2, u"km/s"_s, u"LSRK"_s), u"120.379 km/s LSRK"_s);
    QCOMPARE(stripValueText(-297.4, 12.0, u"km/s"_s, QString()), u"-297.4 km/s"_s);
    QCOMPARE(stripDecimals(12.0), 1);
    // The sign of the step (a descending axis) does not matter.
    QCOMPARE(stripDecimals(-1.3), stripDecimals(1.3));
}

void TestSpectralStripText::aFrequencyKeepsTheDigitsItsChannelsNeed()
{
    // 15.26 kHz channels at 1.42 GHz, in Hz: whole hertz, no invented decimals.
    QCOMPARE(stripDecimals(15260.0), 0);
    QCOMPARE(stripValueText(1414222222.22, 15260.0, u"Hz"_s, QString()), u"1414222222 Hz"_s);
    // The same axis in GHz needs more decimals, so two channels still read differently.
    const double step = 15260.0 / 1e9;
    const QString a = stripValueText(1.41422222222, step, u"GHz"_s, QString());
    const QString b = stripValueText(1.41422222222 + step, step, u"GHz"_s, QString());
    QVERIFY(a != b);
}

void TestSpectralStripText::theTextIsShortEnoughToShowWhole()
{
    // The long number ("120.378699771 km/s LSRK") a narrow strip had to cut.
    const QString text = stripValueText(120.378699771, 1.3, u"km/s"_s, u"LSRK"_s);
    QVERIFY(text.size() <= 18);
}

void TestSpectralStripText::noUnitOrFrameLeavesNoStraySpace()
{
    QCOMPARE(stripValueText(1.5, 0.5, QString(), QString()), u"1.500"_s);
    QCOMPARE(stripValueText(1.5, 0.5, u"m"_s, QString()), u"1.500 m"_s);
    QCOMPARE(stripValueText(1.5, 0.5, QString(), u"LSRK"_s), u"1.500 LSRK"_s);
}

void TestSpectralStripText::aBadStepOrValueIsHandled()
{
    // No usable step (one channel, a table with equal values): two decimals.
    QCOMPARE(stripDecimals(0.0), 2);
    QCOMPARE(stripDecimals(std::numeric_limits<double>::quiet_NaN()), 2);
    QCOMPARE(stripDecimals(std::numeric_limits<double>::infinity()), 2);
    // A huge step reaches zero decimals.
    QCOMPARE(stripDecimals(1e9), 0);
    // Past nine decimals the text is in significant digits, so a fine axis still tells
    // neighbouring channels apart (a wavelength in metres with a 1e-10 m channel).
    QCOMPARE(stripDecimals(1e-12), 14);
    QVERIFY(stripDecimals(1e-9) > visivo::spectral::kMaxFixedDecimals);
    const double fine = 2.1e-10;
    const QString a = stripValueText(0.2110611, fine, u"m"_s, QString());
    const QString b = stripValueText(0.2110611 + fine, fine, u"m"_s, QString());
    QVERIFY2(a != b, qPrintable(a + u" / "_s + b));
    // A value that rounds to zero has no minus sign.
    QCOMPARE(stripValueText(-0.001, 1.3, u"km/s"_s, QString()), u"0.00 km/s"_s);
    QCOMPARE(stripValueText(-0.0, 1.3, QString(), QString()), u"0.00"_s);
    QCOMPARE(stripValueText(-0.004, 0.5, QString(), QString()), u"-0.004"_s);
    // A value that is not a number gives no text (the caller falls back).
    QVERIFY(stripValueText(std::nan(""), 1.0, u"km/s"_s, QString()).isEmpty());
}
