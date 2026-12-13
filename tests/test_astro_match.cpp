// test_astro_match.cpp
// See TestAstroMatch.h.

#include "TestAstroMatch.h"

#include "AstroUtils.h"
#include "FitsHeaderString.h"
#include "LinkedViewFrame.h"

#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>
#include <utility>
#include <string>
#include <vector>

using namespace Qt::StringLiterals;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kJ2000 = 1;   // libwcs WCS_J2000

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

std::vector<std::string> header(const char *ctype1, const char *ctype2, double crval1, double crval2,
                                double crpix1, double crpix2, bool fk5, const double *cd,
                                double cdelt1, double cdelt2)
{
    std::vector<std::string> c{
        card("SIMPLE", u"T"_s), card("BITPIX", u"-32"_s), card("NAXIS", u"2"_s),
        card("NAXIS1", u"200"_s), card("NAXIS2", u"200"_s),
        card("CTYPE1", QLatin1String(ctype1), true), card("CTYPE2", QLatin1String(ctype2), true),
        card("CRVAL1", num(crval1)), card("CRVAL2", num(crval2)),
        card("CRPIX1", num(crpix1)), card("CRPIX2", num(crpix2))
    };
    if (cd) {
        c.push_back(card("CD1_1", num(cd[0])));
        c.push_back(card("CD1_2", num(cd[1])));
        c.push_back(card("CD2_1", num(cd[2])));
        c.push_back(card("CD2_2", num(cd[3])));
    } else {
        c.push_back(card("CDELT1", num(cdelt1)));
        c.push_back(card("CDELT2", num(cdelt2)));
    }
    if (fk5) {
        c.push_back(card("RADESYS", u"FK5"_s, true));
        c.push_back(card("EQUINOX", u"2000.0"_s));
    }
    return c;
}

// The grids the astropy numbers were made from: 1.8 arcsec/px north-up TAN; 1.2
// arcsec/px SIN turned by 30 degrees; a Galactic TAN of 2.16 arcsec/px; an FK5
// STG of 1.08 arcsec/px centred on a star of that Galactic map.
std::vector<std::string> named(const QString &name)
{
    const double p = 1.2 / 3600.0, c = std::cos(30.0 * kPi / 180.0), s = std::sin(30.0 * kPi / 180.0);
    const double cd[4] = { -p * c, p * s, p * s, p * c };
    if (name == u"tan"_s)
        return header("RA---TAN", "DEC--TAN", 150.1, 2.2, 100.5, 120.5, true, nullptr, -0.0005, 0.0005);
    if (name == u"sinrot"_s)
        return header("RA---SIN", "DEC--SIN", 150.12, 2.25, 64.5, 64.5, true, cd, 0, 0);
    if (name == u"galtan"_s)
        return header("GLON-TAN", "GLAT-TAN", 0.0, 2.5, 40.5, 40.5, false, nullptr, -0.0006, 0.0006);
    if (name == u"stg"_s)
        return header("RA---STG", "DEC--STG", 263.99589337289785, -27.61197071915682, 11.0, 7.0, true,
                      nullptr, -0.0003, 0.0003);
    // An ALMA continuum image (1.0278e-6 deg/px, shown at a reduced level, its
    // world the full-resolution pixels) and a cube of the same field (8.333e-7
    // deg/px), their reference points on the same sky position.
    if (name == u"continuum"_s)
        return header("RA---SIN", "DEC--SIN", 150.1, 2.2, 5184.5, 5184.5, true, nullptr, -1.0278e-6,
                      1.0278e-6);
    if (name == u"cube"_s)
        return header("RA---SIN", "DEC--SIN", 150.1, 2.2, 750.5, 750.5, true, nullptr, -8.333e-7,
                      8.333e-7);
    // 0.05 deg/px, 1000 px wide: a view zoomed out far beyond the image is
    // tens of degrees from CRPIX, where the linear plane is wrong.
    if (name == u"widetan"_s)
        return header("RA---TAN", "DEC--TAN", 83.82, -5.39, 500.5, 500.5, true, nullptr, -0.05, 0.05);
    if (name == u"widesin"_s)
        return header("RA---SIN", "DEC--SIN", 83.82, -5.39, 500.5, 500.5, true, nullptr, -0.05, 0.05);
    if (name == u"far"_s)   // the far side of the sky from "tan"
        return header("RA---TAN", "DEC--TAN", 330.0, 0.0, 10.0, 10.0, true, nullptr, -0.1, 0.1);
    // One sky box on pixel grids of 4.5, 2 and 7 arcsec (the astropy numbers of
    // the layer-placement test): a TAN base, a finer TAN layer, a coarser TAN
    // layer with its own reference pixel, and a coarse Galactic CAR layer, which
    // is also turned against the base.
    if (name == u"boxbase"_s)
        return header("RA---TAN", "DEC--TAN", 150.1, 2.2, 100.5, 100.5, true, nullptr, -0.00125,
                      0.00125);
    if (name == u"box2"_s)
        return header("RA---TAN", "DEC--TAN", 150.1, 2.2, 150.5, 140.5, true, nullptr, -2.0 / 3600.0,
                      2.0 / 3600.0);
    if (name == u"box7"_s)
        return header("RA---TAN", "DEC--TAN", 150.1, 2.2, 80.5, 90.5, true, nullptr, -7.0 / 3600.0,
                      7.0 / 3600.0);
    if (name == u"boxcar"_s)
        return header("GLON-CAR", "GLAT-CAR", 236.81365438570782, 42.10264576052743, 100.5, 100.5,
                      false, nullptr, -7.0 / 3600.0, 7.0 / 3600.0);
    if (name == u"linear"_s)
        return { card("SIMPLE", u"T"_s), card("BITPIX", u"-32"_s), card("NAXIS", u"2"_s),
                 card("NAXIS1", u"20"_s), card("NAXIS2", u"20"_s) };
    return {};
}

}   // namespace

