#ifndef ParticleSplatDefaults_h
#define ParticleSplatDefaults_h

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

namespace ParticleSplatDefaults {

/// Gaussian size in units of the mean 3-D particle spacing. The UI maps a
/// slider value of 100 to size 3, so 25 is a 0.75-spacing initial footprint.
inline constexpr double kInitialSize = 0.75;

/// The size slider's own default, which every other shape starts from.
inline constexpr int kDefaultSliderValue = 100;

inline int initialSliderValue()
{
    return static_cast<int>(std::lround(kInitialSize * 100.0 / 3.0));
}

/// The size slider after the shape changes, while it still holds a value the
/// viewer chose itself. The Gaussian default (initialSliderValue) is a quarter
/// of the slider's own, and carried over to Point it drew one-pixel points.
/// So leaving splats gives the slider its own default back, and coming back
/// to splats takes the Gaussian one again. The caller does not ask once the
/// user has moved the slider.
inline int automaticSliderValue(bool toSplats, int value)
{
    if (toSplats && value == kDefaultSliderValue)
        return initialSliderValue();
    if (!toSplats && value == initialSliderValue())
        return kDefaultSliderValue;
    return value;
}

/// The size slider's range, as the window's form sets it
/// (ui/vtkWindowCatalogue3D.ui).
inline constexpr int kSliderMinimum = 1;
inline constexpr int kSliderMaximum = 500;

/// A size from the slider's @p value, linear between @p knots (slider value,
/// size), in increasing order of both, and held at the end knots outside them.
template <std::size_t N>
double sizeThroughKnots(int value, const std::array<std::array<double, 2>, N> &knots)
{
    const double v = static_cast<double>(value);
    if (v <= knots.front()[0])
        return knots.front()[1];
    for (std::size_t i = 1; i < N; ++i) {
        if (v <= knots[i][0]) {
            const double t = (v - knots[i - 1][0]) / (knots[i][0] - knots[i - 1][0]);
            return knots[i - 1][1] + t * (knots[i][1] - knots[i - 1][1]);
        }
    }
    return knots.back()[1];
}

/// The splats' size for the size slider's @p value, in the former VBT
/// viewer's size step. The whole slider changes it (issue #456): it ran as
/// 3 × value / 100 clamped to 0.25..12, so the right fifth of the slider and
/// its first steps did nothing, and a drag there looked broken. The ends stay
/// 0.25 and 12, the range the backend's point session accepts
/// (render_session/points.py, set_point_style), and the splat default (25,
/// size 0.75) and the slider's own default (100, size 3) keep their sizes, as
/// does everything between them, so views opened at a default do not change;
/// a view saved at another value draws its splats a little differently.
inline double splatSizeForSlider(int value)
{
    static constexpr std::array<std::array<double, 2>, 4> knots{ {
            { double(kSliderMinimum), 0.25 },
            { kInitialSize * 100.0 / 3.0, kInitialSize },
            { double(kDefaultSliderValue), 3.0 },
            { double(kSliderMaximum), 12.0 } } };
    return sizeThroughKnots(value, knots);
}

/// A local splat's radius for the mean particle @p spacing and the size
/// slider's @p value: spacing × size / 8, as the backend's point session
/// (app/render_session/points.py, gaussian_splat) sizes its own.
inline double splatRadiusForSlider(double spacing, int value)
{
    return spacing * splatSizeForSlider(value) / 8.0;
}

/// The points' size in pixels for the size slider's @p value. It was
/// 4 × value / 100 rounded and clamped to 3..12 pixels, flat below 75 and
/// above 300 (issue #456); that middle stretch is kept as it was, and the
/// ends now reach 1 and 16 pixels. Not rounded: VTK takes a fractional point
/// size, and the backend's physical pixels are rounded after the pixel ratio.
inline double pointSizeForSlider(int value)
{
    static constexpr std::array<std::array<double, 2>, 4> knots{ {
            { double(kSliderMinimum), 1.0 },
            { 75.0, 3.0 },
            { 300.0, 12.0 },
            { double(kSliderMaximum), 16.0 } } };
    return sizeThroughKnots(value, knots);
}

/// The VR page's 8-bit splat rule (``v2-8bit``, issue #447): an 8-bit WebGL
/// target rounds every addition, so there a splat's opacity is a whole number
/// of steps of its channel, at least 8, and a cloud deeper than about 48
/// splats along its longest sightline comes out brighter than the nominal 1.5
/// (about 2.1x at a million rows, 3.2x at 3.66 M, 4.5x at 10 M). The desktop
/// adds its splats into a float target and does not use it; it is kept here,
/// pinned by the tests to the same steps as backend/app/point_splat.py
/// (splat_opacity) and the page (points.js), as the reference for that rule.
inline constexpr int kMinAlphaSteps = 8;
inline constexpr int kMaxAlphaSteps = 64;   ///< about 0.25

/// ``intensity``: the point session's and the page's brightness control, 35
/// its standard (the desktop has none).
inline int alphaStepsForDepth(double depth, double intensity = 35.0)
{
    if (!(std::isfinite(depth) && depth > 0.0))
        return kMaxAlphaSteps;
    // Half up, in the same operations as the backend's and the page's copies,
    // so that the three agree to the bit on a step's boundary.
    const double steps = std::floor(1.5 * intensity / (35.0 * depth) * 255.0 + 0.5);
    return static_cast<int>(std::clamp(steps, double(kMinAlphaSteps), double(kMaxAlphaSteps)));
}

/// The desktop's intensity: the point session's standard.
inline constexpr double kIntensity = 35.0;
/// The peak opacity of a splat in a float target never exceeds this
/// (point_splat.FLOAT_OPACITY_MAX): it dims only clouds a few splats deep.
inline constexpr double kMaxOpacity = 0.25;

/// Peak opacity of a splat for an estimated number of particles along the
/// longest sightline (issue #457): 1.5 / depth at the standard intensity,
/// unquantised and with no floor, so N splats add up to the same light for
/// any N. The exposure is the intensity alone, never taken from the frame, so
/// two comparison panes stay comparable and real density differences show.
/// The same rule as the backend point session's float target (issue #457:
/// point_splat.splat_opacity(depth, intensity, steps=False), which until
/// then kept a floor of 0.005).
inline double opacityForDepth(double depth, double intensity = kIntensity)
{
    if (!(std::isfinite(depth) && depth > 0.0))
        return kMaxOpacity;
    return std::min(1.5 * intensity / (35.0 * depth), kMaxOpacity);
}

/// The alpha a splat is drawn with, a constant of its own (issue #603, found
/// in the app: dense cores came out black). VTK's tone-mapping pass puts the
/// float target back as ``A * clamp(rgb) + (1 - A) * rgb``, A the alpha the
/// splats accumulated, and additive splats accumulate the *square* of their
/// opacity there (blend factors SRC_ALPHA, ONE on every channel). Wherever
/// the light exceeds 1 and the squares add up past 1, that is below 1 and
/// then negative: black, where white belongs. So the splat's light goes into
/// the colour (the same sum in the red, green and blue) and its alpha is this
/// small, so that a pixel's A stays far below 1 for any number of splats
/// (1e-4 squared, a hundred million of them). point_splat.SPLAT_ALPHA.
inline constexpr const char *kSplatAlphaLiteral = "1.0e-4";

/// The fragment code (vtkPointGaussianMapper::SetSplatShaderCode) of a splat
/// of peak opacity ``gain``, for a mapper whose opacity function is 1 and
/// whose renderer adds into a float target: VTK's own code reads the opacity
/// from the colour's 8-bit alpha, which cannot hold 1.5 / depth. Character
/// for character point_splat.vtk_splat_shader (issue #457), so the desktop
/// and the point session draw the same splat; their levels of detail differ
/// (the point session raises the gain by the stride, the desktop grows the
/// radius), for the same light. A gain that is not a finite number at least 0
/// gives an empty string.
inline std::string splatShaderCode(double gain, int weightPower = 1)
{
    if (!(std::isfinite(gain) && gain >= 0.0))
        return {};
    char literal[32];
    std::snprintf(literal, sizeof literal, "%.9e", gain);
    // Per-particle widths (issue #603): the alpha holds each splat's weight to
    // the power 1 / weightPower (adaptiveSplats), raised again here.
    char decode[48] = "opacity";
    if (weightPower != 1)
        std::snprintf(decode, sizeof decode, "pow(opacity, %.1f)", double(weightPower));
    // The opacity VTK sees is the constant kSplatAlphaLiteral, and the light goes
    // into the colour: see there.
    return std::string("//VTK::Color::Impl\n"
                       "  float dist2 = dot(offsetVCVSOutput.xy, offsetVCVSOutput.xy);\n"
                       "  float splatLight = ")
            + decode + " * exp(-0.5 * dist2) * " + literal + ";\n"
            + "  opacity = " + kSplatAlphaLiteral + ";\n"
              "  ambientColor *= splatLight / " + kSplatAlphaLiteral + ";\n"
              "  diffuseColor *= splatLight / " + kSplatAlphaLiteral + ";\n";
}

/// The stride of the render budget's level of detail: every stride-th row of
/// ``rows`` is drawn, so that at most ``budget`` are (0: every row).
inline long long renderStride(long long rows, long long budget)
{
    if (budget <= 0 || rows <= budget)
        return 1;
    return (rows + budget - 1) / budget;
}

/// Rows per cell the occupancy grid aims at, and its most cells: the same
/// numbers as app/point_splat.py (OCCUPANCY_ROWS_PER_CELL, OCCUPANCY_CELLS_MAX).
inline constexpr double kOccupancyRowsPerCell = 8.0;
inline constexpr double kOccupancyCellsMax = 2097152.0;   // 1 << 21

/// Cells a side of the occupancy grid for ``rows`` points in a box of ``dims``
/// (app/point_splat.py occupancy_grid): cubes of one size, rows / 8 of them at
/// most kOccupancyCellsMax, a flat axis counted as a thousandth of the longest.
inline std::array<long long, 3> occupancyGrid(double rows, const double dims[3])
{
    const double longest = std::max({ dims[0], dims[1], dims[2], 1.0e-30 });
    double sides[3];
    for (int i = 0; i < 3; ++i)
        sides[i] = std::max(dims[i], longest * 1.0e-3);
    const double target = std::min(std::max(rows / kOccupancyRowsPerCell, 1.0), kOccupancyCellsMax);
    // An axis thinner than the cell is one cell, and the others share the
    // target between them (a plane of points is a 2-D grid): the edge is
    // worked out again without it.
    // An axis with no extent at all is one cell from the start.
    bool free[3] = { dims[0] > 0.0, dims[1] > 0.0, dims[2] > 0.0 };
    if (!free[0] && !free[1] && !free[2])
        return { 1, 1, 1 };
    double edge = 0.0;
    for (;;) {
        double volume = 1.0;
        int active = 0;
        for (int i = 0; i < 3; ++i) {
            if (free[i]) {
                volume *= sides[i];
                ++active;
            }
        }
        edge = active == 3 ? std::cbrt(volume / target) : std::pow(volume / target, 1.0 / active);
        int thin = 0;
        for (int i = 0; i < 3; ++i)
            thin += (free[i] && sides[i] < edge) ? 1 : 0;
        if (thin == 0 || thin == active)
            break;
        for (int i = 0; i < 3; ++i)
            if (free[i] && sides[i] < edge)
                free[i] = false;
    }
    std::array<long long, 3> counts{};
    for (int i = 0; i < 3; ++i)
        counts[i] = free[i] ? std::max<long long>(1, static_cast<long long>(sides[i] / edge)) : 1;
    return counts;
}

/// The share of ``bounds`` (xmin, xmax, ymin, ymax, zmin, zmax) the points
/// occupy, in (0, 1] (app/point_splat.py occupied_fraction, issue #690): the
/// cells holding a point, of the grid occupancyGrid gives. A uniform cloud is
/// 1, a few dense clumps in a box that is mostly empty their share of it; a
/// handful of far outliers fill a few cells of hundreds of thousands. ``xyz``
/// is ``rows`` points, three values each, of any floating type.
template<typename T>
inline double occupiedFraction(const T *xyz, long long rows, const double bounds[6])
{
    const double dims[3] = { bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4] };
    if (!xyz || rows <= 0 || !std::isfinite(dims[0]) || !std::isfinite(dims[1])
        || !std::isfinite(dims[2]))
        return 1.0;
    const std::array<long long, 3> n = occupancyGrid(static_cast<double>(rows), dims);
    const long long total = n[0] * n[1] * n[2];
    if (total <= 1)
        return 1.0;
    double scale[3];
    for (int i = 0; i < 3; ++i)
        scale[i] = dims[i] > 0.0 ? static_cast<double>(n[i]) / dims[i] : 0.0;
    std::vector<unsigned char> occupied(static_cast<std::size_t>(total), 0);
    for (long long r = 0; r < rows; ++r) {
        long long cell[3];
        bool finite = true;
        for (int i = 0; i < 3 && finite; ++i) {
            const double v = (static_cast<double>(xyz[3 * r + i]) - bounds[2 * i]) * scale[i];
            // A NaN or infinite coordinate has no cell (and casting it is undefined):
            // the row is left out, as the bounds leave it out.
            if (!std::isfinite(v)) {
                finite = false;
                break;
            }
            cell[i] = static_cast<long long>(
                    std::clamp(v, 0.0, static_cast<double>(n[i] - 1)));
        }
        if (finite)
            occupied[static_cast<std::size_t>((cell[0] * n[1] + cell[1]) * n[2] + cell[2])] = 1;
    }
    const long long count = std::count(occupied.begin(), occupied.end(), static_cast<unsigned char>(1));
    return static_cast<double>(std::max<long long>(count, 1)) / static_cast<double>(total);
}

