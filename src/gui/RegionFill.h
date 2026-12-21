#ifndef REGION_FILL_H
#define REGION_FILL_H
// RegionFill.h
// The triangles of a region's light fill (issue #960).
//
// The fill used to go through vtkContourTriangulator, whose ear clipping can cut
// a triangle straight across a notch of a concave polygon (found on a six-vertex
// outline: the filled area was larger than the polygon's, the notch and what lies
// outside the outline were shaded, much like the convex hull). Here the fill is
// triangulated by one small exact routine that every viewer shares: the region
// list's overlay (RegionListOverlay), the polygon being drawn in the image window
// and the two cube windows.
//
// Header-only and free of Qt and VTK, so the test binary runs it as it is.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace visivo::regions {

namespace fill_detail {

using P2 = std::array<double, 2>;

inline double cross(const P2 &o, const P2 &a, const P2 &b)
{
    return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
}

inline double signedArea(const std::vector<P2> &loop)
{
    double a = 0.0;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const P2 &u = loop[i];
        const P2 &v = loop[(i + 1) % loop.size()];
        a += u[0] * v[1] - v[0] * u[1];
    }
    return a / 2.0;
}

/// The loop without a closing vertex that repeats the first, and without
/// neighbours that sit on the same spot: neither can be an ear.
inline std::vector<P2> cleaned(const std::vector<P2> &in)
{
    std::vector<P2> out;
    out.reserve(in.size());
    for (const P2 &p : in)
        if (out.empty() || p != out.back())
            out.push_back(p);
    while (out.size() > 1 && out.front() == out.back())
        out.pop_back();
    return out;
}

/// Whether the open segments a-b and c-d cross, or one ends on the other.
inline bool segmentsTouch(const P2 &a, const P2 &b, const P2 &c, const P2 &d)
{
    const double d1 = cross(a, b, c), d2 = cross(a, b, d), d3 = cross(c, d, a), d4 = cross(c, d, b);
    if (((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0)))
        return true;
    const auto onSeg = [](const P2 &p, const P2 &q, const P2 &r) {   // r on p-q, given collinear
        return r[0] >= std::min(p[0], q[0]) && r[0] <= std::max(p[0], q[0])
                && r[1] >= std::min(p[1], q[1]) && r[1] <= std::max(p[1], q[1]);
    };
    return (d1 == 0 && onSeg(a, b, c)) || (d2 == 0 && onSeg(a, b, d))
            || (d3 == 0 && onSeg(c, d, a)) || (d4 == 0 && onSeg(c, d, b));
}

/// Whether the closed loop crosses or touches itself: two of its edges that do not share a
/// vertex meet. Ear clipping assumes a simple polygon; a bow-tie or a loop that is pinched
/// at a vertex is shaded outside its own outline, so such a loop gets no fill (#1016).
inline bool selfIntersects(const std::vector<P2> &loop)
{
    const std::size_t n = loop.size();
    if (n < 4)
        return false;   // a triangle cannot cross itself
    for (std::size_t i = 0; i < n; ++i) {
        const P2 &a = loop[i], &b = loop[(i + 1) % n];
        for (std::size_t j = i + 2; j < n; ++j) {
            if (i == 0 && j == n - 1)
                continue;   // the closing edge is next to the first one
            if (segmentsTouch(a, b, loop[j], loop[(j + 1) % n]))
                return true;
        }
    }
    return false;
}

/// Whether `hole` lies inside `outer`: every vertex in it and no edge of one
/// crossing an edge of the other. A hole that fails this cannot be bridged.
inline bool holeInside(const std::vector<P2> &outer, const std::vector<P2> &hole)
{
    const auto inLoop = [&](const P2 &q) {
        bool in = false;
        for (std::size_t i = 0, j = outer.size() - 1; i < outer.size(); j = i++)
            if ((outer[i][1] > q[1]) != (outer[j][1] > q[1])
                && q[0] < (outer[j][0] - outer[i][0]) * (q[1] - outer[i][1]) / (outer[j][1] - outer[i][1])
                                + outer[i][0])
                in = !in;
        return in;
    };
    for (const P2 &q : hole)
        if (!inLoop(q))
            return false;
    const auto crosses = [](const P2 &a, const P2 &b, const P2 &c, const P2 &d) {
        const double d1 = cross(a, b, c), d2 = cross(a, b, d), d3 = cross(c, d, a), d4 = cross(c, d, b);
        return ((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0));
    };
    for (std::size_t i = 0; i < outer.size(); ++i)
        for (std::size_t j = 0; j < hole.size(); ++j)
            if (crosses(outer[i], outer[(i + 1) % outer.size()], hole[j], hole[(j + 1) % hole.size()]))
                return false;
    return true;
}

}   // namespace fill_detail

/// The fill of a region: its vertices and the triangles over them (indices into
/// `points`, counter-clockwise).
struct FillMesh
{
    std::vector<std::array<double, 2>> points;
    std::vector<std::array<int, 3>> triangles;

    /// Sum of the triangles' areas.
    double area() const
    {
        double a = 0.0;
        for (const auto &t : triangles)
            a += std::abs(fill_detail::cross(points[std::size_t(t[0])], points[std::size_t(t[1])],
                                             points[std::size_t(t[2])])) / 2.0;
        return a;
    }
};