void TestAstroMatch::theNativeSkyFollowsTheProjectionFarFromTheReference_data()
{
    QTest::addColumn<QString>("grid");
    QTest::addColumn<double>("x");
    QTest::addColumn<double>("y");
    QTest::addColumn<bool>("defined");
    QTest::addColumn<double>("lon");
    QTest::addColumn<double>("lat");
    // astropy: wcs_pix2world(x, y, 0). The linear plane about CRPIX would give
    // 33.795, -5.365 for the TAN pixel (1500, 500): 8.8 degrees off in longitude.
    const auto row = [](const char *grid, double x, double y, bool defined, double lon, double lat) {
        QTest::newRow(qPrintable(QStringLiteral("%1 (%2, %3)").arg(QLatin1String(grid)).arg(x).arg(y)))
                << QString::fromLatin1(grid) << x << y << defined << lon << lat;
    };
    row("widetan", 0.0, 0.0, true, 108.36197039127055, -26.703866771826565);
    row("widetan", 999.0, 999.0, true, 61.01147989110143, 16.82533646629941);
    row("widetan", 1500.0, 500.0, true, 42.57109911514666, -4.038816019052575);
    row("widetan", -800.0, 1800.0, true, 129.63581844164403, 33.22809107123347);
    row("widetan", 500.0, 2000.0, true, 83.7976502243482, 47.24141756139763);
    row("widesin", 1500.0, 500.0, true, 22.893076563173402, -2.5999650829752254);
    row("widesin", 700.0, 500.0, true, 73.69971348727164, -5.281616242558323);
    // Outside the SIN disc there is no sky: astropy gives NaN.
    row("widesin", -800.0, 1800.0, false, 0.0, 0.0);
    row("widesin", 500.0, 2000.0, false, 0.0, 0.0);
}

void TestAstroMatch::theNativeSkyFollowsTheProjectionFarFromTheReference()
{
    QFETCH(QString, grid);
    QFETCH(double, x);
    QFETCH(double, y);
    QFETCH(bool, defined);
    QFETCH(double, lon);
    QFETCH(double, lat);
    AstroUtils a(named(grid));
    double gotLon = 0.0, gotLat = 0.0;
    QCOMPARE(a.pixelToNative(x, y, gotLon, gotLat), defined);
    if (!defined)
        return;
    QVERIFY2(std::abs(gotLon - lon) < 1e-7, qPrintable(QString::number(gotLon, 'f', 9)));
    QVERIFY2(std::abs(gotLat - lat) < 1e-7, qPrintable(QString::number(gotLat, 'f', 9)));
}