/// How a cloud of splats is drawn: radius in the points' units, the
/// sightline depth in splats, and the peak opacity.
struct SplatStyle {
    double radius = 0.0;
    double depth = 1.0;
    double gain = kMaxOpacity;
};

/// Splats for ``rows`` points filling ``bounds`` (xmin, xmax, ymin, ymax,
/// zmin, zmax) at size step ``size``, as the former VBT viewer and the point
/// session (app/render_session/points.py gaussian_splat) size them: spacing
/// ∛(volume / rows) of the box, a flat axis counted as a thousandth of the
/// longest; radius = spacing × size / 8; depth = longest side / spacing (∛N
/// for a cube, unchanged by a filter that cuts a slab). ``occupied`` is the
/// share of the box the points occupy (occupiedFraction, issue #690): the
/// radius' spacing is that of the occupied volume, so clumps in a box that is
/// mostly empty get the splats of their points, not of the box. The depth
/// stays the box's, as the backend's (point_splat.splat_spacing says why).
/// ``rows`` may be fractional: a level of detail's every stride-th row of a
/// table is table / stride rows over the same box, and its larger, brighter
/// splats carry the light of the whole table.
inline SplatStyle splatStyle(const double bounds[6], double rows, double size,
                             double intensity = kIntensity, double occupied = 1.0)
{
    const double dims[3] = { bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4] };
    const double longest = std::max({ dims[0], dims[1], dims[2], 1.0e-6 });
    double volume = 1.0;
    for (const double d : dims)
        volume *= std::max(d, longest * 1.0e-3);
    const double box = std::cbrt(volume / std::max(1.0, rows));
    const double share = occupied > 0.0 && occupied <= 1.0 ? occupied : 1.0;
    SplatStyle style;
    style.radius = box * std::cbrt(share) * size / 8.0;
    style.depth = std::max(longest / box, 1.0);
    style.gain = opacityForDepth(style.depth, intensity);
    return style;
}

