#ifndef CatalogueReproject_h
#define CatalogueReproject_h

// CatalogueReproject.h
// Moving a catalogue overlay that was placed on the linear plane about CRPIX
// to where the file's projection puts each source, once the header has
// arrived (issue #741). A source the projection rejects (the far side of a SIN
// grid) keeps its table row but leaves the view: its position becomes NaN, its
// marker and label go. Every positional consumer then asks sourcePlaced()
// first, so no NaN reaches a camera or a display conversion.
//
// Plain logic on QtCore: unit-tested in tests/test_catalogue_reproject.cpp.

#include <QStringList>

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

namespace visivo::catalogue {

using Pixel = std::array<double, 2>;
using Polyline = std::vector<Pixel>;

/// True when the source has a place on the view.
inline bool sourcePlaced(const Pixel &p)
{
    return std::isfinite(p[0]) && std::isfinite(p[1]);
}

/// Where to centre the view on source @p index; nothing for a source with no
/// place (rejected by the projection) or an index out of range.
inline std::optional<Pixel> centreOf(const std::vector<Pixel> &pixels, int index)
{
    if (index < 0 || static_cast<std::size_t>(index) >= pixels.size()
        || !sourcePlaced(pixels[static_cast<std::size_t>(index)]))
        return std::nullopt;
    return pixels[static_cast<std::size_t>(index)];
}

/// The overlay's geometry, as the cube window keeps it: one anchor per source,
/// the polylines of its marker (@p first and @p count index @p polylines), a
/// label per source.
struct OverlayGeometry
{
    std::vector<Pixel> &pixels;
    std::vector<Polyline> &polylines;
    const std::vector<int> &first;
    const std::vector<int> &count;
    QStringList &labels;
};

/// Moves every source that @p project places (project(i, anchor) -> bool) by
/// the step from its old anchor, marker included, and hides the ones it
/// rejects. A source for which skip(i) is true (one given in pixels) stays.
template <typename Skip, typename Project>
void reprojectSources(OverlayGeometry g, Skip skip, Project project)
{
    for (std::size_t i = 0; i < g.pixels.size(); ++i) {
        if (skip(i))
            continue;
        Pixel anchor{ 0.0, 0.0 };
        const bool placed = project(i, anchor) && sourcePlaced(anchor);
        if (!placed) {
            anchor = { std::numeric_limits<double>::quiet_NaN(),
                       std::numeric_limits<double>::quiet_NaN() };
            if (static_cast<qsizetype>(i) < g.labels.size())
                g.labels[static_cast<qsizetype>(i)].clear();
        }
        const double dx = anchor[0] - g.pixels[i][0];
        const double dy = anchor[1] - g.pixels[i][1];
        const int from = i < g.first.size() ? g.first[i] : 0;
        const int n = i < g.count.size() ? g.count[i] : 0;
        for (int p = from; p >= 0 && p < from + n && p < static_cast<int>(g.polylines.size()); ++p) {
            Polyline &line = g.polylines[static_cast<std::size_t>(p)];
            if (!placed) {
                line.clear();
                continue;
            }
            // A source that had no place before has no marker to move.
            if (!sourcePlaced(g.pixels[i]))
                continue;
            for (Pixel &point : line) {
                point[0] += dx;
                point[1] += dy;
            }
        }
        g.pixels[i] = anchor;
    }
}

}   // namespace visivo::catalogue

#endif   // CatalogueReproject_h
