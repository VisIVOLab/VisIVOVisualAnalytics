"""Additive splats drawn by the VR page's rule (issue #262), for the point
session's refined stereo frames (render_session/_stereo_points.py).

While the view moves, the VR page draws a sample of a point table itself
(static/vr/js/points.js); when it holds still the backend draws every row and
the page blends that frame in. With splats the backend's frame has to look
like the page's: the same splat size, brightness and colours. VTK's Gaussian
mapper could not give that. From VTK 9.4 it projects each splat with the
camera's view-to-clip matrix divided by the view-space depth (EWA splatting),
which assumes the view is in the projection's units: the stereo camera has a
view in table units and a projection that scales them to metres, so every
splat came out smaller by that scale (1/20 for a box 20 units wide, 1/50 for a
50 Mpc snapshot: almost nothing drawn, the frame nearly black). Older VTK (the
POWER9 EGL image's 9.3.1) sizes them otherwise, and none of them has the
page's floor for sub-pixel splats. So the stereo splats are drawn here, on the
CPU, by the page's own shader:

- a splat is a square ``clamp(px, 1, MAX_PX)`` page pixels wide (an
  instanced quad on the page since issue #263, a point sprite before),
  ``px = 6 r s P11 H / 2 / depth`` (r the splat radius in table units, s the
  table-to-metre scale, P11 H / 2 the projection's pixels per metre at 1 m,
  depth in metres): out to 3 sigma of a Gaussian of sigma r; a point is
  clipped by the near and far planes only (OpenGL ES 3.0 §2.17), so a sprite
  centred just outside the view still lights its edge;
- each covered pixel adds ``colour × exp(-d² / 2) × opacity × max(min(px, 1), 0.25)``,
  ``d`` = 6 × (pixel centre - sprite centre) / sprite width: sub-pixel splats
  keep their light instead of dropping out;
- the splat radius follows the page's sample (``splat_style``): the page sizes
  its splats for the rows it draws (radius × ∛(table rows / sampled rows)), and
  the backend, which draws every row, uses that radius and weights each row by
  sampled rows / rows drawn, so its frame shows what the preview shows in
  expectation, without the sample's noise.

The picture is drawn at the page's own eye size, then put over the page's
background as the page does: tone-mapped (:func:`tone_map`, issue #263: the
page adds its splats into a half-float target and maps that onto the frame)
or, for a page without one, clamped as its 8-bit framebuffer clamps it; a
smaller frame (refinement at 0.6×, an eye capped by the link) is that picture
averaged over the page pixels each frame pixel covers. The light is summed in
floating point, the page's in half floats (or rounded to 8 bits at every
addition): the two agree in expectation, not pixel for pixel.
"""
from __future__ import annotations

import math

import numpy as np

try:   # numba is a backend dependency; the fallback only keeps imports working
    from numba import get_num_threads, njit, prange
except ImportError:   # pragma: no cover
    njit = None
    prange = range

from .numba_parallel import LOCK as PARALLEL

#: The page's widest splat (points.js MAX_SPLAT_PX, page pixels: instanced
#: quads, issue #263) and a page's from before (v1: point sprites, 64 px).
MAX_PX = 256.0
LEGACY_MAX_PX = 64.0
#: The tone curves of the page's splats (:func:`rule_tone`).
TONE_MAPS = ("none", "exposure")
#: The page's splat rules (set_point_style ``splat_rule``, issue #263), by
#: what its splats are added into:
#: - ``v1``: the rule before #263 (8-bit target, the desktop's opacity, the
#:   light clamped): what an older page, which sends none, draws;
#: - ``v2-8bit``: a page without a float target: the same numbers as v1
#:   (opacity over size² would put a size-12 splat at 0.05/144, below half
#:   an 8-bit step: the preview would go black);
#: - ``v2-f16``: half floats: opacity over size², at least F16_OPACITY_FLOOR,
#:   tone-mapped;
#: - ``v2-f32``: float32: opacity over size², tone-mapped.
SPLAT_RULES = ("v1", "v2-8bit", "v2-f16", "v2-f32")
#: The faintest splat in a half-float target: at a pixel's light of about 1 a
#: half float's step is 2^-10, and additions below half of it are dropped;
#: 1/512 keeps a splat's core above that up to a light of about 4.
F16_OPACITY_FLOOR = 1.0 / 512.0
#: A splat's opacity in an 8-bit target counts in steps of its channel (issue
#: #447): VTK keeps it as the 8-bit alpha of the splat's colour and adds the
#: splats into an 8-bit framebuffer, where an opacity of 1/255 was stored 22 %
#: low, a step more or less moved the brightness by a quarter, and the dark
#: end of a colour map or a kernel's wings added nothing. So there it is a
#: whole number of steps, at least ALPHA_STEPS_MIN, and a cloud deeper than
#: about 48 splats along its longest sightline comes out brighter than the
#: nominal 1.5 (about 2.1x at a million rows, 3.2x at 3.66 M, 4.5x at 10 M):
#: the VR page's 8-bit targets (points.js splatOpacity) still draw so. A
#: float target has no such store and takes 1.5 / depth unquantised, at most
#: FLOAT_OPACITY_MAX and with no floor (issue #457: the former floor of 0.005
#: brightened a table from about 2.7e7 rows): the VR page's float targets,
#: and VTK's Gaussian splats drawn by :func:`vtk_splat_shader` into a float
#: target (the point session; the desktop's VTK scene is to follow). The cap
#: dims only clouds a few splats deep (below about 200 rows in a cube at the
#: standard intensity).
ALPHA_STEPS_MIN = 8
ALPHA_STEPS_MAX = 64
FLOAT_OPACITY_MAX = 0.25
#: The splat rules that add into a float target (no 8-bit store).
FLOAT_RULES = ("v2-f16", "v2-f32")
#: Added to an opacity given to VTK's opacity function: VTK truncates to its
#: 8-bit step, and k / 255 × 255 can come out a hair below k; a quarter step
#: above lands on k whether it truncates or rounds.
VTK_ALPHA_NUDGE = 0.25 / 255.0
#: Rec. 709 luminance (points.js LUMA).
_LUMA = np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
#: The page's floor on a sub-pixel splat's light (points.js FS, max(vSplat, 0.25)).
SUBPIXEL_FLOOR = 0.25
#: The threads' own images, at most: their memory (here 256 MB) and count.
_CHUNK_BYTES = 256 << 20
_MAX_CHUNKS = 8
_ROWS_PER_CHUNK = 65536


