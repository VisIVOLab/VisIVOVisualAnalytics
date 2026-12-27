// test_cube_sky.cpp
// See TestCubeSky.h.

#include "TestCubeSky.h"

#include "AstroUtils.h"
#include "CatalogueReproject.h"
#include "FitsHeaderString.h"
#include "fitshead.h"
#include "wcs.h"
#include "gui/BoxAxisTicks.h"
#include "SkyProjection.h"

#include <QSet>
#include <QString>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

using namespace Qt::StringLiterals;

namespace {

constexpr double kPi = 3.14159265358979323846;

// One 80-column card.
std::string card(const char *key, const QString &value, bool quoted = false)
{
    const QString v = quoted ? QStringLiteral("'%1'").arg(value, -8) : value.rightJustified(20);
    return QStringLiteral("%1= %2").arg(QLatin1String(key), -8).arg(v).leftJustified(80).toStdString();
}

QString num(double v)
{
    return QString::number(v, 'g', 15);
}

struct Grid
{
    const char *ctype1;
    const char *ctype2;
    double crval1, crval2, crpix1, crpix2, cdelt1, cdelt2;
    bool equatorial;
};

// The grids of tests/data/cube_sky_reference.py, 241 x 241 x 20.
Grid grid(const QString &name)
{
    if (name == u"sfl"_s)
        return { "RA---SFL", "DEC--SFL", 210.0, 45.0, 121.0, 121.0, -1.6667e-3, 1.6667e-3, true };
    if (name == u"tan"_s)
        return { "RA---TAN", "DEC--TAN", 83.82, -5.39, 121.0, 121.0, -2.0e-3, 2.0e-3, true };
    if (name == u"car"_s)
        return { "RA---CAR", "DEC--CAR", 150.0, 0.0, 121.0, 61.0, -2.5e-3, 2.5e-3, true };
    if (name == u"sin"_s)
        return { "RA---SIN", "DEC--SIN", 201.37, -43.02, 121.0, 121.0, -5.0e-3, 5.0e-3, true };
    if (name == u"gls"_s)
        return { "RA---GLS", "DEC--GLS", 210.0, 45.0, 121.0, 121.0, -1.6667e-3, 1.6667e-3, true };
    return { "GLON-CAR", "GLAT-CAR", 30.0, 0.0, 121.0, 51.0, -2.2222e-3, 2.2222e-3, false };
}

// The cards as the backend's /v1/files/header serves them for a cube.
std::vector<std::string> header(const Grid &g)
{
    std::vector<std::string> c{
        card("SIMPLE", u"T"_s), card("BITPIX", u"-32"_s), card("NAXIS", u"3"_s),
        card("NAXIS1", u"241"_s), card("NAXIS2", u"241"_s), card("NAXIS3", u"20"_s),
        card("CTYPE1", QLatin1String(g.ctype1), true), card("CTYPE2", QLatin1String(g.ctype2), true),
        card("CTYPE3", u"VRAD"_s, true),
        card("CRVAL1", num(g.crval1)), card("CRVAL2", num(g.crval2)), card("CRVAL3", num(1.0e5)),
        card("CRPIX1", num(g.crpix1)), card("CRPIX2", num(g.crpix2)), card("CRPIX3", num(1.0)),
        card("CDELT1", num(g.cdelt1)), card("CDELT2", num(g.cdelt2)), card("CDELT3", num(5.0e3)),
        card("CUNIT1", u"deg"_s, true), card("CUNIT2", u"deg"_s, true), card("CUNIT3", u"m/s"_s, true)
    };
    if (g.equatorial) {
        c.push_back(card("RADESYS", u"FK5"_s, true));
        c.push_back(card("EQUINOX", u"2000.0"_s));
    }
    return c;
}

// What the window hands the helper until the header arrives: the open
// response's CRVAL/CRPIX/CDELT of the two sky axes.
visivo::skyproj::LinearPlane plane(const Grid &g)
{
    return { { g.crval1, g.crval2 }, { g.crpix1, g.crpix2 }, { g.cdelt1, g.cdelt2 } };
}

// How far apart two sky positions are, in pixels of the grid.
double offsetPx(double lonA, double latA, double lonB, double latB, double step)
{
    const double dlon = std::remainder(lonA - lonB, 360.0);
    return std::hypot(dlon * std::cos(latB * kPi / 180.0), latA - latB) / std::abs(step);
}

constexpr double kTolerancePx = 0.01;

}   // namespace

