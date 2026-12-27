// test_value_text.cpp
// See TestValueText.h.

#include "TestValueText.h"

#include "RemoteLevels.h"
#include "ValueText.h"

#include <QTest>

namespace vt = visivo::valuetext;

void TestValueText::fourSignificantDigits()
{
    QCOMPARE(vt::format(0.00727438), QStringLiteral("0.007274"));
    QCOMPARE(vt::format(-12.3456), QStringLiteral("-12.35"));
    QCOMPARE(vt::format(1.2), QStringLiteral("1.2"));
    QCOMPARE(vt::format(100.0), QStringLiteral("100"));
    QCOMPARE(vt::format(0.0), QStringLiteral("0"));
    // A large number keeps its integer digits instead of going to exponent form.
    QCOMPARE(vt::format(45035.246), QStringLiteral("45035"));
}

void TestValueText::scientificBelowAThousandthAndFromAHundredThousand()
{
    QCOMPARE(vt::format(0.001), QStringLiteral("0.001"));
    QCOMPARE(vt::format(0.000727438), QStringLiteral("7.274e-04"));
    QCOMPARE(vt::format(-3.0e-8), QStringLiteral("-3e-08"));
    QCOMPARE(vt::format(100000.0), QStringLiteral("1e+05"));
    QCOMPARE(vt::format(1234567.0), QStringLiteral("1.235e+06"));
}

void TestValueText::theEndsOfANarrowRangeStayApart()
{
    QCOMPARE(vt::rangeDigits(0.0, 1.0), vt::kDigits);
    const double lo = 1.2345678, hi = 1.2345999;
    const int digits = vt::rangeDigits(lo, hi);
    QVERIFY(vt::format(lo, digits).toDouble() < vt::format(hi, digits).toDouble());
    QCOMPARE(vt::rangeDigits(5.0, 5.0), vt::kDigits);
}

void TestValueText::theFieldKeepsTheFullNumberUntilTheUserTypes()
{
    vt::Held held;
    const double full = visivo::thresholdValue(0.00727438f);
    const QString shown = held.hold(full);
    QCOMPARE(shown, QStringLiteral("0.007274"));
    bool ok = false;
    QCOMPARE(held.read(shown, &ok), full);
    QVERIFY(ok);
    QVERIFY(!held.isTyped());
    // The same text typed by the user is what they mean.
    held.typed();
    QCOMPARE(held.read(shown), 0.007274);
    // A draft that is given up leaves the number held.
    QCOMPARE(held.revert(), shown);
    QCOMPARE(held.read(shown), full);
    // A new value starts over.
    held.hold(2.0);
    QVERIFY(!held.isTyped());
    // A threshold is applied as the shortest text of its float, as before.
    QCOMPARE(visivo::thresholdValue(0.1f), 0.1);
}

void TestValueText::whatIsTypedReadsBack()
{
    vt::Held held;
    held.hold(1.0);
    held.typed();
    QCOMPARE(held.read(QStringLiteral("0.000123456789")), 0.000123456789);
    QCOMPARE(held.read(QStringLiteral("1.5e-3")), 0.0015);
    bool ok = true;
    held.read(QStringLiteral("abc"), &ok);
    QVERIFY(!ok);
    for (const double v : { 7.27438e-9, -0.5, 3.25, 812345.0 })
        QCOMPARE(held.read(vt::format(v, 17)), v);
}

void TestValueText::theUnitIsTheSurfacesAndEmptyWithoutBunit()
{
    // The cube's own values: the brightness unit shown, read as written on screen.
    QCOMPARE(vt::unitLabel(QString(), QString(), QStringLiteral("JY/BEAM")),
             QStringLiteral("Jy/beam"));
    QCOMPARE(vt::unitLabel(QString(), QString(), QStringLiteral("K")), QStringLiteral("K"));
    QVERIFY(vt::unitLabel(QString(), QString(), QString()).isEmpty());
    QVERIFY(vt::unitLabel(QString(), QString(), QStringLiteral("-")).isEmpty());
    // A map has its own unit, never the cube's.
    QCOMPARE(vt::unitLabel(QStringLiteral("moment0"), QStringLiteral("JY/BEAM km/s"),
                           QStringLiteral("K")),
             QStringLiteral("Jy/beam km/s"));
    QVERIFY(vt::unitLabel(QStringLiteral("mask"), QString(), QStringLiteral("K")).isEmpty());
}

void TestValueText::theSliceBarIsTitledByWhatTheSliceShows()
{
    using visivo::valuetext::mapBarTitle;
    using visivo::valuetext::sliceBarTitle;
    const QString cube = QStringLiteral("Jy/beam");
    const QString moment = QStringLiteral("Jy/beam km/s");
    // A moment as the slice's background: its unit, as on its own pane (#1094).
    QCOMPARE(sliceBarTitle(QStringLiteral("moment0"), moment, cube), mapBarTitle(moment));
    QCOMPARE(sliceBarTitle(QStringLiteral("moment0"), moment, cube), moment);
    // A map with no unit is not named in the cube's.
    QCOMPARE(sliceBarTitle(QStringLiteral("moment0"), QString(), cube), QString());
    // Back on the channel: the cube's title.
    QCOMPARE(sliceBarTitle(QString(), QString(), cube), cube);
}