// ── Per-particle widths (issue #603) ─────────────────────────────────────────

/// How the interactive splats' width is chosen. The widths of the last two
/// are those of the ray-traced view at the same particles (backend
/// ``/v1/particle_render/lengths``): a smoothing-length column (Gadget HSML) or
/// half the distance to the N-th nearest particle, wrapped round a periodic
/// box; the size slider scales them.
enum class SplatWidth { Uniform, SmoothingLength, Neighbours };

/// The backend's ``size_mode`` of a width (set_point_style, /lengths).
inline const char *splatWidthKey(SplatWidth width)
{
    switch (width) {
    case SplatWidth::SmoothingLength:
        return "smoothing_length";
    case SplatWidth::Neighbours:
        return "neighbours";
    case SplatWidth::Uniform:
        break;
    }
    return "uniform";
}

inline SplatWidth splatWidthFromKey(const std::string &key)
{
    if (key == "smoothing_length")
        return SplatWidth::SmoothingLength;
    if (key == "neighbours")
        return SplatWidth::Neighbours;
    return SplatWidth::Uniform;
}

/// The ray-traced panel's default N.
inline constexpr int kDefaultNeighbours = 32;

/// A size step of this draws the ray-traced widths (smoothing length × 1): the
/// slider's own default, so slider 100 matches the ray-traced view and the
/// slider scales the widths from there (point_splat.ADAPTIVE_REFERENCE_SIZE).
inline constexpr double kAdaptiveReferenceSize = 3.0;
/// The power a splat's weight is stored under (point_splat.WEIGHT_POWER).
inline constexpr int kWeightPower = 4;
/// Added to an alpha handed to VTK's opacity function (point_splat.VTK_ALPHA_NUDGE).
inline constexpr double kAlphaNudge = 0.25 / 255.0;
/// The widest ratio of two splat radii the 8-bit alpha keeps apart: the alpha
/// is (rMin / r)^(2 / kWeightPower), so its smallest step, 1/255, is a ratio
/// of 255^(kWeightPower / 2) (point_splat.ADAPTIVE_RADIUS_RANGE). A splat
/// narrower than the widest over this is drawn at that width, a little wider
/// than it is, rather than far too bright.
inline constexpr double kAdaptiveRadiusRange = 255.0 * 255.0;   // 255^(kWeightPower / 2)
static_assert(kWeightPower == 4, "kAdaptiveRadiusRange is 255^(kWeightPower / 2)");

