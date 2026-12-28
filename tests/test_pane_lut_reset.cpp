// test_pane_lut_reset.cpp
// Reset on a map pane (#1139): the product's range, map and stretch, not inverted, and said to
// the window so that it draws the pane. The stretch is the one the product was registered with,
// whatever was chosen on the pane since. Offscreen; a process of its own because Pane2DView
// needs QtWidgets and VTK, which the main suite deliberately does not.

#include "ColorMaps.h"
#include "Pane2DView.h"
#include "SourceText.h"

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

    // The pane was put in Log and the product is Linear from zero: the reset ends on Linear
    // over the product's range, not over the floor Log had put in the place of its Min.
    void reset_leavesAStretchChosenOnThePane()
    {
        Pane2DView pane;
        pane.setImageData(ramp(), 0.0, 63.0);
        pane.setColorMap(QStringLiteral("Gray"), LutScale::Mode::Linear, 2.0, false);
        pane.setScale(LutScale::Mode::Log);
        QCOMPARE(pane.scale(), LutScale::Mode::Log);
        QVERIFY(pane.rangeMin() > 0.0);

        QSignalSpy changed(&pane, &Pane2DView::lutChanged);
        pane.resetLut(0.0, 63.0, QStringLiteral("Gray"), LutScale::Mode::Linear, 2.0, false);

        QCOMPARE(pane.scale(), LutScale::Mode::Linear);
        QCOMPARE(pane.rangeMin(), 0.0);
        QCOMPARE(pane.rangeMax(), 63.0);
        QVERIFY(isUpright(pane.lookupTable(), "Gray", LutScale::Mode::Linear));
        QCOMPARE(changed.count(), 1);
    }

    // A product registered in Log, put in Linear on the pane: the reset ends where a mount of
    // the product does, on Log from the floor the data gives.
    void reset_intoLogEndsAsAMountDoes()
    {
        Pane2DView mounted;
        mounted.setImageData(ramp(), 0.0, 63.0, LutScale::Mode::Log);
        mounted.setColorMap(QStringLiteral("Gray"), LutScale::Mode::Log, 2.0, false);
        QCOMPARE(mounted.scale(), LutScale::Mode::Log);

        Pane2DView pane;
        pane.setImageData(ramp(), 0.0, 63.0, LutScale::Mode::Log);
        pane.setColorMap(QStringLiteral("Gray"), LutScale::Mode::Log, 2.0, false);
        pane.setScale(LutScale::Mode::Linear);
        pane.setRange(10.0, 20.0);

        pane.resetLut(0.0, 63.0, QStringLiteral("Gray"), LutScale::Mode::Log, 2.0, false);

        QCOMPARE(pane.scale(), LutScale::Mode::Log);
        QCOMPARE(pane.rangeMin(), mounted.rangeMin());
        QCOMPARE(pane.rangeMax(), mounted.rangeMax());
        QVERIFY(isUpright(pane.lookupTable(), "Gray", LutScale::Mode::Log));
    }

    // The window is not built here (it needs the whole app), so its Reset is read. A product's
    // scaleMode and gamma follow the stretch last chosen on a pane (#404); what Reset passes
    // is the stretch the product was registered with.
    void windowResetsToTheRegisteredStretch()
    {
        const QString body = visivo::test::functionBody(
                QStringLiteral("src/gui/vtkWindowCube.cpp"),
                QStringLiteral("void vtkWindowCube::resetActiveDisplayLut()"));
        QVERIFY2(!body.isEmpty(), "resetActiveDisplayLut not found");
        QVERIFY(body.contains(QStringLiteral("p.defaultScaleMode")));
        QVERIFY(body.contains(QStringLiteral("p.defaultGamma")));
        QVERIFY(!body.contains(QStringLiteral("p.scaleMode")));
        QVERIFY(!body.contains(QStringLiteral("p.gamma")));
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