void TestCubeSky::pixelToSkyAgreesWithAstropy_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<double>("x");
    QTest::addColumn<double>("y");
    QTest::addColumn<double>("lon");
    QTest::addColumn<double>("lat");
    // astropy: WCS(header).celestial.pixel_to_world_values(x, y), 0-based.
    const auto row = [](const char *name, double x, double y, double lon, double lat) {
        QTest::newRow(qPrintable(QStringLiteral("%1 (%2, %3)").arg(QLatin1String(name)).arg(x).arg(y)))
                << QString::fromLatin1(name) << x << y << lon << lat;
    };
    row("sfl", 0.0, 0.0, 210.2818650354603, 44.79964813165881);
    row("sfl", 240.0, 0.0, 209.7181349645397, 44.79964813165881);
    row("sfl", 0.0, 240.0, 210.28383974512548, 45.19965369453612);
    row("sfl", 240.0, 240.0, 209.71616025487452, 45.19965369453612);
    row("sfl", 120.0, 120.0, 210.0, 45.0);
    row("sfl", 120.0, 0.0, 210.0, 44.799996);
    row("sfl", 0.0, 120.0, 210.2828472204869, 44.99965092160468);
    row("sfl", 37.25, 201.5, 210.19551120668834, 45.13566965867154);
    row("sfl", -60.0, 300.0, 210.42650769558193, 45.299216421807415);
    row("tan", 0.0, 0.0, 84.06115979067518, -5.629949046403816);
    row("tan", 240.0, 0.0, 83.57884020932481, -5.629949046403816);
    row("tan", 0.0, 240.0, 84.06096924605419, -5.14995610211699);
    row("tan", 240.0, 240.0, 83.5790307539458, -5.14995610211699);
    row("tan", 120.0, 120.0, 83.82, -5.390000000000001);
    row("tan", 120.0, 0.0, 83.82, -5.6299985963377);
    row("tan", 0.0, 120.0, 84.06106448071185, -5.389952574267809);
    row("tan", 37.25, 201.5, 83.9861899541509, -5.226978573493696);
    row("tan", -60.0, 300.0, 84.18137982311796, -5.029905200004347);
    row("car", 0.0, 0.0, 150.3, -0.15);
    row("car", 240.0, 0.0, 149.7, -0.15);
    row("car", 0.0, 240.0, 150.3, 0.45);
    row("car", 240.0, 240.0, 149.7, 0.45);
    row("car", 120.0, 120.0, 150.0, 0.15);
    row("car", 37.25, 201.5, 150.206875, 0.35375);
    row("car", -60.0, 300.0, 150.45, 0.6);
    row("sin", 0.0, 0.0, 202.19879640361003, -43.61705006777983);
    row("sin", 240.0, 0.0, 200.54120359638998, -43.61705006777983);
    row("sin", 0.0, 240.0, 202.18275541140736, -42.417085441533956);
    row("sin", 240.0, 240.0, 200.55724458859265, -42.417085441533956);
    row("sin", 120.0, 120.0, 201.37, -43.02000000000001);
    row("sin", 120.0, 0.0, 201.37, -43.62001096676832);
    row("sin", 0.0, 120.0, 202.19065253802086, -43.01706835617056);
    row("sin", 37.25, 201.5, 201.9321954677027, -42.61111161772829);
    row("sin", -60.0, 300.0, 202.58332575466994, -42.11346044021992);
    // AIPS's GLS: wcslib (astropy, the backend) has the latitude linear in y;
    // libwcs alone took it as a tilted SFL, 0.21 px off at the corners.
    row("gls", 0.0, 0.0, 210.28186617039827, 44.799996);
    row("gls", 240.0, 0.0, 209.71813382960173, 44.799996);
    row("gls", 0.0, 240.0, 210.2838409081374, 45.200004);
    row("gls", 240.0, 240.0, 209.7161590918626, 45.200004);
    row("gls", 120.0, 120.0, 210.0, 45.0);
    row("gls", 0.0, 120.0, 210.28284836932886, 45.0);
    row("gls", 37.25, 201.5, 210.19551158655807, 45.13583605);
    row("gls", -60.0, 300.0, 210.4265116449535, 45.300006);
    row("glcar", 0.0, 0.0, 30.266664, -0.11111);
    row("glcar", 240.0, 0.0, 29.733336, -0.11111);
    row("glcar", 0.0, 240.0, 30.266664, 0.42221800000000004);
    row("glcar", 240.0, 240.0, 29.733336, 0.42221800000000004);
    row("glcar", 120.0, 120.0, 30.0, 0.155554);
    row("glcar", 37.25, 201.5, 30.18388705, 0.3366633);
    row("glcar", -60.0, 300.0, 30.399996, 0.55555);
}

