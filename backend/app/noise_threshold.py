"""The default threshold of a 3-D view, from the cube's noise (issue #93).

A threshold that lets noise through draws a fog; one chosen as a fixed number
of standard deviations lets through a number of noise voxels that grows with
the cube (3σ passes 0.13 % of a cube's noise voxels: 100 000 in a 77 M-voxel
cube). The default here instead fixes the NUMBER of noise voxels expected
above it, ``NOISE_VOXELS`` (and at most ``MAX_NOISE_FRACTION`` of a small
cube), so the cut rises with the size of the cube.

The noise is read from the negative side of the cube. Emission is positive,
so the values below the median are noise alone: the threshold mirrors their
tail, as many voxels lying above it as the noise puts below the mirror point.
On Gaussian noise this is ``median + Φ⁻¹(1 − NOISE_VOXELS / N) · σ``; on
heavier-tailed noise it rises by itself. Two cases are left to the caller's
own default (``None`` is returned): data that is not noise around a median
(a constant cube, or a skewed positive distribution such as a simulation's
density), and a cube without a lower side to read.

Measured on HCG 44 and WALLABY against their reference masks, and on an
APERTIF cube with heavy-tailed noise: ``validation/threshold_from_noise.py``.
"""
from __future__ import annotations

import math
from typing import Iterable, NamedTuple

import numpy as np
from scipy.stats import norm

#: Noise voxels expected above the default threshold, in the whole cube.
NOISE_VOXELS = 100.0

#: ...and at most this fraction of the cube's voxels: in a small cube 100
#: noise voxels would be a visible share of it (10 % of a 10³ cube).
MAX_NOISE_FRACTION = 1e-4

#: The smallest lower tail, in sample voxels, whose quantile is read directly;
#: rarer fractions are extrapolated from it along a Gaussian tail.
_TAIL_SAMPLES = 20

#: The mirrored tail may raise the cut above the Gaussian one by this factor
#: at most: heavy-tailed noise needs it (×1.43 on the APERTIF cube), while
#: negative artefacts (absorption, sidelobes) would raise it without bound.
_MAX_TAIL_EXCESS = 1.6

#: Noise is symmetric about the median. Above this ratio of the upper to the
#: lower spread the data is not noise around a median, and the rule does not
#: apply.
_MAX_ASYMMETRY = 1.5

#: σ from the median absolute deviation of a Gaussian.
_MAD_TO_SIGMA = 1.4826


class NoiseFit(NamedTuple):
    """The noise a sample shows: the default ``threshold`` and the ``median``
    and ``sigma`` it is measured from."""
    threshold: float
    median: float
    sigma: float


def noise_threshold(sample: np.ndarray, n_voxels: int,
                    noise_voxels: float = NOISE_VOXELS) -> float | None:
    """The threshold above which about ``noise_voxels`` noise voxels are
    expected in a cube of ``n_voxels``, estimated from ``sample`` (any
    unbiased sample of the cube's voxels: a stride, a set of bricks).

    ``None`` when the data does not look like noise around a median; the
    caller then keeps a default of its own.
    """
    fit = noise_fit(sample, n_voxels, noise_voxels)
    return None if fit is None else fit.threshold


