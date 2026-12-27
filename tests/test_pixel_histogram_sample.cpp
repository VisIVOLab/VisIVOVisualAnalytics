// The sample both windows hand to the pixel histogram (PixelHistogramWidget::sampleOf): the
// finite values of the displayed image, sorted, thinned by a regular stride beyond about half a
// million pixels. A process of its own: it needs the widget (QtWidgets, QCustomPlot) and the VTK
// image class.

#include "PixelHistogramWidget.h"
#include "qcustomplot.h"

#include <vtkDataArray.h>
#include <vtkImageData.h>
#include <vtkNew.h>
#include <vtkPointData.h>

#include <QTest>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

vtkSmartPointer<vtkImageData> makeImage(int width, int height)
{
    auto image = vtkSmartPointer<vtkImageData>::New();
    image->SetDimensions(width, height, 1);
    image->AllocateScalars(VTK_DOUBLE, 1);
    return image;
}

}   // namespace

class TestPixelHistogramSample : public QObject
{
    Q_OBJECT
private slots:
    void nullImageGivesNothing()
    {
        int stride = 7;
        QVERIFY(PixelHistogramWidget::sampleOf(nullptr, &stride).empty());
        QCOMPARE(stride, 1);
    }

    void aSmallImageIsSortedAndKeepsOnlyFiniteValues()
    {
        auto image = makeImage(3, 2);
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        const double v[6] = { 3.0, nan, -1.0, inf, 2.0, 0.5 };
        for (int i = 0; i < 6; ++i)
            image->SetScalarComponentFromDouble(i % 3, i / 3, 0, 0, v[i]);
        int stride = 0;
        const std::vector<double> values = PixelHistogramWidget::sampleOf(image, &stride);
        QCOMPARE(stride, 1);
        QCOMPARE(values.size(), std::size_t(4));
        QVERIFY(std::is_sorted(values.begin(), values.end()));
        QCOMPARE(values.front(), -1.0);
        QCOMPARE(values.back(), 3.0);
    }

    void aLargeImageIsThinnedByARegularStride()
    {
        // 4 million pixels: a stride of 2 brings it to a million, still every pixel's share.
        auto image = makeImage(2000, 2000);
        image->GetPointData()->GetScalars()->FillComponent(0, 1.5);
        int stride = 0;
        const std::vector<double> values = PixelHistogramWidget::sampleOf(image, &stride);
        QCOMPARE(stride, 2);
        QCOMPARE(values.size(), std::size_t(1000) * 1000);
        QCOMPARE(values.front(), 1.5);
    }

    void theAxisNamesTheUnitOfTheSampleShown()
    {
        PixelHistogramWidget widget({ 0.0, 1.0, 2.0 }, QStringLiteral("Jy/beam"), 0.0, 2.0);
        auto *plot = widget.findChild<QCustomPlot *>();
        QVERIFY(plot);
        QCOMPARE(plot->xAxis->label(), QStringLiteral("Pixel value (Jy/beam)"));
        widget.setSample({ 1.0, 5.0 }, QStringLiteral("Jy/beam km/s"), 1.0, 5.0);
        QCOMPARE(plot->xAxis->label(), QStringLiteral("Pixel value (Jy/beam km/s)"));
        // A constant map has no histogram: the axis must not keep the unit before it (#1099).
        widget.setSample({}, QStringLiteral("km/s"), 0.0, 0.0);
        QCOMPARE(plot->xAxis->label(), QStringLiteral("Pixel value (km/s)"));
    }
};

QTEST_MAIN(TestPixelHistogramSample)
#include "test_pixel_histogram_sample.moc"