void TestAstroMatch::pixelToPixelAgreesWithAstropy_data()
{
    QTest::addColumn<QString>("from");
    QTest::addColumn<QString>("to");
    QTest::addColumn<double>("x");
    QTest::addColumn<double>("y");
    QTest::addColumn<double>("tx");
    QTest::addColumn<double>("ty");
    // astropy: b.world_to_pixel(a.pixel_to_world(x, y)), 0-based pixels. Several
    // land off the 200 x 200 image of the other grid: a view panned past an
    // edge is still placed.
    const auto row = [](const char *a, const char *b, double x, double y, double tx, double ty) {
        QTest::newRow(qPrintable(QStringLiteral("%1 to %2 (%3, %4)")
                                         .arg(QLatin1String(a), QLatin1String(b)).arg(x).arg(y)))
                << QString::fromLatin1(a) << QString::fromLatin1(b) << x << y << tx << ty;
    };
    row("tan", "sinrot", 80.0, 90.0, -7.032478534813748, -120.07857046872775);
    row("tan", "sinrot", 0.0, 0.0, -178.45453116468667, -176.99407509926925);
    row("tan", "sinrot", 150.3, -4.5, 13.417320122764686, -295.56208293558007);
    row("tan", "sinrot", 99.0, 119.0, 39.39892281193433, -96.65585792997447);
    row("galtan", "stg", 40.0, 41.0, 10.0, 5.999999999988305);
    row("galtan", "stg", 10.0, 12.0, -71.1691429369903, 25.379619604776583);
    row("galtan", "stg", 70.5, 3.25, -20.832191364423252, -86.03599752877969);
    row("stg", "galtan", 10.0, 6.0, 40.000000000080426, 41.00000000003784);
    row("stg", "galtan", 25.0, -8.0, 49.93539563675307, 43.556934568962845);
}

void TestAstroMatch::pixelToPixelAgreesWithAstropy()
{
    QFETCH(QString, from);
    QFETCH(QString, to);
    QFETCH(double, x);
    QFETCH(double, y);
    QFETCH(double, tx);
    QFETCH(double, ty);
    AstroUtils a(named(from)), b(named(to));
    QVERIFY(a.hasSky() && b.hasSky());
    double gx = 0.0, gy = 0.0;
    QVERIFY(a.pixelToPixel(b, x, y, gx, gy));
    // A hundredth of a pixel (a 10 mas): what libwcs and astropy can differ by
    // in the Galactic-FK5 rotation, far below what a view can show.
    QVERIFY2(std::abs(gx - tx) < 1e-2 && std::abs(gy - ty) < 1e-2,
             qPrintable(QStringLiteral("(%1, %2) vs (%3, %4)")
                                .arg(gx, 0, 'f', 6).arg(gy, 0, 'f', 6).arg(tx, 0, 'f', 6).arg(ty, 0, 'f', 6)));
}

void TestAstroMatch::matchViewKeepsCentreAndAngularHeight_data()
{
    QTest::addColumn<QString>("from");
    QTest::addColumn<QString>("to");
    QTest::addColumn<double>("x");
    QTest::addColumn<double>("y");
    QTest::addColumn<double>("scale");
    // The local pixel-scale ratio from astropy's numerical Jacobian (sqrt|det|):
    // 1.8" / 1.2", 2.16" / 1.08" and the inverse, to the digits that matter.
    QTest::newRow("tan to sinrot") << u"tan"_s << u"sinrot"_s << 80.0 << 90.0 << 1.499999401926722;
    QTest::newRow("galtan to stg") << u"galtan"_s << u"stg"_s << 40.0 << 41.0 << 1.9999999995393007;
    QTest::newRow("stg to galtan") << u"stg"_s << u"galtan"_s << 10.0 << 6.0 << 0.5000000001945532;
}

void TestAstroMatch::matchViewKeepsCentreAndAngularHeight()
{
    QFETCH(QString, from);
    QFETCH(QString, to);
    QFETCH(double, x);
    QFETCH(double, y);
    QFETCH(double, scale);
    AstroUtils a(named(from)), b(named(to));
    AstroUtils::View out;
    QVERIFY(a.matchView(b, { x, y, 200.0 }, out));
    double cx = 0.0, cy = 0.0;
    QVERIFY(a.pixelToPixel(b, x, y, cx, cy));
    QVERIFY(std::abs(out.cx - cx) < 1e-9 && std::abs(out.cy - cy) < 1e-9);
    QVERIFY2(std::abs(out.height - 200.0 * scale) < 0.05, qPrintable(QString::number(out.height)));
}

