"""The default mask of a spectral-line cube's 3-D view (issue #755).

A line cube's emission is often entirely below the cut a raw threshold needs to
keep its noise out of the picture: a threshold that leaves ~100 noise voxels in
the cube (:mod:`app.noise_threshold`) can sit at 7σ, above all of a faint,
extended line. Neither a lower threshold (a fog of noise voxels: at 3σ about
0.1 % of the voxels pass) nor the colour range can fix that. What tells a line
from noise is what SoFiA uses: it is smooth and extended, noise is not. So the
default view of a cube with a spectral axis draws the volume THROUGH a mask:

0. **scale** each pixel's spectrum by its own noise: a map's edges, or a scan
   pattern, make the noise vary across the sky (a stripe of a few columns at
   several times the field's σ lights up whole columns of any global cut),
   which SoFiA's noise scaling also handles. The noise of a pixel is read from
   a spread of its channels (:func:`pixel_noise`);
1. **clip** the voxels at ±``CLIP_SIGMA`` σ about the median, so an isolated
   spike (RFI, a bright edge pixel) weighs no more than a faint line voxel and
   cannot reach the cut once it is averaged with its neighbours;
2. **smooth** with a boxcar along the spectral axis and a small one in the sky
   (the noise falls by the square root of the voxels averaged, a line's
   amplitude does not);
3. **clip** the smoothed cube at ``MASK_SIGMA`` σ of ITS noise (the median and
   the lower-side σ of the smoothed voxels, :func:`noise_threshold.lower_side_noise`);
4. **link**: keep only the 6-connected components that are big enough to be
   emission. Smoothing turns a noise peak into a blob, and how big depends on the
   cube: independent voxels make blobs of a few, noise smooth over an
   interferometer's beam makes blobs of dozens, which a fixed size cut (24
   voxels) keeps. The size is read from the cube itself: the same cut applied
   to its mirror image (the voxels BELOW the median) finds the noise's own
   components, and a size is big enough when they are rare above it
   (:func:`reliable_size`); a component with a voxel deeper than noise reaches
   is emission whatever its size, and a negative one that deep is structure
   (absorption) and is not counted as noise;
5. **repeat** at the wider scales of ``KERNELS`` and keep what any finds: a
   faint, extended line is lost in the noise of a 3 x 3 x 3 average and stands
   out in a wider one (SoFiA's scale-and-clip), the voxels a wider scale adds
   being those that are also clearly positive at the base scale.

It runs on the array the view is built from (the desktop's preview, the render
session's cube), in slabs of channels, so its temporaries are a few channels
deep and its cost is a few passes over the array. The mask is on that array's
grid; the voxels it keeps are drawn with their own (unsmoothed) values.
"""
from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np
from scipy import ndimage

from .noise_threshold import _MAD_TO_SIGMA, lower_side_noise, stride_for

#: Boxcar widths, in voxels, along the spectral axis and in the sky (odd).
SPECTRAL_WIDTH = 3
SKY_WIDTH = 3

#: The scales the cube is read at, (spectral, sky) boxcar widths, the first being
#: the base one (``SPECTRAL_WIDTH``, ``SKY_WIDTH``): a faint extended line is lost
#: in the noise of a 3 x 3 x 3 average and stands out in a wider one, a compact
#: one the other way round. SoFiA's scale-and-clip reads several kernels the same
#: way and keeps what any of them finds.
KERNELS = ((SPECTRAL_WIDTH, SKY_WIDTH), (5, 5), (9, 7))

#: What a voxel found at a wider scale must still be at the base one: at least
#: this many σ of the base scale's noise above its median. A wide average drags a
#: fringe of noise voxels along a source's edge; they are not the emission.
WIDE_FLOOR_SIGMA = 1.5

#: How many noise components the kept ones may carry, as a fraction of them (the
#: size cut of each scale, :func:`reliable_size`), and the margin by which the
#: cut clears the noise's own components.
FALSE_FRACTION = 0.1
SIZE_MARGIN = 2.0