/// Whether a column holds a table's smoothing lengths, by the names the
/// backend knows them by (routers/particle_render.py, _SPH_LENGTHS), in any case.
inline bool isSmoothingLengthColumn(const std::string &name)
{
    std::string lower;
    for (const char c : name)
        lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower == "hsml" || lower == "hsml_stars" || lower == "smoothinglength"
            || lower == "smoothing_length";
}

/// What each of the particle views is (issue #603), as the controls, the
/// colour bar and the exports word it. Visual smoothing: a Gaussian drawn for
/// the eye, whose brightness is not a measurement. SPH reconstruction: the
/// estimate rho(x) = sum m_i W(x - x_i, h_i) of a field, normalised, in
/// physical units.
inline constexpr const char *kVisualSmoothingUniform = "visual smoothing (Gaussian, uniform width)";
inline constexpr const char *kVisualSmoothingAdaptive = "visual smoothing (Gaussian, adaptive width)";
inline constexpr const char *kSphReconstruction = "SPH reconstruction (kernel, physical units)";
/// The same estimate for a table without physical units (a generic table's
/// densities stay relative); projected_units.SMOOTHING_KINDS["kernel_relative"].
inline constexpr const char *kSphReconstructionRelative = "SPH reconstruction (kernel, relative units)";