void TestAstroMatch::matchViewThereAndBackIsTheIdentity()
{
    AstroUtils a(named(u"tan"_s)), b(named(u"sinrot"_s));
    AstroUtils::View there, back;
    QVERIFY(a.matchView(b, { 90.0, 100.0, 120.0 }, there));
    QVERIFY(b.matchView(a, there, back));
    QVERIFY(std::abs(back.cx - 90.0) < 1e-6 && std::abs(back.cy - 100.0) < 1e-6
            && std::abs(back.height - 120.0) < 1e-4);
    // A view with no height is not a view.
    QVERIFY(!a.matchView(b, { 90.0, 100.0, 0.0 }, there));
}

void TestAstroMatch::aCentreOffTheProjectionIsRefused()
{
    // The far side of the TAN plane has no pixel on it.
    AstroUtils a(named(u"tan"_s)), far(named(u"far"_s));
    AstroUtils::View out;
    QVERIFY(!a.matchView(far, { 90.0, 100.0, 120.0 }, out));
    double x = 0.0, y = 0.0;
    QVERIFY(!a.pixelToPixel(far, 90.0, 100.0, x, y));
}

void TestAstroMatch::imagesWithoutSkyAreRefused()
{
    AstroUtils a(named(u"tan"_s)), plain(named(u"linear"_s));
    QVERIFY(!plain.hasSky());
    double x = 0.0, y = 0.0;
    QVERIFY(!a.pixelToPixel(plain, 10.0, 10.0, x, y));
    QVERIFY(!plain.pixelToPixel(a, 10.0, 10.0, x, y));
}

namespace {

// The cube's 2-D slice at preview stride 2 (1500 px, 750 samples): its world is
// the cube's pixels at any stride, so a fitted view is 1500 world units tall.
// The window frames it in a 900 x 700 viewport with a gutter, so the data area
// is a fraction of the viewport (0.8 here, as measured in the app).
const visivo::linkview::Frame kCubeFrame{ 900.0, 700.0, 40.0, 70.0, 640.0, 560.0 };

double arcsec(double pixels, double cdelt)
{
    return pixels * cdelt * 3600.0;
}

}   // namespace

void TestAstroMatch::aCubeViewKeepsItsAngularHeightOnAnImage()
{
    AstroUtils cube(named(u"cube"_s)), image(named(u"continuum"_s));
    // The cube zoomed on a feature off its centre: the data area 300 pixels tall.
    const visivo::linkview::Normalized shared{ 820.0, 700.0, 300.0 };
    const AstroUtils::View viewport = visivo::linkview::viewportOf(kCubeFrame, shared);
    // The viewport is what the cube shows: 300 * 700 / 560 pixels tall.
    QVERIFY(std::abs(viewport.height - 300.0 * 700.0 / 560.0) < 1e-9);
    AstroUtils::View onImage;
    QVERIFY(cube.matchView(image, viewport, onImage));
    // An image window shows the whole viewport it is given: the angular height
    // of the cube's viewport, not of its data area.
    const double cubeSky = arcsec(viewport.height, 8.333e-7);
    const double imageSky = arcsec(onImage.height, 1.0278e-6);
    QVERIFY2(std::abs(imageSky / cubeSky - 1.0) < 0.01, qPrintable(QString::number(imageSky / cubeSky)));
    // Handing the data area's height over as it was (the bug) is 20% short.
    AstroUtils::View naive;
    QVERIFY(cube.matchView(image, { shared.cx, shared.cy, shared.height }, naive));
    QVERIFY(std::abs(arcsec(naive.height, 1.0278e-6) / cubeSky - 1.0) > 0.1);
}

