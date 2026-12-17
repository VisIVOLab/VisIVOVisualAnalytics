// test_region_fill.cpp
// The selected region's light fill (issue #960): a concave polygon's fill must
// follow its outline, not its convex hull. The test runs the real
// RegionListOverlay (no window, no GL: the fill is plain polygon data) and
// reads the triangles its fill actor would draw (RegionFill.h). A process of its own: it needs
// VTK, which VisIVOTests does not link.

#include "CubeWcsUtil.h"
#include "RegionListOverlay.h"
#include "RegionModel.h"

#include <QtTest/QtTest>

#include <vtkActor.h>
#include <vtkActorCollection.h>
#include <vtkAlgorithm.h>
#include <vtkCellArray.h>
#include <vtkMapper.h>
#include <vtkNew.h>
#include <vtkPolyData.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkTriangle.h>

#include <array>
#include <cmath>
#include <vector>

namespace reg = visivo::regions;

// The overlay's labels take the UI font from CubeWcsUtil, which needs libwcs;
// the fill does not, so the test supplies a no-op instead of linking it.
void CubeWcs::applyOverlayFont(vtkTextProperty *) {}

namespace {

double shoelace(const std::vector<reg::Vec2> &p)
{
    double a = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const auto &u = p[i];
        const auto &v = p[(i + 1) % p.size()];
        a += u[0] * v[1] - v[0] * u[1];
    }
    return std::abs(a) / 2.0;
}

/// Area of the triangles the overlay's fill actor draws, and how many there are.
struct Filled
{
    double area{ 0.0 };
    vtkIdType triangles{ 0 };
};

Filled filledBy(const std::vector<reg::Vec2> &poly, bool selected = true)
{
    reg::RegionList list;
    reg::Region r;
    r.shape = reg::Shape::Polygon;
    r.points = poly;
    const int id = list.add(r);
    if (selected)
        list.select(id);
    else
        list.select(-1);

    vtkNew<vtkRenderer> renderer;
    RegionListOverlay overlay;
    overlay.attach(renderer);
    overlay.update(list, 0.0, [](const reg::Vec2 &p) { return std::array<double, 3>{ p[0], p[1], 0.0 }; });

    // The fill is the one actor with the light opacity.
    vtkActor *fill = nullptr;
    vtkActorCollection *actors = renderer->GetActors();
    actors->InitTraversal();
    while (vtkActor *a = actors->GetNextActor())
        if (a->GetProperty()->GetOpacity() < 1.0)
            fill = a;
    Filled out;
    if (!fill || !fill->GetVisibility())
        return out;
    vtkAlgorithm *source = fill->GetMapper()->GetInputAlgorithm();
    source->Update();
    auto *tris = vtkPolyData::SafeDownCast(source->GetOutputDataObject(0));
    if (!tris)
        return out;
    vtkCellArray *polys = tris->GetPolys();
    vtkIdType n = 0;
    const vtkIdType *ids = nullptr;
    polys->InitTraversal();
    while (polys->GetNextCell(n, ids)) {
        if (n != 3)
            continue;
        double p[3][3];
        for (int i = 0; i < 3; ++i)
            tris->GetPoint(ids[i], p[i]);
        out.area += vtkTriangle::TriangleArea(p[0], p[1], p[2]);
        ++out.triangles;
    }
    return out;
}

}   // namespace

class TestRegionFill : public QObject
{
    Q_OBJECT
private slots:
    void aConcavePolygonIsFilledOnlyInsideItsOutline();
    void theFillFollowsAnyVertexOrderOrStart();
    void aConvexPolygonIsFilledWhole();
    void anUnselectedRegionHasNoFill();
    void aNotchedPolygonOnAnImageGridIsFilledInside();
    void theFillIsRebuiltWhenTheSelectionMoves();
    void anOutlineTheOldTriangulatorOverFilledIsFilledExactly();
    void anAnnulusIsFilledBetweenItsRings();
};

void TestRegionFill::aConcavePolygonIsFilledOnlyInsideItsOutline()
{
    // Top, bottom-left, the notch, bottom-right: the hull is a triangle of 50.
    const std::vector<reg::Vec2> poly{ { 5, 10 }, { 0, 0 }, { 5, 4 }, { 10, 0 } };
    QCOMPARE(shoelace(poly), 30.0);
    const Filled f = filledBy(poly);
    QVERIFY(f.triangles >= 2);
    QCOMPARE(f.area, 30.0);
}

void TestRegionFill::theFillFollowsAnyVertexOrderOrStart()
{
    std::vector<reg::Vec2> poly{ { 5, 10 }, { 0, 0 }, { 5, 4 }, { 10, 0 } };
    for (int rot = 0; rot < 4; ++rot) {
        std::rotate(poly.begin(), poly.begin() + 1, poly.end());
        QCOMPARE(filledBy(poly).area, 30.0);
        auto rev = poly;
        std::reverse(rev.begin(), rev.end());
        QCOMPARE(filledBy(rev).area, 30.0);
    }
}

void TestRegionFill::aConvexPolygonIsFilledWhole()
{
    const std::vector<reg::Vec2> sq{ { 0, 0 }, { 4, 0 }, { 4, 3 }, { 0, 3 } };
    QCOMPARE(filledBy(sq).area, 12.0);
}