void TestCubeSky::pixelToSkyAgreesWithAstropy()
{
    QFETCH(QString, name);
    QFETCH(double, x);
    QFETCH(double, y);
    QFETCH(double, lon);
    QFETCH(double, lat);
    const Grid g = grid(name);
    AstroUtils sky(header(g));
    QVERIFY(sky.hasSky());
    double gotLon = 0.0, gotLat = 0.0;
    QVERIFY(visivo::skyproj::pixelToNative(&sky, plane(g), x, y, gotLon, gotLat));
    const double off = offsetPx(gotLon, gotLat, lon, lat, g.cdelt2);
    QVERIFY2(off < kTolerancePx,
             qPrintable(QStringLiteral("(%1, %2) is %3 px from astropy's")
                                .arg(gotLon, 0, 'f', 9).arg(gotLat, 0, 'f', 9).arg(off, 0, 'g', 3)));
}

void TestCubeSky::skyToPixelAgreesWithAstropy_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<double>("lon");
    QTest::addColumn<double>("lat");
    QTest::addColumn<double>("x");
    QTest::addColumn<double>("y");
    // astropy: WCS(header).celestial.world_to_pixel_values(lon, lat). The last
    // of each grid lies off the cube, as a catalogue source past an edge can.
    const auto row = [](const char *name, double lon, double lat, double x, double y) {
        QTest::newRow(qPrintable(QStringLiteral("%1 (%2, %3)").arg(QLatin1String(name)).arg(lon).arg(lat)))
                << QString::fromLatin1(name) << lon << lat << x << y;
    };
    row("sfl", 210.258930003, 45.183462074, 10.500000168382257, 230.24999981068635);
    row("sfl", 209.73451753, 44.812604389, 232.9999998337447, 7.750000243426129);
    row("sfl", 210.0, 45.0, 120.00000000000297, 120.0);
    row("sfl", 210.355006906, 45.232790327, -29.99999991884286, 260.0000001083653);
    row("tan", 84.039891712, -5.169463224, 10.500000094428927, 230.2500000828969);
    row("tan", 83.59291351, -5.614455035, 233.00000020496464, 7.7499999873002);
    row("tan", 83.82, -5.39, 120.0, 119.99999999999825);
    row("tan", 84.121190727, -5.109931999, -29.999999801594157, 259.9999999796173);
    row("car", 150.27375, 0.425625, 10.499999999997272, 230.25);
    row("car", 149.7175, -0.130625, 232.99999999999955, 7.750000000000007);
    row("car", 150.0, 0.15, 120.0, 120.0);
    row("car", 150.375, 0.5, -30.0, 260.0);
    row("sin", 202.112218213, -42.466321942, 10.499999982337428, 230.24999995168127);
    row("sin", 200.590051268, -43.578635149, 232.99999996534, 7.7500000741985815);
    row("sin", 201.37, -43.02, 120.0, 120.0);
    row("sin", 202.384320953, -42.315452839, -29.99999998734063, 259.99999999226293);
    row("gls", 210.258930886, 45.183753675, 10.500000073455155, 230.24999999999903);
    row("gls", 209.734516581, 44.812912925, 233.00000007774162, 7.74999999999946);
    row("gls", 210.0, 45.0, 120.0, 120.0);
    row("gls", 210.355009182, 45.233338, -29.999999852129747, 260.00000000000205);
    row("glcar", 30.2433309, 0.40055155, 10.499999999999943, 230.24999999999997);
    row("glcar", 29.7488914, -0.09388795, 232.99999999999932, 7.75);
    row("glcar", 30.0, 0.155554, 120.0, 120.0);
    row("glcar", 30.33333, 0.466662, -30.000000000000057, 260.0);
}

