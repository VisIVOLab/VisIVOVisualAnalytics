// test_external_map.cpp
// See TestExternalMap.h.

#include "TestExternalMap.h"

#include "ExternalMap.h"
#include "ProductRegistry.h"

#include <QTest>

using namespace Qt::StringLiterals;
namespace ext = visivo::externalmap;

namespace {
const std::array<int, 2> kCube{ 120, 90 };
}

void TestExternalMap::aMapOfTheCubesSizeIsOnItsGrid()
{
    // The backend gives the map the cube's width and height: the pane holding it
    // places the regions the way it does for a moment map.
    const auto p = visivo::regions::skyMapPlacement(kCube, { 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 },
                                                    kCube, {});
    QVERIFY(p.has_value());
    const auto cubePixel = p->toCube(37.0, 12.0);
    QCOMPARE(cubePixel[0], 37.0);
    QCOMPARE(cubePixel[1], 12.0);
}

void TestExternalMap::aMapOfAnotherSizeHasNoPlacement()
{
    // A file's own grid (before the reprojection) is not the cube's: regions are
    // not drawn there, which is why the reprojected plane is the product.
    QVERIFY(!visivo::regions::skyMapPlacement({ 400, 300 }, { 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 },
                                              kCube, {})
                     .has_value());
}

void TestExternalMap::aRegionPixelLandsOnTheSamePixelOfTheMap()
{
    // A region of the cube is in cube pixels; on the added map the same pixel
    // index is the same sky: no offset, no scale.
    const auto p = *visivo::regions::skyMapPlacement(kCube, { 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 },
                                                     kCube, {});
    const auto world = p.toWorld({ 60.0, 45.0 });
    QCOMPARE(world[0], 60.0);
    QCOMPARE(world[1], 45.0);
}

void TestExternalMap::contoursOnTheSliceAreTheIdentity()
{
    // The slice's world is the cube's pixels, whatever its stride.
    const auto slice = visivo::regions::worldIsCube({ 0.0, 0.0 }, { 1.0, 1.0 }, { 0, 0 });
    QVERIFY(ext::affineOf(slice).isIdentity());
}

void TestExternalMap::contoursOnAMapPaneFollowItsOriginAndSpacing()
{
    // A pane whose image starts at world (10, 20) with 2 world units a pixel:
    // cube pixel c is at 10 + 2c, 20 + 2c.
    const auto p = *visivo::regions::skyMapPlacement(kCube, { 10.0, 20.0 }, { 2.0, 2.0 },
                                                     { 0, 0 }, kCube, {});
    const ext::Affine a = ext::affineOf(p);
    QCOMPARE(a.scaleX, 2.0);
    QCOMPARE(a.scaleY, 2.0);
    QCOMPARE(a.shiftX, 10.0);
    QCOMPARE(a.shiftY, 20.0);
    // The map's pixel (7, 3) is drawn where the pane puts cube pixel (7, 3).
    const auto world = p.toWorld({ 7.0, 3.0 });
    QCOMPARE(a.scaleX * 7.0 + a.shiftX, world[0]);
    QCOMPARE(a.scaleY * 3.0 + a.shiftY, world[1]);
}

void TestExternalMap::contoursOnAStridedSliceStillSitOnCubePixels()
{
    // A wide channel drawn every 4th pixel carries its stride as its spacing:
    // its world is still the cube's pixels, so the map's contours need no scale.
    const auto strided = visivo::regions::worldIsCube({ 0.0, 0.0 }, { 4.0, 4.0 }, { 0, 0 });
    const ext::Affine a = ext::affineOf(strided);
    QCOMPARE(a.scaleX, 1.0);
    QCOMPARE(a.scaleY, 1.0);
    QCOMPARE(a.shiftX, 0.0);
}

void TestExternalMap::theRecordRoundTripsThroughTheRowsParameters()
{
    ext::Record r;
    r.path = u"/data/field/continuum_1.4GHz.fits"_s;
    r.label = u"Continuum 1.4 GHz"_s;
    r.order = 3;
    const QVariantMap params = ext::toParams(r);
    QCOMPARE(params.value(u"File"_s).toString(), r.path);
    QCOMPARE(params.value(u"Resampling"_s).toString(), u"flux-conserving"_s);
    QVERIFY(ext::fromParams(params) == r);

    r.order = 1;
    QVERIFY(ext::fromParams(ext::toParams(r)) == r);
    QCOMPARE(ext::toParams(r).value(u"Resampling"_s).toString(), u"bilinear"_s);
}

