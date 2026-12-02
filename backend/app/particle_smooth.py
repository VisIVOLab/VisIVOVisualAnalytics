"""SPH-smoothed slices and gridded cubes of gas particles (issue #599).

A per-particle value has no physical meaning on its own: a figure needs the
field the particles sample. The SPH interpolant (Price 2007, PASA 24, 159,
eq. 4 and 6) of a quantity A, carried by particles of volume V_j = m_j / rho_j
with a kernel of support H_j, is

    f(r) = sum_j V_j A_j W(|r - r_j|, H_j)                 (plain)
    f(r) = sum_j V_j A_j W / sum_j V_j W                   (Shepard: normalised)

and its mass-weighted form (the usual one for a temperature or a velocity) is
f = sum_j m_j A_j W / sum_j m_j W. The kernels are those of the projected maps
(app/particle_raytrace.py, M4 and Wendland C4, support H = the snapshot's
smoothing length times a scale): the maps integrate W along the line of sight,
a slice or a grid samples it in space, so a column of the grid and a projected
map of the same density agree.

Where it lives
--------------
The grid is a lattice in a *frame*: origin and orthonormal axes (rows of
``Grid.rotation``) in the table's coordinates, voxel ``i`` along axis ``a``
spanning ``lo[a] + i step[a]`` to ``lo[a] + (i + 1) step[a]``. A slice is a
grid one voxel thick whose third axis is the plane's normal, so any plane (an
axis-aligned one, or the camera's) is the same code as a cube, whose frame is
the table's own.

Cost
----
The particles are read once in chunks (the caller's: a snapshot out of core, a
loaded table by slices); only those whose kernel reaches the grid, periodic
images included, are kept. The grid is filled in slabs of whole planes
(``SLAB_VOXELS`` voxels at most, 16 bytes a voxel in the accumulators, float64
so that a sum of thousands of kernels is exact to rounding): the first slab
while the particles stream by, the others from a spill file of the kept
particles (48 bytes each), so the snapshot is read once whatever the cube's
size. Within a slab the work is parallel over tiles of voxel columns, each
tile owned by one thread (no atomics); one parallel kernel at a time
(app/numba_parallel.py).

Resolution
----------
A kernel narrower than a voxel can fall between voxel centres and deposit
less than its share. ``unresolved`` counts the particles whose support is
below half a voxel; the mass of a grid is exact only where the kernels
span a few voxels, as with any gridding of SPH (Price 2007, sec. 4).
"""
from __future__ import annotations

import math
import tempfile
from collections.abc import Callable, Iterable, Iterator
from dataclasses import dataclass
from datetime import datetime, timezone

import numpy as np

from .numba_parallel import LOCK as PARALLEL
from .particle_raytrace import SPH_KERNELS, sph_kernel

try:   # numba is a backend dependency; the fallback only keeps imports working
    from numba import njit, prange
except ImportError:   # pragma: no cover
    njit = None
    prange = range

#: Voxels of a slab at most (a whole plane is the least: a wider one is one slab).
SLAB_VOXELS = 1 << 24
#: Grids above this many voxels are refused unless asked for more (up to HARD).
DEFAULT_MAX_VOXELS = 1 << 26
HARD_MAX_VOXELS = 1 << 30
_TABLE_STEPS = 16384        # W tabulated at q = k / 16384; linear in between (< 1e-7 relative)
_TILE = 16                  # voxel columns per tile side
_RECORD = 6                 # a kept particle: three frame coordinates, support, weight, value
_MAX_IMAGES = 64            # periodic images of a particle along one axis, at most
#: Voxels a stamping call visits at most (a cancel waits for one such batch,
#: so about a second at worst however many particles or wide kernels there are).
_BATCH_VOXELS = 1 << 26

WEIGHTINGS = ("volume", "mass")


class SmoothError(ValueError):
    """A request the smoothing cannot meet (bad plane, grid too large...)."""


class SmoothCancelled(Exception):
    """The smoothing was stopped (checked between chunks and between the
    bounded batches inside one)."""


# ── The grid ─────────────────────────────────────────────────────────────────