def noise_fit(sample: np.ndarray, n_voxels: int,
              noise_voxels: float = NOISE_VOXELS) -> NoiseFit | None:
    """:func:`noise_threshold` with the median and σ it was read from."""
    s = np.asarray(sample).ravel()
    s = s[np.isfinite(s)]
    quantized = s.size > 0 and _quantized(s)
    # Exact zeros are blanking (or slabs not read yet), not noise -- unless the
    # data is quantized (integer counts), where 0 is the commonest noise value.
    if s.size and np.count_nonzero(s == 0.0) > 0.01 * s.size and not quantized:
        s = s[s != 0.0]
    if s.size < 1000 or n_voxels <= 0:
        return None
    med = float(np.median(s))
    lower = med - s[s < med]
    upper = s[s > med] - med
    if lower.size < 100 or upper.size < 100:
        return None
    if quantized:
        # On a few levels the median absolute deviation is a whole step (σ of
        # 1 count reads as 1.48): the power of each side, counted over all the
        # values (half of the noise lies on each side), is not.
        sigma = float(np.sqrt(2.0 * np.sum(lower.astype(np.float64) ** 2) / s.size))
        sigma_up = float(np.sqrt(2.0 * np.sum(upper.astype(np.float64) ** 2) / s.size))
    else:
        sigma = _MAD_TO_SIGMA * float(np.median(lower))
        sigma_up = _MAD_TO_SIGMA * float(np.median(upper))
    if not sigma > 0.0 or sigma_up > _MAX_ASYMMETRY * sigma:
        return None

    f = min(MAX_NOISE_FRACTION, max(noise_voxels, 1.0) / float(n_voxels))
    k_gauss = float(norm.isf(f))
    # The mirror of the lower tail, read where the sample can measure it and
    # carried out to ``f`` along a Gaussian tail.
    f0 = min(0.25, max(f, _TAIL_SAMPLES / s.size))
    k0 = (med - float(np.quantile(s, f0))) / sigma
    k = k0 * k_gauss / float(norm.isf(f0))
    k = min(max(k, k_gauss), _MAX_TAIL_EXCESS * k_gauss)
    return NoiseFit(med + k * sigma, med, sigma)


def lower_side_noise(sample: np.ndarray) -> tuple[float, float] | None:
    """(median, σ) of the noise in ``sample``, read from the side emission does
    not reach: σ is 1.4826 x the median distance of the values below the median.
    Unlike :func:`noise_fit` there is no symmetry test, so a cube whose emission
    fills much of the field (a Galactic CO map) still has a measure; it is the
    noise of the default line mask (:mod:`app.line_mask`). Exact zeros are
    blanks when they are more than 1 % of the values and the data is not
    quantized, as in :func:`noise_fit`. None below 1000 voxels or when σ is not
    positive."""
    s = np.asarray(sample).ravel()
    s = s[np.isfinite(s)]
    if s.size and np.count_nonzero(s == 0.0) > 0.01 * s.size and not _quantized(s):
        s = s[s != 0.0]
    if s.size < 1000:
        return None
    med = float(np.median(s))
    below = s[s < med]
    if below.size < 100:
        return None
    sigma = _MAD_TO_SIGMA * float(np.median(med - below))
    return (med, sigma) if sigma > 0.0 and math.isfinite(sigma) else None