void TestCubeSky::skyToPixelAgreesWithAstropy()
{
    QFETCH(QString, name);
    QFETCH(double, lon);
    QFETCH(double, lat);
    QFETCH(double, x);
    QFETCH(double, y);
    const Grid g = grid(name);
    AstroUtils sky(header(g));
    double gx = 0.0, gy = 0.0;
    QVERIFY(visivo::skyproj::nativeToPixel(&sky, plane(g), lon, lat, gx, gy));
    QVERIFY2(std::hypot(gx - x, gy - y) < kTolerancePx,
             qPrintable(QStringLiteral("(%1, %2) vs astropy's (%3, %4)")
                                .arg(gx, 0, 'f', 6).arg(gy, 0, 'f', 6).arg(x, 0, 'f', 6).arg(y, 0, 'f', 6)));
}

void TestCubeSky::theLinearPlaneWasTensOfPixelsOffOnSfl()
{
    // What the window printed before #741 at the corner (0, 0) of the SFL cube:
    // the linear plane about CRPIX, 34.85 px from astropy's position; the
    // header's projection is on it.
    const Grid g = grid(u"sfl"_s);
    const double lon = 210.2818650354603, lat = 44.79964813165881;
    double linLon = 0.0, linLat = 0.0;
    QVERIFY(visivo::skyproj::pixelToNative(nullptr, plane(g), 0.0, 0.0, linLon, linLat));
    QVERIFY(offsetPx(linLon, linLat, lon, lat, g.cdelt2) > 30.0);
    AstroUtils sky(header(g));
    double gotLon = 0.0, gotLat = 0.0;
    QVERIFY(visivo::skyproj::pixelToNative(&sky, plane(g), 0.0, 0.0, gotLon, gotLat));
    QVERIFY(offsetPx(gotLon, gotLat, lon, lat, g.cdelt2) < kTolerancePx);
    // A source at that corner went 35 px astray on the catalogue overlay too.
    double px = 0.0, py = 0.0;
    QVERIFY(visivo::skyproj::nativeToPixel(nullptr, plane(g), lon, lat, px, py));
    QVERIFY(std::hypot(px, py) > 30.0);
    QVERIFY(visivo::skyproj::nativeToPixel(&sky, plane(g), lon, lat, px, py));
    QVERIFY(std::hypot(px, py) < kTolerancePx);
}

void TestCubeSky::theLinearPlaneStandsInUntilTheHeaderArrives()
{
    // No header yet: CRVAL + (pixel + 1 - CRPIX) * CDELT on each axis, exact on
    // a CAR grid with its reference on the equator, and the way back.
    const Grid g = grid(u"car"_s);
    double lon = 0.0, lat = 0.0;
    QVERIFY(visivo::skyproj::pixelToNative(nullptr, plane(g), 37.25, 201.5, lon, lat));
    QVERIFY(std::abs(lon - 150.206875) < 1e-12 && std::abs(lat - 0.35375) < 1e-12);
    double px = 0.0, py = 0.0;
    QVERIFY(visivo::skyproj::nativeToPixel(nullptr, plane(g), lon, lat, px, py));
    QVERIFY(std::abs(px - 37.25) < 1e-9 && std::abs(py - 201.5) < 1e-9);
    // No sky at all without a step.
    visivo::skyproj::LinearPlane none;
    QVERIFY(!visivo::skyproj::pixelToNative(nullptr, none, 0.0, 0.0, lon, lat));
    QVERIFY(!visivo::skyproj::nativeToPixel(nullptr, none, 0.0, 0.0, px, py));
}

