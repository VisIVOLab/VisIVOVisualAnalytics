// test_region_fill_mesh.cpp
// The fill of a region (issue #960): the triangles must cover exactly the area
// inside the outline, whatever its shape. The old fill, vtkContourTriangulator,
// could shade a notch of a concave polygon, and the hull around it.

#include "TestRegionFillMesh.h"

#include "RegionFill.h"
#include "RegionModel.h"

#include <QtTest/QtTest>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace reg = visivo::regions;
using Loop = std::vector<reg::Vec2>;

namespace {

double areaOf(const Loop &p)
{
    double a = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const auto &u = p[i];
        const auto &v = p[(i + 1) % p.size()];
        a += u[0] * v[1] - v[0] * u[1];
    }
    return std::abs(a) / 2.0;
}

bool insideLoop(const Loop &p, const reg::Vec2 &q)
{
    bool in = false;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if ((p[i][1] > q[1]) != (p[j][1] > q[1])
            && q[0] < (p[j][0] - p[i][0]) * (q[1] - p[i][1]) / (p[j][1] - p[i][1]) + p[i][0])
            in = !in;
    return in;
}

double cross(const reg::Vec2 &o, const reg::Vec2 &a, const reg::Vec2 &b)
{
    return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
}

/// No two edges cross, no vertex repeats or lies on another edge.
bool isSimple(const Loop &v)
{
    const std::size_t n = v.size();
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = i + 1; j < n; ++j) {
            if (v[i] == v[j])
                return false;
            if (j == i + 1 || (i == 0 && j == n - 1))
                continue;
            const auto &a = v[i], &b = v[(i + 1) % n], &c = v[j], &d = v[(j + 1) % n];
            if (cross(a, b, c) * cross(a, b, d) < 0 && cross(c, d, a) * cross(c, d, b) < 0)
                return false;
        }
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) {
            const std::size_t k = (j + 1) % n;
            if (j == i || k == i)
                continue;
            const auto &a = v[j], &b = v[k], &p = v[i];
            if (cross(a, b, p) == 0 && p[0] >= std::min(a[0], b[0]) && p[0] <= std::max(a[0], b[0])
                && p[1] >= std::min(a[1], b[1]) && p[1] <= std::max(a[1], b[1]))
                return false;
        }
    return true;
}

Loop circle(double r, int n)
{
    Loop c;
    for (int i = 0; i < n; ++i) {
        const double t = 2.0 * M_PI * i / n;
        c.push_back({ r * std::cos(t), r * std::sin(t) });
    }
    return c;
}

}   // namespace

void TestRegionFillMesh::aNotchIsNotFilled()
{
    // Top, bottom-left, the notch, bottom-right: the polygon is 30, its hull 50.
    const Loop poly{ { 5, 10 }, { 0, 0 }, { 5, 4 }, { 10, 0 } };
    const auto mesh = reg::triangulateFill({ poly });
    QCOMPARE(mesh.triangles.size(), std::size_t(2));
    QCOMPARE(mesh.area(), 30.0);
    // A point of the notch (inside the hull, outside the polygon) is in no triangle.
    const reg::Vec2 notch{ 5, 2 };
    QVERIFY(!insideLoop(poly, notch));
    for (const auto &t : mesh.triangles) {
        const auto &a = mesh.points[std::size_t(t[0])], &b = mesh.points[std::size_t(t[1])],
                   &c = mesh.points[std::size_t(t[2])];
        const bool in = cross(a, b, notch) >= 0 && cross(b, c, notch) >= 0 && cross(c, a, notch) >= 0;
        QVERIFY(!in);
    }
}

void TestRegionFillMesh::theFillDoesNotDependOnStartOrDirection()
{
    Loop poly{ { 5, 10 }, { 0, 0 }, { 5, 4 }, { 10, 0 } };
    for (int rot = 0; rot < 4; ++rot) {
        std::rotate(poly.begin(), poly.begin() + 1, poly.end());
        QCOMPARE(reg::triangulateFill({ poly }).area(), 30.0);
        Loop rev(poly.rbegin(), poly.rend());
        QCOMPARE(reg::triangulateFill({ rev }).area(), 30.0);
    }
}

void TestRegionFillMesh::aRepeatedClosingVertexChangesNothing()
{
    Loop poly{ { 5, 10 }, { 0, 0 }, { 5, 4 }, { 10, 0 }, { 5, 10 } };
    QCOMPARE(reg::triangulateFill({ poly }).area(), 30.0);
    poly = { { 5, 10 }, { 0, 0 }, { 5, 4 }, { 5, 4 }, { 10, 0 } };
    QCOMPARE(reg::triangulateFill({ poly }).area(), 30.0);
}