void TestAstroMatch::anImageViewKeepsItsAngularHeightOnACube()
{
    AstroUtils cube(named(u"cube"_s)), image(named(u"continuum"_s));
    // An image window zoomed on a feature: its viewport 2000 full-resolution pixels tall.
    const AstroUtils::View shown{ 5300.0, 5000.0, 2000.0 };
    AstroUtils::View onCube;
    QVERIFY(image.matchView(cube, shown, onCube));
    const auto shared = visivo::linkview::normalizedOf(kCubeFrame, onCube);
    // The data area is 0.8 of the viewport: the shared height is 0.8 of the viewport's.
    QVERIFY(std::abs(shared.height / onCube.height - 560.0 / 700.0) < 1e-9);
    // What the cube window then shows is the viewport of that shared view.
    const AstroUtils::View cubeViewport = visivo::linkview::viewportOf(kCubeFrame, shared);
    const double imageSky = arcsec(shown.height, 1.0278e-6);
    const double cubeSky = arcsec(cubeViewport.height, 8.333e-7);
    QVERIFY2(std::abs(cubeSky / imageSky - 1.0) < 0.01, qPrintable(QString::number(cubeSky / imageSky)));
    // and its centre is the image's, on the sky.
    double cx = 0.0, cy = 0.0;
    QVERIFY(image.pixelToPixel(cube, shown.cx, shown.cy, cx, cy));
    QVERIFY(std::abs(cubeViewport.cx - cx) < 1e-6 && std::abs(cubeViewport.cy - cy) < 1e-6);
    // There and back is the identity.
    AstroUtils::View back;
    QVERIFY(cube.matchView(image, cubeViewport, back));
    QVERIFY(std::abs(back.cx - shown.cx) < 1e-3 && std::abs(back.cy - shown.cy) < 1e-3
            && std::abs(back.height / shown.height - 1.0) < 1e-6);
}

void TestAstroMatch::aLinkedCursorGoesAcrossBySkyAndStopsAtTheEdge()
{
    // The cursor of one cube in another cube of a different projection and scale: the same
    // sky position, found through each file's own projection (not the same pixel).
    AstroUtils a(named(u"galtan"_s)), b(named(u"stg"_s));
    QVERIFY(a.hasSky() && b.hasSky());
    double tx = 0.0, ty = 0.0;
    QVERIFY(a.pixelToPixel(b, 40.0, 41.0, tx, ty));
    QVERIFY(std::abs(tx - 10.0) < 1e-2 && std::abs(ty - 6.0) < 1e-2);   // not (40, 41)
    // A 200 x 200 field: its edges are half a pixel beyond the first and last pixel centres.
    namespace lv = visivo::linkview;
    QVERIFY(lv::cursorOnData(tx, ty, -0.5, 199.5, -0.5, 199.5));
    // The same position seen from the other side of the field is off it.
    QVERIFY(a.pixelToPixel(b, 10.0, 12.0, tx, ty));
    QVERIFY(tx < -0.5);
    QVERIFY(!lv::cursorOnData(tx, ty, -0.5, 199.5, -0.5, 199.5));
    // Only one of the two coordinates out is out too: a crossing line would still cut the field.
    QVERIFY(!lv::cursorOnData(50.0, 250.0, -0.5, 199.5, -0.5, 199.5));
    QVERIFY(!lv::cursorOnData(-0.6, 50.0, -0.5, 199.5, -0.5, 199.5));
    QVERIFY(lv::cursorOnData(-0.5, 199.5, -0.5, 199.5, -0.5, 199.5));   // the edge is on it
    QVERIFY(!lv::cursorOnData(std::nan(""), 5.0, -0.5, 199.5, -0.5, 199.5));
}

void TestAstroMatch::aDecimatedPreviewKeepsTheDatasetsEdges()
{
    namespace lv = visivo::linkview;
    // A 200 x 100 dataset shown as a stride-2 preview: centres 0, 2 .. 198 and 0 .. 98.
    const double bounds[4] = { 0.0, 198.0, 0.0, 98.0 };
    const double spacing[2] = { 2.0, 2.0 };
    const lv::DataEdges d = lv::dataEdges(bounds, spacing, 200, 100);
    QCOMPARE(d.xmin, -0.5);   // not -1: half a pixel of the dataset, not of the preview
    QCOMPARE(d.xmax, 199.5);
    QCOMPARE(d.ymin, -0.5);
    QCOMPARE(d.ymax, 99.5);
    QVERIFY(!lv::cursorOnData(-0.75, 50.0, d.xmin, d.xmax, d.ymin, d.ymax));
    QVERIFY(lv::cursorOnData(199.25, 50.0, d.xmin, d.xmax, d.ymin, d.ymax));   // past the last centre
    // A stride-8 average starts at its first block's centre, and a viewport tile at its own
    // origin: the dataset's edges (200 x 200) do not move with either.
    const double avgBounds[4] = { 3.5, 195.5, 3.5, 195.5 };
    const double stride8[2] = { 8.0, 8.0 };
    const double tileBounds[4] = { 64.0, 135.0, 32.0, 187.0 };
    const double unit[2] = { 1.0, 1.0 };
    for (const auto &c : { std::pair<const double *, const double *>{ avgBounds, stride8 },
                           std::pair<const double *, const double *>{ tileBounds, unit } }) {
        const lv::DataEdges e = lv::dataEdges(c.first, c.second, 200, 200);
        QCOMPARE(e.xmin, -0.5);
        QCOMPARE(e.xmax, 199.5);
        QVERIFY(lv::cursorOnData(1.0, 100.0, e.xmin, e.xmax, e.ymin, e.ymax));
        QVERIFY(!lv::cursorOnData(-0.75, 100.0, e.xmin, e.xmax, e.ymin, e.ymax));
    }
    // Size not known (a full-resolution image): half its own spacing.
    const double one[2] = { 1.0, 1.0 };
    const double fb[4] = { 0.0, 199.0, 0.0, 99.0 };
    const lv::DataEdges f = lv::dataEdges(fb, one, 0, 0);
    QCOMPARE(f.xmin, -0.5);
    QCOMPARE(f.xmax, 199.5);
}

