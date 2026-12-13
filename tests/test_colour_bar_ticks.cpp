#include "TestColourBarTicks.h"

#include "gui/ColourBarTicks.h"

#include <QtTest>

#include <cmath>

using namespace Qt::Literals::StringLiterals;

void TestColourBarTicks::smallValuesKeepThreeDigits()
{
    // A radio cube's Jy/beam: as before.
    QCOMPARE(visivo::tickLabels({ -0.0108, 0.0092, 0.0292, 0.0492, 0.0692 }),
             QStringList({ u"-0.0108"_s, u"0.0092"_s, u"0.0292"_s, u"0.0492"_s, u"0.0692"_s }));
}

void TestColourBarTicks::aVelocityIsWrittenOut()
{
    // km/s, not "1.23e+03": whole numbers when the ticks are tens apart, a
    // decimal when they are a few apart.
    QCOMPARE(visivo::tickLabels({ 976.0, 1039.5, 1103.0, 1166.5, 1230.0 }),
             QStringList({ u"976"_s, u"1040"_s, u"1103"_s, u"1167"_s, u"1230"_s }));
    QCOMPARE(visivo::tickLabels({ 1000.0, 1002.5, 1005.0 }),
             QStringList({ u"1000.0"_s, u"1002.5"_s, u"1005.0"_s }));
}

void TestColourBarTicks::farApartValuesTakeExponents()
{
    QCOMPARE(visivo::tickLabels({ 5.31e-6, 0.000183 }),
             QStringList({ u"5.31e-06"_s, u"1.83e-04"_s }));
    QCOMPARE(visivo::tickLabels({ 1e4, 1e7 }), QStringList({ u"1.00e+04"_s, u"1.00e+07"_s }));
    // A log bar over many decades reaches a thousand, but written out its
    // small ticks would read 0; ticks a hair apart would read alike.
    QCOMPARE(visivo::tickLabels({ 1e-8, 1e-5, 0.01, 10.0, 10000.0 }),
             QStringList({ u"1.00e-08"_s, u"1.00e-05"_s, u"1.00e-02"_s, u"1.00e+01"_s,
                           u"1.00e+04"_s }));
    QCOMPARE(visivo::tickLabels({ 1000.0, 1000.00001, 1000.00002 }).first(), u"1.00e+03"_s);
}

void TestColourBarTicks::comparableRangesShareANotation()
{
    // The 3-D bar over -0.00117..0.00892 and a slice over -9.88e-4..1.06e-3: both
    // are written out, though the slice has a tick at 3.6e-5 (issue #682).
    const auto five = [](double lo, double hi) {
        QVector<double> v;
        for (int i = 0; i < 5; ++i)
            v << lo + (hi - lo) * i / 4.0;
        return visivo::tickLabels(v);
    };
    const QStringList cube = five(-0.00117, 0.00892);
    const QStringList slice = five(-9.88e-4, 1.06e-3);
    for (const QString &l : cube + slice)
        QVERIFY2(!l.contains(u'e'), qPrintable(l));
    QCOMPARE(slice.first(), u"-0.000988"_s);
    QCOMPARE(slice.last(), u"0.00106"_s);
    // Under a thousandth the whole bar takes exponents, as before.
    for (const QString &l : five(-9.0e-5, 9.5e-4))
        QVERIFY(l.contains(u'e'));
    // A range over many decades is not written out.
    QVERIFY(visivo::tickLabels({ 1e-6, 1e-4, 1e-2, 0.1, 1.0 }).first().contains(u'e'));
}

void TestColourBarTicks::noiseAroundZeroReadsZero()
{
    // The middle of a range symmetric about zero is a rounding residue, not a
    // tick that turns the bar to exponents.
    const QStringList labels = visivo::tickLabels({ -0.5, -0.25, 1.1e-17, 0.25, 0.5 });
    QCOMPARE(labels[2], u"0"_s);
    QVERIFY(!labels.join(u' ').contains(u'e'));
}