void TestCubeSky::aCatalogueSourceRejectedOnceTheHeaderArrivesLeavesTheView()
{
    // A catalogue loaded on a SIN cube before its header arrived: both sources
    // are placed on the linear plane. Then the header arrives; the source on
    // the far side of the sky has no pixel on the projection.
    namespace cat = visivo::catalogue;
    const Grid g = grid(u"sin"_s);
    const std::vector<std::array<double, 2>> sky{ { 202.112218213, -42.466321942 },
                                                  { 21.37, 43.02 } };
    std::vector<cat::Pixel> pixels;
    std::vector<cat::Polyline> polylines;
    std::vector<int> first, count;
    QStringList labels{ u"near"_s, u"far"_s };
    for (const auto &s : sky) {
        cat::Pixel p{ 0.0, 0.0 };
        QVERIFY(visivo::skyproj::nativeToPixel(nullptr, plane(g), s[0], s[1], p[0], p[1]));
        first.push_back(int(polylines.size()));
        polylines.push_back({ { p[0] - 3.0, p[1] }, { p[0] + 3.0, p[1] } });
        count.push_back(1);
        pixels.push_back(p);
    }
    AstroUtils headerWcs(header(g));
    cat::reprojectSources(
            { pixels, polylines, first, count, labels }, [](std::size_t) { return false; },
            [&](std::size_t i, cat::Pixel &anchor) {
                return visivo::skyproj::nativeToPixel(&headerWcs, plane(g), sky[i][0], sky[i][1],
                                                      anchor[0], anchor[1]);
            });
    // The near one lands where astropy puts it, the far one has no place.
    QVERIFY(std::hypot(pixels[0][0] - 10.499999982337428, pixels[0][1] - 230.24999995168127)
            < kTolerancePx);
    QVERIFY(!cat::centreOf(pixels, 1));
    QVERIFY(polylines[1].empty() && labels[1].isEmpty());
    QCOMPARE(polylines[0][0][0], pixels[0][0] - 3.0);
}

void TestCubeSky::aGlsWithoutCdelt2IsReadAsWritten()
{
    // No CDELT2: libwcs takes the latitude scale from CDELT1. The GLS rewrite
    // leaves such a header alone, so the reference pixel still reads (210, 45).
    std::vector<std::string> cards = header(grid(u"gls"_s));
    cards.erase(std::remove_if(cards.begin(), cards.end(),
                               [](const std::string &c) { return c.rfind("CDELT2", 0) == 0; }),
                cards.end());
    AstroUtils sky(cards);
    double lon = 0.0, lat = 0.0;
    QVERIFY(sky.pixelToNative(120.0, 120.0, lon, lat));
    QVERIFY2(std::abs(lon - 210.0) < 1e-9 && std::abs(lat - 45.0) < 1e-9,
             qPrintable(QStringLiteral("(%1, %2)").arg(lon, 0, 'f', 9).arg(lat, 0, 'f', 9)));
}

namespace {

// The GLS grid at +45 written as GILDAS and astropy write a GLS: SFL with the
// fiducial point at native (0, CRVAL2). wcslib (astropy) reads it exactly as
// the "gls" grid, so the same astropy rows apply.
std::vector<std::string> sflWithPv(double theta0)
{
    Grid g = grid(u"gls"_s);
    g.ctype1 = "RA---SFL";
    g.ctype2 = "DEC--SFL";
    std::vector<std::string> cards = header(g);
    cards.push_back(card("PV1_0", num(1.0)));
    cards.push_back(card("PV1_1", num(0.0)));
    cards.push_back(card("PV1_2", num(theta0)));
    cards.push_back(card("LONPOLE", num(0.0)));
    cards.push_back(card("LATPOLE", num(90.0)));
    return cards;
}

}   // namespace