namespace {
// A 1.8 arcsec/px TAN written in a celestial unit of `perDegree` of them in a
// degree (CD matrix when `cd`), with CUNIT1/2 = `unit`.
std::vector<std::string> inUnit(const char *unit, double perDegree, bool cd)
{
    const double p = 1.8 / 3600.0 * perDegree;
    std::vector<std::string> c{
        card("SIMPLE", u"T"_s), card("BITPIX", u"-32"_s), card("NAXIS", u"2"_s),
        card("NAXIS1", u"200"_s), card("NAXIS2", u"200"_s),
        card("CTYPE1", u"RA---TAN"_s, true), card("CTYPE2", u"DEC--TAN"_s, true),
        card("CRVAL1", num(150.1 * perDegree)), card("CRVAL2", num(2.2 * perDegree)),
        card("CRPIX1", num(100.5)), card("CRPIX2", num(120.5)),
    };
    if (cd) {
        c.push_back(card("CD1_1", num(-p)));
        c.push_back(card("CD1_2", num(0.1 * p)));
        c.push_back(card("CD2_1", num(0.1 * p)));
        c.push_back(card("CD2_2", num(p)));
    } else {
        c.push_back(card("CDELT1", num(-p)));
        c.push_back(card("CDELT2", num(p)));
    }
    if (unit) {
        c.push_back(card("CUNIT1", QLatin1String(unit), true));
        c.push_back(card("CUNIT2", QLatin1String(unit), true));
    }
    c.push_back(card("RADESYS", u"FK5"_s, true));
    c.push_back(card("EQUINOX", u"2000.0"_s));
    return c;
}
}   // namespace

void TestAstroMatch::anAngularUnitOtherThanDegreesGivesTheSameSkyAsDegrees_data()
{
    QTest::addColumn<QString>("unit");
    QTest::addColumn<double>("perDegree");
    QTest::addColumn<bool>("cdMatrix");
    for (const bool cd : { false, true }) {
        const QString how = cd ? u" CD"_s : u" CDELT"_s;
        QTest::newRow(qPrintable(u"ARCSEC"_s + how)) << u"ARCSEC"_s << 3600.0 << cd;
        QTest::newRow(qPrintable(u"arcsec"_s + how)) << u"arcsec"_s << 3600.0 << cd;
        QTest::newRow(qPrintable(u"ARCMIN"_s + how)) << u"ARCMIN"_s << 60.0 << cd;
        QTest::newRow(qPrintable(u"RAD"_s + how)) << u"RAD"_s << kPi / 180.0 << cd;
    }
}

