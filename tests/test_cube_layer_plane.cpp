// test_cube_layer_plane.cpp
#include "TestCubeLayerPlane.h"
#include "app/CubeLayerPlane.h"

#include <QTest>

#include <limits>

using namespace visivo::cubelayer;
using namespace Qt::StringLiterals;

namespace {
Axis axis(const QString &type, int size = 10, double crval = 0., double crpix = 1.,
          double cdelt = 1.)
{
    return { type, size, crval, crpix, cdelt };
}
}   // namespace

void TestCubeLayerPlane::celestialAxes_areRecognised()
{
    for (const char *t : { "RA---SIN", "DEC--SIN", "GLON-CAR", "GLAT-CAR", "ELON-TAN", "RA", "DEC", "HPLN-TAN" })
        QVERIFY2(isCelestialAxis(QString::fromLatin1(t)), t);
    for (const char *t : { "FREQ", "VRAD", "OFFSET", "STOKES", "", "VELO-LSR", "RADI-LSR" })
        QVERIFY2(!isCelestialAxis(QString::fromLatin1(t)), t);
}

void TestCubeLayerPlane::skyPlane_refusesAPositionVelocityCube()
{
    const auto pv = checkSkyPlane({ axis(u"OFFSET"_s), axis(u"VRAD"_s), axis(u"RA---SIN"_s) });
    QVERIFY(!pv.ok);
    QVERIFY(pv.error.contains(u"OFFSET"_s));
    QVERIFY(pv.error.contains(u"VRAD"_s));
    // A spectral axis first is no sky plane either.
    QVERIFY(!checkSkyPlane({ axis(u"FREQ"_s), axis(u"RA---SIN"_s), axis(u"DEC--SIN"_s) }).ok);
    // A 2-D image of RA by velocity is refused too, by name.
    const auto rv = checkSkyPlane({ axis(u"RA---TAN"_s), axis(u"VELO"_s) });
    QVERIFY(!rv.ok);
    QVERIFY(rv.error.contains(u"RA---TAN"_s) && rv.error.contains(u"VELO"_s));
    QVERIFY(rv.error.contains(u"image"_s));
    // A header with no axis names is left to the "no celestial solution" check.
    QVERIFY(checkSkyPlane({ axis(QString()), axis(QString()) }).ok);
    QVERIFY(checkSkyPlane({ axis(u"RA---SIN"_s), axis(u"DEC--SIN"_s) }).ok);
}

void TestCubeLayerPlane::skyPlane_acceptsASkyCubeAndNamesARealStokesAxis()
{
    const auto sky = checkSkyPlane({ axis(u"RA---SIN"_s), axis(u"DEC--SIN"_s), axis(u"VRAD"_s) });
    QVERIFY(sky.ok);
    QVERIFY(sky.stokes.isEmpty());
    // Stokes axis with 4 planes starting at Q: the first plane shown is Q.
    const auto q = checkSkyPlane({ axis(u"RA---SIN"_s), axis(u"DEC--SIN"_s), axis(u"FREQ"_s),
                                   axis(u"STOKES"_s, 4, 2., 1., 1.) });
    QVERIFY(q.ok);
    QCOMPARE(q.stokes, u"Q"_s);
    // A degenerate Stokes axis (one plane) is not worth a mention.
    QVERIFY(checkSkyPlane({ axis(u"RA---SIN"_s), axis(u"DEC--SIN"_s), axis(u"FREQ"_s),
                            axis(u"STOKES"_s, 1, 1., 1., 1.) }).stokes.isEmpty());
    // The reference pixel counts: CRPIX 2 puts CRVAL on the second plane.
    QCOMPARE(checkSkyPlane({ axis(u"RA---SIN"_s), axis(u"DEC--SIN"_s), axis(u"FREQ"_s),
                             axis(u"STOKES"_s, 4, 2., 2., 1.) }).stokes, u"I"_s);
}

void TestCubeLayerPlane::firstFinitePlane_skipsBlankChannels()
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    // Three planes of 4 pixels: two blank, then data.
    const float data[12] = { nan, nan, nan, nan, nan, nan, nan, nan, nan, 2.f, nan, nan };
    QCOMPARE(firstFinitePlane(data, 4, 3), 2);
    QCOMPARE(firstFinitePlane(data, 4, 2), -1);
    const float first[4] = { 1.f, nan, nan, nan };
    QCOMPARE(firstFinitePlane(first, 4, 1), 0);
    const float inf[4] = { std::numeric_limits<float>::infinity(), nan, nan, nan };
    QCOMPARE(firstFinitePlane(inf, 4, 1), -1);
}

void TestCubeLayerPlane::isCubeLayer_marksACubeOnEitherPath()
{
    // The remote path knows the backend's kind; the local one the plane count.
    QVERIFY(isCubeLayer(u"cube"_s, 0));
    QVERIFY(isCubeLayer(QString(), 40));
    QVERIFY(!isCubeLayer(u"image"_s, 0));
    QVERIFY(!isCubeLayer(QString(), 1));
}

void TestCubeLayerPlane::describePlane_saysWhichChannelAndStokes()
{
    QCOMPARE(describePlane(0, 200, QString()), u"channel 1 of 200"_s);
    QCOMPARE(describePlane(11, 200, QString()), u"channel 12 of 200, the first with data"_s);
    QCOMPARE(describePlane(0, 64, u"Q"_s), u"Stokes Q, channel 1 of 64"_s);
    QVERIFY(describePlane(0, 0, QString()).isEmpty());
}