void TestCubeSky::aSflWithTheGlsPvCardsIsTheGlsGrid()
{
    // libwcs ignores the PV cards: before the rewrite this grid read as the
    // plain "sfl" one, 0.2 px off astropy at the corners.
    AstroUtils sky(sflWithPv(45.0));
    const double rows[][4] = {
        { 0.0, 0.0, 210.28186617039827, 44.799996 },
        { 240.0, 240.0, 209.7161590918626, 45.200004 },
        { 0.0, 120.0, 210.28284836932886, 45.0 },
        { 37.25, 201.5, 210.19551158655807, 45.13583605 },
        { -60.0, 300.0, 210.4265116449535, 45.300006 },
    };
    for (const auto &r : rows) {
        double lon = 0.0, lat = 0.0;
        QVERIFY(sky.pixelToNative(r[0], r[1], lon, lat));
        const double off = offsetPx(lon, lat, r[2], r[3], 1.6667e-3);
        QVERIFY2(off < kTolerancePx,
                 qPrintable(QStringLiteral("(%1, %2): %3 px from astropy's").arg(r[0]).arg(r[1]).arg(off, 0, 'g', 3)));
    }
}

void TestCubeSky::aSflWithAnotherFiducialPointIsPassedThrough()
{
    // PV1_2 off the reference latitude is another grid, not the GLS one: the
    // cards go to libwcs as written.
    const std::vector<std::string> cards = sflWithPv(30.0);
    QVERIFY(visivo::aipsGlsAsSfl(cards) == cards);
    // Without PV1_0 wcslib places the grid elsewhere too.
    std::vector<std::string> noOffset = sflWithPv(45.0);
    noOffset.erase(std::remove_if(noOffset.begin(), noOffset.end(),
                                  [](const std::string &c) { return c.rfind("PV1_0", 0) == 0; }),
                   noOffset.end());
    QVERIFY(visivo::aipsGlsAsSfl(noOffset) == noOffset);
    // LATPOLE 0 selects the southern pole solution: another grid as well.
    std::vector<std::string> southPole = sflWithPv(45.0);
    for (std::string &c : southPole)
        if (c.rfind("LATPOLE", 0) == 0)
            c = card("LATPOLE", num(0.0));
    QVERIFY(visivo::aipsGlsAsSfl(southPole) == southPole);
}

void TestCubeSky::offTheProjectionHasNoSky()
{
    // 0.005 deg/px SIN: the disc ends 1 rad (11459 px) from the reference; astropy
    // gives NaN beyond it, and the readout prints nothing rather than a position.
    const Grid g = grid(u"sin"_s);
    AstroUtils sky(header(g));
    double lon = 0.0, lat = 0.0;
    QVERIFY(!visivo::skyproj::pixelToNative(&sky, plane(g), 120.0 + 12000.0, 120.0, lon, lat));
    // The far side of the sky has no pixel on a SIN grid.
    double px = 0.0, py = 0.0;
    QVERIFY(!visivo::skyproj::nativeToPixel(&sky, plane(g), 21.37, 43.02, px, py));
}

