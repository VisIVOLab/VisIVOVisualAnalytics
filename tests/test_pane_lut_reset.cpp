// test_pane_lut_reset.cpp
// Reset on a map pane (#1139): the product's range, map and stretch, not inverted, and said to
// the window so that it draws the pane. Offscreen; a process of its own because Pane2DView
// needs QtWidgets and VTK, which the main suite deliberately does not.

#include "ColorMaps.h"
#include "Pane2DView.h"

#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>

#include <QApplication>
#include <QSignalSpy>
#include <QTest>
#include <QVTKOpenGLNativeWidget.h>

namespace {

vtkSmartPointer<vtkImageData> ramp()
{
    auto img = vtkSmartPointer<vtkImageData>::New();
    img->SetDimensions(8, 8, 1);
    img->AllocateScalars(VTK_FLOAT, 1);
    auto *p = static_cast<float *>(img->GetScalarPointer());
    for (int i = 0; i < 64; ++i)
        p[i] = static_cast<float>(i);
    return img;
}

/// Whether @p lut holds @p map as built, not reversed.
bool isUpright(vtkLookupTable *lut, const char *map, LutScale::Mode mode)
{
    vtkNew<vtkLookupTable> ref;
    const double *range = lut->GetTableRange();
    LutScale::build(ref, map, mode, range[0], range[1], 2.0);
    if (ref->GetNumberOfTableValues() != lut->GetNumberOfTableValues())
        return false;
    for (vtkIdType i = 0; i < ref->GetNumberOfTableValues(); ++i) {
        double a[4], b[4];
        ref->GetTableValue(i, a);
        lut->GetTableValue(i, b);
        for (int c = 0; c < 4; ++c)
            if (a[c] != b[c])
                return false;
    }
    return true;
}

} // namespace

class TestPaneLutReset : public QObject
{
    Q_OBJECT

private slots:
    void reset_clearsInvertAndRestoresTheProduct()
    {
        Pane2DView pane;
        pane.setImageData(ramp(), 0.0, 63.0);
        pane.setColorMap(QStringLiteral("Gray"), LutScale::Mode::Linear, 2.0, false);
        // The user's: another map, inverted, a narrower range.
        pane.applyLut(QStringLiteral("Glow"), LutScale::Mode::Linear, 2.0, /*invert=*/true);
        pane.setRange(10.0, 20.0);
        QVERIFY(!isUpright(pane.lookupTable(), "Glow", LutScale::Mode::Linear));

        QSignalSpy changed(&pane, &Pane2DView::lutChanged);
        pane.resetLut(0.0, 63.0, QStringLiteral("Gray"), LutScale::Mode::Linear, 2.0, false);

        QVERIFY(!pane.invert());
        QCOMPARE(pane.colorMapName(), QStringLiteral("Gray"));
        QCOMPARE(pane.scale(), LutScale::Mode::Linear);
        QCOMPARE(pane.rangeMin(), 0.0);
        QCOMPARE(pane.rangeMax(), 63.0);
        QVERIFY(isUpright(pane.lookupTable(), "Gray", LutScale::Mode::Linear));
        QCOMPARE(changed.count(), 1);
    }

    // The range is already the product's, so setRange draws nothing: the reset still does.
    void reset_atTheProductsRangeStillSaysSo()
    {
        Pane2DView pane;
        pane.setImageData(ramp(), 0.0, 63.0);
        pane.setColorMap(QStringLiteral("Gray"), LutScale::Mode::Linear, 2.0, false);
        pane.setInvert(true);

        QSignalSpy changed(&pane, &Pane2DView::lutChanged);
        QSignalSpy table(&pane, &Pane2DView::tableChanged);
        QSignalSpy range(&pane, &Pane2DView::rangeChanged);
        const vtkMTimeType before = pane.lookupTable()->GetMTime();
        pane.resetLut(0.0, 63.0, QStringLiteral("Gray"), LutScale::Mode::Linear, 2.0, false);

        QCOMPARE(range.count(), 0);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(table.count(), 1);   // an open editor binds again once, on the reset state
        QVERIFY(pane.lookupTable()->GetMTime() > before);
        QVERIFY(!pane.invert());
        QVERIFY(isUpright(pane.lookupTable(), "Gray", LutScale::Mode::Linear));
    }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    TestPaneLutReset test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_pane_lut_reset.moc"