void TestColourBarTicks::narrowRangesKeepTheirTicksApart()
{
    // A field that hardly varies (a PLUTO pressure over 0.0100003..0.0100053)
    // read "0.01" on every tick; each tick now reads differently.
    const auto five = [](double lo, double hi) {
        QVector<double> v;
        for (int i = 0; i < 5; ++i)
            v << lo + (hi - lo) * i / 4.0;
        return visivo::tickLabels(v);
    };
    for (const auto &range : { QPair<double, double>(0.0101, 0.0109),
                               QPair<double, double>(0.0100003, 0.0100053),
                               QPair<double, double>(12345.6, 12345.9),
                               QPair<double, double>(1.0e-8 + 3e-12, 1.0e-8 + 5e-12) }) {
        const QStringList labels = five(range.first, range.second);
        QVERIFY2(QSet<QString>(labels.begin(), labels.end()).size() == 5,
                 qPrintable(labels.join(u' ')));
    }
    QCOMPARE(five(0.0101, 0.0109),
             QStringList({ u"0.0101"_s, u"0.0103"_s, u"0.0105"_s, u"0.0107"_s, u"0.0109"_s }));
}

namespace {
// The value at position u of a bar over lo..hi whose colours run along t^exponent (LutScale::valueAt).
double stretchedValue(double lo, double hi, double exponent, double u)
{
    return lo + (hi - lo) * std::pow(u, 1.0 / exponent);
}
}   // namespace

void TestColourBarTicks::aBunchedStretchIsNotWrittenOutToDigits()
{
    // The image window's Power 0.1 over 833.309..1673.3: the first three quarters of the bar
    // lie within 0.9 of Min. They used to read 833.309, 833.310, 834.127 (#883).
    QVector<double> values;
    for (const double u : { 0.0, 0.25, 0.5, 0.75, 1.0 })
        values << stretchedValue(833.309, 1673.3, 0.1, u);
    QCOMPARE(visivo::tickLabels(values),
             QStringList({ u"833"_s, u"833"_s, u"834"_s, u"881"_s, u"1673"_s }));
    // A bar over a narrow range that is evenly spaced still gets its digits.
    const QStringList even = visivo::tickLabels({ 833.0, 833.25, 833.5, 833.75, 834.0 });
    QCOMPARE(QSet<QString>(even.begin(), even.end()).size(), 5);
}

void TestColourBarTicks::everyStretchGivesPlainLabelsAtEvenPlaces()
{
    for (const double exponent : { 0.1, 0.5, 2.0, 3.0, 10.0 }) {
        QVector<double> values;
        for (const double u : { 0.0, 0.25, 0.5, 0.75, 1.0 })
            values << stretchedValue(-0.0123, 4.56, exponent, u);
        const QStringList labels = visivo::tickLabels(values);
        for (const QString &label : labels)
            QVERIFY2(label.size() <= 8, qPrintable(u"%1 (power %2)"_s.arg(label).arg(exponent)));
        // Rounded to what the labels say, the ticks still rise.
        for (int i = 1; i < labels.size(); ++i)
            QVERIFY(labels[i].toDouble() >= labels[i - 1].toDouble());
    }
}

void TestColourBarTicks::aNarrowStretchedRangeKeepsItsDecimals()
{
    // Power 3 over 833..834: three digits would read 833, 834, 834, 834, 834; the decimals stay.
    QVector<double> values;
    for (const double u : { 0.0, 0.25, 0.5, 0.75, 1.0 })
        values << stretchedValue(833.0, 834.0, 3.0, u);
    const QStringList labels = visivo::tickLabels(values);
    QVERIFY2(QSet<QString>(labels.begin(), labels.end()).size() >= 3, qPrintable(labels.join(u' ')));
    QCOMPARE(labels, QStringList({ u"833"_s, u"833.6"_s, u"833.8"_s, u"833.9"_s, u"834"_s }));
}

void TestColourBarTicks::aLogBarKeepsItsNotation()
{
    const auto log = [](double lo, double hi) {
        QVector<double> v;
        for (const double u : { 0.0, 0.25, 0.5, 0.75, 1.0 })
            v << lo * std::pow(hi / lo, u);
        return visivo::tickLabels(v);
    };
    // Six decades through a thousandth: written out as it always was, not turned to exponents.
    QCOMPARE(log(1e-3, 1e3),
             QStringList({ u"0.001"_s, u"0.032"_s, u"1.000"_s, u"31.623"_s, u"1000.000"_s }));
    QCOMPARE(log(1.0, 1e4),
             QStringList({ u"1.0"_s, u"10.0"_s, u"100.0"_s, u"1000.0"_s, u"10000.0"_s }));
    QVERIFY(log(1e-6, 1.0).first().contains(u'e'));
}
