#include "TestBoxAxisTicks.h"

#include "gui/BoxAxisTicks.h"
#include "vtk/CubeAxesEdgeOn.h"

#include <QSet>
#include <QtTest>

#include <cmath>

namespace {

constexpr double kPi = 3.14159265358979323846;

// An RA/Dec field the way the Apertif header has it: 661 pixels of 6 arcsec, the
// RA growing to the left, centred on (168.447, 56.015). A small-angle sky with the
// cos(dec) factor of the projection; the real NCP header is read in TestCubeSky.
bool apertifSky(double x, double y, double &lon, double &lat)
{
    const double step = 1.66666673018e-3;
    lat = 56.014556 + (y - 330.0) * step;
    lon = 168.447289 - (x - 330.0) * step / std::cos(lat * kPi / 180.0);
    return true;
}

QStringList labels(const visivo::BoxAxisValues &v, int axis)
{
    QStringList out;
    for (const double value : v.value)
        out << visivo::formatDegreeTick(axis == 0 ? visivo::wrapLongitude(value) : value, v.span);
    return out;
}

}   // namespace

void TestBoxAxisTicks::aDescendingRaAxisHasFiveTicksFromTheLeftEdge()
{
    const auto ra = visivo::boxSkyAxisValues(0, 0.0, 660.0, 0.0, 660.0, apertifSky);
    QVERIFY(ra.ok);
    // x = 0 is the left end of the axis and carries the largest RA: the values fall.
    for (std::size_t i = 1; i < ra.value.size(); ++i)
        QVERIFY(ra.value[i] < ra.value[i - 1]);
    QCOMPARE(int(ra.value.size()), 5);
}

void TestBoxAxisTicks::raTicksAtDec56SpanTheFieldNotTheLinearGuess()
{
    const auto ra = visivo::boxSkyAxisValues(0, 0.0, 660.0, 0.0, 660.0, apertifSky);
    // 660 px x 6 arcsec = 1.1 degrees on the sky: 1.1 / cos(55.46) = 1.94 degrees of RA
    // along the bottom edge (astropy has 1.94005 for the NCP header); the linear read
    // gave 1.1.
    QVERIFY2(std::fabs(ra.span - 1.94) < 0.01,
             qPrintable(QString::number(ra.span)));
}

void TestBoxAxisTicks::everyRaLabelIsDistinctAndInRange()
{
    const auto ra = visivo::boxSkyAxisValues(0, 0.0, 660.0, 0.0, 660.0, apertifSky);
    const QStringList text = labels(ra, 0);
    QCOMPARE(QSet<QString>(text.begin(), text.end()).size(), 5);
    for (const QString &t : text) {
        QVERIFY(!t.isEmpty());
        QVERIFY(t.toDouble() > 167.0 && t.toDouble() < 170.0);
    }
    // And the Dec axis beside it.
    const auto dec = visivo::boxSkyAxisValues(1, 0.0, 660.0, 0.0, 660.0, apertifSky);
    const QStringList decText = labels(dec, 1);
    QCOMPARE(QSet<QString>(decText.begin(), decText.end()).size(), 5);
}

void TestBoxAxisTicks::aFieldAcrossRaZeroKeepsItsDirection()
{
    // RA 359.8 down to 0.2 across the edge: the far end reads 360.2 against 359.8, so
    // the span is 0.4 and not 359.6, and the labels wrap back into [0, 360).
    const auto across = [](double x, double, double &lon, double &lat) {
        lon = std::fmod(720.0 + 359.8 + x * 0.1, 360.0);
        lat = 0.0;
        return true;
    };
    const auto ra = visivo::boxSkyAxisValues(0, 0.0, 4.0, 0.0, 1.0, across);
    QVERIFY(ra.ok);
    QVERIFY(std::fabs(ra.span - 0.4) < 1e-9);
    QVERIFY(visivo::wrapLongitude(ra.value[4]) < 1.0);
    QVERIFY(ra.value[4] > 360.0);
}