@dataclass(frozen=True)
class Grid:
    """A lattice of ``shape`` = (nx, ny, nz) voxels in a frame (see the module
    docstring): ``centre`` its origin in the table's coordinates, ``rotation``
    (3, 3) its axes as rows, ``lo`` the lower edge of voxel 0 and ``step`` the
    voxel sides, in the frame (the table's units)."""
    centre: tuple[float, float, float]
    rotation: np.ndarray
    lo: tuple[float, float, float]
    step: tuple[float, float, float]
    shape: tuple[int, int, int]

    @property
    def voxels(self) -> int:
        return math.prod(int(n) for n in self.shape)   # Python ints: no overflow

    @property
    def slab_planes(self) -> int:
        """Planes (along the third axis) of a slab: as many as ``SLAB_VOXELS``
        holds, at least one."""
        return max(1, min(self.shape[2], SLAB_VOXELS // max(1, self.shape[0] * self.shape[1])))

    @property
    def passes(self) -> int:
        return -(-self.shape[2] // self.slab_planes)

    @property
    def upper(self) -> tuple[float, float, float]:
        return tuple(l + n * s for l, n, s in zip(self.lo, self.shape, self.step))

    def slabs(self) -> Iterator[tuple[int, int]]:
        """Runs ``[k0, k1)`` of planes of a slab each."""
        step = self.slab_planes
        for k0 in range(0, self.shape[2], step):
            yield k0, min(self.shape[2], k0 + step)

    def table_bounds(self) -> tuple[np.ndarray, np.ndarray]:
        """The grid's bounding box in the table's axes (the frame's corners)."""
        corners = np.array([[x, y, z] for x in (self.lo[0], self.upper[0])
                            for y in (self.lo[1], self.upper[1])
                            for z in (self.lo[2], self.upper[2])])
        table = np.asarray(self.centre) + corners @ self.rotation
        return table.min(axis=0), table.max(axis=0)

    def plan(self, max_voxels: int = DEFAULT_MAX_VOXELS) -> dict:
        """The grid as the route states it before anything runs."""
        cap = int(min(max(int(max_voxels), 8), HARD_MAX_VOXELS))
        out = {"shape": list(self.shape), "voxels": self.voxels, "step": list(self.step),
               "lower": list(self.lo), "upper": list(self.upper),
               "bytes_estimate": self.voxels * 4, "passes": self.passes,
               "slab_planes": self.slab_planes,
               "peak_memory_bytes_estimate": self.slab_planes * self.shape[0] * self.shape[1] * 16,
               "fits": self.voxels <= cap, "max_voxels": cap,
               "hard_max_voxels": HARD_MAX_VOXELS}
        if not out["fits"]:
            out["reason"] = (f"{self.voxels:,} voxels is more than the {cap:,} allowed: lower "
                             f"the resolution, or ask for a larger limit (up to "
                             f"{HARD_MAX_VOXELS:,}).")
        return out


def plane_basis(normal, up=None) -> np.ndarray:
    """The frame of a plane as rows (right, up, normal), right-handed: the
    image's +x, +y and the normal pointing towards the viewer (a camera's
    negated direction of projection). ``up`` is made perpendicular to the
    normal; None takes the table's z, or y when the normal lies along it."""
    n = np.asarray(normal, dtype=np.float64)
    if n.shape != (3,) or not np.isfinite(n).all() or not np.linalg.norm(n):
        raise SmoothError("The plane's normal must be a finite, non-zero 3-vector.")
    n = n / np.linalg.norm(n)
    if up is None:
        up = (0.0, 0.0, 1.0) if abs(n[2]) < 0.999999 else (0.0, 1.0, 0.0)
    u = np.asarray(up, dtype=np.float64)
    if u.shape != (3,) or not np.isfinite(u).all():
        raise SmoothError("The plane's up vector must be a finite 3-vector.")
    u = u - n * float(u @ n)
    if np.linalg.norm(u) < 1e-9 * max(1.0, np.linalg.norm(np.asarray(up, dtype=np.float64))):
        raise SmoothError("The up vector is parallel to the plane's normal.")
    u = u / np.linalg.norm(u)
    return np.stack([np.cross(u, n), u, n])


#: The images of the axis-aligned slices, as yt and most codes draw them,
#: (right, up) = z: (x, y), x: (y, z), y: (z, x); right-handed with the normal.
_AXIS_NORMAL = {"x": (1.0, 0.0, 0.0), "y": (0.0, 1.0, 0.0), "z": (0.0, 0.0, 1.0)}
_AXIS_UP = {"x": (0.0, 0.0, 1.0), "y": (1.0, 0.0, 0.0), "z": (0.0, 1.0, 0.0)}


def axis_plane(axis: str) -> tuple[tuple, tuple]:
    """``(normal, up)`` of the slice perpendicular to the table's ``axis``."""
    if axis not in _AXIS_NORMAL:
        raise SmoothError(f"The axis is x, y or z, not {axis!r}.")
    return _AXIS_NORMAL[axis], _AXIS_UP[axis]


def slice_grid(centre, normal, up, width: float, height: float, pixels: int) -> Grid:
    """The grid of a slice: the plane through ``centre`` with ``normal`` and
    ``up`` (see :func:`plane_basis`), a window ``width`` x ``height`` (the
    table's units) centred on it, ``pixels`` along x and as many square pixels
    along y as ``height`` asks for; one voxel thick, centred on the plane."""
    c = np.asarray(centre, dtype=np.float64)
    if c.shape != (3,) or not np.isfinite(c).all():
        raise SmoothError("The plane's centre must be a finite 3-vector.")
    if not (math.isfinite(width) and width > 0 and math.isfinite(height) and height > 0):
        raise SmoothError("The window's width and height must be finite and positive.")
    nx = int(pixels)
    if nx < 1:
        raise SmoothError("A slice needs at least one pixel.")
    d = width / nx
    ny = max(1, int(round(height / d)))
    return Grid(tuple(float(v) for v in c), plane_basis(normal, up),
                (-width / 2.0, -(ny * d) / 2.0, -d / 2.0), (d, d, d), (nx, ny, 1))


def cube_grid(lo, hi, resolution: int | None = None, shape=None) -> Grid:
    """The grid of a cube over the box ``lo``..``hi`` (the table's units, its
    axes): ``shape`` voxels along each axis, or ``resolution`` along the
    longest side and as many along the others as keep the voxels near-cubic.
    The box is kept exactly: the voxel sides are its sides over the counts."""
    a, b = np.asarray(lo, dtype=np.float64), np.asarray(hi, dtype=np.float64)
    if a.shape != (3,) or b.shape != (3,) or not (np.isfinite(a).all() and np.isfinite(b).all()):
        raise SmoothError("The box's lo and hi must be finite 3-vectors.")
    side = b - a
    if (side <= 0).any():
        raise SmoothError("Every side of the box needs hi above lo.")
    if shape is not None:
        n = [int(v) for v in shape]
        if len(n) != 3 or min(n) < 1 or max(n) > 1 << 20:
            raise SmoothError("The shape is three voxel counts, each from 1 to 2^20.")
    else:
        if not resolution or int(resolution) < 1:
            raise SmoothError("Give the resolution (voxels along the longest side) or the shape.")
        d = float(side.max()) / int(resolution)
        n = [max(1, int(round(float(s) / d))) for s in side]
    return Grid((0.0, 0.0, 0.0), np.eye(3), tuple(float(v) for v in a),
                tuple(float(s) / k for s, k in zip(side, n)), tuple(n))


# ── The kernel ───────────────────────────────────────────────────────────────

_TABLES: dict[str, np.ndarray] = {}


def kernel_table(kernel: str) -> np.ndarray:
    """W(q) of ``kernel`` (support 1) at q = k / _TABLE_STEPS, from the very
    functions of the projected maps (particle_raytrace.sph_kernel), plus a
    zero so that the last interval interpolates."""
    if kernel not in SPH_KERNELS:
        raise SmoothError(f"Unknown kernel {kernel!r}: one of {SPH_KERNELS}.")
    if kernel not in _TABLES:
        q = np.linspace(0.0, 1.0, _TABLE_STEPS + 1)
        _TABLES[kernel] = np.append(sph_kernel(kernel, q), 0.0)
    return _TABLES[kernel]


if njit is not None:
    @njit(cache=True, nogil=True)
    def _span(c, h, o, d, n):
        """Voxels ``[i0, i1]`` (inclusive; i1 < i0: none) along one axis whose
        centre lies within ``h`` of ``c``."""
        first = math.ceil((c - h - o) / d - 0.5)
        last = math.floor((c + h - o) / d - 0.5)
        if last < 0 or first > n - 1 or last < first:
            return 0, -1
        return int(max(first, 0)), int(min(last, n - 1))

    @njit(cache=True, nogil=True)
    def _bin(rec, ox, oy, oz, dx, dy, dz, nx, ny, nz, k0, k1, ntx, nty, ty0, ty1, starts, items,
             fill):
        """Counting sort of the particles that reach the slab ``[k0, k1)`` into
        the tile lists of the tile rows ``[ty0, ty1)``. ``fill`` False: count them into ``starts`` (one past the
        tile); True: write their indices into ``items`` at ``starts``'s
        offsets (a running copy in ``starts``' place is the caller's)."""
        for p in range(rec.shape[0]):
            h = rec[p, 3]
            i0, i1 = _span(rec[p, 0], h, ox, dx, nx)
            j0, j1 = _span(rec[p, 1], h, oy, dy, ny)
            m0, m1 = _span(rec[p, 2], h, oz, dz, nz)
            m0 = max(m0, k0)
            m1 = min(m1, k1 - 1)
            if i1 < i0 or j1 < j0 or m1 < m0:
                continue
            for ty in range(max(j0 // _TILE, ty0), min(j1 // _TILE + 1, ty1)):
                for tx in range(i0 // _TILE, i1 // _TILE + 1):
                    t = ty * ntx + tx
                    if fill:
                        items[starts[t]] = p
                    starts[t] += 1

    @njit(cache=True, nogil=True, parallel=True)
    def _stamp(rec, ox, oy, oz, dx, dy, dz, nx, ny, nz, k0, k1, table, starts, items, ntx,
               ty0, ty1, num, den):
        """Add each particle's kernel to the slab accumulators ``num`` (sum of
        w A W) and ``den`` (sum of w W), shaped (k1 - k0, ny, nx). A tile of
        voxel columns belongs to one thread: no two write the same voxel. Only
        the tile rows ``[ty0, ty1)`` are stamped."""
        steps = table.size - 2
        for u in prange((ty1 - ty0) * ntx):
            t = ty0 * ntx + u
            xs = (t % ntx) * _TILE
            ys = (t // ntx) * _TILE
            for s in range(starts[t], starts[t + 1]):
                p = items[s]
                h = rec[p, 3]
                h2 = h * h
                inv_h = 1.0 / h
                norm = inv_h * inv_h * inv_h
                w = rec[p, 4]
                wa = w * rec[p, 5]
                i0, i1 = _span(rec[p, 0], h, ox, dx, nx)
                j0, j1 = _span(rec[p, 1], h, oy, dy, ny)
                m0, m1 = _span(rec[p, 2], h, oz, dz, nz)
                i0, i1 = max(i0, xs), min(i1, xs + _TILE - 1)
                j0, j1 = max(j0, ys), min(j1, ys + _TILE - 1)
                m0, m1 = max(m0, k0), min(m1, k1 - 1)
                for k in range(m0, m1 + 1):
                    z = oz + (k + 0.5) * dz - rec[p, 2]
                    z2 = z * z
                    if z2 >= h2:
                        continue
                    for j in range(j0, j1 + 1):
                        y = oy + (j + 0.5) * dy - rec[p, 1]
                        yz2 = z2 + y * y
                        if yz2 >= h2:
                            continue
                        for i in range(i0, i1 + 1):
                            x = ox + (i + 0.5) * dx - rec[p, 0]
                            r2 = yz2 + x * x
                            if r2 >= h2:
                                continue
                            f = math.sqrt(r2) * inv_h * steps
                            n = int(f)
                            wk = (table[n] + (f - n) * (table[n + 1] - table[n])) * norm
                            num[k - k0, j, i] += wa * wk
                            den[k - k0, j, i] += w * wk


def _work(grid: Grid, k0: int, k1: int, rec: np.ndarray, j0: int, j1: int) -> np.ndarray:
    """Voxels each particle's bounding box covers in the slab ``[k0, k1)`` and
    the pixel rows ``[j0, j1]`` (at least 1)."""
    work = np.ones(len(rec))
    for ax, (lo, hi) in enumerate(((0, grid.shape[0] - 1), (j0, j1), (k0, k1 - 1))):
        c, h = rec[:, ax], rec[:, 3]
        first = np.maximum(np.ceil((c - h - grid.lo[ax]) / grid.step[ax] - 0.5), lo)
        last = np.minimum(np.floor((c + h - grid.lo[ax]) / grid.step[ax] - 0.5), hi)
        work *= np.maximum(last - first + 1, 1.0)
    return work


def _batch_ends(grid: Grid, k0: int, k1: int, rec: np.ndarray, j0: int | None = None,
                j1: int | None = None) -> list[int]:
    """Row indices that cut ``rec`` into batches each stamping about
    ``_BATCH_VOXELS`` voxels (its particles' bounding boxes in the slab and
    rows ``[j0, j1]``, all by default). Cutting does not change the result: a
    voxel still gets its particles in the same order. A particle alone above
    the budget is the caller's to split into bands (see :func:`deposit`)."""
    n = len(rec)
    cum = np.cumsum(_work(grid, k0, k1, rec, 0 if j0 is None else j0,
                          grid.shape[1] - 1 if j1 is None else j1))
    ends, start = [], 0
    while start < n:
        before = cum[start - 1] if start else 0.0
        end = int(np.searchsorted(cum, before + _BATCH_VOXELS, side="right"))
        start = min(max(end, start + 1), n)
        ends.append(start)
    return ends


def deposit(grid: Grid, k0: int, k1: int, rec: np.ndarray, kernel: str, num: np.ndarray,
            den: np.ndarray, stop=None) -> None:
    """Add the kept particles ``rec`` (m, 6: frame coordinates, support, weight,
    value) to the slab ``[k0, k1)``'s accumulators (float64, (k1 - k0, ny, nx)).
    The particles go in bounded batches and ``stop`` (an event) is looked at
    before each, so a cancel is heard within seconds even when one chunk holds
    every particle and the kernels are wide. When one particle alone would
    exceed the budget (a very wide plane under a wide kernel) the plane is cut
    into bands of tile rows, each stamped on its own: a voxel belongs to one
    band and still gets its particles in order, so the result is the same."""
    if njit is None:   # pragma: no cover
        raise RuntimeError("Smoothed slices and grids need numba.")
    if not len(rec):
        return
    rec = np.ascontiguousarray(rec, dtype=np.float64)
    ny = grid.shape[1]
    nty = -(-ny // _TILE)
    worst = float(_work(grid, k0, k1, rec, 0, ny - 1).max())
    bands = min(nty, max(1, math.ceil(worst / _BATCH_VOXELS)))
    rows = -(-nty // bands)                       # tile rows a band holds
    for ty0 in range(0, nty, rows):
        ty1 = min(ty0 + rows, nty)
        lo, hi = ty0 * _TILE, min(ty1 * _TILE, ny) - 1
        begin = 0
        for end in _batch_ends(grid, k0, k1, rec, lo, hi):
            if stop is not None and stop.is_set():
                raise SmoothCancelled()
            _deposit_batch(grid, k0, k1, rec[begin:end], kernel, num, den, ty0, ty1)
            begin = end


def _deposit_batch(grid: Grid, k0: int, k1: int, rec: np.ndarray, kernel: str, num: np.ndarray,
                   den: np.ndarray, ty0: int, ty1: int) -> None:
    nx, ny, nz = grid.shape
    ntx, nty = -(-nx // _TILE), -(-ny // _TILE)
    o, d = grid.lo, grid.step
    args = (rec, o[0], o[1], o[2], d[0], d[1], d[2], nx, ny, nz, k0, k1, ntx, nty, ty0, ty1)
    counts = np.zeros(ntx * nty, dtype=np.int64)
    _bin(*args, counts, np.empty(0, dtype=np.int64), False)
    starts = np.concatenate([[0], np.cumsum(counts)]).astype(np.int64)
    if not starts[-1]:
        return
    items = np.empty(int(starts[-1]), dtype=np.int64)
    _bin(*args, starts[:-1].copy(), items, True)
    with PARALLEL:   # one parallel kernel at a time (app/numba_parallel.py)
        _stamp(rec, o[0], o[1], o[2], d[0], d[1], d[2], nx, ny, nz, k0, k1, kernel_table(kernel),
               starts, items, ntx, ty0, ty1, num, den)


# ── The particles ────────────────────────────────────────────────────────────

def kept_particles(grid: Grid, pos: np.ndarray, support: np.ndarray, weight: np.ndarray,
                   value: np.ndarray, periods=(None, None, None)) -> np.ndarray:
    """The records (m, 6) of the particles whose kernel reaches the grid, in
    the grid's frame: centre inside the grid or not, and each periodic image
    of a particle that does (``periods``: the table's period per axis, None or
    0 none; coordinates are wrapped into the period first, and a box smaller
    than the kernels' reach is still handled, up to _MAX_IMAGES images along
    an axis)."""
    lo, hi = grid.table_bounds()
    rows = np.arange(len(pos))
    p = np.asarray(pos, dtype=np.float64)
    h = np.asarray(support, dtype=np.float64)
    for axis in range(3):
        if not len(rows):
            break
        x, hh = p[:, axis], h[rows]
        period = periods[axis]
        if not period:
            keep = (x + hh >= lo[axis]) & (x - hh <= hi[axis])
            rows, p = rows[keep], p[keep]
            continue
        # Wrap into one period first: the images needed depend on where a
        # particle sits within the box, not on how far its stored coordinate
        # lies from the grid (a chunk spanning many periods is still valid).
        # A row without a finite position or support has no kernel.
        ok = np.isfinite(x) & np.isfinite(hh)
        if not ok.all():
            rows, p = rows[ok], p[ok]
            if not len(rows):
                break
            x, hh = p[:, axis], h[rows]
        p = p.copy()
        p[:, axis] = x = lo[axis] + np.mod(x - lo[axis], period)
        reach = float(hh.max())
        k_lo = math.ceil((lo[axis] - reach - float(x.max())) / period)
        k_hi = math.floor((hi[axis] + reach - float(x.min())) / period)
        if k_hi - k_lo + 1 > _MAX_IMAGES:
            raise SmoothError(
                f"The grid spans about {k_hi - k_lo + 1} periods of the box ({period:g} in the "
                f"table's units), more than the {_MAX_IMAGES} that can be wrapped: the box length "
                "does not match the window. Set the periodic box to None, or to the real box "
                "length in the table's units.")
        parts_rows, parts_p = [], []
        for k in range(k_lo, k_hi + 1):
            shifted = x + k * period
            keep = (shifted + hh >= lo[axis]) & (shifted - hh <= hi[axis])
            if keep.any():
                q = p[keep].copy()
                q[:, axis] = shifted[keep]
                parts_rows.append(rows[keep])
                parts_p.append(q)
        rows = np.concatenate(parts_rows) if parts_rows else rows[:0]
        p = np.concatenate(parts_p) if parts_p else p[:0]
    if not len(rows):
        return np.empty((0, _RECORD))
    a = (p - np.asarray(grid.centre)) @ grid.rotation.T
    hh = h[rows]
    keep = np.ones(len(rows), dtype=bool)
    for axis in range(3):
        keep &= (a[:, axis] + hh >= grid.lo[axis]) & (a[:, axis] - hh <= grid.upper[axis])
    rec = np.empty((int(keep.sum()), _RECORD))
    rec[:, :3] = a[keep]
    rec[:, 3] = hh[keep]
    rec[:, 4] = np.asarray(weight, dtype=np.float64)[rows[keep]]
    rec[:, 5] = np.asarray(value, dtype=np.float64)[rows[keep]]
    return rec


@dataclass(frozen=True)
class Source:
    """What a chunk of the selection is made of (see :func:`chunk_inputs`)."""
    position: tuple[str, str, str]
    field: str
    support: str | None        # the smoothing-length column (None: ``supports`` of the run)
    mass: str | None
    density: str | None
    weighting: str = "volume"
    kernel_scale: float = 1.0
    neighbours: int = 32


def volume_source(src: Source) -> str:
    """Where a particle's volume comes from, as the header states it."""
    if src.weighting == "mass":
        return f"mass ({src.mass}) as the weight"
    if src.mass and src.density:
        return f"{src.mass} / {src.density}"
    return f"(4 pi / 3) H^3 / {src.neighbours} (no {'density' if src.mass else 'mass'} column)"


def chunk_inputs(cols: dict[str, np.ndarray], src: Source, supports: np.ndarray | None = None,
                 ) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, int]:
    """``(pos, support, weight, value, dropped)`` of a chunk: the positions
    (n, 3), each particle's support H (the smoothing-length column times the
    kernel scale, or ``supports`` times it), its weight (V = m / rho, or m
    for the mass-weighted form), the quantity. A particle with a non-finite
    position, no positive support or weight, or a non-finite value is dropped
    and counted: it has no kernel to give."""
    pos = np.column_stack([np.asarray(cols[c], dtype=np.float64) for c in src.position])
    raw = np.asarray(cols[src.support] if src.support else supports, dtype=np.float64)
    value = np.asarray(cols[src.field], dtype=np.float64)
    with np.errstate(divide="ignore", invalid="ignore"):
        if src.weighting == "mass":
            weight = np.asarray(cols[src.mass], dtype=np.float64)
        elif src.mass and src.density:
            weight = (np.asarray(cols[src.mass], dtype=np.float64)
                      / np.asarray(cols[src.density], dtype=np.float64))
        else:
            weight = (4.0 * math.pi / 3.0) * raw ** 3 / src.neighbours
    support = raw * src.kernel_scale
    ok = (np.isfinite(pos).all(axis=1) & np.isfinite(support) & (support > 0)
          & np.isfinite(weight) & (weight > 0) & np.isfinite(value))
    dropped = int((~ok).sum())
    if dropped:
        pos, support, weight, value = pos[ok], support[ok], weight[ok], value[ok]
    return pos, support, weight, value, dropped


# ── The interpolation ────────────────────────────────────────────────────────

class _Spill:
    """The kept particles of the first pass, for the passes over the other
    slabs: raw float64 records in an anonymous temporary file, read back in
    blocks, so memory stays at a block whatever the selection's size."""

    def __init__(self) -> None:
        self._file = tempfile.TemporaryFile()
        self.rows = 0

    def append(self, rec: np.ndarray) -> None:
        if len(rec):
            self._file.write(np.ascontiguousarray(rec, dtype=np.float64).tobytes())
            self.rows += len(rec)

    def blocks(self, rows: int = 1 << 20) -> Iterator[np.ndarray]:
        self._file.seek(0)
        left = self.rows
        while left:
            take = min(rows, left)
            raw = self._file.read(take * _RECORD * 8)
            yield np.frombuffer(raw, dtype=np.float64).reshape(take, _RECORD)
            left -= take

    def close(self) -> None:
        self._file.close()


def finish_slab(num: np.ndarray, den: np.ndarray, normalise: bool) -> np.ndarray:
    """A slab's values: float32; the ratio of the sums where the kernels reach
    (NaN elsewhere) when ``normalise``, the plain sum of kernels otherwise (0
    where no particle reaches)."""
    if not normalise:
        return num.astype(np.float32)
    with np.errstate(divide="ignore", invalid="ignore"):
        return np.where(den > 0, num / den, np.nan).astype(np.float32)


def smooth_grid(chunks: Iterable[tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, int]],
                grid: Grid, *, kernel: str = "m4", normalise: bool = True,
                periods=(None, None, None), sink: Callable[[np.ndarray], None],
                stop=None, progress: Callable[[float], None] | None = None) -> dict:
    """Interpolate the particles onto ``grid``. ``chunks`` yields what
    :func:`chunk_inputs` returns, with the fraction of the selection read as a
    sixth item (``(pos, support, weight, value, dropped, fraction)``); each
    slab, float32 (planes, ny, nx), goes to ``sink`` in order along the third
    axis. Returns the counts: ``particles`` read, ``dropped``, ``kept`` (records
    that reach the grid, periodic images among them), ``unresolved`` and
    ``covered`` (voxels some kernel covers: where the sum of W is above 0)."""
    if kernel not in SPH_KERNELS:
        raise SmoothError(f"Unknown kernel {kernel!r}: one of {SPH_KERNELS}.")
    nx, ny, _ = grid.shape
    slabs = list(grid.slabs())
    spill = _Spill() if len(slabs) > 1 else None
    k0, k1 = slabs[0]
    num = np.zeros((k1 - k0, ny, nx))
    den = np.zeros_like(num)
    half_voxel = 0.5 * min(grid.step)
    counts = {"particles": 0, "dropped": 0, "kept": 0, "unresolved": 0, "covered": 0}
    try:
        for pos, support, weight, value, dropped, fraction in chunks:
            if stop is not None and stop.is_set():
                raise SmoothCancelled()
            counts["particles"] += len(pos) + dropped
            counts["dropped"] += dropped
            rec = kept_particles(grid, pos, support, weight, value, periods)
            counts["kept"] += len(rec)
            counts["unresolved"] += int((rec[:, 3] < half_voxel).sum())
            if spill is not None:
                spill.append(rec)
            deposit(grid, k0, k1, rec, kernel, num, den, stop)
            if progress:
                progress(fraction * (0.9 if spill else 0.99))
        counts["covered"] += int((den > 0).sum())
        sink(finish_slab(num, den, normalise))
        for n, (k0, k1) in enumerate(slabs[1:], start=1):
            if stop is not None and stop.is_set():
                raise SmoothCancelled()
            num = np.zeros((k1 - k0, ny, nx))
            den = np.zeros_like(num)
            for block in spill.blocks():
                deposit(grid, k0, k1, block, kernel, num, den, stop)
            counts["covered"] += int((den > 0).sum())
            sink(finish_slab(num, den, normalise))
            if progress:
                progress(0.9 + 0.09 * n / len(slabs))
    finally:
        if spill is not None:
            spill.close()
    return counts


# ── FITS ─────────────────────────────────────────────────────────────────────

_FORMULAS = {
    ("volume", True): "f = sum_j V_j A_j W / sum_j V_j W (Shepard), V = m/rho",
    ("volume", False): "f = sum_j V_j A_j W, V = m/rho (Price 2007, eq. 4)",
    ("mass", True): "f = sum_j m_j A_j W / sum_j m_j W (mass-weighted)",
}


def formula(weighting: str, normalise: bool) -> str:
    """The expression a pass computes, as the header and the response state it."""
    return _FORMULAS[(weighting, bool(normalise))]


def fits_header(grid: Grid, kind: str, units: dict, meta: dict):
    """The header of a slice (``kind`` ``"slice"``, a 2-D image) or a grid
    (``"cube"``, 3-D): linear axes in physical kpc for a snapshot's table (its
    own units otherwise), BUNIT the quantity's unit, the expansion cards of a
    comoving run, and how it was made (the SPH* cards). A slice's axes are the
    offsets from the plane's centre (PROJAXIS, XAXIS, YAXIS, FOCALX/Y/Z as a
    projected map states them, projected_units.projected_fits); a cube's are
    the table's own coordinates, so it lines up with the particles."""
    from astropy.io import fits  # noqa: PLC0415

    from .projected_units import RELATIVE, fits_unit, frame_cards  # noqa: PLC0415
    kpc = units.get("kpc_per_unit")
    unit = units.get("value_unit", RELATIVE)
    flat = kind == "slice"
    hdr = fits.Header()
    hdr["SIMPLE"] = True
    hdr["BITPIX"] = -32
    hdr["NAXIS"] = 2 if flat else 3
    for axis, n in enumerate(grid.shape[:2 if flat else 3], start=1):
        hdr[f"NAXIS{axis}"] = int(n)
    for axis, (name, lo, step) in enumerate(
            zip("XYZ", grid.lo, grid.step), start=1):
        if flat and axis == 3:
            break
        hdr[f"CTYPE{axis}"] = ("LINEAR", "offset from the plane's centre") if flat else name
        if flat:     # the plane's centre is at x = 0
            hdr[f"CRPIX{axis}"] = (-lo / step + 0.5, "the plane's centre")
            hdr[f"CRVAL{axis}"] = 0.0
        else:
            hdr[f"CRPIX{axis}"] = 1.0
            hdr[f"CRVAL{axis}"] = (lo + 0.5 * step) * (kpc or 1.0)
        hdr[f"CDELT{axis}"] = ((step * kpc, "physical kpc per pixel") if kpc
                               else (step, "table units per pixel"))
        if kpc:
            hdr[f"CUNIT{axis}"] = "kpc"
    what = f"SPH-smoothed {meta['field']}"
    hdr["BUNIT"] = ("" if unit in (RELATIVE, "none") else fits_unit(unit), what)
    hdr["OBJECT"] = meta["field"]
    hdr["CREATOR"] = "VisIVO (SPH-smoothed " + ("slice)" if flat else "grid)")
    hdr["DATE"] = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%S")
    frame_cards(hdr, units, grid.step[0] * kpc if kpc else None)
    if flat:
        right, up, normal = grid.rotation
        vector = lambda v: " ".join(f"{x + 0.0:.6g}" for x in v)  # noqa: E731
        hdr["PROJAXIS"] = (vector(-normal), "line of sight, table axes")
        hdr["XAXIS"] = (vector(right), "image +x, table axes")
        hdr["YAXIS"] = (vector(up), "image +y, table axes")
        for card, v in zip(("FOCALX", "FOCALY", "FOCALZ"), grid.centre):
            hdr[card] = (float(v), "plane centre, table units")
    else:
        for d, (a, b) in enumerate(zip(grid.lo, grid.upper), start=1):
            hdr[f"SPHLO{d}"] = (a, f"lower edge, {'XYZ'[d - 1]}, table units")
            hdr[f"SPHHI{d}"] = (b, f"upper edge, {'XYZ'[d - 1]}, table units")
    hdr["SPHFLD"] = (meta["field"], "quantity interpolated")
    hdr["SPHWGT"] = (meta["weighting"], "volume: V = m/rho weights; mass: m weights")
    hdr["SPHNORM"] = (bool(meta["normalise"]), "T: divided by the kernel sum (Shepard 1968)")
    hdr["SPHVOL"] = (meta["volume"], "weight source")
    shape, scaled = ("cubic spline M4, 3-D" if meta["kernel"] == "m4"
                     else "Wendland C4, 3-D"), "H = smoothing length x KSCALE"
    hdr["KERNEL"] = (meta["kernel"].upper(), shape)
    hdr["KSCALE"] = (meta["kernel_scale"], scaled)
    hdr["HSMLDEF"] = ("support", "HSML read as the support radius H (Gadget)")
    hdr["HSMLSRC"] = (meta["smoothing"], "smoothing lengths")
    hdr["SPHPART"] = (int(meta["counts"]["particles"]), "particles read")
    hdr["SPHDROP"] = (int(meta["counts"]["dropped"]), "without a kernel (non-finite or <= 0)")
    hdr["SPHKEPT"] = (int(meta["counts"]["kept"]), "kernels reaching the grid, images included")
    hdr["SPHUNRS"] = (int(meta["counts"]["unresolved"]), "support below half a voxel")
    periods = [p for p in meta.get("periods", ()) if p]
    hdr["SPHPERIO"] = (float(periods[0]) if periods else 0.0, "period wrapped, table units (0: none)")
    hdr["ORIGIN"] = "VisIVO Visual Analytics"
    hdr["HISTORY"] = formula(meta["weighting"], meta["normalise"])
    hdr["HISTORY"] = "Kernel interpolation after Price (2007), PASA 24, 159."
    return hdr


# ── A velocity field ─────────────────────────────────────────────────────────

#: The frame a deposited velocity field is in, as the velocity viewer reads it
#: from VFRAME (a value without "assumed" is taken as stated).
VELOCITY_FRAME = "simulation box (table axes)"
VELOCITY_COMPONENTS = ("vx", "vy", "vz")


def velocity_header(grid: Grid, units: dict, meta: dict, reference=None):
    """The header of a velocity field made of particles: the cube's header
    (:func:`fits_header`: linear axes in physical kpc in the table's frame,
    BUNIT the velocity's unit, the SPH* cards) with the three components as a
    fourth axis, which is how the velocity viewer reads a vector field
    (app/velocity_field.py: numpy shape (3, nz, ny, nx), component 1 is vx).
    ``reference``: the velocity subtracted from every particle (in the unit
    the table states), or None."""
    hdr = fits_header(grid, "cube", units, {**meta, "field": "velocity"})
    hdr["NAXIS"] = 4
    hdr.insert("NAXIS3", ("NAXIS4", 3), after=True)
    hdr["CTYPE4"] = ("COMPONENT", "1: vx, 2: vy, 3: vz")
    hdr["CRPIX4"] = 1.0
    hdr["CRVAL4"] = 1.0
    hdr["CDELT4"] = 1.0
    hdr["VFRAME"] = (VELOCITY_FRAME, "axes of the particle table")
    hdr["SPHFLD"] = (", ".join(meta.get("components", VELOCITY_COMPONENTS)),
                     "columns interpolated")
    hdr["VELREF"] = (", ".join(f"{float(v):.6g}" for v in reference) if reference is not None
                     else "none", "subtracted, in BUNIT")
    return hdr
