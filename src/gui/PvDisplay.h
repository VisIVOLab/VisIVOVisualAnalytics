#ifndef PvDisplay_h
#define PvDisplay_h

// PvDisplay.h
// The pure part of how a PV diagram is shown beyond its stretch (issue #581):
// the colour map as the stops of a gradient, and the contours, whose levels,
// noise and line styles are the shared ones (ContourSettings.h) applied to the
// diagram's own pixels, placed on the diagram's axes. No widget and no VTK, so
// that it can be unit-tested; PvDiagramWidget draws what it returns.

#include "ContourSettings.h"

#include <QString>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace visivo::pvdisplay {

using Rgb = std::array<unsigned char, 3>;

/// One stop of a colour gradient: @c position runs 0 to 1 along the colour bar.
struct Stop
{
    double position{ 0.0 };
    Rgb colour{ 0, 0, 0 };
};

/// The gradient of a colour map given as its table (the low end first), with the
/// maps' stretch: the stop at position t takes the colour the table holds at
/// t^@p exponent (LutScale::build does the same for the map panes; 1 is
/// linear). An empty table gives no stops.
inline std::vector<Stop> gradientStops(const std::vector<Rgb> &table, double exponent = 1.0,
                                       int stops = 256)
{
    std::vector<Stop> out;
    if (table.empty() || stops < 2)
        return out;
    const double exp = (std::isfinite(exponent) && exponent > 0.0) ? exponent : 1.0;
    out.reserve(std::size_t(stops));
    for (int i = 0; i < stops; ++i) {
        const double t = double(i) / double(stops - 1);
        const double at = std::clamp(std::pow(t, exp), 0.0, 1.0) * double(table.size() - 1);
        out.push_back({ t, table[std::size_t(std::lround(at))] });
    }
    return out;
}

/// Where cell @p index (0-based, may be fractional) of @p count lies on an axis
/// that runs from @p lo to @p hi: QCPColorMap puts the first cell's centre at
/// @p lo and the last one's at @p hi.
inline double axisValue(double index, int count, double lo, double hi)
{
    return count < 2 ? lo : lo + index / double(count - 1) * (hi - lo);
}

/// The contour lines of one style (a colour, solid or dashed) as one path on
/// the diagram's axes; a gap (NaN in both coordinates) separates the lines.
struct StyledPath
{
    QString colour;
    bool dashed{ false };
    std::vector<std::array<double, 2>> points;
};

/// @p lines (their vertices in pixels of the diagram: x along the offset axis,
/// y along the rows) as paths on the axes, one per style. A closed line is
/// closed again by repeating its first vertex. The axes run @p xLo to @p xHi
/// over @p columns cells and @p yLo to @p yHi over @p rows.
inline std::vector<StyledPath> contourPaths(const std::vector<visivo::contours::Line> &lines,
                                            int columns, int rows, double xLo, double xHi,
                                            double yLo, double yHi)
{
    const double gap = std::numeric_limits<double>::quiet_NaN();
    std::vector<StyledPath> out;
    for (const auto &line : lines) {
        if (line.pixels.size() < 2)
            continue;
        auto it = std::find_if(out.begin(), out.end(), [&](const StyledPath &p) {
            return p.dashed == line.dashed && p.colour == line.colour;
        });
        if (it == out.end()) {
            out.push_back({ line.colour, line.dashed, {} });
            it = std::prev(out.end());
        }
        if (!it->points.empty())
            it->points.push_back({ gap, gap });
        for (const auto &p : line.pixels)
            it->points.push_back({ axisValue(p[0], columns, xLo, xHi),
                                   axisValue(p[1], rows, yLo, yHi) });
        if (line.closed)
            it->points.push_back(it->points[it->points.size() - line.pixels.size()]);
    }
    return out;
}

/// What a PV diagram's contours start with: the rule every viewer uses for a
/// new set (levels in sigma of the noise, with the negative side kept for radio
/// units, or logarithmic where sigma says nothing), on the diagram's own pixels.
inline visivo::contours::Settings contourSettingsFor(const std::vector<double> &cells,
                                                     const QString &bunit, QString *note = nullptr)
{
    return visivo::contours::defaultSettings(visivo::contours::dataStats(cells),
                                             visivo::contours::isRadioUnit(bunit), note);
}

/// The noise of the diagram: 1.4826 x the MAD of its pixels, the same estimate
/// the map panes' Estimate button gives. 0 when it cannot be told.
inline double noiseOf(const std::vector<double> &cells)
{
    return visivo::contours::robustSigma(cells);
}

}   // namespace visivo::pvdisplay

#endif   // PvDisplay_h