def rule_max_px(rule: str) -> float:
    """The widest splat of a splat rule (SPLAT_RULES): a page from before
    #263 (v1, no rule sent) capped its point sprites at 64 px, a v2 page's
    quads at 256."""
    return LEGACY_MAX_PX if rule == "v1" else MAX_PX


def rule_tone(rule: str) -> str:
    """The tone curve of a splat rule (SPLAT_RULES)."""
    return "exposure" if rule in ("v2-f16", "v2-f32") else "none"


def splat_opacity(depth: float, intensity: float = 35.0, steps: bool = True) -> float:
    """The per-splat opacity for ``depth`` splats along the longest sightline:
    1.5 / depth at the standard intensity (35), in whole 8-bit steps (half
    up) from ALPHA_STEPS_MIN to ALPHA_STEPS_MAX, in the same operations as
    the desktop's and the page's copies so the three agree to the bit. With
    ``steps`` false (a float target, which has no 8-bit store) it is not
    quantised, only kept at most FLOAT_OPACITY_MAX: the light of N splats
    then stays the same for any N, at an exposure that is the intensity
    alone (1.5 x intensity / 35), so two views at one intensity compare."""
    if not (math.isfinite(depth) and depth > 0.0):
        return ALPHA_STEPS_MAX / 255.0 if steps else FLOAT_OPACITY_MAX
    if not steps:
        return min(1.5 * float(intensity) / (35.0 * depth), FLOAT_OPACITY_MAX)
    k = math.floor(1.5 * float(intensity) / (35.0 * depth) * 255.0 + 0.5)
    return min(max(k, ALPHA_STEPS_MIN), ALPHA_STEPS_MAX) / 255.0


def rule_opacity(opacity: float, size: float, rule: str) -> float:
    """The desktop's splat opacity as a splat rule (SPLAT_RULES) draws it:
    over size² in a float target (the size step changes the size, not the
    brightness; floored in half floats), as it is in an 8-bit one."""
    if rule not in SPLAT_RULES:
        raise ValueError(f"splat_rule must be one of {SPLAT_RULES}.")
    if rule == "v2-f32":
        return opacity / (float(size) * float(size))
    if rule == "v2-f16":
        return max(opacity / (float(size) * float(size)), F16_OPACITY_FLOOR)
    return opacity


#: Rows per cell the occupancy grid aims at (:func:`occupied_fraction`): a
#: uniform cloud then leaves a cell empty with probability e^-8 (3 in 10 000).
OCCUPANCY_ROWS_PER_CELL = 8
#: The most cells of the occupancy grid (2 MB of flags), reached from about
#: 17 million rows; a 10 M-row sample gets 108 cells a side.
OCCUPANCY_CELLS_MAX = 1 << 21
#: Rows read as float64 at a time: the temporaries stay near 10 MB whatever
#: the sample (test_vr_layers.py::test_sample_peak_memory_per_row).
_OCCUPANCY_CHUNK = 1 << 16


def occupancy_grid(n_rows: int, dims) -> tuple[int, int, int]:
    """Cells a side of the occupancy grid for ``n_rows`` points in a box of
    ``dims``: cubes of one size, as many as rows / OCCUPANCY_ROWS_PER_CELL (at
    most OCCUPANCY_CELLS_MAX, at least one), a flat axis counted as a
    thousandth of the longest as the splat spacing counts it."""
    longest = max(max(dims), 1.0e-30)
    sides = [max(d, longest * 1.0e-3) for d in dims]
    target = min(max(n_rows / OCCUPANCY_ROWS_PER_CELL, 1.0), float(OCCUPANCY_CELLS_MAX))
    # An axis thinner than the cell is one cell, and the others share the
    # target between them (a plane of points is a 2-D grid, not a 3-D one
    # with a layer of cells): the edge is worked out again without it.
    # An axis with no extent at all is one cell from the start.
    free = [i for i in range(3) if dims[i] > 0.0]
    if not free:
        return (1, 1, 1)
    while True:
        share = math.prod(sides[i] for i in free) / target
        edge = math.cbrt(share) if len(free) == 3 else share ** (1.0 / len(free))
        thin = [i for i in free if sides[i] < edge]
        if not thin or len(thin) == len(free):
            break
        free = [i for i in free if i not in thin]
    # Rounded down: the grid never has more cells than the target, so a
    # uniform cloud keeps at least OCCUPANCY_ROWS_PER_CELL rows in a cell.
    return tuple(max(1, int(sides[i] / edge)) if i in free else 1 for i in range(3))