/// Triangulates a simple polygon, with at most one hole. `loops[0]` is the outline,
/// `loops[1]` (when present and not empty) a hole inside it; either may run in
/// either direction and may repeat its first vertex at the end. A concave outline is
/// followed exactly: no triangle leaves it. A loop of fewer than three distinct
/// vertices, a degenerate one, or one that crosses itself gives no triangles (the outline is
/// drawn without a fill); a hole that crosses itself is left out.
inline FillMesh triangulateFill(const std::vector<std::vector<std::array<double, 2>>> &loops)
{
    using namespace fill_detail;
    FillMesh mesh;
    if (loops.empty())
        return mesh;
    std::vector<P2> outer = cleaned(loops[0]);
    if (outer.size() < 3 || signedArea(outer) == 0.0)
        return mesh;
    if (signedArea(outer) < 0.0)
        std::reverse(outer.begin(), outer.end());
    if (selfIntersects(outer))
        return mesh;
    std::vector<P2> hole;
    if (loops.size() > 1) {
        hole = cleaned(loops[1]);
        if (hole.size() < 3 || signedArea(hole) == 0.0)
            hole.clear();
        else if (selfIntersects(hole) || !holeInside(outer, hole))
            hole.clear();   // not a hole of this outline: fill the outline alone
        else if (signedArea(hole) > 0.0)
            std::reverse(hole.begin(), hole.end());   // a hole runs the other way round
    }

    mesh.points = outer;
    // The polygon walked as indices into mesh.points; a hole is joined to the
    // outline by a bridge (two edges between the same pair of vertices), which
    // makes the pair one simple loop for the ear clipping below.
    std::vector<int> ring(outer.size());
    for (std::size_t i = 0; i < outer.size(); ++i)
        ring[i] = int(i);
    if (!hole.empty()) {
        const int holeBase = int(mesh.points.size());
        mesh.points.insert(mesh.points.end(), hole.begin(), hole.end());
        // The hole's right-most vertex is joined to the nearest outline vertex it can
        // see (a segment that crosses no edge of either loop).
        std::size_t m = 0;
        for (std::size_t i = 1; i < hole.size(); ++i)
            if (hole[i][0] > hole[m][0])
                m = i;
        std::vector<std::size_t> order(outer.size());
        for (std::size_t i = 0; i < order.size(); ++i)
            order[i] = i;
        const auto d2 = [&](std::size_t i) {
            const double dx = outer[i][0] - hole[m][0], dy = outer[i][1] - hole[m][1];
            return dx * dx + dy * dy;
        };
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return d2(a) < d2(b); });
        const auto sees = [&](std::size_t o) {
            for (std::size_t i = 0; i < outer.size(); ++i) {
                const std::size_t j = (i + 1) % outer.size();
                if (i == o || j == o)
                    continue;
                if (segmentsTouch(outer[o], hole[m], outer[i], outer[j]))
                    return false;
            }
            for (std::size_t i = 0; i < hole.size(); ++i) {
                const std::size_t j = (i + 1) % hole.size();
                if (i == m || j == m)
                    continue;
                if (segmentsTouch(outer[o], hole[m], hole[i], hole[j]))
                    return false;
            }
            return true;
        };
        std::size_t bridge = order.front();
        for (std::size_t o : order)
            if (sees(o)) {
                bridge = o;
                break;
            }
        std::vector<int> merged;
        for (std::size_t i = 0; i <= bridge; ++i)
            merged.push_back(int(i));
        for (std::size_t k = 0; k <= hole.size(); ++k)   // round the hole and back to its start
            merged.push_back(holeBase + int((m + k) % hole.size()));
        for (std::size_t i = bridge; i < outer.size(); ++i)
            merged.push_back(int(i));
        ring = std::move(merged);
    }

    // Ear clipping: a convex corner whose triangle holds no other vertex of the
    // polygon is cut off; what is left stays simple. Vertices that share a spot with
    // the triangle's own (the two ends of a bridge) are not "inside" it.
    const auto pt = [&](int i) -> const P2 & { return mesh.points[std::size_t(i)]; };
    const auto inside = [&](const P2 &p, const P2 &a, const P2 &b, const P2 &c) {
        if (p == a || p == b || p == c)
            return false;
        return cross(a, b, p) >= 0.0 && cross(b, c, p) >= 0.0 && cross(c, a, p) >= 0.0;
    };
    while (ring.size() > 3) {
        const std::size_t n = ring.size();
        bool clipped = false;
        for (std::size_t i = 0; i < n && !clipped; ++i) {
            const int ia = ring[(i + n - 1) % n], ib = ring[i], ic = ring[(i + 1) % n];
            const P2 &a = pt(ia), &b = pt(ib), &c = pt(ic);
            if (cross(a, b, c) <= 0.0)
                continue;   // reflex or flat: not an ear
            bool empty = true;
            for (std::size_t k = 0; k < n && empty; ++k) {
                const int ik = ring[k];
                if (ik != ia && ik != ib && ik != ic && inside(pt(ik), a, b, c))
                    empty = false;
            }
            if (!empty)
                continue;
            mesh.triangles.push_back({ ia, ib, ic });
            ring.erase(ring.begin() + std::ptrdiff_t(i));
            clipped = true;
        }
        if (clipped)
            continue;
        // No ear: only flat corners and numerical ties are left. Drop the flattest
        // corner without a triangle (it has no area) so the loop always ends.
        std::size_t flattest = 0;
        double least = std::abs(cross(pt(ring[n - 1]), pt(ring[0]), pt(ring[1])));
        for (std::size_t i = 1; i < n; ++i) {
            const double c = std::abs(cross(pt(ring[(i + n - 1) % n]), pt(ring[i]), pt(ring[(i + 1) % n])));
            if (c < least) {
                least = c;
                flattest = i;
            }
        }
        ring.erase(ring.begin() + std::ptrdiff_t(flattest));
    }
    if (ring.size() == 3 && cross(pt(ring[0]), pt(ring[1]), pt(ring[2])) > 0.0)
        mesh.triangles.push_back({ ring[0], ring[1], ring[2] });
    return mesh;
}

}   // namespace visivo::regions

#endif   // REGION_FILL_H