// An Apertif HI cube (661 x 661, 6 arcsec, RA---NCP at dec 56): the 3-D box's RA axis
// was one label at a corner and, read linearly, 1.1 degrees wide where the field is
// 1.94. The values are astropy's on the same CRVAL / CRPIX / CDELT (it reads NCP as the
// SIN it is a case of, with PV2 set).
void TestCubeSky::theBoxAxesOfAnNcpCubeAtDec56AreReadThroughTheProjection()
{
    Grid g{ "RA---NCP", "DEC--NCP", 168.447289, 56.014556, 331.0, 331.0,
            -1.66666673018e-3, 1.66666673018e-3, true };
    AstroUtils sky(header(g));
    QVERIFY(sky.hasSky());
    const auto skyAt = [&](double x, double y, double &lon, double &lat) {
        return visivo::skyproj::pixelToNative(&sky, plane(g), x, y, lon, lat);
    };
    const visivo::BoxAxisValues ra = visivo::boxSkyAxisValues(0, 0.0, 660.0, 0.0, 660.0, skyAt);
    QVERIFY(ra.ok);
    const double wantRa[5] = { 169.41731352538477, 168.93233601983061, 168.447289,
                               167.9622419801694, 167.47726447461525 };
    for (int i = 0; i < 5; ++i)
        QVERIFY2(std::fabs(ra.value[std::size_t(i)] - wantRa[i]) < 1e-4,
                 qPrintable(QStringLiteral("RA tick %1: %2").arg(i).arg(ra.value[std::size_t(i)], 0, 'f', 6)));
    // The RA grows to the left; the span is the field's 1.94 degrees, not the linear 1.1.
    QVERIFY(ra.value[0] > ra.value[4]);
    QVERIFY(std::fabs(ra.span - 1.94005) < 1e-3);

    // Five different labels, in degrees as in sexagesimal.
    QStringList degrees;
    for (const double v : ra.value)
        degrees << visivo::formatDegreeTick(visivo::wrapLongitude(v), ra.span);
    QCOMPARE(QSet<QString>(degrees.begin(), degrees.end()).size(), 5);

    // The box's far side (y = 660) reads the same axis a little differently: the
    // meridians converge towards the pole, so the RA ends are 169.4453 and 167.4492 there.
    const visivo::BoxAxisValues raFar =
            visivo::boxSkyAxisValues(0, 0.0, 660.0, 0.0, 660.0, skyAt, /*farEdge=*/true);
    QVERIFY(raFar.ok);
    QVERIFY(std::fabs(raFar.value[0] - 169.44533205071173) < 1e-4);
    QVERIFY(std::fabs(raFar.value[2] - 168.447289) < 1e-4);
    QVERIFY(std::fabs(raFar.value[4] - 167.4492459492883) < 1e-4);
    QVERIFY(std::fabs(raFar.value[0] - ra.value[0]) > 0.02);

    const visivo::BoxAxisValues dec = visivo::boxSkyAxisValues(1, 0.0, 660.0, 0.0, 660.0, skyAt);
    QVERIFY(dec.ok);
    const double wantDec[5] = { 55.4571039869971, 55.73343518658043, 56.00886080399512,
                                56.283395969860784, 56.55705549010521 };
    for (int i = 0; i < 5; ++i)
        QVERIFY(std::fabs(dec.value[std::size_t(i)] - wantDec[i]) < 1e-4);
    QStringList decLabels;
    for (const double v : dec.value)
        decLabels << visivo::formatDegreeTick(v, dec.span);
    QCOMPARE(QSet<QString>(decLabels.begin(), decLabels.end()).size(), 5);
}

namespace {

// A 15979 x 14204 x 1 x 1 continuum image in the shape radio pipelines write it:
// SIN sky axes, FREQ and STOKES of length one, a PC matrix and PV2_i cards
// (issue #853). The two sky CTYPEs are parameters so a test can make them too long.
std::vector<std::string> continuumHeader(const QString &ctype1, const QString &ctype2)
{
    return {
        card("SIMPLE", u"T"_s), card("BITPIX", u"-32"_s), card("NAXIS", u"4"_s),
        card("NAXIS1", u"15979"_s), card("NAXIS2", u"14204"_s),
        card("NAXIS3", u"1"_s), card("NAXIS4", u"1"_s),
        card("EQUINOX", u"2000.0"_s), card("RADESYS", u"FK5"_s, true),
        card("LONPOLE", u"180.0"_s), card("LATPOLE", num(-62.17081944444)),
        card("PC01_01", u"1.0"_s), card("PC02_02", u"1.0"_s), card("PC03_03", u"1.0"_s),
        card("PC04_04", u"1.0"_s),
        card("CTYPE1", ctype1, true), card("CRVAL1", num(303.2624083333)),
        card("CDELT1", num(-5.555555555556e-4)), card("CRPIX1", num(12908.0)),
        card("CUNIT1", u"deg"_s, true),
        card("CTYPE2", ctype2, true), card("CRVAL2", num(-62.17081944444)),
        card("CDELT2", num(5.555555555556e-4)), card("CRPIX2", num(4156.0)),
        card("CUNIT2", u"deg"_s, true),
        card("CTYPE3", u"FREQ"_s, true), card("CRVAL3", num(9.434907407407e8)),
        card("CDELT3", num(1.0)), card("CRPIX3", num(1.0)), card("CUNIT3", u"Hz"_s, true),
        card("CTYPE4", u"STOKES"_s, true), card("CRVAL4", num(1.0)),
        card("CDELT4", num(1.0)), card("CRPIX4", num(1.0)), card("CUNIT4", u""_s, true),
        card("PV2_1", u"0.0"_s), card("PV2_2", u"0.0"_s),
        card("DATE-OBS", u"2019-07-17T13:23:37.3"_s, true), card("ORIGIN", u"synthetic"_s, true)
    };
}

}   // namespace

