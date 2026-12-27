// The cube's isosurface, Local and Remote (issue #1113): the surface made and
// lit by vtk/IsoSurfaceLook.h (from the image, and from the mesh the backend
// sends) is drawn offscreen and its mean colour compared
// with the number backend/tests/test_render_iso_color.py pins the Remote
// session to. Both draw the same cube, level, camera and size.
//
// Skipped, with a message, when no GL context can be made (a CI box with no
// display).

#include "vtk/IsoSurfaceLook.h"

#include <vtkCamera.h>
#include <vtkDataArray.h>
#include <vtkIdList.h>
#include <vtkPointData.h>
#include <vtkNew.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkUnsignedCharArray.h>

#include <QGuiApplication>
#include <QtTest>

#include <array>
#include <cmath>

namespace {

// A blob with structure a few voxels across, as noise is: smooth and faceted
// normals light it very differently. The same formula as the Python test's.
vtkSmartPointer<vtkImageData> cube()
{
    constexpr int n = 48;
    auto image = vtkSmartPointer<vtkImageData>::New();
    image->SetDimensions(n, n, n);
    image->AllocateScalars(VTK_FLOAT, 1);
    auto *value = static_cast<float *>(image->GetScalarPointer());
    for (int k = 0; k < n; ++k) {
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const double x = i - 23.5, y = j - 23.5, z = k - 23.5;
                *value++ = static_cast<float>(
                        std::exp(-(x * x + y * y + z * z) / 162.0)
                        + 0.15 * std::sin(2.1 * i) * std::sin(2.3 * j) * std::sin(2.7 * k));
            }
        }
    }
    return image;
}

// A mesh as POST /v1/products/isosurface sends it, once decompressed
// (backend/app/compute/pv_iso.py): float32 points, the int32 legacy triangles
// and the normals as int8.
struct Payload
{
    QByteArray points, polys, normals;
    int numPoints = 0;
    int numPolys = 0;
};

Payload payload(vtkPolyData *mesh)
{
    Payload out;
    out.numPoints = static_cast<int>(mesh->GetNumberOfPoints());
    out.numPolys = static_cast<int>(mesh->GetNumberOfPolys());
    vtkDataArray *normals = mesh->GetPointData()->GetNormals();
    for (vtkIdType i = 0; i < out.numPoints; ++i) {
        double p[3], n[3];
        mesh->GetPoint(i, p);
        normals->GetTuple(i, n);
        for (int c = 0; c < 3; ++c) {
            const float x = static_cast<float>(p[c]);
            out.points.append(reinterpret_cast<const char *>(&x), sizeof(x));
            out.normals.append(static_cast<char>(std::lrint(n[c] * 127.0)));
        }
    }
    vtkNew<vtkIdList> ids;
    for (vtkIdType cell = 0; cell < out.numPolys; ++cell) {
        mesh->GetCellPoints(cell, ids);
        const qint32 row[4] = { 3, static_cast<qint32>(ids->GetId(0)),
                                static_cast<qint32>(ids->GetId(1)),
                                static_cast<qint32>(ids->GetId(2)) };
        out.polys.append(reinterpret_cast<const char *>(row), sizeof(row));
    }
    return out;
}

} // namespace