void TestAstroMatch::anAngularUnitOtherThanDegreesGivesTheSameSkyAsDegrees()
{
    QFETCH(QString, unit);
    QFETCH(double, perDegree);
    QFETCH(bool, cdMatrix);
    // libwcs reads the numbers as degrees whatever CUNIT says; the unit has to
    // be applied before it does (issue #710).
    AstroUtils reference(inUnit("deg", 1.0, cdMatrix));
    AstroUtils other(inUnit(unit.toLatin1().constData(), perDegree, cdMatrix));
    QVERIFY(other.hasSky());
    if (!cdMatrix)   // the skewed CD matrix has no round pixel scale to state
        QVERIFY(std::abs(other.getSecPix() - 1.8) < 1e-6);
    QVERIFY(std::abs(other.getSecPix() / reference.getSecPix() - 1.0) < 1e-9);
    // The header the client keeps is the degree one.
    QCOMPARE(other.getAxisUnit(0), std::string("deg"));
    // and the same sky, pixel for pixel.
    for (const double px : { 0.0, 50.0, 100.5, 199.0 }) {
        for (const double py : { 0.0, 120.5, 199.0 }) {
            double lon = 0.0, lat = 0.0, refLon = 0.0, refLat = 0.0;
            const double pix[2] = { px, py };
            double pos[2] = { 0, 0 }, refPos[2] = { 0, 0 };
            other.xy2sky(pix, pos, kJ2000);
            reference.xy2sky(pix, refPos, kJ2000);
            lon = pos[0]; lat = pos[1]; refLon = refPos[0]; refLat = refPos[1];
            QVERIFY(std::abs(lon - refLon) < 1e-9);
            QVERIFY(std::abs(lat - refLat) < 1e-9);
        }
    }
}

void TestAstroMatch::aLocalFileInArcsecondsGivesTheSameSkyAsDegrees()
{
    // The other constructor: a file read by libwcs directly, with no backend in between.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto write = [&dir](const QString &name, const std::vector<std::string> &cards) {
        const std::string header = visivo::buildFitsHeaderString(cards);
        std::string padded = header;
        padded.resize(((header.size() + 2879) / 2880) * 2880, ' ');
        QFile file(dir.filePath(name));
        if (!file.open(QIODevice::WriteOnly))
            return QString();
        file.write(padded.data(), static_cast<qint64>(padded.size()));
        return file.fileName();
    };
    const QString degPath = write(u"deg.fits"_s, inUnit("deg", 1.0, false));
    const QString arcPath = write(u"arc.fits"_s, inUnit("ARCSEC", 3600.0, false));
    QVERIFY(!degPath.isEmpty() && !arcPath.isEmpty());
    AstroUtils reference(degPath.toStdString());
    AstroUtils other(arcPath.toStdString());
    QVERIFY(other.hasSky());
    QVERIFY(std::abs(other.getSecPix() - 1.8) < 1e-6);
    QVERIFY(std::abs(other.getSecPix() / reference.getSecPix() - 1.0) < 1e-9);
    const double pix[2] = { 30.0, 40.0 };
    double pos[2] = { 0, 0 }, refPos[2] = { 0, 0 };
    other.xy2sky(pix, pos, kJ2000);
    reference.xy2sky(pix, refPos, kJ2000);
    QVERIFY(std::abs(pos[0] - refPos[0]) < 1e-9 && std::abs(pos[1] - refPos[1]) < 1e-9);
}

void TestAstroMatch::aLegacyCdMatrixInArcsecondsGivesTheSameSkyAsDegrees()
{
    // The CD00i00j spelling carries the scale too (issue #710): the arcsecond header
    // gives the sky and the pixel scale of the degree CDi_j one.
    const auto legacy = [](std::vector<std::string> cards) {
        for (std::string &c : cards) {
            const std::string key = c.substr(0, 8);
            for (const auto &[from, to] : { std::pair<const char *, const char *>{ "CD1_1   ", "CD001001" },
                                            { "CD1_2   ", "CD001002" }, { "CD2_1   ", "CD002001" },
                                            { "CD2_2   ", "CD002002" } })
                if (key == from)
                    c.replace(0, 8, to);
        }
        return cards;
    };
    // The reference is the degree header with the modern CDi_j: libwcs reads only
    // those, so the legacy spelling is renamed after the unit is converted.
    AstroUtils reference(inUnit("deg", 1.0, true));
    AstroUtils other(legacy(inUnit("ARCSEC", 3600.0, true)));
    QVERIFY(other.hasSky());
    QVERIFY(std::abs(other.getSecPix() / reference.getSecPix() - 1.0) < 1e-9);
    QVERIFY(std::abs(other.getSecPix() - 1.8) < 0.1);   // the real scale, not a 1 degree pixel
    const double pix[2] = { 30.0, 40.0 };
    double pos[2] = { 0, 0 }, refPos[2] = { 0, 0 };
    other.xy2sky(pix, pos, kJ2000);
    reference.xy2sky(pix, refPos, kJ2000);
    QVERIFY(std::abs(pos[0] - refPos[0]) < 1e-9 && std::abs(pos[1] - refPos[1]) < 1e-9);
}