void TestExternalMap::theRecordSurvivesTheProductRegistry()
{
    // What the session keeps: the row carries the recipe in its parameters (the
    // registry stores the product as given), and the record reads back from it.
    ext::Record r;
    r.path = u"/data/hgal/70um.fits"_s;
    r.label = ext::defaultLabel(r.path);
    r.order = 1;
    AnalysisProduct p;
    p.kind = ext::kind();
    p.label = r.label;
    p.renderer = u"image2d"_s;
    p.params = ext::toParams(r);
    p.params.insert(u"Unit"_s, u"Jy/pixel"_s);   // extra display rows do not disturb it
    p.params.insert(u"Covers"_s, u"98.0% of the cube's field"_s);
    const AnalysisProduct stored = p;
    QCOMPARE(stored.kind, u"externalmap"_s);
    QVERIFY(ext::fromParams(stored.params) == r);
    QCOMPARE(r.label, u"70um"_s);
}

void TestExternalMap::otherParametersAreNotAMap()
{
    QVariantMap moment;
    moment.insert(u"Channels"_s, u"1..512"_s);
    QVERIFY(ext::fromParams(moment).path.isEmpty());
}

void TestExternalMap::theKeyIsStableAndPerFile()
{
    const QString a = ext::productKey(u"/data/a.fits"_s);
    QCOMPARE(ext::productKey(u"/data/a.fits"_s), a);   // adding it again refreshes its row
    QVERIFY(ext::productKey(u"/data/b.fits"_s) != a);
    QVERIFY(a.startsWith(u"extmap-"_s));
    QVERIFY(!a.contains(u'/'));
    QVERIFY(!a.contains(u'@'));   // the product id is key@dataset#window: the key must not break it
}

void TestExternalMap::aFinerImageIsAveraged()
{
    QCOMPARE(ext::resampleOrder(1.0, 10.0), 3);    // a 1" continuum on a 10" cube
    QCOMPARE(ext::resampleOrder(10.0, 10.0), 1);
    QCOMPARE(ext::resampleOrder(30.0, 10.0), 1);   // coarser: interpolated
    QCOMPARE(ext::resampleOrder(0.0, 10.0), 1);    // unknown sizes: interpolated
    QCOMPARE(ext::resampleOrder(1.0, 0.0), 1);
    QCOMPARE(ext::resampleOrder(7.0, 10.0), 3);    // 0.7 of a pixel is still finer
    QCOMPARE(ext::resampleOrder(8.0, 10.0), 1);
}

void TestExternalMap::coverageIsWordedAndAMapOfOtherSkyIsRefused()
{
    bool refuse = true;
    QVERIFY(ext::coverageProblem(0.9, refuse).isEmpty());
    QVERIFY(!refuse);
    QVERIFY(ext::coverageProblem(-1.0, refuse).isEmpty());   // an older backend: no word
    QVERIFY(!refuse);
    const QString poor = ext::coverageProblem(0.02, refuse);
    QVERIFY(poor.contains(u"2.0%"_s));
    QVERIFY(!refuse);
    QVERIFY(ext::coverageProblem(0.0, refuse).contains(u"none of the sky"_s));
    QVERIFY(refuse);
}

void TestExternalMap::aCubeIsNotAMapAndIsRefusedWithThatSaid()
{
    QVERIFY(ext::planeProblem(u"a.fits"_s, 2, 1).isEmpty());   // an image
    QVERIFY(ext::planeProblem(u"a.fits"_s, 0, 0).isEmpty());   // an older backend: no word
    const QString cube = ext::planeProblem(u"cube.fits"_s, 3, 789);
    QVERIFY(cube.contains(u"cube.fits"_s));
    QVERIFY(cube.contains(u"789 planes"_s));
    QVERIFY(cube.contains(u"first plane"_s));
    // Three long axes but no long third one: still not one image.
    QVERIFY(!ext::planeProblem(u"s.fits"_s, 3, 1).isEmpty());
}

void TestExternalMap::blankPixelsAreWordedOnlyWhenThereAreSome()
{
    QVERIFY(ext::blankPixelsNote(0.0, u"x"_s).isEmpty());
    QVERIFY(ext::blankPixelsNote(-1.0, u"x"_s).isEmpty());   // an older backend
    QCOMPARE(ext::blankPixelsNote(0.4, u"the backend's words"_s), u"the backend's words"_s);
    QVERIFY(ext::blankPixelsNote(0.25, QString()).contains(u"25.0%"_s));
}