void TestBoxAxisTicks::aPointOffTheProjectionIsBlank()
{
    // A latitude axis that runs past the pole at its far end.
    const auto past = [](double, double y, double &lon, double &lat) {
        lon = 10.0;
        lat = 40.0 + y;
        return true;
    };
    const auto dec = visivo::boxSkyAxisValues(1, 0.0, 1.0, 0.0, 60.0, past);
    QVERIFY(dec.ok);
    QVERIFY(std::isfinite(dec.value[0]));
    QVERIFY(std::isnan(dec.value[4]));   // 40 + 60 = 100 degrees: nowhere
    QVERIFY(visivo::formatBoxLinearTick(dec.value[4], dec.span).isEmpty());
}

void TestBoxAxisTicks::aFrequencyInHzReadsInGhz()
{
    // The Apertif axis: 1218 channels of 36.6 kHz from 1.29249 GHz.
    const auto hz = [](double voxel) { return 1292487792.96875 + voxel * 36621.09375; };
    auto freq = visivo::boxLinearAxisValues(0.0, 1217.0, hz);
    QVERIFY(freq.ok);
    const auto unit = visivo::boxSpectralTickUnit(QStringLiteral("Hz"), freq.value.back());
    QCOMPARE(unit.unit, QStringLiteral("GHz"));
    for (double &v : freq.value)
        v *= unit.factor;
    freq.span *= unit.factor;
    QStringList text;
    for (const double v : freq.value)
        text << visivo::formatBoxLinearTick(v, freq.span);
    QCOMPARE(QSet<QString>(text.begin(), text.end()).size(), 5);
    QCOMPARE(text.first(), QStringLiteral("1.292"));
    QCOMPARE(text.last(), QStringLiteral("1.337"));
    QCOMPARE(visivo::boxAxisTitle(QStringLiteral("Frequency"), unit.unit),
             QStringLiteral("Frequency (GHz)"));
    // A velocity in m/s reads in km/s.
    QCOMPARE(visivo::boxSpectralTickUnit(QStringLiteral("m/s"), 2.5e5).unit, QStringLiteral("km/s"));
}

void TestBoxAxisTicks::spectralLabelsKeepAUsersOwnUnit()
{
    // WCS > Spectral Axis already put the axis in MHz or km/s: left as it is.
    QCOMPARE(visivo::boxSpectralTickUnit(QStringLiteral("MHz"), 1292.4).unit, QStringLiteral("MHz"));
    QCOMPARE(visivo::boxSpectralTickUnit(QStringLiteral("MHz"), 1292.4).factor, 1.0);
    QCOMPARE(visivo::boxSpectralTickUnit(QStringLiteral("km/s"), 1500.0).factor, 1.0);
    // A small Hz value is not rescaled into a fraction.
    QCOMPARE(visivo::boxSpectralTickUnit(QStringLiteral("Hz"), 500.0).unit, QStringLiteral("Hz"));
    QCOMPARE(visivo::boxAxisTitle(QStringLiteral("Channel"), QString()), QStringLiteral("Channel"));
}

void TestBoxAxisTicks::aChannelAxisPrintsWholeNumbers()
{
    const auto channel = [](double voxel) { return voxel + 1.0; };
    const auto v = visivo::boxLinearAxisValues(0.0, 1217.0, channel);
    QStringList text;
    for (const double x : v.value)
        text << visivo::formatBoxLinearTick(x, v.span);
    QCOMPARE(text.first(), QStringLiteral("1"));
    QCOMPARE(text.last(), QStringLiteral("1218"));
}

