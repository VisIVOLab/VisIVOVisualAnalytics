#ifndef CubeRegionGeom_h
#define CubeRegionGeom_h

// Shared ROI hit-testing + annulus-fill helpers, identical between the cube and
// image viewers (deduplicated). Free functions, no class state / no RegionMode.
//
// The four hit-testers are pure geometry (no VTK) and live inline here (moved
// verbatim from CubeRegionGeom.cpp, E-04) so they can be unit-tested headless
// without linking the VTK-dependent buildAnnulusFill. Behaviour is unchanged.

#include "ArrowGesture.h"   // isDrag

#include <QString>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

class vtkCellArray;
class vtkPoints;
class vtkPolyData;

namespace CubeRegionGeom {

inline bool pointInBox(const std::array<int, 2> &anchor, const std::array<int, 2> &current,
                       int x, int y)
{
    const int xmin = std::min(anchor[0], current[0]);
    const int xmax = std::max(anchor[0], current[0]);
    const int ymin = std::min(anchor[1], current[1]);
    const int ymax = std::max(anchor[1], current[1]);
    return x >= xmin && x <= xmax && y >= ymin && y <= ymax;
}

inline bool pointInCircle(const std::array<int, 2> &anchor, const std::array<int, 2> &current,
                          int x, int y)
{
    const double dx = static_cast<double>(current[0] - anchor[0]);
    const double dy = static_cast<double>(current[1] - anchor[1]);
    const double radius = std::sqrt(dx * dx + dy * dy);
    if (radius <= 0.0) {
        return x == anchor[0] && y == anchor[1];
    }
    const double px = static_cast<double>(x - anchor[0]);
    const double py = static_cast<double>(y - anchor[1]);
    return (px * px + py * py) <= radius * radius;
}

// Ray-casting point-in-polygon over integer vertices, sampled at the pixel CENTRE
// (x+0.5, y+0.5) so edge pixels test consistently; needs ≥3 vertices; the
// horizontal-edge (yj==yi) case is guarded against a divide-by-zero.
inline bool pointInPolygon(const std::vector<std::array<int, 2>> &vertices, int x, int y)
{
    if (vertices.size() < 3) {
        return false;
    }

    bool inside = false;
    const double px = static_cast<double>(x) + 0.5;
    const double py = static_cast<double>(y) + 0.5;
    for (std::size_t i = 0, j = vertices.size() - 1; i < vertices.size(); j = i++) {
        const double xi = static_cast<double>(vertices[i][0]) + 0.5;
        const double yi = static_cast<double>(vertices[i][1]) + 0.5;
        const double xj = static_cast<double>(vertices[j][0]) + 0.5;
        const double yj = static_cast<double>(vertices[j][1]) + 0.5;
        const bool intersects = ((yi > py) != (yj > py))
                && (px < (xj - xi) * (py - yi) / ((yj - yi) == 0.0 ? 1e-12 : (yj - yi)) + xi);
        if (intersects) {
            inside = !inside;
        }
    }
    return inside;
}

inline bool pointInAnnulus(const std::array<int, 2> &center, const std::array<int, 2> &outerPoint,
                           double innerRadius, int x, int y)
{
    const double outerDx = static_cast<double>(outerPoint[0] - center[0]);
    const double outerDy = static_cast<double>(outerPoint[1] - center[1]);
    const double outerRadius = std::sqrt(outerDx * outerDx + outerDy * outerDy);
    if (outerRadius <= 0.0) {
        return false;
    }

    const double px = static_cast<double>(x - center[0]);
    const double py = static_cast<double>(y - center[1]);
    const double radius = std::sqrt(px * px + py * py);
    return radius >= std::max(0.0, innerRadius) && radius <= outerRadius;
}

// ── Bounding boxes to scan ───────────────────────────────────────────────────
// The hit-testers above are only asked about pixels inside these bounds, so a
// box that does not cover the shape silently drops part of the measurement.
// That is exactly what happened to circles and annuli in both viewers: their
// geometry is a CENTRE plus a point on the rim, and taking the box between
// those two corners scans one quadrant. A circle's statistics were computed
// over a quarter of the circle, in the direction the user happened to drag.

/// {xmin, xmax, ymin, ymax} spanned by the two opposite corners of a box.
inline std::array<int, 4> boxBounds(const std::array<int, 2> &anchor,
                                    const std::array<int, 2> &current)
{
    return { std::min(anchor[0], current[0]), std::max(anchor[0], current[0]),
             std::min(anchor[1], current[1]), std::max(anchor[1], current[1]) };
}

/// {xmin, xmax, ymin, ymax} around a centre and a point on the rim. The radius
/// is rounded OUT so a rim pixel is never cut off by truncation.
inline std::array<int, 4> circleBounds(const std::array<int, 2> &center,
                                       const std::array<int, 2> &rimPoint)
{
    const double dx = static_cast<double>(rimPoint[0] - center[0]);
    const double dy = static_cast<double>(rimPoint[1] - center[1]);
    const int r = static_cast<int>(std::ceil(std::sqrt(dx * dx + dy * dy)));
    return { center[0] - r, center[0] + r, center[1] - r, center[1] + r };
}

/// {xmin, xmax, ymin, ymax} of a polygon, from its vertices alone. The in-progress
/// cursor vertex is passed as one of them while drawing; a restored polygon has no
/// cursor, and folding in unrelated anchor/current values would inflate the box.
inline std::array<int, 4> polygonBounds(const std::vector<std::array<int, 2>> &vertices)
{
    if (vertices.empty())
        return { 0, 0, 0, 0 };
    int xmin = vertices.front()[0], xmax = xmin;
    int ymin = vertices.front()[1], ymax = ymin;
    for (const auto &v : vertices) {
        xmin = std::min(xmin, v[0]);
        xmax = std::max(xmax, v[0]);
        ymin = std::min(ymin, v[1]);
        ymax = std::max(ymax, v[1]);
    }
    return { xmin, xmax, ymin, ymax };
}

// ── Regions drawn outside the data (#1115) ───────────────────────────────────
// A press outside the data starts no region, and the window says why: at once for
// a click tool, on the release for a drag one.

enum class RegionPlacement { Inside, PartlyOutside, WhollyOutside };

/// What the armed tool draws: a point by a click, a polygon or path vertex by vertex,
/// and by a drag the box between its ends, the line between them, or a circle (annulus)
/// centred on the press with its rim on the release.
enum class RegionGesture { Click, Vertices, Box, Segment, Circle };

/// A point of a 2-D view: on screen, in the displayed voxels of its image, and that
/// image's extent {x0, x1, y0, y1}. A voxel reaches half a voxel past its index.
struct ViewPoint
{
    std::array<int, 2> display{ 0, 0 };
    std::array<double, 2> voxel{ 0.0, 0.0 };
    std::array<int, 4> extent{ 0, 0, 0, 0 };

