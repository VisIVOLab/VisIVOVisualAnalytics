// test_kinematic_rings.cpp
// See TestKinematicRings.h.

#include "TestKinematicRings.h"

#include "KinematicRings.h"

#include <QTest>

#include <limits>

using namespace Qt::StringLiterals;
using visivo::kinematic::parseRings;

void TestKinematicRings::aValidTableReadsAsRings()
{
    QString error;
    const auto rings = parseRings({ { u"10"_s, u"30"_s, u"60"_s, u"90"_s },
                                    { u" 20.5 "_s, u"35"_s, u"62.5"_s, u"120"_s } }, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(rings.size(), 2);
    QCOMPARE(rings[1][0], 20.5);
    QCOMPARE(rings[1][2], 62.5);
    // An empty table is not an error here: the caller says what an empty table means.
    QVERIFY(parseRings({}, &error).isEmpty());
    QVERIFY(error.isEmpty());
}

void TestKinematicRings::aCellThatIsNotANumberIsAnErrorNotAZero()
{
    QString error;
    QVERIFY(parseRings({ { u"10"_s, u"30"_s, u"sixty"_s, u"90"_s } }, &error).isEmpty());
    QVERIFY(error.contains(u"Ring 1"_s));
    error.clear();
    QVERIFY(parseRings({ { u"10"_s, u"30"_s, u"60"_s } }, &error).isEmpty());   // a short row
    QVERIFY(!error.isEmpty());
    error.clear();
    QVERIFY(parseRings({ { u"10"_s, u"nan"_s, u"60"_s, u"90"_s } }, &error).isEmpty());
    QVERIFY(!error.isEmpty());
}

void TestKinematicRings::radiusAndInclinationAreRangeChecked()
{
    QString error;
    QVERIFY(parseRings({ { u"0"_s, u"30"_s, u"60"_s, u"90"_s } }, &error).isEmpty());
    QVERIFY(error.contains(u"radius"_s));
    error.clear();
    QVERIFY(parseRings({ { u"5"_s, u"30"_s, u"91"_s, u"90"_s } }, &error).isEmpty());
    QVERIFY(error.contains(u"inclination"_s));
    error.clear();
    QVERIFY(!parseRings({ { u"5"_s, u"30"_s, u"90"_s, u"-90"_s } }, &error).isEmpty());   // edge-on, counter-rotating
}

void TestKinematicRings::radiiMustBeDistinct()
{
    QString error;
    QVERIFY(parseRings({ { u"10"_s, u"30"_s, u"60"_s, u"90"_s },
                         { u"10"_s, u"31"_s, u"61"_s, u"91"_s } }, &error).isEmpty());
    QVERIFY(error.contains(u"distinct"_s));
}

void TestKinematicRings::seedAndNextRingFollowTheDisc()
{
    const auto seed = visivo::kinematic::seedRings(30.0, 40.0, 50.0, 100.0);
    QCOMPARE(seed.size(), 2);
    QCOMPARE(seed[0][0], 10.0);       // the inner third, at half the velocity
    QCOMPARE(seed[0][3], 50.0);
    QCOMPARE(seed[1][0], 30.0);       // the edge, at the full one
    QCOMPARE(seed[1][3], 100.0);
    // A disc smaller than three pixels still gets an inner ring of at least one.
    QCOMPARE(visivo::kinematic::seedRings(2.0, 0, 0, 1)[0][0], 1.0);
    QCOMPARE(visivo::kinematic::nextRingRadius(0, 0.0, 30.0), 30.0);   // the first at the edge
    QCOMPARE(visivo::kinematic::nextRingRadius(2, 30.0, 40.0), 40.0);  // a quarter of the disc beyond
    QCOMPARE(visivo::kinematic::nextRingRadius(2, 5.0, 2.0), 6.0);     // at least one pixel
}

void TestKinematicRings::aTableSurvivesBeingSavedAsText()
{
    // The table as typed, a half-edited cell included, comes back as it was left (#984).
    const QVector<QStringList> rows{ { u"10"_s, u"30"_s, u"60"_s, u"90"_s },
                                     { u"20.5"_s, u"3x"_s, u"62.5"_s, u"-120"_s } };
    const QString text = visivo::kinematic::tableToText(rows);
    QVERIFY(!text.contains(u','));   // a settings file reads a comma as a list
    QCOMPARE(visivo::kinematic::tableFromText(text), rows);
    QVERIFY(visivo::kinematic::tableFromText({}).isEmpty());
    // A short row is padded, so the table never has a missing cell.
    QCOMPARE(visivo::kinematic::tableFromText(u"5 6"_s).value(0).size(), 4);
}

void TestKinematicRings::theWireKeepsAFewPlanesAtAnyModelSize()
{
    using visivo::kinematic::wirePlanes;
    // Six across the longest side, the others at the same spacing.
    QCOMPARE(wirePlanes({ 90.0, 60.0, 45.0 }), (std::array<int, 3>{ 6, 4, 3 }));
    // Ten times the model, the same wire: as open on screen at the same size.
    QCOMPARE(wirePlanes({ 900.0, 600.0, 450.0 }), (std::array<int, 3>{ 6, 4, 3 }));
    // A thin side still shows depth.
    QCOMPARE(wirePlanes({ 120.0, 120.0, 3.0 }), (std::array<int, 3>{ 6, 6, 2 }));
    // A model of a few voxels: never closer than two voxels.
    QCOMPARE(wirePlanes({ 6.0, 6.0, 4.0 }), (std::array<int, 3>{ 3, 3, 2 }));
    QCOMPARE(wirePlanes({ 0.0, 0.0, 0.0 }), (std::array<int, 3>{ 2, 2, 2 }));
}

void TestKinematicRings::theCubesAxisIsReadInTheModelsUnit()
{
    using visivo::kinematic::modelAxisValue;
    QCOMPARE(modelAxisValue(1100.0, u"km/s"_s, 0.0), 1100.0);
    QCOMPARE(modelAxisValue(1.1e6, u"m/s"_s, 0.0), 1100.0);
    // A simulation's axis in CGS.
    QCOMPARE(modelAxisValue(1.1e8, u"cm/s"_s, 0.0), 1100.0);
    // A frequency with the header's rest frequency: optical velocity, c (rest / f - 1).
    const double rest = 1.420405752e9;
    const double freq = rest / (1.0 + 1100.0e3 / 299792458.0);
    QVERIFY(std::abs(modelAxisValue(freq, u"Hz"_s, rest) - 1100.0) < 1.0e-6);
    QVERIFY(std::abs(modelAxisValue(freq / 1.0e9, u"GHz"_s, rest) - 1100.0) < 1.0e-6);
    // No rest frequency, or a unit that is neither: the axis as it is.
    QCOMPARE(modelAxisValue(freq, u"Hz"_s, 0.0), freq);
    QCOMPARE(modelAxisValue(12.0, QString(), rest), 12.0);
}

void TestKinematicRings::theStartVelocitiesLandOnTheBand()
{
    using visivo::kinematic::startVelocities;
    for (const auto &start : { startVelocities(1000.0, 1400.0, 4.0),
                               startVelocities(1400.0, 1000.0, -4.0) }) {   // descending
        QCOMPARE(start.vsys, 1200.0);
        QCOMPARE(start.vrot, 100.0);
        QCOMPARE(start.sigma, 10.0);
    }
}

void TestKinematicRings::aNarrowOrCoarseBandScalesTheStartVelocities()
{
    using visivo::kinematic::startVelocities;
    // Too narrow for a disc of +-100.
    const auto narrow = startVelocities(1000.0, 1040.0, 0.5);
    QCOMPARE(narrow.vsys, 1020.0);
    QCOMPARE(narrow.vrot, 10.0);
    QCOMPARE(narrow.sigma, 1.0);
    // Channels wider than sigma: only sigma has to follow them.
    const auto coarse = startVelocities(0.0, 2000.0, 20.0);
    QCOMPARE(coarse.vrot, 100.0);
    QCOMPARE(coarse.sigma, 20.0);
    // An axis left in Hz.
    const auto hz = startVelocities(1.40e9, 1.41e9, 1.0e5);
    QCOMPARE(hz.vsys, 1.405e9);
    QCOMPARE(hz.vrot, 2.5e6);
    QCOMPARE(hz.sigma, 2.5e5);
    // A handful of channels: sigma is still not narrower than one.
    const auto few = startVelocities(10.0, 14.0, 2.0);
    QCOMPARE(few.vrot, 1.0);
    QCOMPARE(few.sigma, 2.0);
}

void TestKinematicRings::anUnreadableBandKeepsThePlainValues()
{
    using visivo::kinematic::startVelocities;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (const auto &start : { startVelocities(1100.0, 1100.0, 0.0),   // one channel
                               startVelocities(nan, 1400.0, 4.0),
                               startVelocities(1000.0, nan, nan) }) {
        QCOMPARE(start.vsys, 0.0);
        QCOMPARE(start.vrot, 100.0);
        QCOMPARE(start.sigma, 10.0);
    }
}

void TestKinematicRings::aVsysOutsideTheBandIsNamed()
{
    using visivo::kinematic::vsysOutsideBandText;
    QCOMPARE(vsysOutsideBandText(0.0, 1000.0, 1400.0, u"km/s"_s),
             u"Vsys 0 km/s is outside the cube's band (1000 to 1400 km/s)."_s);
    QCOMPARE(vsysOutsideBandText(200.0, 0.0, 108.0, QString()),
             u"Vsys 200 is outside the cube's band (0 to 108)."_s);
    QVERIFY(vsysOutsideBandText(1200.0, 1000.0, 1400.0, u"km/s"_s).isEmpty());
    // An older backend sends no band.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    QVERIFY(vsysOutsideBandText(0.0, nan, nan, u"km/s"_s).isEmpty());
}