void TestBoxAxisTicks::aSingleChannelCubePrintsItsOneValueOnce()
{
    // One channel: no extent, so five ticks read the same.
    const auto hz = [](double) { return 1292487792.96875; };
    auto freq = visivo::boxLinearAxisValues(0.0, 0.0, hz);
    QVERIFY(freq.ok);
    QCOMPARE(freq.span, 0.0);
    QStringList text;
    for (const double v : freq.value)
        text << visivo::formatBoxLinearTick(v * 1e-9, freq.span * 1e-9);
    QCOMPARE(QSet<QString>(text.begin(), text.end()).size(), 1);
    const QStringList once = visivo::collapseRepeatedTickLabels(text, freq);
    int printed = 0;
    for (const QString &t : once)
        printed += !t.isEmpty();
    QCOMPARE(printed, 1);
    QCOMPARE(once.at(2), text.at(2));
    // A sky axis with a single finite tick is not "one value": it keeps its place.
    const auto onePoint = [](double x, double, double &lon, double &lat) {
        lon = 10.0;
        lat = x < 1.0 ? 30.0 : 200.0;   // only the first tick is on the sky
        return true;
    };
    const auto partial = visivo::boxSkyAxisValues(1, 0.0, 1.0, 0.0, 4.0, [&](double, double y, double &lon, double &lat) {
        return onePoint(y, 0.0, lon, lat);
    });
    QVERIFY(!partial.ok);
    const QStringList labels{ QStringLiteral("30"), QString(), QString(), QString(), QString() };
    QCOMPARE(visivo::collapseRepeatedTickLabels(labels, partial), labels);
}

void TestBoxAxisTicks::theSharedCornerCarriesOneLabel()
{
    // RA, Dec and the spectral axis start at one corner of the triad; RA gives its first
    // label up, and keeps the other four.
    const QStringList ra{ QStringLiteral("11:17:40.2"), QStringLiteral("11:15:43.8"),
                          QStringLiteral("11:13:47.3"), QStringLiteral("11:11:50.9"),
                          QStringLiteral("11:09:54.5") };
    const QStringList kept = visivo::withoutCornerLabel(ra);
    QCOMPARE(kept.size(), 5);
    QVERIFY(kept.first().isEmpty());
    QCOMPARE(kept.mid(1), ra.mid(1));
    QVERIFY(visivo::withoutCornerLabel(QStringList()).isEmpty());
}

void TestBoxAxisTicks::everyRefreshAsksTheActorForARangeOfItsOwnWithFiveTicks()
{
    // The actor rebuilds its labels only when its range differs from the one it drew: any
    // run of refreshes before one render (the window refreshes twice on a data swap)
    // must end on another range than it started, and every range makes five ticks.
    for (unsigned start = 0; start < 250; ++start)
        for (unsigned n = 1; n <= 20; ++n)
            QVERIFY(visivo::boxAxisRangeTop(start) != visivo::boxAxisRangeTop(start + n));
    for (unsigned i = 0; i < 100; ++i) {
        const double top = visivo::boxAxisRangeTop(i);
        QVERIFY(top >= 4.0 && top < 4.001);
        QCOMPARE(int(std::floor(top + 1e-6)) + 1, visivo::boxTickCount);
    }
}

void TestBoxAxisTicks::theSpectralAxisIsEndOnLookingDownTheCube()
{
    // The default view: the eye above the middle of the box on the spectral (z)
    // axis, looking down it. x and y are across the view, z is along it.
    const double middle[3] = { 110.0, 110.0, 200.0 };
    const double eye[3] = { 110.0, 110.0, 2000.0 };
    const auto sines = CubeAxesEdgeOn::axisSines(eye, middle);
    QVERIFY(CubeAxesEdgeOn::readable(sines[0]));
    QVERIFY(CubeAxesEdgeOn::readable(sines[1]));
    QVERIFY(!CubeAxesEdgeOn::readable(sines[2]));
}

void TestBoxAxisTicks::aRotatedViewBringsTheSpectralAxisBack()
{
    const double middle[3] = { 110.0, 110.0, 200.0 };
    // Turned 60 degrees about the x axis: z is across the view again.
    const double a = 60.0 * kPi / 180.0;
    const double eye[3] = { 110.0, 110.0 + 2000.0 * std::sin(a), 200.0 + 2000.0 * std::cos(a) };
    const auto sines = CubeAxesEdgeOn::axisSines(eye, middle);
    QVERIFY(CubeAxesEdgeOn::readable(sines[2]));
}
