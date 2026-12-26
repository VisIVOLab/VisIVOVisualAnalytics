// test_fit_in_gutter.cpp
// The camera fit the cube's 2-D panes and the image window share keeps the picture inside the
// room its axes leave, at any viewport width (#1068).

#include "CubeViewportGeometry.h"

#include <vtkCamera.h>
#include <vtkNew.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>

#include <QtTest>

class TestFitInGutter : public QObject
{
    Q_OBJECT
private slots:
    void boundsStayClearOfTheAxes_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::newRow("wide") << 1400 << 800;
        QTest::newRow("1280 window, inspector open") << 620 << 640;
        QTest::newRow("narrow") << 380 << 700;
    }

    void boundsStayClearOfTheAxes()
    {
        QFETCH(int, width);
        QFETCH(int, height);
        vtkNew<vtkRenderWindow> window;
        window->SetSize(width, height);
        vtkNew<vtkRenderer> renderer;
        window->AddRenderer(renderer);

        const double bounds[6] = { -0.5, 1023.5, -0.5, 767.5, 0.0, 0.0 };
        const CubeGeom::ImageGutter gutter{ 136.0, 34.0, 58.0, 28.0 };
        CubeGeom::ImageRect area;
        QVERIFY(CubeGeom::fitBoundsInGutter(renderer, bounds, gutter, &area));

        // Where the camera puts the corners of the picture, in pixels.
        auto *camera = renderer->GetActiveCamera();
        const double perUnit = height / (2.0 * camera->GetParallelScale());
        const double *focal = camera->GetFocalPoint();
        const auto x = [&](double world) { return width / 2.0 + (world - focal[0]) * perUnit; };
        const auto y = [&](double world) { return height / 2.0 + (world - focal[1]) * perUnit; };
        QVERIFY(x(bounds[0]) >= gutter.left - 0.5);
        QVERIFY(x(bounds[1]) <= width - gutter.right + 0.5);
        QVERIFY(y(bounds[2]) >= gutter.bottom - 0.5);
        QVERIFY(y(bounds[3]) <= height - gutter.top + 0.5);
    }

    void noBoundsLeavesTheCamera()
    {
        vtkNew<vtkRenderWindow> window;
        window->SetSize(400, 400);
        vtkNew<vtkRenderer> renderer;
        window->AddRenderer(renderer);
        const double empty[6] = { 1.0, -1.0, 1.0, -1.0, 1.0, -1.0 };
        const double before = renderer->GetActiveCamera()->GetParallelScale();
        QVERIFY(!CubeGeom::fitBoundsInGutter(renderer, empty, {}));
        QCOMPARE(renderer->GetActiveCamera()->GetParallelScale(), before);
    }
};

QTEST_GUILESS_MAIN(TestFitInGutter)
#include "test_fit_in_gutter.moc"
