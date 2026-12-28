#ifndef ISOSURFACELOOK_H
#define ISOSURFACELOOK_H

#include <vtkActor.h>
#include <vtkCellArray.h>
#include <vtkFloatArray.h>
#include <vtkFlyingEdges3D.h>
#include <vtkIdTypeArray.h>
#include <vtkImageData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkSmartPointer.h>

#include <QByteArray>

#include <cstring>

// How the cube's 3-D isosurface is made and lit, as the backend's Remote and VR
// views draw theirs (backend/app/render_session/_scene.py);
// tests/test_iso_surface_look.cpp and backend/tests/test_render_iso_color.py pin
// both to the same picture.
//
// Every surface carries point normals from the data's gradient, so it is smooth
// shaded. Without them each triangle is lit on its own face, and a noisy cube's
// surface comes out much brighter than the Remote one (issue #1113). Geometric
// normals taken from the mesh are not the same thing.
namespace visivo::isolook {

inline constexpr double kColour[3] = { 1.0, 0.5, 1.0 };
// Lit by the renderer's headlight alone, with no ambient part and no highlight
// (VTK's defaults, which the backend keeps).
inline constexpr double kAmbient = 0.0;
inline constexpr double kDiffuse = 1.0;
inline constexpr double kSpecular = 0.0;

// The surface of `image` at `level`, in the image's coordinates.
inline vtkSmartPointer<vtkPolyData> surface(vtkImageData *image, double level)
{
    vtkNew<vtkFlyingEdges3D> filter;
    filter->SetInputData(image);
    filter->SetValue(0, level);
    filter->ComputeNormalsOn();
    filter->ComputeGradientsOff();
    filter->Update();

    auto mesh = vtkSmartPointer<vtkPolyData>::New();
    mesh->ShallowCopy(filter->GetOutput());
    return mesh;
}

// The surface POST /v1/products/isosurface answers with: float32 xyz points, the
// legacy int32 connectivity of triangles, and one normal per point, the backend's
// gradient normals as int8 xyz (component x 127). No normals (an older backend)
// leaves the faces lit one by one. nullptr when the sizes do not match the counts.
inline vtkSmartPointer<vtkPolyData> fromPayload(const QByteArray &pointsData,
                                                const QByteArray &polysData,
                                                const QByteArray &normalsData, int numPoints,
                                                int numPolys)
{
    if (numPoints <= 0 || numPolys <= 0)
        return vtkSmartPointer<vtkPolyData>::New();

    const qsizetype pointsBytes =
            static_cast<qsizetype>(numPoints) * 3 * static_cast<qsizetype>(sizeof(float));
    const qsizetype polysBytes =
            static_cast<qsizetype>(numPolys) * 4 * static_cast<qsizetype>(sizeof(qint32));
    const qsizetype normalsBytes = static_cast<qsizetype>(numPoints) * 3;
    if (pointsData.size() != pointsBytes || polysData.size() != polysBytes
        || (!normalsData.isEmpty() && normalsData.size() != normalsBytes))
        return nullptr;

    vtkNew<vtkFloatArray> pointArray;
    pointArray->SetNumberOfComponents(3);
    pointArray->SetNumberOfTuples(numPoints);
    std::memcpy(pointArray->GetVoidPointer(0), pointsData.constData(),
                static_cast<std::size_t>(pointsBytes));
    vtkNew<vtkPoints> points;
    points->SetData(pointArray);

    const auto *rawPolys = reinterpret_cast<const qint32 *>(polysData.constData());
    vtkNew<vtkIdTypeArray> legacyCells;
    legacyCells->SetNumberOfValues(static_cast<vtkIdType>(numPolys) * 4);
    for (vtkIdType i = 0; i < legacyCells->GetNumberOfValues(); ++i)
        legacyCells->SetValue(i, static_cast<vtkIdType>(rawPolys[i]));
    vtkNew<vtkCellArray> cells;
    cells->ImportLegacyFormat(legacyCells);

    auto mesh = vtkSmartPointer<vtkPolyData>::New();
    mesh->SetPoints(points);
    mesh->SetPolys(cells);
    if (!normalsData.isEmpty()) {
        vtkNew<vtkFloatArray> normals;
        normals->SetName("Normals");
        normals->SetNumberOfComponents(3);
        normals->SetNumberOfTuples(numPoints);
        const auto *raw = reinterpret_cast<const signed char *>(normalsData.constData());
        float *out = normals->GetPointer(0);
        for (qsizetype i = 0; i < normalsBytes; ++i)
            out[i] = static_cast<float>(raw[i]) / 127.0f;
        mesh->GetPointData()->SetNormals(normals);
    }
    mesh->BuildCells();
    mesh->BuildLinks();
    return mesh;
}

// The actor of one surface. `previous` is the property of the surface it
// replaces, which keeps the colour the user picked.
inline vtkSmartPointer<vtkActor> actor(vtkPolyData *mesh, vtkProperty *previous = nullptr)
{
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(mesh);
    mapper->ScalarVisibilityOff();

    auto out = vtkSmartPointer<vtkActor>::New();
    out->SetMapper(mapper);
    vtkProperty *property = out->GetProperty();
    if (previous) {
        property->DeepCopy(previous);
    } else {
        property->SetColor(kColour[0], kColour[1], kColour[2]);
        property->SetAmbient(kAmbient);
        property->SetDiffuse(kDiffuse);
        property->SetSpecular(kSpecular);
    }
    return out;
}

} // namespace visivo::isolook

#endif // ISOSURFACELOOK_H