void TestRegionFillMesh::anOutlineVtkContourTriangulatorOverFilledIsFilledExactly()
{
    // A simple six-vertex outline of 4231 on which vtkContourTriangulator cut a
    // triangle of 4526 across the notch (the fill was 5351).
    const Loop poly{ { 223, 1016 }, { 165, 1024 }, { 175, 984 }, { 137, 922 }, { 130, 954 }, { 110, 1038 } };
    QVERIFY(isSimple(poly));
    QCOMPARE(areaOf(poly), 4231.0);
    QCOMPARE(reg::triangulateFill({ poly }).area(), 4231.0);
}

void TestRegionFillMesh::everyTriangleLiesInsideTheOutline()
{
    // A comb: three teeth and the gaps between them.
    const Loop comb{ { 0, 0 }, { 9, 0 }, { 9, 6 }, { 7, 6 }, { 7, 2 }, { 6, 2 }, { 6, 6 }, { 4, 6 },
                     { 4, 2 }, { 3, 2 }, { 3, 6 }, { 0, 6 } };
    QVERIFY(isSimple(comb));
    const auto mesh = reg::triangulateFill({ comb });
    QVERIFY(std::abs(mesh.area() - areaOf(comb)) < 1e-9);
    for (const auto &t : mesh.triangles) {
        const auto &a = mesh.points[std::size_t(t[0])], &b = mesh.points[std::size_t(t[1])],
                   &c = mesh.points[std::size_t(t[2])];
        QVERIFY(cross(a, b, c) > 0.0);   // counter-clockwise, with area
        const reg::Vec2 centroid{ (a[0] + b[0] + c[0]) / 3.0, (a[1] + b[1] + c[1]) / 3.0 };
        QVERIFY(insideLoop(comb, centroid));
    }
}

void TestRegionFillMesh::randomSimplePolygonsAreFilledExactly()
{
    std::mt19937 gen(960);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    int checked = 0;
    for (int it = 0; it < 6000; ++it) {
        const int n = 3 + int(gen() % 12);
        const double cx = u(gen) * 3000.0, cy = u(gen) * 3000.0, scale = std::pow(10.0, 0.5 + u(gen) * 2.5);
        Loop v;
        for (int i = 0; i < n; ++i)
            v.push_back({ std::round(cx + (u(gen) * 2 - 1) * scale), std::round(cy + (u(gen) * 2 - 1) * scale) });
        if (!isSimple(v) || areaOf(v) < 1.0)
            continue;
        ++checked;
        const double filled = reg::triangulateFill({ v }).area();
        if (std::abs(filled - areaOf(v)) > 1e-9 * areaOf(v)) {
            QFAIL(qPrintable(QStringLiteral("polygon %1: filled %2, area %3").arg(it).arg(filled).arg(areaOf(v))));
        }
    }
    QVERIFY(checked > 500);
}

void TestRegionFillMesh::collinearAndRepeatedVerticesChangeNothing()
{
    std::mt19937 gen(961);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    int checked = 0;
    for (int it = 0; it < 4000; ++it) {
        const int n = 3 + int(gen() % 8);
        Loop v;
        for (int i = 0; i < n; ++i)
            v.push_back({ std::round(u(gen) * 60.0), std::round(u(gen) * 60.0) });
        if (!isSimple(v) || areaOf(v) < 1.0)
            continue;
        // Every edge gets a vertex at its middle (collinear, exact in double), some vertices are repeated, and the first closes the loop.
        Loop w;
        for (std::size_t i = 0; i < v.size(); ++i) {
            const auto &a = v[i], &b = v[(i + 1) % v.size()];
            w.push_back(a);
            if (gen() % 2)
                w.push_back(a);
            if (gen() % 2)
                w.push_back({ (a[0] + b[0]) / 2.0, (a[1] + b[1]) / 2.0 });
        }
        if (gen() % 2)
            w.push_back(w.front());
        ++checked;
        const double filled = reg::triangulateFill({ w }).area();
        if (std::abs(filled - areaOf(v)) > 1e-9 * areaOf(v))
            QFAIL(qPrintable(QStringLiteral("polygon %1: filled %2, area %3").arg(it).arg(filled).arg(areaOf(v))));
    }
    QVERIFY(checked > 300);
}

void TestRegionFillMesh::aSelfIntersectingOutlineEndsWithoutAnAreaClaim()
{
    // A bow-tie, and random scribbles: the call must come back with valid indices.
    const auto sound = [](const reg::FillMesh &m) {
        for (const auto &t : m.triangles)
            for (int k : t)
                if (k < 0 || std::size_t(k) >= m.points.size())
                    return false;
        return true;
    };
    QVERIFY(sound(reg::triangulateFill({ { { 0, 0 }, { 10, 10 }, { 10, 0 }, { 0, 10 } } })));
    std::mt19937 gen(962);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    for (int it = 0; it < 500; ++it) {
        Loop v;
        const int n = 3 + int(gen() % 14);
        for (int i = 0; i < n; ++i)
            v.push_back({ std::round(u(gen) * 20.0), std::round(u(gen) * 20.0) });
        QVERIFY(sound(reg::triangulateFill({ v })));
        QVERIFY(sound(reg::triangulateFill({ v, circle(3.0, 12) })));
    }
}

