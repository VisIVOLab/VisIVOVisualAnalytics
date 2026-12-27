// test_fit_in_gutter.cpp
// The camera fit the cube's 2-D panes and the image window share keeps the picture inside the
// room its axes leave, at any viewport width (#1068).

#include "CubeViewportGeometry.h"

#include <vtkCamera.h>
#include <vtkImageData.h>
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

    void aResizeRefitsOnlyAViewTheUserLeftAlone()   // #1085
    {
        vtkNew<vtkRenderWindow> window;
        window->SetSize(1000, 600);
        vtkNew<vtkRenderer> renderer;
        window->AddRenderer(renderer);
        vtkNew<vtkImageData> image;
        image->SetDimensions(200, 200, 1);
        const CubeGeom::ImageGutter gutter{ 100.0, 40.0, 50.0, 20.0 };
        CubeGeom::FittedView fitted;
        auto *camera = renderer->GetActiveCamera();
        const auto layout = [&] {
            return CubeGeom::fitImageInGutterUnlessZoomed(renderer, image, gutter, nullptr, fitted);
        };
        QVERIFY(layout());
        const double whole = camera->GetParallelScale();

        window->SetSize(1000, 300);   // untouched: framed again
        QVERIFY(layout());
        QVERIFY(camera->GetParallelScale() != whole);

        camera->SetParallelScale(camera->GetParallelScale() / 2.0);   // the wheel
        const double zoomed = camera->GetParallelScale();
        window->SetSize(600, 300);   // the Inspector opens
        CubeGeom::ImageRect area;
        QVERIFY(CubeGeom::fitImageInGutterUnlessZoomed(renderer, image, gutter, nullptr, fitted,
                                                       &area));
        QCOMPARE(camera->GetParallelScale(), zoomed);
        QVERIFY(area.valid);
        QVERIFY(layout());   // and again: still the user's view
        QCOMPARE(camera->GetParallelScale(), zoomed);

        image->SetDimensions(300, 200, 1);   // another picture is framed whole
        QVERIFY(layout());
        QVERIFY(camera->GetParallelScale() != zoomed);

        camera->SetParallelScale(1.0);
        fitted.forget();   // "r"
        QVERIFY(layout());
        QVERIFY(camera->GetParallelScale() > 1.0);
    }

    void aLoadedCubeIsFramedAsAReset_data()   // #1081
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::newRow("wide pane") << 900 << 750;
        QTest::newRow("tall pane") << 400 << 750;
    }

    void aLoadedCubeIsFramedAsAReset()
    {
        QFETCH(int, width);
        QFETCH(int, height);
        double bounds[6] = { 0.0, 255.0, 0.0, 255.0, 0.0, 127.0 };
        constexpr int strip = 48;
        const auto distance = [](vtkRenderer *r) { return r->GetActiveCamera()->GetDistance(); };

        // "r": VTK's reset of the whole window, then the pane's shape and strip.
        vtkNew<vtkRenderWindow> window;
        window->SetSize(width, height);
        vtkNew<vtkRenderer> reset;
        window->AddRenderer(reset);
        reset->ResetCamera(bounds);
        visivo::framing::ViewShape shape{ double(width) / height, 0.0 };
        CubeGeom::reframeForPaneShape(reset, shape, width, height, strip);

        // A load into a camera that had fitted a one-voxel placeholder.
        vtkNew<vtkRenderWindow> window2;
        window2->SetSize(width, height);
        vtkNew<vtkRenderer> load;
        window2->AddRenderer(load);
        load->ResetCamera(0.0, 1.0, 0.0, 1.0, 0.0, 1.0);
        CubeGeom::refitCubeCamera(load, bounds, shape, /*whole=*/true);
        QVERIFY(std::abs(distance(load) - distance(reset)) < 1e-6 * distance(reset));

        // Later loads keep a camera standing further out, and bring a closer one back.
        load->GetActiveCamera()->Dolly(0.5);
        const double far = distance(load);
        CubeGeom::refitCubeCamera(load, bounds, shape, /*whole=*/false);
        QVERIFY(std::abs(distance(load) - far) < 1e-6 * far);
        load->GetActiveCamera()->Dolly(8.0);
        CubeGeom::refitCubeCamera(load, bounds, shape, /*whole=*/false);
        QVERIFY(std::abs(distance(load) - distance(reset)) < 1e-6 * distance(reset));
    }
};

QTEST_GUILESS_MAIN(TestFitInGutter)
#include "test_fit_in_gutter.moc"