def occupied_fraction(xyz: np.ndarray, lo, hi, extent=None) -> float:
    """The share of the bounding box ``lo`` .. ``hi`` the points occupy, in (0, 1]:
    the cells holding at least one point, of a grid of cubes sized by
    :func:`occupancy_grid` over the box. A uniform cloud gives 1 (so its splats
    keep the size the box sets); a zoom-in with its few dense clumps in a box
    that spans a whole simulation gives the clumps' share. A handful of far
    outliers each fill a cell of hundreds of thousands, so they do not move
    it. ``xyz`` is (n, 3), read in chunks. ``extent``: the box's sides in the
    table's units when ``xyz`` is in coordinates scaled per axis (a sample's
    local ones, point_sample.place_rows): the cells are cubes of those, not of
    the scaled box. Default ``hi - lo``.

    The one estimator of the occupied volume: the sample's header
    (``X-Visivo-Occupied-Fraction``) and the point session both use it. The
    estimate depends a little on the rows it is made from (the grid is as fine
    as they allow), so a refined frame takes the page's number from its pose
    (``occupied_fraction``) rather than its own."""
    n = len(xyz)
    lo = np.asarray(lo, dtype=np.float64)
    dims = np.asarray(hi, dtype=np.float64) - lo
    if n == 0 or not np.all(np.isfinite(dims)):
        return 1.0
    sides = dims if extent is None else np.asarray(extent, dtype=np.float64)
    counts = occupancy_grid(n, sides)
    total = counts[0] * counts[1] * counts[2]
    if total <= 1:
        return 1.0
    # Cell index per axis = floor((x - lo) / extent * cells); a flat axis has
    # one cell, whatever its value.
    scale = np.array([c / d if d > 0.0 else 0.0 for c, d in zip(counts, dims)])
    top = np.array(counts, dtype=np.int64) - 1
    occupied = np.zeros(total, dtype=bool)
    for start in range(0, n, _OCCUPANCY_CHUNK):
        part = np.asarray(xyz[start:start + _OCCUPANCY_CHUNK], dtype=np.float64)
        # A row with a NaN or infinite coordinate has no cell (its integer cast
        # is meaningless): left out, as the bounds leave it out.
        part = part[np.isfinite(part).all(axis=1)]
        if not len(part):
            continue
        cell = np.clip(((part - lo) * scale).astype(np.int64), 0, top)
        occupied[(cell[:, 0] * counts[1] + cell[:, 1]) * counts[2] + cell[:, 2]] = True
    return max(int(occupied.sum()), 1) / total


def splat_spacing(bounds, rows: float, occupied: float = 1.0) -> tuple[float, float, float]:
    """``(spacing, box_spacing, longest)`` of ``rows`` points in ``bounds`` (a
    flat axis counted as a thousandth of the longest). ``box_spacing`` is
    ∛(box volume / rows); ``spacing`` is the one that sizes the splats,
    ∛(occupied volume / rows): the box volume times ``occupied``
    (:func:`occupied_fraction`), so a clustered cloud, most of whose box is
    empty, gets the spacing of its points and not of the box (issue #690). A
    uniform one has ``occupied`` 1: the box's spacing, as before.

    The depth behind the opacity stays ``longest / box_spacing``: the occupied
    volume is the box shrunk evenly, the sightline through it holds
    the same ∛N splats, and the splat's area falls as the occupied area does,
    so the light per pixel is what a uniform cloud of that depth gives."""
    dims = [bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4]]
    longest = max(max(dims), 1.0e-6)
    volume = math.prod(max(d, longest * 1.0e-3) for d in dims)
    box = math.cbrt(volume / max(1.0, float(rows)))
    fraction = occupied if 0.0 < occupied <= 1.0 else 1.0
    return box * math.cbrt(fraction), box, longest


def splat_style(bounds, total_rows: int, sample_rows: int, size: float,
                intensity: float, rule: str = "v1",
                occupied: float = 1.0) -> tuple[float, float, float]:
    """``(radius, opacity, sample_radius)`` in table units, as the VR page's
    ``splatStyle`` (static/vr/js/points.js) works them out: spacing ∛(occupied
    volume / total rows) of the box the points fill (:func:`splat_spacing`: a
    flat axis counted as a thousandth of the longest; ``occupied`` the share of
    the box the points occupy, 1 when unknown), radius = spacing × size / 8, the
    sample's radius larger by ∛(total / sample rows), and opacity = 1.5 / D at
    the standard intensity (:func:`splat_opacity`: whole 8-bit steps, at least
    8, in an 8-bit target; unquantised in a float one), as the splat ``rule``
    draws it (:func:`rule_opacity`: over size² in a float target, issue
    #263). D is the longest side over the spacing of the rows drawn: the
    sample's for a v2 rule (issue #457), so S splats of the sample's radius
    carry the light of the whole table whatever S is (from the table's rows,
    the sample showed (S / N)^(1/3) of it: a third for a million rows of 30
    million); the table's for v1, as a page from before draws it. With every
    row sampled, in an 8-bit target, it is
    :func:`app.render_session.points.gaussian_splat`'s radius with its
    opacity in 8-bit steps."""
    spacing, box, longest = splat_spacing(bounds, total_rows, occupied)
    radius = spacing * float(size) / 8.0
    grow = math.cbrt(max(1.0, total_rows / max(1, sample_rows)))
    depth = max(longest / (box if rule == "v1" else box * grow), 1.0)
    opacity = rule_opacity(splat_opacity(depth, intensity, rule not in FLOAT_RULES), size, rule)
    return radius, opacity, radius * grow