void TestAstroMatch::aLayerLandsOnTheBaseGridWhereItsPixelEdgesAre_data()
{
    QTest::addColumn<QString>("layer");
    QTest::addColumn<double>("x0");   // the layer's pixel (-0.5, -0.5) corner, on the base grid
    QTest::addColumn<double>("y0");
    QTest::addColumn<double>("x1");   // and its (199.5, 199.5) corner
    QTest::addColumn<double>("y1");
    // astropy: base.world_to_pixel(layer.pixel_to_world(-0.5, -0.5)) and
    // (199.5, 199.5), 0-based. A pixel edge is half a pixel from its centre, so
    // these are the footprints Hi-GAL layers of different pixel size must keep.
    QTest::newRow("finer TAN (2 arcsec)") << u"box2"_s << 32.83333333333174 << 37.27777777777043
                                          << 121.72222222223185 << 126.16666666667493;
    QTest::newRow("coarser TAN (7 arcsec)") << u"box7"_s << -24.944444444443647 << -40.49999999999682
                                            << 286.1666666666857 << 270.6111111111219;
    QTest::newRow("coarser Galactic CAR, turned") << u"boxcar"_s << 135.91218567939126
                                                  << -117.45590505688483 << 63.08781432058885
                                                  << 316.4559050568815;
}

void TestAstroMatch::aLayerLandsOnTheBaseGridWhereItsPixelEdgesAre()
{
    QFETCH(QString, layer);
    QFETCH(double, x0);
    QFETCH(double, y0);
    QFETCH(double, x1);
    QFETCH(double, y1);
    AstroUtils base(named(u"boxbase"_s)), lay(named(layer));
    QVERIFY(base.hasSky() && lay.hasSky());
    AstroUtils::Placement p;
    QVERIFY(lay.placeOnto(base, 0.0, 0.0, 100.0, p));

    // What the window draws: the layer's pixel i at origin + i * spacing, turned
    // about the first pixel (ImageLayer::updateImageTransform). The edge of pixel
    // i is half a spacing before its centre.
    const double s = lay.getSecPix() / base.getSecPix();
    const double th = p.rotationDegrees * kPi / 180.0;
    const auto place = [&](double ix, double iy, double &bx, double &by) {
        const double dx = ix * s, dy = iy * s;
        bx = p.originX + dx * std::cos(th) - dy * std::sin(th);
        by = p.originY + dx * std::sin(th) + dy * std::cos(th);
    };
    double bx = 0.0, by = 0.0;
    // One percent of a layer pixel, in base pixels.
    const double tol = 0.01 * s;
    place(-0.5, -0.5, bx, by);
    QVERIFY2(std::abs(bx - x0) < tol && std::abs(by - y0) < tol,
             qPrintable(QStringLiteral("corner 0: (%1, %2) vs (%3, %4)").arg(bx).arg(by).arg(x0).arg(y0)));
    place(199.5, 199.5, bx, by);
    QVERIFY2(std::abs(bx - x1) < tol && std::abs(by - y1) < tol,
             qPrintable(QStringLiteral("corner 1: (%1, %2) vs (%3, %4)").arg(bx).arg(by).arg(x1).arg(y1)));
}

void TestAstroMatch::aLayerOfTheBasesOwnGridSitsAtItsOrigin()
{
    // The same WCS: the layer is the base, at 1:1, with no tilt. This was always
    // right (the offset is 1 - s), and must stay so.
    AstroUtils a(named(u"boxbase"_s)), b(named(u"boxbase"_s));
    AstroUtils::Placement p;
    QVERIFY(a.placeOnto(b, 0.0, 0.0, 100.0, p));
    QVERIFY(std::abs(p.originX) < 1e-6 && std::abs(p.originY) < 1e-6);
    QVERIFY(std::abs(p.rotationDegrees) < 1e-6);
    // A layer with no sky cannot be placed.
    AstroUtils plain(named(u"linear"_s));
    QVERIFY(!plain.placeOnto(b, 0.0, 0.0, 100.0, p));
    QVERIFY(!a.placeOnto(plain, 0.0, 0.0, 100.0, p));
}