    /// The voxel under the point is one of the image's.
    bool inData() const
    {
        const long x = std::lround(voxel[0]);
        const long y = std::lround(voxel[1]);
        return x >= extent[0] && x <= extent[1] && y >= extent[2] && y <= extent[3];
    }
};

/// Where @p region {xmin, xmax, ymin, ymax}, in displayed voxels, lies on an image of
/// @p extent.
inline RegionPlacement regionPlacement(const std::array<double, 4> &region,
                                       const std::array<int, 4> &extent)
{
    const double x0 = extent[0] - 0.5, x1 = extent[1] + 0.5;
    const double y0 = extent[2] - 0.5, y1 = extent[3] + 0.5;
    if (region[1] < x0 || region[0] > x1 || region[3] < y0 || region[2] > y1)
        return RegionPlacement::WhollyOutside;
    if (region[0] >= x0 && region[1] <= x1 && region[2] >= y0 && region[3] <= y1)
        return RegionPlacement::Inside;
    return RegionPlacement::PartlyOutside;
}

/// The placement of the shape a drag from @p press to @p release draws.
inline RegionPlacement dragPlacement(RegionGesture gesture, const ViewPoint &press,
                                     const ViewPoint &release)
{
    const auto &a = press.voxel;
    const auto &b = release.voxel;
    const auto &e = press.extent;
    if (gesture != RegionGesture::Circle) {
        const RegionPlacement box = regionPlacement(
                { std::min(a[0], b[0]), std::max(a[0], b[0]),
                  std::min(a[1], b[1]), std::max(a[1], b[1]) },
                e);
        if (gesture != RegionGesture::Segment || box != RegionPlacement::PartlyOutside)
            return box;
        // The box around a line can overlap the image that the line passes by: clip the
        // line to each side of the image in turn, and see whether anything is left.
        double t0 = 0.0, t1 = 1.0;
        for (int axis = 0; axis < 2; ++axis) {
            const double lo = e[2 * axis] - 0.5, hi = e[2 * axis + 1] + 0.5;
            const double d = b[axis] - a[axis];
            if (d == 0.0)
                continue;   // parallel to these sides, and the box already overlaps them
            const double u = (lo - a[axis]) / d, v = (hi - a[axis]) / d;
            t0 = std::max(t0, std::min(u, v));
            t1 = std::min(t1, std::max(u, v));
        }
        return t0 > t1 ? RegionPlacement::WhollyOutside : box;
    }
    const double r = std::hypot(b[0] - a[0], b[1] - a[1]);
    // The box around a circle can touch a corner of the image that the circle misses:
    // measure to the image's nearest point.
    const double dx = a[0] - std::clamp(a[0], e[0] - 0.5, e[1] + 0.5);
    const double dy = a[1] - std::clamp(a[1], e[2] - 0.5, e[3] + 0.5);
    if (std::hypot(dx, dy) > r)
        return RegionPlacement::WhollyOutside;
    return regionPlacement({ a[0] - r, a[0] + r, a[1] - r, a[1] + r }, e);
}

/// The refusal of a shape with nothing on the data, in every 2-D view.
inline QString outsideDataMessage()
{
    return QStringLiteral("The region lies outside the data; nothing was added.");
}

/// The refusal of a gesture that began off the data, whatever it reaches. @p what
/// names it where it is not a region (a ruler, an angle).
inline QString startsOutsideDataMessage(const QString &what = QStringLiteral("region"))
{
    return QStringLiteral("The %1 starts outside the data; nothing was added.").arg(what);
}

/// The presses with a region tool armed that found no data, for a window to report.
class OutsidePress
{
public:
    /// A press that started nothing because it is outside the data. @p draftOpen: a
    /// polygon or path already has vertices (the press is then only not one more).
    /// True when there is something to say at once.
    bool press(RegionGesture gesture, const ViewPoint &point, bool draftOpen)
    {
        m_drag.reset();
        if (point.inData())
            return false;
        if (gesture == RegionGesture::Click)
            return true;
        if (gesture == RegionGesture::Vertices)
            return !draftOpen;
        m_drag = { gesture, point };
        return false;
    }

    /// A drag tool's press is waiting for its release.
    bool pending() const { return m_drag.has_value(); }

    /// The release of that press: what to say of the shape the drag drew, wholly
    /// outside the data or only begun there. Empty (say nothing) without a waiting
    /// press, and for a press and release too close to be a drag.
    QString release(const ViewPoint &point)
    {
        const auto drag = std::exchange(m_drag, std::nullopt);
        if (!drag
            || !visivo::annot::isDrag(drag->second.display[0], drag->second.display[1],
                                      point.display[0], point.display[1]))
            return {};
        return dragPlacement(drag->first, drag->second, point) == RegionPlacement::WhollyOutside
                ? outsideDataMessage()
                : startsOutsideDataMessage();
    }

    void reset() { m_drag.reset(); }

private:
    std::optional<std::pair<RegionGesture, ViewPoint>> m_drag;
};

// VTK-dependent (fills a triangle-strip); defined in CubeRegionGeom.cpp.
void buildAnnulusFill(vtkPoints *points, vtkCellArray *cells, vtkPolyData *polyData,
                      const std::array<int, 2> &center, double innerRadius, double outerRadius,
                      int sides);

}  // namespace CubeRegionGeom

#endif