void TestRegionFillMesh::aCrossingOutlineIsNotFilled()
{
    // A bow-tie, a pentagram and a loop pinched at a vertex have no inside the ear clipping can
    // follow: no fill (the outline is still drawn) rather than shading outside it (#1016).
    QVERIFY(reg::triangulateFill({ { { 0, 0 }, { 10, 10 }, { 10, 0 }, { 0, 10 } } }).triangles.empty());
    QVERIFY(reg::triangulateFill({ { { 5, 10 }, { 8, 1 }, { 0, 7 }, { 10, 7 }, { 2, 1 } } }).triangles.empty());
    QVERIFY(reg::triangulateFill({ { { 0, 0 }, { 4, 0 }, { 2, 3 }, { 4, 6 }, { 0, 6 }, { 2, 3 } } })
                    .triangles.empty());
    // The same outline without the crossing is filled, and a simple outline with a crossing
    // hole is filled without the hole.
    QCOMPARE(reg::triangulateFill({ { { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } } }).area(), 100.0);
    const Loop bowTie{ { 2, 2 }, { 6, 6 }, { 6, 2 }, { 2, 6 } };
    QCOMPARE(reg::triangulateFill({ { { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } }, bowTie }).area(), 100.0);
    // Random scribbles: only a simple outline is filled.
    std::mt19937 gen(1016);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    for (int it = 0; it < 500; ++it) {
        Loop v;
        const int n = 4 + int(gen() % 8);
        for (int i = 0; i < n; ++i)
            v.push_back({ std::round(u(gen) * 30.0), std::round(u(gen) * 30.0) });
        bool repeats = false;   // a neighbour on the same spot is dropped before the check
        for (std::size_t i = 0; i < v.size(); ++i)
            repeats = repeats || v[i] == v[(i + 1) % v.size()];
        if (repeats)
            continue;
        if (!reg::triangulateFill({ v }).triangles.empty())
            QVERIFY(isSimple(v));
    }
}

void TestRegionFillMesh::aHoleOutsideTheOutlineIsDropped()
{
    const Loop box{ { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } };
    Loop away = circle(2.0, 16), across = circle(3.0, 16);
    for (auto &p : away)
        p[0] += 40.0;
    for (auto &p : across)
        p[0] += 10.0;   // straddles the right edge

    QCOMPARE(reg::triangulateFill({ box, away }).area(), 100.0);
    QCOMPARE(reg::triangulateFill({ box, across }).area(), 100.0);
}

void TestRegionFillMesh::anAnnulusIsFilledBetweenItsRings()
{
    const Loop outer = circle(20.0, 96), inner = circle(8.0, 96);
    const double ring = areaOf(outer) - areaOf(inner);
    QVERIFY(std::abs(reg::triangulateFill({ outer, inner }).area() - ring) < 1e-9);
    // Either direction of the inner loop gives the same ring.
    const Loop innerRev(inner.rbegin(), inner.rend());
    QVERIFY(std::abs(reg::triangulateFill({ outer, innerRev }).area() - ring) < 1e-9);
    // Off-centre inner loop.
    Loop shifted = inner;
    for (auto &p : shifted)
        p[0] += 6.0;
    QVERIFY(std::abs(reg::triangulateFill({ outer, shifted }).area() - ring) < 1e-9);
}

void TestRegionFillMesh::aBoxAnnulusAndAnEmptyInnerLoop()
{
    const Loop box{ { -10, -10 }, { 10, -10 }, { 10, 10 }, { -10, 10 } };
    const Loop slot{ { -4, -4 }, { 4, -4 }, { 4, 4 }, { -4, 4 } };
    QVERIFY(std::abs(reg::triangulateFill({ box, slot }).area() - (400.0 - 64.0)) < 1e-9);
    // An annulus with inner radius 0 has an empty inner loop: the whole disc.
    const Loop disc = circle(20.0, 96);
    QVERIFY(std::abs(reg::triangulateFill({ disc, {} }).area() - areaOf(disc)) < 1e-9);
}

void TestRegionFillMesh::degenerateLoopsGiveNoFill()
{
    QVERIFY(reg::triangulateFill({}).triangles.empty());
    QVERIFY(reg::triangulateFill({ {} }).triangles.empty());
    QVERIFY(reg::triangulateFill({ { { 0, 0 }, { 5, 5 } } }).triangles.empty());
    QVERIFY(reg::triangulateFill({ { { 0, 0 }, { 5, 5 }, { 10, 10 } } }).triangles.empty());   // a line
}