#: The power a per-particle splat weight is stored under (issue #603): the
#: weight reaches VTK as the 8-bit alpha of the splat's colour, linear steps
#: of 1/255 that cannot span the 1:10^6 the peaks of splats of different
#: widths cover, so the alpha holds the weight's 1/4th root and the fragment
#: code raises it again.
WEIGHT_POWER = 4
#: A splat width of 1 for per-particle sizes is the size step this one is
#: (the slider's own default, 3): there the widths are those of the
#: ray-traced view (smoothing length x 1).
ADAPTIVE_REFERENCE_SIZE = 3.0
#: The widest ratio of two splat radii whose light the 8-bit alpha keeps
#: apart: the alpha is (r_min / r)^(2 / WEIGHT_POWER), so its smallest step,
#: 1/255, is a radius ratio of 255^(WEIGHT_POWER / 2) = 65025.
#: A splat narrower than the widest over this is drawn at that width, a
#: little wider than it is, rather than far too bright.
ADAPTIVE_RADIUS_RANGE = 255.0 ** (WEIGHT_POWER / 2.0)


#: The alpha a VTK splat is drawn with, as the literal the shader holds: its
#: light goes into the colour instead. VTK's tone-mapping pass puts the float
#: target back as ``A * clamp(rgb) + (1 - A) * rgb``, A being the alpha the
#: splats accumulated, which for additive splats (blend factors SRC_ALPHA, ONE
#: on every channel) is the sum of the *squares* of their opacities: a pixel
#: whose light exceeds 1 and whose squares add up past 1 came out black
#: (issue #603, dense cores). A constant this small keeps A far below 1 for
#: any number of splats. ParticleSplatDefaults::kSplatAlphaLiteral.
SPLAT_ALPHA = "1.0e-4"


def vtk_splat_shader(gain: float, weight_power: int = 1) -> str:
    """The fragment code (vtkPointGaussianMapper::SetSplatShaderCode) of a
    VTK Gaussian splat of peak opacity ``gain`` (:func:`splat_opacity` with
    ``steps`` false), for a mapper whose opacity function is 1 and whose
    renderer adds the splats into a float target (vtkToneMappingPass,
    clamped): VTK's own code takes the opacity from the colour's 8-bit
    alpha, which cannot hold 1.5 / depth (issue #457). Written for the point
    session and for the desktop's VTK scene to share; VTK 9.3 has both.
    ``weight_power`` above 1: the alpha holds each splat's weight to the
    power 1 / ``weight_power`` (:func:`adaptive_splat_weights`) and the
    code raises it back, ``gain`` being the peak of the heaviest."""
    g = float(gain)
    if not (math.isfinite(g) and g >= 0.0):
        raise ValueError("A splat's gain must be a finite number, at least 0.")
    decode = ("opacity" if weight_power == 1
              else f"pow(opacity, {float(weight_power):.1f})")
    return ("//VTK::Color::Impl\n"
            "  float dist2 = dot(offsetVCVSOutput.xy, offsetVCVSOutput.xy);\n"
            f"  float splatLight = {decode} * exp(-0.5 * dist2) * {g:.9e};\n"
            f"  opacity = {SPLAT_ALPHA};\n"
            f"  ambientColor *= splatLight / {SPLAT_ALPHA};\n"
            f"  diffuseColor *= splatLight / {SPLAT_ALPHA};\n")


def adaptive_splat_radii(lengths, uniform_radius: float, multiplier: float,
                         widening: float) -> np.ndarray:
    """The Gaussian widths of splats sized per particle (issue #603), float32
    in the table's units: each particle's length (a smoothing length, or half
    the distance to its N-th neighbour, as the ray-traced view sizes it)
    times ``multiplier`` (the size step over ADAPTIVE_REFERENCE_SIZE) and
    ``widening``, the cube root of the population over the particles drawn
    (a sample's splats are wider, as the uniform ones are). A particle with
    no length (NaN, not above 0) gets ``uniform_radius``. No radius is below
    the widest over ADAPTIVE_RADIUS_RANGE: past that the 8-bit weight cannot
    tell the light apart (:func:`adaptive_splat_weights`), and a particle
    drawn slightly wider than its length keeps the light within the 8-bit
    quantisation instead of far too bright."""
    r = np.asarray(lengths, dtype=np.float64) * (float(multiplier) * float(widening))
    ok = np.isfinite(r) & (r > 0.0)
    r = np.where(ok, r, float(uniform_radius))
    if len(r):
        r = np.maximum(r, float(r.max()) / ADAPTIVE_RADIUS_RANGE)
    return r.astype(np.float32)