void TestRegionFill::anUnselectedRegionHasNoFill()
{
    const std::vector<reg::Vec2> sq{ { 0, 0 }, { 4, 0 }, { 4, 3 }, { 0, 3 } };
    QCOMPARE(filledBy(sq, false).triangles, vtkIdType(0));
}

void TestRegionFill::aNotchedPolygonOnAnImageGridIsFilledInside()
{
    // A U shape in pixel units, with a deep slot (a hull of 400, a polygon of 250).
    const std::vector<reg::Vec2> u{ { 100, 100 }, { 120, 100 }, { 120, 110 }, { 110, 110 }, { 110, 115 },
                                    { 120, 115 }, { 120, 120 }, { 100, 120 } };
    const Filled f = filledBy(u);
    QVERIFY(std::abs(f.area - shoelace(u)) < 1e-9);
}

void TestRegionFill::theFillIsRebuiltWhenTheSelectionMoves()
{
    // One overlay, as the window has: a circle, then the notched polygon, then
    // the polygon moved, each update over the previous one.
    reg::RegionList list;
    reg::Region circle;
    circle.shape = reg::Shape::Circle;
    circle.center = { 50, 50 };
    circle.radius = 10;
    const int c = list.add(circle);
    reg::Region poly;
    poly.shape = reg::Shape::Polygon;
    poly.points = { { 5, 10 }, { 0, 0 }, { 5, 4 }, { 10, 0 } };
    const int p = list.add(poly);

    vtkNew<vtkRenderer> renderer;
    RegionListOverlay overlay;
    overlay.attach(renderer);
    const auto fillArea = [&] {
        vtkActorCollection *actors = renderer->GetActors();
        actors->InitTraversal();
        double area = -1.0;
        while (vtkActor *a = actors->GetNextActor()) {
            if (a->GetProperty()->GetOpacity() >= 1.0 || !a->GetVisibility())
                continue;
            vtkAlgorithm *src = a->GetMapper()->GetInputAlgorithm();
            src->Update();
            auto *t = vtkPolyData::SafeDownCast(src->GetOutputDataObject(0));
            area = 0.0;
            vtkCellArray *polys = t->GetPolys();
            vtkIdType n = 0;
            const vtkIdType *ids = nullptr;
            polys->InitTraversal();
            while (polys->GetNextCell(n, ids)) {
                double q[3][3];
                for (int i = 0; i < 3; ++i)
                    t->GetPoint(ids[i], q[i]);
                area += vtkTriangle::TriangleArea(q[0], q[1], q[2]);
            }
        }
        return area;
    };
    const auto toWorld = [](const reg::Vec2 &v) { return std::array<double, 3>{ v[0], v[1], 0.0 }; };
    list.select(c);
    overlay.update(list, 0.0, toWorld);
    QVERIFY(fillArea() > 300.0);
    list.select(p);
    overlay.update(list, 0.0, toWorld);
    QCOMPARE(fillArea(), 30.0);
    overlay.update(list, 0.0, toWorld);
    QCOMPARE(fillArea(), 30.0);
}

void TestRegionFill::anOutlineTheOldTriangulatorOverFilledIsFilledExactly()
{
    // vtkContourTriangulator cut a triangle across this notch: 5351 filled for 4231.
    const std::vector<reg::Vec2> poly{ { 223, 1016 }, { 165, 1024 }, { 175, 984 },
                                       { 137, 922 },  { 130, 954 },  { 110, 1038 } };
    QVERIFY(std::abs(filledBy(poly).area - shoelace(poly)) < 1e-9);
}

void TestRegionFill::anAnnulusIsFilledBetweenItsRings()
{
    reg::RegionList list;
    reg::Region r;
    r.shape = reg::Shape::Annulus;
    r.center = { 40, 40 };
    r.radii = { 5, 15 };
    list.select(list.add(r));
    vtkNew<vtkRenderer> renderer;
    RegionListOverlay overlay;
    overlay.attach(renderer);
    overlay.update(list, 0.0);
    // The ring of two 96-gons.
    const double k = 0.5 * 96 * std::sin(2.0 * M_PI / 96);
    const double expected = k * (15.0 * 15.0 - 5.0 * 5.0);
    vtkActorCollection *actors = renderer->GetActors();
    actors->InitTraversal();
    double area = -1.0;
    while (vtkActor *a = actors->GetNextActor()) {
        if (a->GetProperty()->GetOpacity() >= 1.0 || !a->GetVisibility())
            continue;
        vtkAlgorithm *src = a->GetMapper()->GetInputAlgorithm();
        src->Update();
        auto *t = vtkPolyData::SafeDownCast(src->GetOutputDataObject(0));
        area = 0.0;
        vtkIdType n = 0;
        const vtkIdType *ids = nullptr;
        t->GetPolys()->InitTraversal();
        while (t->GetPolys()->GetNextCell(n, ids)) {
            double q[3][3];
            for (int i = 0; i < 3; ++i)
                t->GetPoint(ids[i], q[i]);
            area += vtkTriangle::TriangleArea(q[0], q[1], q[2]);
        }
    }
    // VTK points are single precision: the ring is exact to a few millionths.
    QVERIFY(std::abs(area - expected) < 1e-5 * expected);
}

QTEST_GUILESS_MAIN(TestRegionFill)
#include "test_region_fill.moc"