class TestIsoSurfaceLook : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theSurfaceHasPointNormalsAndNoHighlight()
    {
        const auto mesh = visivo::isolook::surface(cube(), 0.2);
        QVERIFY(mesh->GetNumberOfPolys() > 0);
        QVERIFY(mesh->GetPointData()->GetNormals());
        QCOMPARE(mesh->GetPointData()->GetNormals()->GetNumberOfTuples(), mesh->GetNumberOfPoints());
        const auto actor = visivo::isolook::actor(mesh);
        double rgb[3];
        actor->GetProperty()->GetColor(rgb);
        QCOMPARE(rgb[0], 1.0);
        QCOMPARE(rgb[1], 0.5);
        QCOMPARE(rgb[2], 1.0);
        QCOMPARE(actor->GetProperty()->GetAmbient(), 0.0);
        QCOMPARE(actor->GetProperty()->GetDiffuse(), 1.0);
        QCOMPARE(actor->GetProperty()->GetSpecular(), 0.0);
    }

    void theMeshTheBackendSendsKeepsItsNormals()
    {
        const Payload sent = payload(visivo::isolook::surface(cube(), 0.2));
        const auto mesh = visivo::isolook::fromPayload(sent.points, sent.polys, sent.normals,
                                                       sent.numPoints, sent.numPolys);
        QVERIFY(mesh);
        QCOMPARE(mesh->GetNumberOfPolys(), sent.numPolys);
        vtkDataArray *normals = mesh->GetPointData()->GetNormals();
        QVERIFY(normals);
        QCOMPARE(normals->GetNumberOfTuples(), sent.numPoints);
        // An older backend sends none: the mesh is still drawn.
        const auto bare = visivo::isolook::fromPayload(sent.points, sent.polys, QByteArray(),
                                                       sent.numPoints, sent.numPolys);
        QVERIFY(bare && !bare->GetPointData()->GetNormals());
        // Sizes that do not match the counts are refused.
        QVERIFY(!visivo::isolook::fromPayload(sent.points, sent.polys, sent.normals.chopped(3),
                                              sent.numPoints, sent.numPolys));
    }

    void theSurfaceIsDrawnAsTheRemoteViewDrawsIt_data()
    {
        QTest::addColumn<bool>("fromBackend");
        QTest::newRow("made by the desktop") << false;
        QTest::newRow("mesh sent by the backend") << true;
    }

    void theSurfaceIsDrawnAsTheRemoteViewDrawsIt()
    {
        QFETCH(bool, fromBackend);
        vtkNew<vtkRenderWindow> window;
        window->SetOffScreenRendering(1);
        window->SetMultiSamples(0);
        window->SetSize(400, 400);
        vtkNew<vtkRenderer> renderer;
        renderer->SetBackground(0.0, 0.0, 0.0157);
        window->AddRenderer(renderer);
        if (window->SupportsOpenGL() == 0)
            QSKIP("SKIP: no OpenGL context");
        auto mesh = visivo::isolook::surface(cube(), 0.2);
        if (fromBackend) {
            const Payload sent = payload(mesh);
            mesh = visivo::isolook::fromPayload(sent.points, sent.polys, sent.normals,
                                                sent.numPoints, sent.numPolys);
        }
        renderer->AddActor(visivo::isolook::actor(mesh));
        vtkCamera *camera = renderer->GetActiveCamera();
        camera->SetPosition(23.5, 23.5, 173.5);
        camera->SetFocalPoint(23.5, 23.5, 23.5);
        camera->SetViewUp(0.0, 1.0, 0.0);
        camera->SetViewAngle(30.0);
        renderer->ResetCameraClippingRange();
        window->Render();

        vtkNew<vtkUnsignedCharArray> pixels;
        window->GetPixelData(0, 0, 399, 399, 1, pixels);
        std::array<double, 3> sum{};
        int count = 0;
        for (vtkIdType i = 0; i < pixels->GetNumberOfTuples(); ++i) {
            const unsigned char *p = pixels->GetPointer(3 * i);
            if (p[0] + p[1] + p[2] <= 40)   // the background
                continue;
            for (int c = 0; c < 3; ++c)
                sum[c] += p[c];
            ++count;
        }
        QVERIFY(count > 10000);
        for (double &channel : sum)
            channel /= count;
        qInfo("mean surface colour (%.1f, %.1f, %.1f) over %d pixels", sum[0], sum[1], sum[2],
              count);
        const std::array<double, 3> expected{ 163.9, 81.9, 163.9 };   // PINNED in both tests
        for (int c = 0; c < 3; ++c)
            QVERIFY2(std::abs(sum[c] - expected[c]) < 4.0, "not the pinned surface colour");
    }
};

QTEST_MAIN(TestIsoSurfaceLook)
#include "test_iso_surface_look.moc"