inline const char *splatWidthCaption(SplatWidth width)
{
    return width == SplatWidth::Uniform ? kVisualSmoothingUniform : kVisualSmoothingAdaptive;
}

/// The same estimate in a 3-D render, where each particle is drawn as the Gaussian of the
/// kernel's width and the brightness is light, not a density in physical units.
inline constexpr const char *kSphReconstructionLight = "SPH reconstruction (kernel width, 3-D light)";

/// A ray-traced view's caption. What it says follows the sizes alone: particles sized by a
/// smoothing-length column are an SPH reconstruction, in a projected map (kernel integrated,
/// physical units) and in a 3-D render (the Gaussian of the kernel's width); any other size
/// (neighbours, a column) is a visual smoothing. The view's mode and its colouring do not
/// decide it (issue #728: it used to read "visual smoothing" in the 3-D render of the very
/// sizes the map calls SPH).
inline const char *raytraceCaption(bool projected, const std::string &sizeColumn)
{
    if (!isSmoothingLengthColumn(sizeColumn))
        return kVisualSmoothingAdaptive;
    return projected ? kSphReconstruction : kSphReconstructionLight;
}

/// What the backend's X-Visivo-Sph-Kernel ("<kernel>;<source>": m4, wendland_c4, wendland_c6 or
/// gauss; run, chosen or assumed) says of the kernel: "kernel: cubic spline M4 (assumed)",
/// "kernel: Wendland C6 (from the run)", "kernel: Wendland C4" (the user's choice). Empty
/// for no header (neighbour sizes, an older backend).
inline std::string kernelStatement(const std::string &header)
{
    const auto semicolon = header.find(';');
    if (header.empty() || semicolon == std::string::npos)
        return {};
    const std::string id = header.substr(0, semicolon);
    const std::string source = header.substr(semicolon + 1);
    const std::string name = id == "m4"            ? "cubic spline M4"
                           : id == "wendland_c4"   ? "Wendland C4"
                           : id == "wendland_c6"   ? "Wendland C6"
                           : id == "gauss"         ? "Gaussian"
                                                   : id;
    return "kernel: " + name
            + (source == "run" ? " (from the run)" : source == "assumed" ? " (assumed)" : "");
}