#: A size cut needs this many components above it, or one of at least
#: ``DOMINANT`` times the noise's largest: a handful of the largest components
#: of a cube of noise can beat the largest negative one by chance. Where the
#: noise makes fewer than ``NOISE_SAMPLE`` components (a small cube, a decimated
#: preview) its tail says nothing about how big a noise blob can be, and only
#: the height of a component can tell it from noise.
EVIDENCE = 5
DOMINANT = 5.0
NOISE_SAMPLE = 60

#: A negative component is structure, not noise, when its smoothed value goes
#: deeper than ``sqrt(2 ln N) + DEPTH_MARGIN`` σ (N the number of voxels: what
#: that many independent Gaussian voxels reach): absorption against a continuum
#: source, or the bowl round a source of a cube without short spacings. It is
#: left out of the noise's components, or one absorption feature, bigger than
#: any noise blob, would veto the emission beside it. A positive component that
#: goes deeper than that, and than ``SURE_MIRROR`` times the deepest negative
#: one (noise is symmetric: a heavy-tailed one reaches as far on both sides), is
#: emission by its height alone.
DEPTH_MARGIN = 1.5
SURE_MIRROR = 2.0
MIN_TAIL = 5

#: Voxels are clipped to this many σ about the median before the smoothing.
CLIP_SIGMA = 3.5

#: A voxel is above the cut at this many σ of the smoothed cube's noise.
MASK_SIGMA = 3.5

#: The smallest connected set (6-neighbours) that is kept, in voxels.
MIN_VOXELS = 24

#: A cube with fewer channels has no spectral structure to read.
MIN_CHANNELS = 8

#: A pixel's noise is read from about this many of its channels, spread over
#: the spectrum (all of them in a shorter one), and not at all in a spectrum
#: with fewer than ``_MIN_PIXEL_CHANNELS`` (the field's noise stands).
_PIXEL_CHANNELS = 48
_MIN_PIXEL_CHANNELS = 24

#: The pixel noise map is averaged over this many pixels of the sky (odd): the
#: noise of each pixel's own estimate is large with so few channels.
_PIXEL_SMOOTH = 3

#: Channels smoothed at a time (plus the halo the boxcar needs).
_SLAB = 32

#: The default view through the mask starts at this quantile of the masked
#: voxels' own values (never below the noise's median) and its colour range runs
#: to the high one: the bulk of a faint line sits at a few σ, and a range from
#: the median leaves it at the dark, transparent end of the colour map. The top
#: is the 99th percentile, not the 99.9th: the last tenth of a percent is a few
#: bright voxels (a core, a residual spike) that stretch the colour map and
#: leave the faint bulk darker.
_RANGE_LOW_QUANTILE = 0.05
_RANGE_HIGH_QUANTILE = 0.99

#: At most this many masked voxels are read for the quantile.
_QUANTILE_SAMPLE = 2_000_000


class LineMask(NamedTuple):
    """The default mask of a cube and the view that goes with it.

    ``mask`` is a boolean array on the cube's grid. ``median`` and ``sigma`` are
    the noise of the cube's own voxels (clipping and smoothing aside). The view
    through the mask starts at ``threshold`` with the colour map over
    ``low``..``high``: the masked voxels' own values, from their 5th percentile
    (never below the median: the mask, not a cut, selects the voxels) to their
    99th, so the bulk of a faint line is not at the dark end of the map."""
    mask: np.ndarray
    voxels: int
    median: float
    sigma: float
    threshold: float
    low: float
    high: float


def _boxcar(a: np.ndarray, width: int, axis: int) -> np.ndarray:
    """``a`` averaged over ``width`` voxels (odd) along ``axis``, the end
    voxels repeated beyond the edges. A new array."""
    half = width // 2
    out = a.copy()
    n = a.shape[axis]

    def sl(start, stop):
        index = [slice(None)] * a.ndim
        index[axis] = slice(start, stop)
        return tuple(index)

    for d in range(1, min(half, n - 1) + 1):
        out[sl(d, None)] += a[sl(0, n - d)]       # the neighbour d voxels before
        out[sl(0, d)] += a[sl(0, 1)]              # ...the first voxel beyond the edge
        out[sl(0, n - d)] += a[sl(d, None)]       # the neighbour d voxels after
        out[sl(n - d, None)] += a[sl(n - 1, n)]
    out /= float(2 * min(half, n - 1) + 1)
    return out