def adaptive_splat_weights(radius, uniform_radius: float) -> tuple[np.ndarray, float]:
    """``(alpha, scale)`` for splats of width ``radius`` (per particle): every
    splat carries the light a uniform splat does (issue #457), so its peak is
    the uniform one times (uniform_radius / radius)^2 and the brightness of
    a pixel is the projected number density, whatever the widths and the
    number of particles drawn. ``alpha``: float32 in (0, 1], the weights
    over the heaviest to the power 1 / WEIGHT_POWER, in 8-bit steps as VTK
    stores them (the opacity array's values). ``radius`` is what
    :func:`adaptive_splat_radii` gives, within ADAPTIVE_RADIUS_RANGE (65025)
    of its widest: past that the smallest alpha step would stand for a
    weight too large and the light would not be conserved. ``scale``: the
    heaviest's weight, which multiplies the uniform gain."""
    r = np.asarray(radius, dtype=np.float64)
    weight = (float(uniform_radius) / r) ** 2
    top = float(weight.max()) if len(weight) else 1.0
    alpha = (weight / top) ** (1.0 / WEIGHT_POWER)
    steps = np.clip(np.rint(alpha * 255.0), 1.0, 255.0)
    return ((steps / 255.0) + VTK_ALPHA_NUDGE).astype(np.float32), top


if njit is not None:
    @njit(parallel=True, cache=True, nogil=True)
    def _splat(xyz, codes, lut, solid, clip, eye_z, diameter, amp, max_px, out):
        """Adds every row's splat to ``out`` (chunks × height × width × 3,
        float32, bottom row first, the page's pixels): chunk c takes the c-th
        share of the rows into its own image, so no two threads add to one
        pixel. ``clip``: 4 × 4, the rows' local coordinates to clip space;
        ``eye_z``: 4 numbers, to the eye's z in metres; ``diameter``: the
        sprite width in pixels at 1 m; ``amp``: opacity × the row weight.
        ``codes`` index ``lut`` (n × 3) over 0..65535, or ``solid`` colours
        every row."""
        n_chunks, height, width = out.shape[0], out.shape[1], out.shape[2]
        n = xyz.shape[0]
        n_lut = lut.shape[0]
        step = (n + n_chunks - 1) // n_chunks
        reach = int(max_px) + 2
        for chunk in prange(n_chunks):
            img = out[chunk]
            fx = np.empty(reach, dtype=np.float64)
            for i in range(chunk * step, min(n, (chunk + 1) * step)):
                x = np.float64(xyz[i, 0])
                y = np.float64(xyz[i, 1])
                z = np.float64(xyz[i, 2])
                cw = clip[3, 0] * x + clip[3, 1] * y + clip[3, 2] * z + clip[3, 3]
                if not cw > 0.0:
                    continue
                cz = clip[2, 0] * x + clip[2, 1] * y + clip[2, 2] * z + clip[2, 3]
                # Points are clipped by the near and far planes alone.
                if cz < -cw or cz > cw:
                    continue
                cx = clip[0, 0] * x + clip[0, 1] * y + clip[0, 2] * z + clip[0, 3]
                cy = clip[1, 0] * x + clip[1, 1] * y + clip[1, 2] * z + clip[1, 3]
                wx = (cx / cw + 1.0) * 0.5 * width
                wy = (cy / cw + 1.0) * 0.5 * height
                ez = eye_z[0] * x + eye_z[1] * y + eye_z[2] * z + eye_z[3]
                px = diameter / max(1.0e-4, -ez)
                sprite = min(max(px, 1.0), max_px)
                half = 0.5 * sprite
                # The pixels whose centre lies in [w - half, w + half); a
                # centre far outside the view (its NDC beyond ±1e6) has none.
                if not (abs(wx) < 1.0e9 and abs(wy) < 1.0e9):
                    continue
                i0 = max(0, int(math.ceil(wx - half - 0.5)))
                i1 = min(width - 1, int(math.ceil(wx + half - 0.5)) - 1)
                j0 = max(0, int(math.ceil(wy - half - 0.5)))
                j1 = min(height - 1, int(math.ceil(wy + half - 0.5)) - 1)
                if i1 < i0 or j1 < j0:
                    continue
                light = amp * max(min(max(px, 0.0), 1.0), SUBPIXEL_FLOOR)
                if solid:
                    r, g, b = lut[0, 0], lut[0, 1], lut[0, 2]
                else:
                    c = (np.int64(codes[i]) * n_lut) >> 16
                    r, g, b = lut[c, 0], lut[c, 1], lut[c, 2]
                # exp(-(s² + t²) / 2) = exp(-s² / 2) exp(-t² / 2): one factor
                # per column and per row of the sprite.
                for ii in range(i0, i1 + 1):
                    s = 6.0 * (ii + 0.5 - wx) / sprite
                    fx[ii - i0] = math.exp(-0.5 * s * s)
                for jj in range(j0, j1 + 1):
                    t = 6.0 * (jj + 0.5 - wy) / sprite
                    vy = light * math.exp(-0.5 * t * t)
                    for ii in range(i0, i1 + 1):
                        v = vy * fx[ii - i0]
                        img[jj, ii, 0] += v * r
                        img[jj, ii, 1] += v * g
                        img[jj, ii, 2] += v * b