/// The kernel header a view states its kernel from: the panel's own choice (@p chosen, one of
/// the kernel ids; empty or "auto" for the automatic one) is known before the backend answers
/// and is always the kernel in use, so it is stated as chosen; otherwise the backend's answer
/// (@p backendHeader), which says whether the run states the kernel or it is assumed. A "chosen"
/// answer kept from before the user went back to automatic is not the kernel in use any more.
inline std::string kernelHeaderFor(const std::string &chosen, const std::string &backendHeader)
{
    if (!chosen.empty() && chosen != "auto")
        return chosen + ";chosen";
    const auto semicolon = backendHeader.find(';');
    if (semicolon != std::string::npos && backendHeader.substr(semicolon + 1) == "chosen")
        return {};
    return backendHeader;
}

/// The caption with the kernel statement after it, for a view sized by smoothing lengths; the
/// caption alone for any other.
inline std::string captionWithKernel(const std::string &caption, const std::string &kernelHeader)
{
    const bool sph = caption == kSphReconstruction || caption == kSphReconstructionRelative
            || caption == kSphReconstructionLight;
    const std::string kernel = sph ? kernelStatement(kernelHeader) : std::string();
    return kernel.empty() ? caption : caption + " \xC2\xB7 " + kernel;   // " · "
}

/// @p caption for a map whose units are @p physical or not (the backend's
/// X-Visivo-Projected-Unit is "relative"): an SPH reconstruction says which.
inline std::string unitsCaption(const std::string &caption, bool physical)
{
    return !physical && caption == kSphReconstruction ? std::string(kSphReconstructionRelative)
                                                      : caption;
}

/// Splats sized per particle: the widths, in the table's units, and the alpha
/// that carries each splat's weight (point_splat.adaptive_splat_radii and
/// adaptive_splat_weights, which the tests pin to the same numbers).
struct AdaptiveSplats {
    std::vector<float> radius;
    std::vector<float> alpha;   ///< float in (0, 1], 8-bit steps, for the opacity array
    double scale = 1.0;         ///< the heaviest splat's weight: × the uniform gain
};

/// ``lengths``: the widths the backend gave each row (NaN or not above 0: none,
/// the row takes @p uniformRadius). The Gaussian's width is the length ×
/// @p sizeStep / kAdaptiveReferenceSize × the cube root of @p population (the
/// rows the view draws) over @p drawn (those on screen), as a sample's
/// uniform splats are wider. Every splat carries the light of a uniform one
/// (issue #457): its peak is the uniform peak × (uniform / radius)², so a
/// pixel's brightness is the projected number density whatever the widths and
/// the number of rows drawn; the weights are stored as the alpha, the
/// weight over the heaviest to the power 1 / kWeightPower. No radius is below
/// the widest over kAdaptiveRadiusRange: past that the 8-bit weight cannot
/// tell the light apart, and a particle drawn slightly wider than its length
/// keeps the light within the 8-bit quantisation instead of far too bright.
inline AdaptiveSplats adaptiveSplats(const std::vector<float> &lengths, double uniformRadius,
                                     double sizeStep, double population, double drawn)
{
    AdaptiveSplats out;
    const double grow = std::cbrt(std::max(1.0, population / std::max(1.0, drawn)));
    const double factor = sizeStep / kAdaptiveReferenceSize * grow;
    out.radius.resize(lengths.size());
    std::vector<double> radius(lengths.size());
    double widest = 0.0;
    for (std::size_t i = 0; i < lengths.size(); ++i) {
        double r = static_cast<double>(lengths[i]) * factor;
        if (!(std::isfinite(r) && r > 0.0))
            r = uniformRadius;
        radius[i] = r;
        widest = std::max(widest, r);
    }
    std::vector<double> weight(lengths.size());
    double top = 0.0;
    for (std::size_t i = 0; i < lengths.size(); ++i) {
        const double r = std::max(radius[i], widest / kAdaptiveRadiusRange);
        out.radius[i] = static_cast<float>(r);
        weight[i] = (uniformRadius / r) * (uniformRadius / r);
        top = std::max(top, weight[i]);
    }
    out.scale = top > 0.0 ? top : 1.0;
    out.alpha.resize(lengths.size());
    for (std::size_t i = 0; i < lengths.size(); ++i) {
        const double a = std::pow(weight[i] / out.scale, 1.0 / kWeightPower);
        const double steps = std::clamp(std::rint(a * 255.0), 1.0, 255.0);
        out.alpha[i] = static_cast<float>(steps / 255.0 + kAlphaNudge);
    }
    return out;
}

} // namespace ParticleSplatDefaults

#endif