def _sorted_median(sorted_values: np.ndarray, count: np.ndarray) -> np.ndarray:
    """Median along axis 0 of ``sorted_values`` (blanks, as NaN, last) of the
    ``count`` finite values of each pixel; NaN where there are none."""
    last = np.maximum(count - 1, 0)[None]
    lo = np.take_along_axis(sorted_values, last // 2, axis=0)[0]
    hi = np.take_along_axis(sorted_values, (last + 1) // 2, axis=0)[0]
    return np.where(count > 0, 0.5 * (lo + hi), np.nan).astype(np.float32)


def pixel_noise(cube: np.ndarray) -> tuple[np.ndarray, np.ndarray] | None:
    """The median and σ of each pixel's spectrum, as two (ny, nx) float32 maps,
    from about ``_PIXEL_CHANNELS`` channels spread over the spectrum: the
    median of each pixel's values and 1.4826 x the median distance from it
    (emission fills a minority of a line cube's channels). The σ map is
    averaged over ``_PIXEL_SMOOTH`` pixels. Pixels with no measure (blank, or
    constant) are NaN. None for a spectrum too short to read."""
    nz = cube.shape[0]
    if nz < _MIN_PIXEL_CHANNELS:
        return None
    step = max(1, nz // _PIXEL_CHANNELS)
    v = np.array(cube[::step], dtype=np.float32)
    v[~np.isfinite(v)] = np.nan
    count = np.count_nonzero(~np.isnan(v), axis=0)
    median = _sorted_median(np.sort(v, axis=0), count)
    np.abs(np.subtract(v, median, out=v), out=v)
    sigma = np.float32(_MAD_TO_SIGMA) * _sorted_median(np.sort(v, axis=0), count)
    sigma[~(sigma > 0.0)] = np.nan
    ok = np.isfinite(sigma)
    if not ok.any():
        return None
    if _PIXEL_SMOOTH > 1:
        # Blank or constant pixels do not enter the average.
        weight = _boxcar(ok.astype(np.float32), _PIXEL_SMOOTH, 0)
        weight = _boxcar(weight, _PIXEL_SMOOTH, 1)
        total = _boxcar(_boxcar(np.where(ok, sigma, 0.0).astype(np.float32), _PIXEL_SMOOTH, 0),
                        _PIXEL_SMOOTH, 1)
        sigma = np.where(ok & (weight > 0), total / np.maximum(weight, 1e-6), np.nan)
    return median, sigma.astype(np.float32)


def smooth_clipped(cube: np.ndarray, median, sigma,
                   spectral_width: int = SPECTRAL_WIDTH, sky_width: int = SKY_WIDTH,
                   clip: float = CLIP_SIGMA) -> np.ndarray:
    """``cube`` (channels first) in units of the noise, clipped to ±``clip`` σ
    and averaged over ``spectral_width`` channels and ``sky_width`` voxels of
    the sky: a float32 array with the noise at unit σ about 0. ``median`` and
    ``sigma`` are the noise as floats, or as (ny, nx) maps (:func:`pixel_noise`;
    NaN pixels, like blank voxels, read 0). Made slab by slab so the
    temporaries stay a few channels deep."""
    nz = cube.shape[0]
    halo = spectral_width // 2
    out = np.empty(cube.shape, dtype=np.float32)
    median = np.asarray(median, dtype=np.float32)
    scale = (1.0 / np.asarray(sigma, dtype=np.float32)).astype(np.float32)
    for z0 in range(0, nz, _SLAB):
        z1 = min(nz, z0 + _SLAB)
        a, b = max(0, z0 - halo), min(nz, z1 + halo)
        block = np.array(cube[a:b], dtype=np.float32)
        block -= median
        block *= scale
        block[~np.isfinite(block)] = 0.0
        np.clip(block, -clip, clip, out=block)
        if sky_width > 1:
            block = _boxcar(_boxcar(block, sky_width, 1), sky_width, 2)
        if spectral_width > 1:
            block = _boxcar(block, spectral_width, 0)
        out[z0:z1] = block[z0 - a:z1 - a]
    return out


class _Components(NamedTuple):
    """The 6-connected components of a boolean array: where its set voxels are
    (``idx``, flat), the component of each (``lab``) and the size of each
    component (``sizes``, entry 0 unused)."""
    idx: np.ndarray
    lab: np.ndarray
    sizes: np.ndarray


def _components(above: np.ndarray) -> _Components:
    """Label ``above``; only its set voxels are read afterwards, so a mostly
    empty array costs the labelling alone."""
    labels, count = ndimage.label(above)
    if not count:
        return _Components(np.zeros(0, np.intp), np.zeros(0, np.intp), np.zeros(1, np.int64))
    idx = np.flatnonzero(above)
    lab = labels.ravel()[idx]
    del labels
    sizes = np.bincount(lab, minlength=count + 1)
    sizes[0] = 0
    return _Components(idx, lab, sizes)


def _keep(shape, comps: _Components, min_voxels: int,
          also: np.ndarray | None = None) -> np.ndarray:
    """The voxels of the components of at least ``min_voxels`` voxels, and of
    those ``also`` marks (a boolean per component, entry ``i`` is component
    ``i + 1``)."""
    out = np.zeros(shape, dtype=bool)
    keep = comps.sizes >= min_voxels
    if also is not None:
        keep[1:] |= also
    keep[0] = False
    out.ravel()[comps.idx[keep[comps.lab]]] = True
    return out


def link(above: np.ndarray, min_voxels: int = MIN_VOXELS) -> np.ndarray:
    """The 6-connected components of ``above`` (a boolean array) that have at
    least ``min_voxels`` voxels, as a boolean array."""
    return _keep(above.shape, _components(above), min_voxels)


def reliable_size(positive: np.ndarray, negative: np.ndarray, floor: int = MIN_VOXELS,
                  fraction: float = FALSE_FRACTION, margin: float = SIZE_MARGIN) -> int | None:
    """The smallest component size, at least ``floor``, from which the cut's
    components are mostly emission, or None where none is.

    Noise is symmetric about its median and emission is not, so the components
    of the voxels BELOW the cut's mirror (``negative``, their sizes) are what
    noise makes of the same cut, whatever the beam, the channel width or the
    noise's correlation: the noise of an interferometer cube is smooth over its
    beam and fills a noise peak with far more than 24 voxels (a fixed size cut
    keeps hundreds of them, and a cube of pure noise gets a mask), where a cube
    of independent voxels needs a handful. A size ``s`` is reliable when the
    noise makes at most ``fraction`` as many components of ``s / margin`` voxels
    or more as the cube has of ``s`` or more (the margin keeps a cube of noise,
    whose largest positive component is only as likely to beat the largest
    negative one as the reverse, from passing), and has ``EVIDENCE`` components
    or is ``DOMINANT`` times the largest the noise makes. None where the noise
    makes fewer than ``NOISE_SAMPLE`` components: a tail of a few components says
    nothing about how big a noise blob can be (a tiny cube of correlated noise
    has one blob of a third of its voxels), and only a component's height can
    tell it from noise (``_scale_mask``). ``positive`` and ``negative`` are
    arrays of component sizes."""
    pos = np.sort(positive[positive >= floor])
    if not pos.size or negative.size < NOISE_SAMPLE:
        return None
    neg = np.sort(negative)
    evidence, dominance, largest = EVIDENCE, DOMINANT, neg[-1]
    cand = np.unique(pos)
    n_pos = pos.size - np.searchsorted(pos, cand, side="left")
    n_neg = neg.size - np.searchsorted(neg, np.ceil(cand / margin), side="left")
    dominant = cand >= dominance * largest
    good = (n_neg <= fraction * n_pos) & ((n_pos >= evidence) | dominant)
    return int(cand[np.argmax(good)]) if good.any() else None


def _unspiked(cube: np.ndarray, mask: np.ndarray) -> np.ndarray:
    """The values of ``cube`` at the masked voxels, each limited to the larger
    of its two spectral neighbours: a spike that lands on a line has neighbours
    at the noise, so it counts for the noise's height and not its own, and does
    not stretch the colour range; a line's voxels, whose neighbours are
    emission too, keep their values."""
    flat = cube.reshape(-1)
    plane = cube.shape[1] * cube.shape[2]
    idx = np.flatnonzero(mask)
    z = idx // plane
    before = flat[np.where(z > 0, idx - plane, idx + plane)]
    after = flat[np.where(z < cube.shape[0] - 1, idx + plane, idx - plane)]
    values = flat[idx]
    # An infinite neighbour is a blank, as a NaN one.
    before, after = (np.where(np.isfinite(v), v, np.nan) for v in (before, after))
    capped = np.minimum(values, np.fmax(before, after))
    return capped[np.isfinite(capped)]


def _noise_of(cube: np.ndarray) -> tuple[float, float] | None:
    st = stride_for(cube.size)
    return lower_side_noise(cube[::st, ::st, ::st])


def _depth_limit(n_voxels: int) -> float:
    """How far, in σ, ``n_voxels`` independent Gaussian voxels reach, and a margin
    (``DEPTH_MARGIN``): a component that goes further is not noise."""
    return math.sqrt(2.0 * math.log(max(n_voxels, 2))) + DEPTH_MARGIN


def _extreme(smooth: np.ndarray, comps: _Components, sign: float,
             halo: tuple[int, int]) -> np.ndarray:
    """The extreme value of each component (entry ``i`` is component ``i + 1``):
    the maximum of ``sign`` x ``smooth`` over its voxels farther than ``halo``
    (spectral, sky) voxels from the cube's faces. The boxcar repeats the end
    voxels beyond a face, so the noise there is larger than in the cube; a
    component with no voxel inside has none (-inf)."""
    count = comps.sizes.size - 1
    if not count:
        return np.zeros(0, np.float32)
    z, y, x = np.unravel_index(comps.idx, smooth.shape)
    hz, hy = halo
    inside = ((z >= hz) & (z < smooth.shape[0] - hz) & (y >= hy) & (y < smooth.shape[1] - hy)
              & (x >= hy) & (x < smooth.shape[2] - hy))
    values = np.where(inside, sign * smooth.reshape(-1)[comps.idx], -np.inf)
    # Sorted by component, one pass of reduceat (ndimage.maximum with an index
    # array is far slower with tens of thousands of components).
    order = np.argsort(comps.lab, kind="stable")
    starts = np.searchsorted(comps.lab[order], np.arange(1, count + 1))
    return np.maximum.reduceat(values[order], starts)


def _scale_mask(cube: np.ndarray, finite: np.ndarray, noise, spectral_width: int,
                sky_width: int, clip: float, mask_sigma: float, min_voxels: int,
                fraction: float, margin: float, base: np.ndarray | None):
    """What one scale of the cube finds: the components of the voxels above the
    cut that are big enough to be emission (:func:`reliable_size`; at least
    ``min_voxels``), as ``(mask, base)``. At the first scale (``base`` None)
    ``base`` is returned for the wider ones: where that scale's voxels are above
    ``WIDE_FLOOR_SIGMA``; a wider scale keeps only the voxels it is above at."""
    smooth = smooth_clipped(cube, *noise, spectral_width, sky_width, clip)
    noise_s = _noise_of(smooth)
    if noise_s is None:
        return None, base
    med_s, sigma_s = noise_s
    first = base is None
    if first:
        base = smooth > np.float32(med_s + WIDE_FLOOR_SIGMA * sigma_s)
    above = smooth > np.float32(med_s + mask_sigma * sigma_s)
    above &= finite
    below = smooth < np.float32(med_s - mask_sigma * sigma_s)
    below &= finite
    pos = _components(above)
    del above
    neg = _components(below)
    del below
    # What the noise does not reach: a component with a voxel further from the
    # median than ``smooth.size`` independent Gaussian voxels go is emission by
    # its height, at any size from ``min_voxels`` up. A negative one that deep
    # (absorption, the bowl round a source) is structure and leaves the noise's
    # own components, or it would veto the emission beside it.
    limit = _depth_limit(smooth.size)
    halo = (spectral_width // 2, sky_width // 2)
    height = (_extreme(smooth, pos, 1.0, halo) - med_s) / sigma_s
    depth = (_extreme(smooth, neg, -1.0, halo) + med_s) / sigma_s
    del smooth
    deep = depth >= limit
    # The noise's reach is the deepest negative component that is not structure.
    # Structure is deep AND far bigger than the noise's own components
    # (absorption, a bowl): it must not raise the bar for the emission beside it.
    # A deep component of noise size is a heavy tail, which keeps the bar up.
    sizes_neg = neg.sizes[1:]
    quiet = sizes_neg[~deep]
    structure = deep & (sizes_neg >= DOMINANT * max(int(quiet.max()) if quiet.size else 0, min_voxels))
    tail = np.isfinite(depth) & ~structure
    if np.count_nonzero(tail) < MIN_TAIL:
        # No measured noise tail left: with nothing to tell structure from a
        # heavy-tailed field's patches, nothing is called structure.
        tail = np.isfinite(depth)
    reach = depth[tail].max(initial=-np.inf)
    sure = height >= max(limit, SURE_MIRROR * reach)
    sizes_pos = pos.sizes[1:]
    size = reliable_size(sizes_pos, sizes_neg[~deep], min_voxels, fraction, margin)
    sure &= sizes_pos >= min_voxels
    if size is None and not sure.any():
        return None, base
    found = _keep(cube.shape, pos, size if size is not None else np.iinfo(np.int64).max, sure)
    if not first:
        found &= base
    return found, base


def default_line_mask(cube: np.ndarray, *, spectral_width: int = SPECTRAL_WIDTH,
                      sky_width: int = SKY_WIDTH, clip: float = CLIP_SIGMA,
                      mask_sigma: float = MASK_SIGMA, min_voxels: int = MIN_VOXELS,
                      kernels=None, fraction: float = FALSE_FRACTION,
                      margin: float = SIZE_MARGIN) -> LineMask | None:
    """The default mask of ``cube`` (channels first, any float array), or None
    where there is nothing to draw through it: fewer than ``MIN_CHANNELS``
    channels, no measurable noise, or no connected emission above the cut (a
    cube of noise): the view then keeps the plain threshold.

    The cube is read at the scales of ``kernels`` (``KERNELS``; just the
    ``spectral_width`` x ``sky_width`` one when only those are given) and the
    mask is the union of what each finds.

    The cube must be a spectral-line cube; the caller reads that from the
    header (``ScientificFitsDataset.declares_spectral_axis``): along any other
    axis neighbours are not channels."""
    cube = np.asarray(cube)
    if cube.ndim != 3 or cube.shape[0] < MIN_CHANNELS or not cube.size:
        return None
    noise = _noise_of(cube)
    if noise is None:
        return None
    med, sigma = noise
    pixels = pixel_noise(cube)
    scaled = pixels if pixels else (med, sigma)
    if kernels is None:
        kernels = KERNELS if (spectral_width, sky_width) == KERNELS[0] else ((spectral_width, sky_width),)
    finite = np.isfinite(cube)
    mask = np.zeros(cube.shape, dtype=bool)
    base = None
    for spectral, sky in kernels:
        found, base = _scale_mask(cube, finite, scaled, spectral, sky, clip, mask_sigma,
                                  min_voxels, fraction, margin, base)
        if found is not None:
            mask |= found
        del found
    del base, finite
    voxels = int(np.count_nonzero(mask))
    if not voxels:
        return None
    values = _unspiked(cube, mask)
    if values.size > _QUANTILE_SAMPLE:
        values = values[:: math.ceil(values.size / _QUANTILE_SAMPLE)]
    if not values.size:
        return None
    low, high = (float(q) for q in np.quantile(values, (_RANGE_LOW_QUANTILE, _RANGE_HIGH_QUANTILE)))
    low = max(low, med)
    if not high > low:
        return None
    return LineMask(mask, voxels, med, sigma, low, low, high)


# ── A mask found on a decimated read of a large cube (issue #769) ────────────
#
# A cube too large to look at whole gets its default mask from every
# ``stride``-th voxel along each axis, with the same function and the same grid
# the desktop's local preview uses (``PREVIEW_VOXELS`` is its 100 MB default
# target), so a remote session and a local view reach the same decision.

# The preview's default size in voxels: Settings "Cube/preview_target_mb" (100)
# over four bytes a voxel. The client picks its stride from it.
PREVIEW_VOXELS = 100 * 1024 * 1024 // 4


def preview_stride(shape, target: int = PREVIEW_VOXELS) -> int:
    """The stride on every axis that brings a cube of ``shape`` to about
    ``target`` voxels (1 where it fits): the desktop's preview rule
    (``computePreviewDownsample``, capped at 64)."""
    total = float(np.prod([int(n) for n in shape], dtype=np.float64))
    if total <= target:
        return 1
    return int(min(64, max(1, math.ceil((total / target) ** (1.0 / 3.0)))))


class StridedMask:
    """A mask on the grid of every ``stride``-th voxel of a cube, read on the
    cube's own grid a slab of channels at a time: each voxel takes the sample
    nearest to it, so the cube-sized mask never exists (a quarter of the cube's
    size in bytes: gigabytes on the cubes this is for). Sample ``i`` sits at
    voxel ``offset + i * stride``: 0 for a strided read, the cell's centre for
    a preview made of block means."""

    __slots__ = ("mask", "stride", "shape", "offset")

    def __init__(self, mask: np.ndarray, stride: float, shape, offset: float = 0.0) -> None:
        self.mask = np.asarray(mask, dtype=bool)
        self.stride = max(1.0, float(stride))
        self.shape = tuple(int(n) for n in shape)
        self.offset = float(offset)

    def _index(self, positions: np.ndarray, axis: int) -> np.ndarray:
        """The sample nearest each of ``positions`` (voxel units of the cube's
        own grid, fractional where a coarser level's voxel centre falls between
        two; beyond the cube they repeat its edge) along ``axis``."""
        p = np.clip(np.asarray(positions, dtype=np.float64), 0, self.shape[axis] - 1)
        # The sample nearest the position itself (halves up, as on integer
        # positions), not the nearest cube voxel's: a coarse block's centres fall
        # between voxels, and rounding twice can pick the neighbouring sample.
        i = np.floor((2.0 * (p - self.offset) + self.stride)
                     / (2.0 * self.stride)).astype(np.int64)
        return np.clip(i, 0, self.mask.shape[axis] - 1)

    def at(self, z: np.ndarray, y: np.ndarray, x: np.ndarray) -> np.ndarray:
        """The mask on the grid of the voxels at the given positions along each
        axis (a new boolean array, ``len(z) x len(y) x len(x)``): the voxels of
        a pyramid block, whose centres are ``origin + i * spacing`` in level-0
        voxels."""
        # One indexing of the three axes together: only the result is allocated.
        return self.mask[np.ix_(self._index(z, 0), self._index(y, 1), self._index(x, 2))]

    def slab(self, z0: int, z1: int) -> np.ndarray:
        """The mask of channels ``z0:z1`` on the cube's grid, a new array."""
        return self.at(np.arange(z0, z1), np.arange(self.shape[1]), np.arange(self.shape[2]))


def mask_slabs(mask, shape, voxels: int = 1 << 26, origin=None, spacing: float = 1.0):
    """``(z0, z1, keep)`` over an array of ``shape``: the mask in slabs of whole
    channels, each of about ``voxels`` voxels. ``mask`` is a boolean array on the
    cube's grid or a :class:`StridedMask`. ``origin`` ((z, y, x) of the array's
    first voxel, in the cube's voxels) and ``spacing`` put the array on a grid
    that is not the cube's own: a block of a coarser pyramid level, whose voxel i
    is centred at ``origin + i * spacing`` (the mask is read at the nearest
    cube voxel, as a strided one is)."""
    nz, ny, nx = (int(n) for n in shape)
    step = max(1, int(voxels) // max(1, ny * nx))
    if origin is not None:
        if not isinstance(mask, StridedMask):
            mask = StridedMask(mask, 1, mask.shape)
        oz, oy, ox = (float(v) for v in origin)
        ys = oy + np.arange(ny) * spacing
        xs = ox + np.arange(nx) * spacing
    for z0 in range(0, nz, step):
        z1 = min(nz, z0 + step)
        if origin is not None:
            keep = mask.at(oz + np.arange(z0, z1) * spacing, ys, xs)
        else:
            keep = mask.slab(z0, z1) if isinstance(mask, StridedMask) else mask[z0:z1]
        yield z0, z1, keep
