// test_image_fit_maps.cpp
// Where a component fit's model and residual maps sit (issue #493). A fit on a
// box returns maps the size of the box; the image window adds them as layers, and
// ImageLayer::applyLoadResult re-applies the layer RESULT's origin and spacing
// over the image's own. A result left at its defaults drew a box's maps at the
// image's lower-left corner instead of over the box (found in the real app on a
// Hi-GAL image). A process of its own: it needs the VTK data classes, which
// VisIVOTests does not link.

#include "ImageFitMaps.h"

#include <QByteArray>
#include <QtTest/QtTest>

#include <vector>

namespace imf = visivo::imagefit;

namespace {

QByteArray floats(int w, int h)
{
    std::vector<float> v(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 1.0f);
    return QByteArray(reinterpret_cast<const char *>(v.data()),
                      static_cast<qsizetype>(v.size() * sizeof(float)));
}

}   // namespace

class TestImageFitMaps : public QObject
{
    Q_OBJECT
private slots:
    void aBoxMapIsPlacedAtTheBoxCorner();
    void aWholeImageMapIsPlacedAtTheOrigin();
    void aMapOnADecimatedGridKeepsItsSpacing();
    void bytesOfTheWrongSizeGiveNoImage();
};

void TestImageFitMaps::aBoxMapIsPlacedAtTheBoxCorner()
{
    // A 90 x 80 px box whose corner is at pixel (120, 150) of the image.
    auto img = imf::mapImage(floats(90, 80), 120, 150, 90, 80);
    QVERIFY(img);
    ImageLayerLoadResult result;
    imf::adoptImagePlacement(result, img);
    QCOMPARE(result.origin[0], 120.0);
    QCOMPARE(result.origin[1], 150.0);
    QCOMPARE(result.spacing[0], 1.0);
    QCOMPARE(result.spacing[1], 1.0);
    // The first pixel of the layer is the box corner, the last one the opposite.
    int ext[6];
    img->GetExtent(ext);
    QCOMPARE(result.origin[0] + result.spacing[0] * ext[1], 209.0);
    QCOMPARE(result.origin[1] + result.spacing[1] * ext[3], 229.0);
}

void TestImageFitMaps::aWholeImageMapIsPlacedAtTheOrigin()
{
    auto img = imf::mapImage(floats(30, 20), 0, 0, 30, 20);
    QVERIFY(img);
    ImageLayerLoadResult result;
    result.origin = { 5.0, 5.0, 0.0 };   // whatever was there is replaced
    imf::adoptImagePlacement(result, img);
    QCOMPARE(result.origin[0], 0.0);
    QCOMPARE(result.origin[1], 0.0);
}

void TestImageFitMaps::aMapOnADecimatedGridKeepsItsSpacing()
{
    auto img = imf::mapImage(floats(10, 10), 4, 6, 10, 10);
    QVERIFY(img);
    img->SetSpacing(2.0, 2.0, 1.0);   // a layer built on a reduced grid
    ImageLayerLoadResult result;
    imf::adoptImagePlacement(result, img);
    QCOMPARE(result.spacing[0], 2.0);
    QCOMPARE(result.spacing[1], 2.0);
    QCOMPARE(result.origin[0], 4.0);
    QCOMPARE(result.origin[1], 6.0);
}

void TestImageFitMaps::bytesOfTheWrongSizeGiveNoImage()
{
    QVERIFY(!imf::mapImage(floats(3, 3), 0, 0, 4, 3));
    // And a null image leaves the result as it was.
    ImageLayerLoadResult result;
    result.origin = { 7.0, 8.0, 0.0 };
    imf::adoptImagePlacement(result, nullptr);
    QCOMPARE(result.origin[0], 7.0);
}

QTEST_APPLESS_MAIN(TestImageFitMaps)
#include "test_image_fit_maps.moc"