def splat_light(xyz: np.ndarray, codes: np.ndarray | None, lut: np.ndarray,
                local_to_eye: np.ndarray, projection: np.ndarray, width: int, height: int,
                radius_m: float, amp: float, max_px: float = MAX_PX) -> np.ndarray:
    """One eye's splats at ``width × height`` (the page's eye size), float32
    light ``height × width × 3``, bottom row first, before the background;
    each splat at most ``max_px`` page pixels wide (:func:`rule_max_px`).

    ``xyz``: the rows' local float32 coordinates; ``local_to_eye``: them to the
    eye's view space in metres (view @ model @ data_to_model @ local_to_table);
    ``projection``: the page's for that eye; ``radius_m``: the splat radius in
    metres (sample radius × table-to-metre scale); ``amp``: opacity × the row
    weight; ``codes`` index ``lut`` (n × 3, 0..1) over 0..65535, None for one
    colour (``lut[0]``)."""
    if njit is None:   # pragma: no cover
        raise RuntimeError("Splatting needs numba.")
    height, width = int(height), int(width)
    clip = np.ascontiguousarray(projection @ local_to_eye, dtype=np.float64)
    eye_z = np.ascontiguousarray(local_to_eye[2], dtype=np.float64)
    # The page: uRadius = 6 r (model) × model scale × P11 × H / 2.
    diameter = 6.0 * radius_m * float(projection[1, 1]) * height * 0.5
    lut = np.ascontiguousarray(lut, dtype=np.float32)
    solid = codes is None
    if solid:
        codes = np.zeros(1, dtype=np.uint16)
    # One image per thread (no two threads add to a pixel), summed after.
    chunks = max(1, min(get_num_threads(), _MAX_CHUNKS, len(xyz) // _ROWS_PER_CHUNK,
                        _CHUNK_BYTES // max(1, 12 * height * width)))
    out = np.zeros((chunks, height, width, 3), dtype=np.float32)
    with PARALLEL:   # one parallel kernel at a time (app/numba_parallel.py)
        _splat(np.ascontiguousarray(xyz, dtype=np.float32), np.ascontiguousarray(codes),
               lut, solid, clip, eye_z, float(diameter), float(amp), float(max_px), out)
    return out[0] if chunks == 1 else out.sum(axis=0, dtype=np.float32)


def area_average(a: np.ndarray, n_out: int, axis: int) -> np.ndarray:
    """``a`` reduced to ``n_out`` samples along ``axis`` (n_out ≤ its length),
    each the mean of the input over its footprint, partial pixels weighted by
    their overlap: differences of the running integral (a cumulative sum,
    linear within a pixel) at the footprints' edges. Pillow's BOX filter
    weighs whole pixels instead, which at 0.6× lost a sixth of a thin
    line's light."""
    a = np.moveaxis(np.asarray(a, dtype=np.float64), axis, 0)
    n = a.shape[0]
    integral = np.concatenate([np.zeros((1,) + a.shape[1:]), np.cumsum(a, axis=0)])
    edges = np.arange(n_out + 1) * (n / n_out)
    whole = np.minimum(np.floor(edges).astype(np.int64), n - 1)
    frac = (edges - whole).reshape((-1,) + (1,) * (a.ndim - 1))
    at = integral[whole] + frac * a[whole]
    return np.moveaxis((at[1:] - at[:-1]) * (n_out / n), 0, axis)


def tone_map(light: np.ndarray) -> np.ndarray:
    """The page's tone curve (points.js toneMap and its resolve shader): the
    luminance Y of each pixel's light goes to 1 - exp(-Y), the three channels
    follow it (the hue is kept), and a channel still above 1 scales the
    three down. A new float32 array."""
    rgb = np.asarray(light, dtype=np.float32)
    y = rgb @ _LUMA
    with np.errstate(divide="ignore", invalid="ignore"):
        f = np.where(y > 0, -np.expm1(-y) / y, 0.0).astype(np.float32)
    out = rgb * f[..., None]
    peak = out.max(axis=-1, keepdims=True)
    np.divide(out, peak, out=out, where=peak > 1.0)
    return out


def page_frame(light: np.ndarray, background, width: int, height: int,
               tone: str = "none") -> np.ndarray:
    """The page's picture of ``light`` (its eye size): tone-mapped
    (``tone`` ``"exposure"``, :func:`tone_map`) or not, added to
    ``background`` (0..1) and clamped, as the page's additive blend over its
    clear colour; then, for a smaller frame, averaged over the page pixels
    each frame pixel covers (:func:`area_average`). RGBX uint8
    ``height × width × 4``, the stereo frame's layout."""
    if tone == "exposure":
        light = tone_map(light)
    elif tone != "none":
        raise ValueError(f"tone must be one of {TONE_MAPS}.")
    rgb = light + np.asarray(background, dtype=np.float32)
    np.clip(rgb, 0.0, 1.0, out=rgb)
    if rgb.shape[:2] != (height, width):
        # A channel at a time (the running integral is float64).
        rgb = np.stack([area_average(area_average(rgb[..., c], height, 0), width, 1)
                        for c in range(3)], axis=-1)
    # In place (rgb is ours): a 1600 × 1000 eye took 34 ms with temporaries.
    rgb = np.asarray(rgb, dtype=np.float32)
    rgb *= np.float32(255.0)
    rgb += np.float32(0.5)
    np.clip(rgb, 0.0, 255.0, out=rgb)
    out = np.empty((height, width, 4), dtype=np.uint8)
    np.copyto(out[..., :3], rgb, casting="unsafe")      # truncation: the + 0.5 rounds
    out[..., 3] = 255
    return out


def splat_eye(xyz, codes, lut, local_to_eye, projection, width: int, height: int,
              radius_m: float, amp: float, background,
              page_size: tuple[int, int] | None = None, tone: str = "none",
              max_px: float = MAX_PX) -> np.ndarray:
    """One eye's frame (RGBX uint8, bottom row first): the splats drawn at the
    page's eye size ``page_size`` (width, height; default, or when not larger,
    the frame's) by :func:`splat_light` (``max_px``), then :func:`page_frame`
    (``tone``)."""
    pw, ph = page_size if page_size else (width, height)
    pw, ph = int(round(pw)), int(round(ph))
    if pw < width or ph < height:      # never drawn below the frame's size
        pw, ph = width, height
    light = splat_light(xyz, codes, lut, local_to_eye, projection, pw, ph, radius_m, amp, max_px)
    return page_frame(light, background, width, height, tone)


# ── The same splats ray-traced (issue #264) ──────────────────────────────────
#
# The ray-traced particle renderer (app/particle_raytrace.py, issue #101)
# composites Gaussian kernels exp(-d² / R²) per image tile, in floating point,
# each particle's light conserved down to a kernel one pixel wide; it can also
# give each pixel the depth its light comes from. For a refined frame it draws
# the page's splats: a sprite of sigma = width / 6 pixels is the kernel of
# R = √2 sigma, and each kernel's peak column is set so that it carries the
# light the page's sprite carries in expectation (its sub-pixel floor
# included), so the frame matches the preview as the splats above do, with
# every particle drawn smooth instead of on the pixel it falls in.

#: The kernels are drawn out to 3 sigma, as the page's sprites: 3 / √2 R.
RT_CUTOFF = 3.0 / math.sqrt(2.0)
#: The narrowest kernel, in pixels (R; sigma = R / √2 = 0.53 px): a smaller
#: splat is widened to it with its light kept. Sampled at the pixel centres a
#: Gaussian of that sigma sums to its integral within 1 % wherever it falls
#: (Poisson summation: 2 exp(-2 pi² sigma²) per axis), with a footprint of
#: about 9 pixels where R = 1 (particle_raytrace's floor) costs 14.
RT_MIN_RADIUS_PX = 0.75
#: ∫∫ of exp(-(s² + t²) / 2) over the page's square sprite (out to 3 sigma)
#: over 2 pi: erf(3 / √2)²; and of the kernel exp(-r² / R²) over its disc (out
#: to RT_CUTOFF R) over pi R²: 1 - exp(-4.5).
_SPRITE_SHARE = math.erf(3.0 / math.sqrt(2.0)) ** 2
_KERNEL_SHARE = 1.0 - math.exp(-RT_CUTOFF ** 2)


if njit is not None:
    @njit(parallel=True, cache=True, nogil=True)
    def _project_kernels(xyz, clip, eye_z, diameter, max_px, min_r, width, height,
                         sx, sy, radius, weight, dist, keep):
        """Each row's kernel for the ray tracer, by the page's sprite: its
        centre (pixels, bottom row first), width ``radius`` (R, at least
        ``min_r``), peak column ``weight`` (the sprite's light in expectation
        over pi R²) and eye distance in metres; ``keep`` False for a row
        clipped by the near or far plane or whose kernel misses the image."""
        n = xyz.shape[0]
        cutoff = RT_CUTOFF
        k = 2.0 * _SPRITE_SHARE / _KERNEL_SHARE
        for i in prange(n):
            keep[i] = False
            x = np.float64(xyz[i, 0])
            y = np.float64(xyz[i, 1])
            z = np.float64(xyz[i, 2])
            cw = clip[3, 0] * x + clip[3, 1] * y + clip[3, 2] * z + clip[3, 3]
            if not cw > 0.0:
                continue
            cz = clip[2, 0] * x + clip[2, 1] * y + clip[2, 2] * z + clip[2, 3]
            if cz < -cw or cz > cw:
                continue
            wx = (clip[0, 0] * x + clip[0, 1] * y + clip[0, 2] * z + clip[0, 3]) / cw
            wy = (clip[1, 0] * x + clip[1, 1] * y + clip[1, 2] * z + clip[1, 3]) / cw
            if not (abs(wx) < 1.0e6 and abs(wy) < 1.0e6):
                continue
            wx = (wx + 1.0) * 0.5 * width
            wy = (wy + 1.0) * 0.5 * height
            ez = -(eye_z[0] * x + eye_z[1] * y + eye_z[2] * z + eye_z[3])
            px = diameter / max(1.0e-4, ez)
            sprite = min(max(px, 1.0), max_px)
            sigma = sprite / 6.0
            r = max(math.sqrt(2.0) * sigma, min_r)
            reach = cutoff * r
            if wx + reach < 0.0 or wx - reach >= width or wy + reach < 0.0 or wy - reach >= height:
                continue
            light = max(min(max(px, 0.0), 1.0), SUBPIXEL_FLOOR)
            sx[i] = wx
            sy[i] = wy
            radius[i] = r
            weight[i] = light * k * sigma * sigma / (r * r)
            dist[i] = ez
            keep[i] = True


def raytrace_light(xyz: np.ndarray, codes: np.ndarray | None, lut: np.ndarray,
                   local_to_eye: np.ndarray, projection: np.ndarray, width: int, height: int,
                   radius_m: float, amp: float, max_px: float = MAX_PX) -> tuple[np.ndarray, np.ndarray]:
    """One eye's splats ray-traced at ``width × height`` (the page's eye
    size): ``(light, zsum)``, float32 ``height × width × 3`` and
    ``height × width``, bottom row first, before the background; ``zsum`` /
    the light's channel sum is the depth (metres along the eye's -z) the
    light of a pixel comes from on average. The arguments are
    :func:`splat_light`'s."""
    from .particle_raytrace import composite
    if njit is None:   # pragma: no cover
        raise RuntimeError("Ray tracing needs numba.")
    height, width = int(height), int(width)
    clip = np.ascontiguousarray(projection @ local_to_eye, dtype=np.float64)
    eye_z = np.ascontiguousarray(local_to_eye[2], dtype=np.float64)
    diameter = 6.0 * radius_m * float(projection[1, 1]) * height * 0.5
    n = len(xyz)
    sx = np.empty(n, dtype=np.float32)
    sy = np.empty(n, dtype=np.float32)
    radius = np.empty(n, dtype=np.float32)
    weight = np.empty(n, dtype=np.float32)
    dist = np.empty(n, dtype=np.float32)
    keep = np.empty(n, dtype=np.bool_)
    with PARALLEL:   # one parallel kernel at a time (app/numba_parallel.py)
        _project_kernels(np.ascontiguousarray(xyz, dtype=np.float32), clip, eye_z,
                         float(diameter), float(max_px), float(RT_MIN_RADIUS_PX), width, height,
                         sx, sy, radius, weight, dist, keep)
    order = np.flatnonzero(keep).astype(np.int64)
    # The colours × opacity × row weight: a palette over the codes, or one.
    emission = np.ascontiguousarray(np.asarray(lut, dtype=np.float32) * np.float32(amp))
    if codes is None:
        emission = emission[:1]
    # Emission alone: the order of the particles does not matter.
    return composite(sx, sy, radius, weight, emission, None, order, width, height,
                     depth=dist, codes=codes, cutoff=RT_CUTOFF)


def block_depth(zsum: np.ndarray, lsum: np.ndarray, width: int, height: int,
                scale: int) -> np.ndarray:
    """The depth of a refined frame ``width × height`` in blocks of
    ``scale`` pixels (the cube's layout: ceil(height / scale) rows,
    bottom row first): each block's light-weighted mean depth, +inf where
    it has no light. ``zsum`` and ``lsum`` (the light summed over the
    channels) at the page's eye size are first averaged to the frame's
    (:func:`area_average`, which keeps the ratio a light-weighted mean)."""
    if zsum.shape != (height, width):
        zsum = area_average(area_average(zsum, height, 0), width, 1)
        lsum = area_average(area_average(lsum, height, 0), width, 1)
    h2, w2 = -(-height // scale), -(-width // scale)
    pad = ((0, h2 * scale - height), (0, w2 * scale - width))

    def blocks(a):
        a = np.asarray(a)
        if pad != ((0, 0), (0, 0)):      # no copy when the blocks fit
            a = np.pad(a, pad)
        return a.reshape(h2, scale, w2, scale).sum(axis=(1, 3), dtype=np.float64)
    z, lw = blocks(zsum), blocks(lsum)
    with np.errstate(divide="ignore", invalid="ignore"):
        out = np.where(lw > 0, z / lw, np.inf)
    return out.astype(np.float32)


def raytrace_eye(xyz, codes, lut, local_to_eye, projection, width: int, height: int,
                 radius_m: float, amp: float, background,
                 page_size: tuple[int, int] | None = None,
                 depth_scale: int | None = None,
                 tone: str = "none", max_px: float = MAX_PX) -> tuple[np.ndarray, np.ndarray | None]:
    """One eye's ray-traced frame: ``(rgba, depth)``, the frame as
    :func:`splat_eye` gives it (the light at the page's eye size, over the
    background, clamped, reduced to the frame's) and, for a ``depth_scale``,
    its depth in metres per block (:func:`block_depth`), else None."""
    pw, ph = page_size if page_size else (width, height)
    pw, ph = int(round(pw)), int(round(ph))
    if pw < width or ph < height:
        pw, ph = width, height
    light, zsum = raytrace_light(xyz, codes, lut, local_to_eye, projection, pw, ph,
                                 radius_m, amp, max_px)
    depth = (block_depth(zsum, light.sum(axis=2), width, height, int(depth_scale))
             if depth_scale else None)
    return page_frame(light, background, width, height, tone), depth