void TestCubeSky::aFourAxisContinuumHeaderReadsAsSin()
{
    AstroUtils sky(continuumHeader(u"RA---SIN"_s, u"DEC--SIN"_s));
    QVERIFY(sky.hasSky());
    // The reference pixel (1-based CRPIX, 0-based here) is the reference value.
    double lon = 0.0, lat = 0.0;
    QVERIFY(sky.pixelToNative(12908.0 - 1.0, 4156.0 - 1.0, lon, lat));
    QVERIFY(std::fabs(lon - 303.2624083333) < 1e-6);
    QVERIFY(std::fabs(lat + 62.17081944444) < 1e-6);
}

void TestCubeSky::aCtypeLongerThanTheFieldIsCutNotOverrun()
{
    // libwcs keeps a CTYPE in 16 bytes. A longer one used to be copied past the
    // end of the field, which the C library's checked copy turns into an abort
    // ("detected buffer overflow"); now the header is read, or refused, in place.
    const QString longLon = u"RA---SIN-ABCDEFGHIJKLMNOP"_s;
    const QString longLat = u"DEC--SIN-ABCDEFGHIJKLMNOP"_s;
    for (const auto &types : { std::pair{ longLon, u"DEC--SIN"_s },
                               std::pair{ u"RA---SIN"_s, longLat },
                               std::pair{ longLon, longLat } }) {
        AstroUtils sky(continuumHeader(types.first, types.second));
        Q_UNUSED(sky.hasSky());
    }
    QVERIFY(true);   // getting here is the check: the process is still alive
}

void TestCubeSky::aStringValueThatDoesNotFitStillEndsInANul()
{
    // hgets() cut a value to the size it was given but left the cut copy
    // without its NUL, so the next strcpy of it read on into the stack.
    const std::string header = visivo::buildFitsHeaderString(
            continuumHeader(u"RA---SIN-ABCDEFGHIJKLMNOP"_s, u"DEC--SIN"_s));
    char value[16];
    std::memset(value, 'X', sizeof(value));
    QVERIFY(hgets(header.c_str(), "CTYPE1", static_cast<int>(sizeof(value)), value));
    QCOMPARE(value[sizeof(value) - 1], '\0');
    QCOMPARE(std::string(value), std::string("RA---SIN-ABCDEF"));
    // A value that fits is copied whole.
    QVERIFY(hgets(header.c_str(), "CTYPE2", static_cast<int>(sizeof(value)), value));
    QCOMPARE(std::string(value), std::string("DEC--SIN"));
}

void TestCubeSky::sexagesimalLabelsStayDistinctAtDeepZoom()
{
    // Five ticks across fields down to a milliarcsecond, as the overlays print them (#1078),
    // starting just under a minute boundary where libwcs carries the seconds over.
    for (const double arcsec : { 3600.0, 40.0, 4.0, 0.4, 0.04, 0.004 }) {
        const double span = arcsec / 3600.0;
        QSet<QString> ra, dec;
        for (int i = 0; i < 5; ++i) {
            char text[64] = { 0 };
            ra2str(text, sizeof(text), 150.25 - span / 8.0 + i * span / 4.0,
                   visivo::sexagesimalTickDecimals(span, 240.0, 1));
            ra.insert(QString::fromLatin1(text));
            dec2str(text, sizeof(text), 2.25 - span / 8.0 + i * span / 4.0,
                    visivo::sexagesimalTickDecimals(span, 3600.0, 0));
            dec.insert(QString::fromLatin1(text));
        }
        QCOMPARE(ra.size(), 5);
        QCOMPARE(dec.size(), 5);
    }
}