def _quantized(s: np.ndarray) -> bool:
    """Whether the values take few distinct levels (integer counts, or BSCALE
    data whose noise spans a few steps): then exact zeros are noise."""
    # From the non-zero values, spread over the whole sample: zeros may be
    # blanking (a whole slab of them first would make any data look
    # quantized), and the first values alone depend on the sample's order.
    nonzero = s[s != 0.0]
    if nonzero.size == 0:
        return True
    probe = nonzero[:: max(1, nonzero.size // 100_000)][:100_000]
    return np.unique(probe).size < 0.5 * probe.size


#: Where the default threshold of data that is not noise sits between its
#: median and its maximum, on the scale the view will draw (a fraction of the
#: way). The median is the bulk of the field and the maximum the end of the
#: colour scale, so the cut keeps the upper part of the bulk and the structure
#: above it. Rendering a PLUTO density with 6 decades (Inferno, Log, Composite):
#: the 99th percentile left a 1 % slab (a thin band at one end of the box),
#: while a quarter of the way keeps about 40 % of the voxels, the cavity and
#: the shocks inside included. Far enough from the median that a field whose
#: bulk is a flat floor with a numerical ripple (a vacuum around a blob) does
#: not turn into a fog.
STRUCTURE_FRACTION = 0.25

#: A positive field that spans this many times its minimum is drawn on a log
#: scale (the client's ``fields::prefersLog``, FieldOverlay.h): its cut is then
#: placed along the logarithm.
LOG_SCALE_DYNAMIC_RANGE = 1e3

#: A signed field (a velocity component: values on both sides of zero) has its
#: bulk at zero and its structure in a sparse tail, so a cut a quarter of the
#: way to the maximum would be far out in the tail (0.2 % of the voxels of a
#: jet's velocity). Its default threshold is the value above which this share
#: of the voxels lies. Rendered on the three velocity components of a PLUTO jet
#: (linear, Inferno, Composite): 0.5 % shows the jet with the bulk left out on
#: all three, 1 % fills the box on one of them (a boundary layer of one plane is
#: 0.3 to 0.7 % of the voxels) and 3 % on two, 10 % on all; 0.2 % is a thin
#: sparse trace.
SIGNED_SHARE = 0.005


def prefers_log(low: float, high: float) -> bool:
    """Whether a field with this ``low``..``high`` range opens on a log scale:
    positive, over three decades (the client's rule, FieldOverlay.h)."""
    return low > 0.0 and math.isfinite(high) and high / low >= LOG_SCALE_DYNAMIC_RANGE


def structure_threshold(sample: np.ndarray) -> float:
    """The default threshold of data that is not noise around a median (a
    simulation's field): :data:`STRUCTURE_FRACTION` of the way from its median
    to its maximum, along the log scale for a positive field of many decades
    (:func:`prefers_log`), else along the values; for a signed field (values on
    both sides of zero) the value above which :data:`SIGNED_SHARE` of the voxels
    lie. The cut is thus placed where
    the view's opacity ramp will start, and the volume opens with its structure
    drawn: an opacity that begins at a high percentile left such fields
    (a 99th percentile: 1 % of the voxels) a thin band. A constant field gives
    its value (nothing is above it). 0 for an empty sample."""
    # In float64: a float32 sample near its limit overflows the median's sum.
    s = np.asarray(sample, dtype=np.float64).ravel()
    s = s[np.isfinite(s)]
    if not s.size:
        return 0.0
    med, lo, hi = float(np.median(s)), float(s.min()), float(s.max())
    if not hi > med:
        return med
    if lo < 0.0 < hi:
        # A sample value, not an interpolation between two (which overflows at the limit).
        return float(np.quantile(s, 1.0 - SIGNED_SHARE, method="lower"))
    if prefers_log(lo, hi):
        return math.exp(math.log(med) + STRUCTURE_FRACTION * (math.log(hi) - math.log(med)))
    return (1.0 - STRUCTURE_FRACTION) * med + STRUCTURE_FRACTION * hi


def default_threshold(sample: np.ndarray, n_voxels: int, simulation: bool = False) -> float:
    """The noise threshold of ``sample`` (see :func:`noise_threshold`), or
    :func:`structure_threshold` where the data is not noise around a median.
    A ``simulation`` volume has no noise to read, whatever its histogram looks
    like (a velocity component is symmetric about zero, a pressure has a narrow
    core): it takes :func:`structure_threshold` straight away."""
    t = None if simulation else noise_threshold(sample, n_voxels)
    return t if t is not None else structure_threshold(sample)


def stride_for(n_voxels: int, target: int = 5_000_000) -> int:
    """The stride along each axis that samples about ``target`` voxels
    (between a third and three times as many: the tails need the voxels)."""
    return max(1, round((n_voxels / target) ** (1.0 / 3.0)))


# ── Spikes against emission (issue #755) ─────────────────────────────────────
# Some cubes have noise made of isolated single-channel spikes (and bright
# edge pixels). The cut above is a number of noise voxels and the colour range
# is the data's own minimum and maximum, so on such a cube the default view is
# a fog of dots and the colour map is spent on the spikes. Emission is told from
# a spike by its neighbours along the spectral axis: a line fills several
# channels, a spike has none. The flat samples above carry no neighbours, so
# this reads small 3-D pieces of the cube (bricks, or channel triples).

#: A voxel is "connected" when a neighbour along the spectral axis stands this
#: many σ above the median, and at least ``STRUCT_NEIGHBOUR_FRACTION`` of the
#: voxel's own height there (a bright spike with a noisy neighbour is not).
STRUCT_FLOOR_SIGMA = 2.0
STRUCT_NEIGHBOUR_FRACTION = 0.25

#: The default view should have at most this fraction of its voxels isolated.
STRUCT_MAX_ISOLATED = 0.4

#: The cut is raised only when the isolated voxels above it outnumber the noise
#: voxels the cut expects by this factor (Gaussian and mildly heavy-tailed
#: noise keeps :func:`default_threshold` as it is).
STRUCT_SPIKE_FACTOR = 5.0

#: ...and never to a level that leaves fewer connected voxels than this in the
#: pieces read (there is then no structure to show, and the cut stays).
STRUCT_MIN_CONNECTED = 10

#: A higher cut is taken only while the connected voxels above it outnumber
#: their mirror images below the median by this factor: noise is symmetric, so
#: a cube whose negative side is as spiky as its positive one has no emission
#: to protect, and its cut stays where the noise tail puts it.
STRUCT_EMISSION_EXCESS = 2.0

#: Step of the search for the cut, in σ, and its growth above a few σ; and the
#: most steps it makes.
_STRUCT_STEP_SIGMA = 0.25
_STRUCT_GEOMETRIC = 1.05
_STRUCT_MAX_STEPS = 4000

#: The high end of the default range: this quantile of the connected voxels.
_RANGE_HIGH_QUANTILE = 0.999

#: The low end of the default range, below the median, in σ.
_RANGE_LOW_SIGMA = 5.0


class Defaults(NamedTuple):
    """The default view of a cube: the ``threshold`` and, when its spikes
    would stretch the colour range, a ``low``..``high`` range (else None: the
    data's own minimum and maximum stand)."""
    threshold: float
    low: float | None
    high: float | None


def array_pieces(cube: np.ndarray, voxels: int = 8_000_000) -> list[np.ndarray]:
    """3-D pieces (channels first) of ``cube`` with spectral neighbours: the
    cube itself when it is small, else triples of consecutive channels spread
    over the spectrum, with a stride in the sky chosen to read about
    ``voxels`` voxels (never the whole of a large cube: with fewer than three
    channels there is none to judge spectral isolation from and the list is
    empty). Reads only those channels, so a memory-mapped cube stays out of
    core. The pieces are copies (the file may be closed after)."""
    nz, ny, nx = (int(n) for n in cube.shape)
    if nz < 3:
        return []      # too few channels to tell a spike from a line: nothing to read
    if cube.size <= voxels:
        return [np.array(cube, dtype=np.float32)]
    wanted = min(40, nz // 3)
    st = max(1, math.ceil(math.sqrt(ny * nx * 3 * wanted / voxels)))
    triple = 3 * math.ceil(ny / st) * math.ceil(nx / st)
    count = int(max(1, min(nz // 3, voxels // triple)))
    centres = np.unique(np.linspace(1, nz - 2, count).astype(int))
    return [np.array(cube[c - 1:c + 2, ::st, ::st], dtype=np.float32) for c in centres]


def _above(pieces: Iterable[np.ndarray], low: float) -> tuple[np.ndarray, np.ndarray]:
    """The finite values above ``low`` in the pieces, each with the larger of its
    two neighbours along axis 0 (-inf where there is none or it is blank: NaN or
    infinite)."""
    values, neighbours = [], []
    for piece in pieces:
        p = np.asarray(piece)
        if p.ndim != 3 or not p.size:
            continue
        nz = p.shape[0]
        z, y, x = np.nonzero((p > low) & np.isfinite(p))
        if nz >= 3:
            # The outer planes of a piece have a neighbour on one side only
            # (the other lies outside what was read): not classified.
            inner = (z > 0) & (z < nz - 1)
            z, y, x = z[inner], y[inner], x[inner]
        if not z.size:
            continue
        before = np.where(z > 0, p[np.maximum(z - 1, 0), y, x], -np.inf)
        after = np.where(z < nz - 1, p[np.minimum(z + 1, nz - 1), y, x], -np.inf)
        before, after = (np.where(np.isfinite(v), v, -np.inf) for v in (before, after))
        nb = np.maximum(before, after)
        values.append(p[z, y, x].astype(np.float32, copy=False))
        neighbours.append(nb.astype(np.float32, copy=False))
    if not values:
        return np.empty(0, np.float32), np.empty(0, np.float32)
    return np.concatenate(values), np.concatenate(neighbours)


def _is_connected(values: np.ndarray, neighbours: np.ndarray, med: float,
                  sigma: float) -> np.ndarray:
    """Which of ``values`` have a spectral neighbour that is emission too."""
    need = np.maximum(STRUCT_FLOOR_SIGMA * sigma,
                      STRUCT_NEIGHBOUR_FRACTION * (values.astype(np.float64) - med))
    return (neighbours.astype(np.float64) - med) > need


def structured_defaults(sample: np.ndarray, pieces: Iterable[np.ndarray],
                        n_voxels: int, simulation: bool = False) -> Defaults:
    """The default threshold and colour range of a cube from its noise
    (``sample``, as :func:`default_threshold` takes it) and from 3-D
    ``pieces`` of it (:func:`array_pieces`, or bricks), which show whether the
    voxels above that cut are emission or isolated spikes.

    The threshold is :func:`default_threshold` unless the voxels above it are
    mostly spectrally isolated, many times the noise voxels it expects, and a
    higher cut leaves a connected set: it is then the lowest cut (in steps of
    0.25 σ) at which at most ``STRUCT_MAX_ISOLATED`` of the voxels above it are
    isolated and the connected ones outnumber their mirror image below the
    median (``STRUCT_EMISSION_EXCESS``). The range is given only where isolated voxels above the
    noise cut are many times the noise voxels it expects and the brightest one
    is above the brightest connected one (so a cube whose maximum is real
    emission keeps it): from the median less 5 σ to the 99.9th percentile of
    the connected voxels.

    A ``simulation`` volume (a field of a run: no noise, no channels) takes
    :func:`structure_threshold` and no range.
    """
    if simulation:
        # No noise, no channels, no spikes: the structure rule alone.
        return Defaults(structure_threshold(sample), None, None)
    fit = noise_fit(sample, n_voxels)
    if fit is None:
        return Defaults(default_threshold(sample, n_voxels), None, None)
    t0, med, sigma = fit
    pieces = list(pieces)
    values, nb = _above(pieces, t0)
    if not values.size:
        return Defaults(t0, None, None)
    connected = _is_connected(values, nb, med, sigma)
    cv = np.sort(values[connected])
    iv = np.sort(values[~connected])
    # The same measure on the mirror image of the cube about the median.
    mvalues, mnb = _above((2.0 * med - np.asarray(p, dtype=np.float32) for p in pieces), t0)
    mv = np.sort(mvalues[_is_connected(mvalues, mnb, med, sigma)])

    def counts(t: float) -> tuple[int, int]:
        return (iv.size - int(np.searchsorted(iv, t, side="right")),
                cv.size - int(np.searchsorted(cv, t, side="right")))

    iso, con = counts(t0)
    sample_voxels = sum(int(np.asarray(p).size) for p in pieces)
    f = min(MAX_NOISE_FRACTION, max(NOISE_VOXELS, 1.0) / float(max(n_voxels, 1)))
    threshold = t0
    many_isolated = iso > STRUCT_SPIKE_FACTOR * max(f * sample_voxels, 1.0)
    spiky = many_isolated and iso > STRUCT_MAX_ISOLATED * (iso + con)
    if spiky:
        # The search runs over a grid of cuts that is geometric above a few σ
        # (steps of at least 0.25 σ, at most 5 % of the level), so its length
        # grows with the logarithm of the brightest voxel, not with its value.
        top = (float(values.max()) - med) / sigma
        x = (t0 - med) / sigma + _STRUCT_STEP_SIGMA
        grid = []
        while x < top and len(grid) < _STRUCT_MAX_STEPS:
            grid.append(x)
            x = max(x + _STRUCT_STEP_SIGMA, x * _STRUCT_GEOMETRIC)
        if grid:
            cuts = med + sigma * np.asarray(grid)
            iso_n = iv.size - np.searchsorted(iv, cuts, side="right")
            con_n = cv.size - np.searchsorted(cv, cuts, side="right")
            mir_n = mv.size - np.searchsorted(mv, cuts, side="right")
            ok = iso_n <= STRUCT_MAX_ISOLATED * (iso_n + con_n)
            stop = (con_n < STRUCT_MIN_CONNECTED) | (con_n <= STRUCT_EMISSION_EXCESS * mir_n)
            first = int(np.argmax(ok | stop))
            if (ok | stop)[first] and not stop[first]:
                threshold = float(cuts[first])
    # The range, where the brightest voxels are isolated ones.
    keep = values > threshold
    linked = keep & connected
    if not many_isolated or not linked.any():
        return Defaults(threshold, None, None)
    # A high percentile, not the maximum: a spike that lands on the line
    # has neighbours too.
    top = values[linked]
    if not float(iv[-1]) > float(top.max()):
        return Defaults(threshold, None, None)
    high = float(np.quantile(top, _RANGE_HIGH_QUANTILE))
    return Defaults(threshold, med - _RANGE_LOW_SIGMA * sigma, high)


def clamp_range(low: float | None, high: float | None,
                data_min: float, data_max: float) -> tuple[float, float] | None:
    """A default range never wider than the data's: ``(low, high)`` cut to
    ``data_min``..``data_max``, or None when it is absent or empty."""
    if low is None or high is None:
        return None
    lo, hi = max(float(low), float(data_min)), min(float(high), float(data_max))
    return (lo, hi) if math.isfinite(lo) and math.isfinite(hi) and hi > lo else None


# ── The desktop's Noise σ (issue #258) ───────────────────────────────────────
# The desktop's Estimate Noise tool (NoiseController, /v1/cube/noise) measures
# σ per channel as 1.4826 x the median absolute deviation about the channel's
# median, over a region (by default the whole field and every channel), and
# reports the median of those σ. The headset's threshold in multiples of σ
# uses the same σ: one definition for both (compute.cube's noise worker and
# the reduced cube's info).


def plane_mad(plane: np.ndarray) -> float:
    """The median absolute deviation about the median of one channel's finite
    values (NaN with fewer than two). Exact zeros are blanks when they are more
    than half of the finite values (cubes that blank with 0.0 instead of NaN);
    otherwise they stay (noise centred on zero is legitimate)."""
    p = np.asarray(plane).ravel()
    finite = p[np.isfinite(p)]
    if finite.size < 2:
        return float("nan")
    nonzero = finite[finite != 0]
    sample = nonzero if 2 <= nonzero.size < finite.size / 2 else finite
    median = float(np.median(sample))
    return float(np.median(np.abs(sample - median)))


def channel_noise_sigma(sample_zyx: np.ndarray) -> float | None:
    """The desktop's Noise σ of ``sample_zyx`` (channels first): the median,
    over the channels with a measure, of 1.4826 x :func:`plane_mad`. A stride
    sample of the cube gives the whole-field estimate without reading the
    whole cube. None when no channel can be measured or σ is not positive."""
    s = np.asarray(sample_zyx)
    if s.ndim != 3 or not s.size:
        return None
    sig = np.array([_MAD_TO_SIGMA * plane_mad(s[k]) for k in range(s.shape[0])], dtype=np.float64)
    sig = sig[np.isfinite(sig)]
    if not sig.size:
        return None
    out = float(np.median(sig))
    return out if out > 0.0 and math.isfinite(out) else None


def flat_noise_sigma(sample: np.ndarray) -> float | None:
    """σ = 1.4826 x MAD about the median of a sample with no channel
    structure (the brick pyramid's level-0 sample, all channels together), with
    :func:`plane_mad`'s zero rule. None when it cannot be measured."""
    m = plane_mad(sample)
    out = _MAD_TO_SIGMA * m
    return out if math.isfinite(out) and out > 0.0 else None
