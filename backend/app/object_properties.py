"""Properties of every object of a SubFind/FoF catalogue from its snapshot
(issue #596, part of the Gadget epic #398): stellar, gas and black-hole mass,
the instantaneous star formation rate and the particle counts of each group
or subhalo, for the stellar mass - black-hole mass relation.

Three ways to say which particles belong to an object, chosen by the caller:

* ``members``: the particles of the catalogue's own runs of rows (Gadget-4
  ``...OffsetType`` / ``...LenType``, the snapshot sorted by group). Each row
  of a type belongs to at most one run, so one pass over the type finds every
  object's members with one binary search per row.
* ``aperture``: the particles within a radius of the object's centre, fixed
  (physical kpc) or a multiple of the stellar half-mass radius measured here.
  All objects are answered together: the objects' centres go into a cell grid
  (cells at least as wide as the largest aperture, periodic when the box
  is), each chunk of particles is sorted by cell once, and a parallel kernel
  visits, per object, the 27 cells round its own, so the cost is that of
  the particles near some object and not objects x particles.
* ``catalogue``: the catalogue's own columns (no pass over the snapshot).

The chunk protocol is that of app/particle_profiles.py: a factory yields
``(columns, done)`` with float64 columns for one slice of the rows, and a
pass stops between two chunks when asked, so memory is one chunk, the
objects' accumulators and (for a half-mass radius) one histogram of radii per
object, whatever the size of the snapshot.

Black-hole rules (``BH_RULES``): the most massive black hole of the object
(ties: the closest to the centre), the closest to the centre, the one with the
lowest potential, or the sum of all of them. The kernel keeps, per object,
the id and mass of the winner of each rule, so no pass is made per rule.
"""
from __future__ import annotations

import math

import numpy as np

try:
    from numba import njit, prange
except ImportError:   # pragma: no cover - numba is a requirement
    njit = None

from .numba_parallel import LOCK as PARALLEL
from .particle_profiles import Chunks, ProfileCancelled, _Passes, _ascii, _wrap

BH_RULES = ("most_massive", "closest", "lowest_potential", "sum")
#: Radial bins of the half-mass radius, log-spaced from ``HALF_INNER`` times
#: the search radius to the search radius; the stars nearer the centre than
#: that are one bin of their own. The cumulative mass is read between the
#: edges log-linearly (error well below one bin, 0.015 dex).
HALF_BINS = 200
HALF_INNER = 1.0e-3
#: The half-mass radius keeps a histogram per object: this many at most.
HALF_MAX_OBJECTS = 250_000
#: Cells of the grid along an axis, at most (keys are int64: n^3 < 2^63).
MAX_CELL_AXIS = 1_000_000
#: Objects whose radii are within this factor share a cell grid.
LEVEL_RATIO = 2.0
#: Shrinking spheres of the stellar centre: each this fraction of the last, a
#: sphere with fewer stars than this ends the search.
CENTRE_FACTOR = 0.5
CENTRE_MIN_PARTICLES = 20
#: The last sphere of the stellar centre, physical kpc.
CENTRE_END_KPC = 10.0
#: The 27 cells round a cell.
_NEIGHBOURS = np.array([(a, b, c) for a in (-1, 0, 1) for b in (-1, 0, 1) for c in (-1, 0, 1)],
                       dtype=np.int64)


# ── The cell grid over the objects ───────────────────────────────────────────

class _Level:
    """A cell grid over the centres of the objects ``ids``, whose radii are
    within a factor ``LEVEL_RATIO`` of each other. ``rmax`` (the largest) is
    the cell width at least, so every particle within an object's radius lies
    in the 27 cells round the object's own. A periodic axis wraps (at least
    3 cells, so the 27 are distinct), another is bounded by the objects'
    extent plus a cell."""

    def __init__(self, centres: np.ndarray, radii: np.ndarray, periods, ids: np.ndarray):
        self.ids = np.ascontiguousarray(ids, dtype=np.int64)
        rmax = float(radii[ids].max())
        self.period = np.array([float(p) if p else 0.0 for p in periods], dtype=np.float64)
        self.ncell = np.empty(3, dtype=np.int64)
        self.size = np.empty(3, dtype=np.float64)
        self.lo = np.zeros(3, dtype=np.float64)
        for ax in range(3):
            if self.period[ax] > 0:
                if 3.0 * rmax > self.period[ax]:
                    raise ValueError(
                        f"The largest aperture ({rmax:.6g} table units) is over a third of "
                        f"the box ({self.period[ax]:.6g}): distances are minimum-image and the "
                        "cell grid needs three cells across. Use a smaller aperture.")
                n = int(min(MAX_CELL_AXIS, math.floor(self.period[ax] / rmax)))
                self.ncell[ax], self.size[ax] = n, self.period[ax] / n
            else:
                lo = float((centres[ids, ax] - radii[ids]).min())
                hi = float((centres[ids, ax] + radii[ids]).max())
                n = int(min(MAX_CELL_AXIS, math.ceil((hi - lo) / rmax) + 1))
                self.lo[ax], self.ncell[ax] = lo, n
                self.size[ax] = max(rmax, (hi - lo) / max(1, n - 1))
        self.cells = self.coordinates(np.where(np.isfinite(centres), centres, 0.0))
        self.needed = self._needed_keys()

    def coordinates(self, pos: np.ndarray) -> np.ndarray:
        """Integer cell of each row of ``pos`` (m, 3); -1 on every axis of a
        bounded axis the row lies outside of."""
        out = np.empty(pos.shape, dtype=np.int64)
        with np.errstate(invalid="ignore"):
            for ax in range(3):
                n = int(self.ncell[ax])
                if self.period[ax] > 0:
                    u = pos[:, ax] / self.period[ax]
                    u -= np.floor(u)
                    out[:, ax] = np.minimum((u * n).astype(np.int64), n - 1)
                else:
                    c = np.floor((pos[:, ax] - self.lo[ax]) / self.size[ax])
                    ok = (c >= 0) & (c < n)
                    out[:, ax] = np.where(ok, np.where(ok, c, 0).astype(np.int64), -1)
        return out

    def keys(self, cells: np.ndarray) -> np.ndarray:
        """One int64 per cell; -1 for a cell outside a bounded axis."""
        key = (cells[:, 0] * self.ncell[1] + cells[:, 1]) * self.ncell[2] + cells[:, 2]
        return np.where((cells >= 0).all(axis=1), key, -1)

    def _needed_keys(self) -> np.ndarray:
        """The sorted keys of every cell within one of an object's own: a
        particle elsewhere is within no aperture."""
        own = self.cells[self.ids]
        keys = []
        for step in _NEIGHBOURS:
            cells = own + step
            for ax in range(3):
                n = int(self.ncell[ax])
                if self.period[ax] > 0:
                    cells[:, ax] %= n
                else:
                    cells[:, ax] = np.where((cells[:, ax] >= 0) & (cells[:, ax] < n),
                                            cells[:, ax], -1)
            keys.append(self.keys(cells))
        found = np.unique(np.concatenate(keys))
        return found[found >= 0]


class ObjectGrid:
    """The objects' apertures split into levels by radius (a factor
    ``LEVEL_RATIO`` each), one cell grid per level: a cluster's aperture does
    not make every small object search cells as wide as its own. An object
    with a non-finite centre or no positive radius is in no level and
    counts nothing."""

    def __init__(self, centres: np.ndarray, radii: np.ndarray, periods):
        self.centres = np.ascontiguousarray(centres, dtype=np.float64)
        self.radii = np.asarray(radii, dtype=np.float64)
        self.valid = (np.isfinite(self.centres).all(axis=1) & np.isfinite(self.radii)
                      & (self.radii > 0))
        ids = np.flatnonzero(self.valid)
        if not len(ids):
            # Nothing to search (no object has a finite centre and a positive
            # radius, e.g. no star near any centre): a pass counts nothing.
            self.levels = []
            return
        level = np.floor(np.log(self.radii[ids] / self.radii[ids].min())
                         / math.log(LEVEL_RATIO) + 1e-9).astype(np.int64)
        self.levels = [_Level(self.centres, self.radii, periods, ids[level == k])
                       for k in np.unique(level)]


if njit is not None:
    @njit(parallel=True, cache=True, nogil=True)
    def _aperture_kernel(skeys, px, py, pz, w, rank, payload, ids, centres, r2, ocell, ncell,
                         period, counts, sums, moments, best_rank, best_d2, best_payload,
                         near_d2, near_payload, hist, hist_lo, hist_inv, nbins):
        """Add the particles (sorted by cell key ``skeys``) of the aperture of
        each object of ``ids`` to that object's accumulators. One thread owns
        one object, so no two threads write the same row. ``w`` (K, m) are
        summed, ``rank`` (m,) picks the winner (largest, ties the nearest)
        whose ``payload`` (P, m) is kept, the nearest particle's payload is
        kept too; the first weight goes into ``hist`` by log radius when
        ``nbins`` > 0 and, times the offset from the centre (minimum image),
        into ``moments``."""
        K = w.shape[0]
        P = payload.shape[0]
        use_rank = rank.shape[0] > 0
        for ii in prange(ids.shape[0]):
            i = ids[ii]
            r2i = r2[i]
            if not (r2i > 0.0):
                continue
            ox = centres[i, 0]
            oy = centres[i, 1]
            oz = centres[i, 2]
            for a in range(-1, 2):
                ca = ocell[i, 0] + a
                if period[0] > 0.0:
                    ca = ca % ncell[0]
                elif ca < 0 or ca >= ncell[0]:
                    continue
                for b in range(-1, 2):
                    cb = ocell[i, 1] + b
                    if period[1] > 0.0:
                        cb = cb % ncell[1]
                    elif cb < 0 or cb >= ncell[1]:
                        continue
                    for c in range(-1, 2):
                        cc = ocell[i, 2] + c
                        if period[2] > 0.0:
                            cc = cc % ncell[2]
                        elif cc < 0 or cc >= ncell[2]:
                            continue
                        key = (ca * ncell[1] + cb) * ncell[2] + cc
                        lo = np.searchsorted(skeys, key, side="left")
                        hi = np.searchsorted(skeys, key, side="right")
                        for j in range(lo, hi):
                            dx = px[j] - ox
                            dy = py[j] - oy
                            dz = pz[j] - oz
                            if period[0] > 0.0:
                                dx -= period[0] * np.floor(dx / period[0] + 0.5)
                            if period[1] > 0.0:
                                dy -= period[1] * np.floor(dy / period[1] + 0.5)
                            if period[2] > 0.0:
                                dz -= period[2] * np.floor(dz / period[2] + 0.5)
                            d2 = dx * dx + dy * dy + dz * dz
                            if d2 > r2i:
                                continue
                            counts[i] += 1
                            for k in range(K):
                                sums[i, k] += w[k, j]
                            moments[i, 0] += w[0, j] * dx
                            moments[i, 1] += w[0, j] * dy
                            moments[i, 2] += w[0, j] * dz
                            if nbins > 0:
                                r = math.sqrt(d2)
                                if r < hist_lo:
                                    bin_ = 0
                                else:
                                    bin_ = 1 + int(math.log(r / hist_lo) * hist_inv)
                                    if bin_ > nbins:
                                        bin_ = nbins
                                hist[i, bin_] += w[0, j]
                            if d2 < near_d2[i]:
                                near_d2[i] = d2
                                for q in range(P):
                                    near_payload[i, q] = payload[q, j]
                            if use_rank:
                                rj = rank[j]
                                if math.isfinite(rj) and (rj > best_rank[i] or (
                                        rj == best_rank[i] and d2 < best_d2[i])):
                                    best_rank[i] = rj
                                    best_d2[i] = d2
                                    for q in range(P):
                                        best_payload[i, q] = payload[q, j]


class Accumulators:
    """What a pass adds up for each of ``n`` objects: the particle count, the
    sums of K weights, the winner of the rank and the nearest particle (each
    with its P payload values and its squared distance) and, for a half-mass
    radius, a histogram of the first weight in radius."""

    def __init__(self, n: int, k: int, payload: int, bins: int = 0):
        self.counts = np.zeros(n, dtype=np.int64)
        self.sums = np.zeros((n, k), dtype=np.float64)
        #: The first weight times the offset from the object's centre, summed.
        self.moments = np.zeros((n, 3), dtype=np.float64)
        self.best_rank = np.full(n, -np.inf)
        self.best_d2 = np.full(n, np.inf)
        self.best_payload = np.full((n, payload), np.nan)
        self.near_d2 = np.full(n, np.inf)
        self.near_payload = np.full((n, payload), np.nan)
        self.hist = np.zeros((n, bins + 1 if bins else 1))
        self.bins = bins


def _clean(columns: dict, names) -> np.ndarray:
    """K weight columns as one (K, m) array with every non-finite value 0."""
    out = np.stack([np.asarray(columns[name], dtype=np.float64) for name in names])
    return np.where(np.isfinite(out), out, 0.0)


def aperture_pass(chunks: Chunks, grid: ObjectGrid, acc: Accumulators, *, pos_fields,
                  weights, payload=(), rank_field: str = "", rank_sign: float = 1.0,
                  hist_range: tuple[float, float] | None = None,
                  stop=None, progress=None) -> Accumulators:
    """One pass over a particle type adding every row to the apertures of the
    objects it lies in. ``weights``: columns summed (the first one is
    histogrammed when ``hist_range`` (inner, outer radius) is given);
    ``rank_field``: the column that picks the winner, times ``rank_sign``
    (``payload`` columns are kept for the winner and the nearest particle)."""
    if njit is None:   # pragma: no cover
        raise RuntimeError("The object properties need numba.")
    passes = _Passes(chunks, stop, progress)
    n = len(grid.centres)
    r2 = np.where(grid.valid, grid.radii, 0.0) ** 2
    hist_lo = hist_inv = 0.0
    if hist_range is not None:
        hist_lo = float(hist_range[0])
        hist_inv = acc.bins / math.log(float(hist_range[1]) / hist_lo)
    for columns in passes.run():
        pos = np.stack([np.asarray(columns[f], dtype=np.float64) for f in pos_fields], axis=1)
        finite = np.isfinite(pos).all(axis=1)
        safe = np.where(np.isfinite(pos), pos, 0.0)
        for level in grid.levels:
            keys = level.keys(level.coordinates(safe))
            keys = np.where(finite, keys, -1)
            at = np.searchsorted(level.needed, keys)
            hit = (keys >= 0) & (level.needed[np.minimum(at, len(level.needed) - 1)] == keys)
            take = np.flatnonzero(hit)
            if not take.size:
                continue
            order = take[np.argsort(keys[take], kind="stable")]
            sub = {name: np.asarray(columns[name])[order] for name in set(weights) | set(payload)
                   | ({rank_field} if rank_field else set())}
            w = _clean(sub, weights)
            rank = (np.asarray(sub[rank_field], dtype=np.float64) * rank_sign
                    if rank_field else np.empty(0))
            pay = (np.stack([np.asarray(sub[name], dtype=np.float64) for name in payload])
                   if payload else np.empty((0, len(order))))
            with PARALLEL:
                _aperture_kernel(
                    np.ascontiguousarray(keys[order]), np.ascontiguousarray(pos[order, 0]),
                    np.ascontiguousarray(pos[order, 1]), np.ascontiguousarray(pos[order, 2]),
                    np.ascontiguousarray(w), np.ascontiguousarray(rank),
                    np.ascontiguousarray(pay), level.ids, grid.centres, r2, level.cells,
                    level.ncell, level.period, acc.counts, acc.sums, acc.moments,
                    acc.best_rank, acc.best_d2, acc.best_payload, acc.near_d2,
                    acc.near_payload, acc.hist, hist_lo, hist_inv,
                    acc.bins if hist_range is not None else 0)
    return acc


def refine_centres(make_chunks, centres: np.ndarray, radii: np.ndarray, periods, *, pos_fields,
                   mass_field: str, end_radius: float, factor: float = CENTRE_FACTOR,
                   min_particles: int = CENTRE_MIN_PARTICLES, stop=None, progress=None
                   ) -> dict:
    """Move each object's centre onto its stars' density peak by shrinking
    spheres (Power et al. 2003): the mass-weighted centre of the stars within
    ``radii[i]`` of the centre, then within ``factor`` times that of the new
    centre, down to ``end_radius``. One pass over the stars per sphere, all
    objects together; an object stops when a sphere holds fewer than
    ``min_particles`` stars (its last centre stays: a catalogue centre in a
    region with no stars stays the catalogue's). ``make_chunks()`` is a
    chunk factory over the stars. Returns ``centres`` (the refined),
    ``spheres`` (how many each object had), ``radius`` (the last radius used)
    and ``passes``."""
    centres = np.array(centres, dtype=np.float64)
    n = len(centres)
    radius = np.where(np.isfinite(radii) & (radii > 0), radii, 0.0)
    active = (radius >= end_radius) & np.isfinite(centres).all(axis=1)
    spheres = np.zeros(n, dtype=np.int64)
    last = np.zeros(n)
    passes = 0
    top = float(radius[active].max()) if active.any() else 0.0
    expected = max(1, int(math.ceil(math.log(max(top / end_radius, 1.0)) / -math.log(factor)))
                   + 1) if active.any() else 1
    while active.any():
        acc = Accumulators(n, 1, 0)
        grid = ObjectGrid(centres, np.where(active, radius, 0.0), periods)
        aperture_pass(make_chunks, grid, acc, pos_fields=pos_fields, weights=[mass_field],
                      stop=stop, progress=None if progress is None else (
                          lambda f, note=None, p=passes: progress((p + f) / expected, note)))
        passes += 1
        enough = active & (acc.counts >= min_particles) & (acc.sums[:, 0] > 0)
        move = np.divide(acc.moments, acc.sums[:, :1], out=np.zeros_like(acc.moments),
                         where=acc.sums[:, :1] > 0)
        centres[enough] += move[enough]
        spheres[enough] += 1
        last[enough] = radius[enough]
        radius = np.where(enough, radius * factor, 0.0)
        active = enough & (radius >= end_radius)
    return {"centres": centres, "spheres": spheres, "radius": last, "passes": passes}


def potential_minimum_centres(make_chunks, centres: np.ndarray, radii: np.ndarray, periods, *,
                              pos_fields, potential_field: str, stop=None, progress=None
                              ) -> dict:
    """Move each object's centre onto the star with the lowest potential
    within ``radii[i]`` of its catalogue centre (one pass). An object with no
    such star keeps its centre. Returns ``centres`` and ``found`` (a bool per
    object)."""
    n = len(centres)
    acc = Accumulators(n, 1, len(pos_fields))
    grid = ObjectGrid(centres, radii, periods)
    aperture_pass(make_chunks, grid, acc, pos_fields=pos_fields, weights=[potential_field],
                  payload=list(pos_fields), rank_field=potential_field, rank_sign=-1.0,
                  stop=stop, progress=progress)
    found = np.isfinite(acc.best_rank)
    out = np.array(centres, dtype=np.float64)
    out[found] = acc.best_payload[found]
    return {"centres": out, "found": found}


def stellar_half_mass_radius(hist: np.ndarray, outer: float, inner_fraction: float = HALF_INNER
                             ) -> np.ndarray:
    """Half-mass radius per object from the radial histograms of
    ``aperture_pass`` (column 0: inside ``inner_fraction * outer``, then
    ``HALF_BINS`` log-spaced bins up to ``outer``). The radius where the
    cumulative mass reaches half the total, interpolated log-linearly inside
    its bin; NaN for an object with no mass, and at most the inner edge when
    half the mass lies inside it."""
    bins = hist.shape[1] - 1
    total = hist.sum(axis=1)
    cumulative = np.cumsum(hist, axis=1)
    half = 0.5 * total
    first = np.argmax(cumulative >= half[:, None], axis=1)
    edges = outer * np.geomspace(inner_fraction, 1.0, bins + 1)       # edge k = outer of col k
    rows = np.arange(len(hist))
    k = np.minimum(first, bins)
    below = np.where(k > 0, cumulative[rows, np.maximum(k - 1, 0)], 0.0)
    inside = hist[rows, k]
    frac = np.divide(half - below, inside, out=np.zeros_like(half), where=inside > 0)
    lo_edge = np.where(k > 0, edges[np.maximum(k - 1, 0)], edges[0])
    hi_edge = edges[k]
    radius = np.where(k == 0, edges[0],
                      np.exp(np.log(lo_edge) + np.clip(frac, 0.0, 1.0) * (np.log(hi_edge)
                                                                         - np.log(lo_edge))))
    return np.where(total > 0, radius, np.nan)


# ── Members: the catalogue's own runs of rows ────────────────────────────────

def members_pass(chunks: Chunks, starts: np.ndarray, lengths: np.ndarray, acc: Accumulators, *,
                 weights, payload=(), rank_field: str = "", rank_sign: float = 1.0,
                 centres=None, pos_fields=(), periods=(None, None, None),
                 stop=None, progress=None) -> Accumulators:
    """One pass over a particle type, row by row in order, adding each row to
    the object whose run ``[start, start + length)`` holds it. The runs must
    not overlap (a catalogue sorted by group: they do not). The chunks must
    be consecutive rows from row 0 of the type (no filter)."""
    n = len(starts)
    runs = np.flatnonzero(lengths > 0)
    by_start = runs[np.argsort(starts[runs], kind="stable")]
    s_sorted = starts[by_start].astype(np.int64)
    ends = s_sorted + lengths[by_start].astype(np.int64)
    if len(s_sorted) > 1 and np.any(ends[:-1] > s_sorted[1:]):
        raise ValueError("The objects' runs of particles overlap: they are not one run per "
                         "object, so the members cannot be told apart.")
    passes = _Passes(chunks, stop, progress)
    base = 0
    for columns in passes.run():
        m = len(next(iter(columns.values())))
        rows = base + np.arange(m, dtype=np.int64)
        base += m
        if not len(s_sorted):
            continue
        at = np.searchsorted(s_sorted, rows, side="right") - 1
        inside = (at >= 0) & (rows < ends[np.maximum(at, 0)])
        sel = np.flatnonzero(inside)
        if not sel.size:
            continue
        obj = by_start[at[sel]]
        w = _clean({k: np.asarray(columns[k])[sel] for k in weights}, weights)
        acc.counts += np.bincount(obj, minlength=n)
        for k in range(len(weights)):
            acc.sums[:, k] += np.bincount(obj, weights=w[k], minlength=n)
        if acc.bins:
            raise ValueError("A half-mass radius needs the aperture, not the members.")
        if centres is None or not (rank_field or payload):
            continue
        pos = np.stack([np.asarray(columns[f], dtype=np.float64)[sel] for f in pos_fields], axis=1)
        d2 = np.zeros(len(sel))
        for ax in range(3):
            delta = pos[:, ax] - centres[obj, ax]
            if periods[ax]:
                delta -= periods[ax] * np.round(delta / periods[ax])
            d2 += delta * delta
        pay = np.stack([np.asarray(columns[name], dtype=np.float64)[sel] for name in payload],
                       axis=1) if payload else np.empty((len(sel), 0))
        # The nearest particle of each object, then the rank's winner (ties
        # nearest): the first row of each object once sorted.
        first = _first_of_each(obj, d2)
        better = d2[first] < acc.near_d2[obj[first]]
        mine = obj[first][better]
        acc.near_d2[mine] = d2[first][better]
        acc.near_payload[mine] = pay[first][better]
        if rank_field:
            rank = np.asarray(columns[rank_field], dtype=np.float64)[sel] * rank_sign
            ok = np.isfinite(rank)
            if ok.any():
                idx = np.flatnonzero(ok)
                won = idx[_first_of_each(obj[idx], d2[idx], -rank[idx])]
                o = obj[won]
                improve = (rank[won] > acc.best_rank[o]) | (
                    (rank[won] == acc.best_rank[o]) & (d2[won] < acc.best_d2[o]))
                o, won = o[improve], won[improve]
                acc.best_rank[o], acc.best_d2[o] = rank[won], d2[won]
                acc.best_payload[o] = pay[won]
    return acc


#: The candidate stars of ``id_aperture_pass`` are held in memory (id, three
#: positions and a weight, 48 bytes each): this many at most.
ID_APERTURE_MAX_CANDIDATES = 60_000_000
#: Rows of an object's ID list read at once.
ID_LIST_CHUNK = 4_000_000


def candidate_rows(grid: ObjectGrid, pos: np.ndarray) -> np.ndarray:
    """The rows of ``pos`` (m, 3) that lie in the 27 cells round some
    object's own, in any level of ``grid``: a superset of the rows within
    some object's radius (the cell grid of ``aperture_pass``, without its
    accumulators)."""
    finite = np.isfinite(pos).all(axis=1)
    safe = np.where(np.isfinite(pos), pos, 0.0)
    take = np.zeros(len(pos), dtype=bool)
    for level in grid.levels:
        keys = np.where(finite, level.keys(level.coordinates(safe)), -1)
        at = np.searchsorted(level.needed, keys)
        take |= (keys >= 0) & (level.needed[np.minimum(at, len(level.needed) - 1)] == keys)
    return np.flatnonzero(take)


def id_usable(values) -> np.ndarray:
    """Which identifiers are identifiers at all: every integer one; a float one
    (as a loaded table may hold them) when finite, not negative and below 2^64."""
    values = np.asarray(values)
    if values.dtype.kind in "iu":
        return np.ones(values.shape, dtype=bool)
    raw = values.astype(np.float64)
    # The sign is tested before rounding: -0.25 would round to -0.0, i.e. id 0.
    with np.errstate(invalid="ignore"):
        return np.isfinite(raw) & (raw >= 0.0) & (np.rint(raw) < 2.0 ** 64)


def id_keys(values) -> np.ndarray:
    """Particle identifiers as uint64 sort keys. Integer ids keep every bit
    (a signed id is reinterpreted, the same on both sides of a match); float
    ids are rounded to the nearest integer. An unusable float id (see
    ``id_usable``) gets 2^64 - 1, a key an integer id may also have: callers
    that match ids drop the unusable ones first."""
    values = np.asarray(values)
    if values.dtype.kind in "iu":
        return values.astype(np.uint64, copy=False)
    floats = np.rint(values.astype(np.float64))
    usable = id_usable(values)
    return np.where(usable, np.where(usable, floats, 0.0).astype(np.uint64),
                    np.uint64(2 ** 64 - 1))


def id_aperture_pass(chunks: Chunks, grid: ObjectGrid, id_lists, acc: Accumulators, *,
                     pos_fields, id_field: str, weight_field: str, periods,
                     stop=None, progress=None) -> Accumulators:
    """For each object, add the particles of its own ID list that lie within
    its radius: the group's stellar mass of a central galaxy (the stars of
    the subhalo's SubFind ID list within an aperture of its centre).

    ``grid`` holds the objects' centres and radii; ``id_lists(i)`` yields the
    ID list of object ``i`` in arrays. Three steps, whatever the size of the
    snapshot or of the lists: (1) one pass over the particles keeps those in
    the cells round an object (a few per object, not the whole type); (2) each
    object's ID list is streamed once against the sorted candidate IDs to find
    whom they belong to; (3) the owner's own distance is tested exactly
    (minimum image) and the weight added. An ID belongs to one object (a
    particle is in at most one subhalo), so no candidate is counted twice.
    The chunks carry the id column as integers (``_selection_chunks(...,
    exact=)``) and the lists are integers: ids are compared bit for bit, so
    2^53 and 2^53 + 1 stay two particles.
    Fills ``acc.counts`` and ``acc.sums[:, 0]``. Raises ValueError when the
    candidates would not fit in memory (``ID_APERTURE_MAX_CANDIDATES``)."""
    passes = _Passes(chunks, stop, progress, expected=1)
    ids_c, pos_c, w_c = [], [], []
    held = 0
    for columns in passes.run():
        pos = np.stack([np.asarray(columns[f], dtype=np.float64) for f in pos_fields], axis=1)
        rows = candidate_rows(grid, pos)
        raw_ids = np.asarray(columns[id_field])[rows]
        keep = id_usable(raw_ids)
        rows, raw_ids = rows[keep], raw_ids[keep]
        if not rows.size:
            continue
        held += int(rows.size)
        if held > ID_APERTURE_MAX_CANDIDATES:
            raise ValueError(f"More than {ID_APERTURE_MAX_CANDIDATES:,} particles lie near the "
                             "objects: use fewer objects (centrals of the most massive groups) "
                             "or a smaller aperture.")
        ids_c.append(id_keys(raw_ids))
        pos_c.append(pos[rows])
        w_c.append(np.asarray(columns[weight_field], dtype=np.float64)[rows])
    if not ids_c:
        return acc
    ids = np.concatenate(ids_c)
    pos = np.concatenate(pos_c)
    w = np.where(np.isfinite(np.concatenate(w_c)), np.concatenate(w_c), 0.0)
    del ids_c, pos_c, w_c
    order = np.argsort(ids, kind="stable")
    sorted_ids = ids[order]
    owner = np.full(len(ids), -1, dtype=np.int64)
    objects = np.flatnonzero(grid.valid)
    for k, i in enumerate(objects):
        for part in id_lists(int(i)):
            if stop is not None and stop.is_set():
                raise ProfileCancelled("Cancelled by client.")
            part = np.asarray(part)
            part = id_keys(part[id_usable(part)])
            if not part.size:
                continue
            at_c = np.minimum(np.searchsorted(sorted_ids, part), len(sorted_ids) - 1)
            hit = sorted_ids[at_c] == part
            owner[order[at_c[hit]]] = i
        if progress is not None:
            progress(0.5 + 0.49 * (k + 1) / max(1, len(objects)))
    if len(sorted_ids) > 1 and (sorted_ids[1:] == sorted_ids[:-1]).any():
        # A repeated id: every copy has the owner the first one met.
        run_start = np.maximum.accumulate(np.where(
            np.r_[True, sorted_ids[1:] != sorted_ids[:-1]], np.arange(len(sorted_ids)), 0))
        owner[order] = owner[order][run_start]
    mine = np.flatnonzero(owner >= 0)
    if mine.size:
        o = owner[mine]
        d2 = np.zeros(len(mine))
        for ax in range(3):
            delta = pos[mine, ax] - grid.centres[o, ax]
            if periods[ax]:
                delta -= periods[ax] * np.round(delta / periods[ax])
            d2 += delta * delta
        inside = d2 <= grid.radii[o] ** 2
        o, w_in = o[inside], w[mine][inside]
        n = len(grid.centres)
        acc.counts += np.bincount(o, minlength=n)
        acc.sums[:, 0] += np.bincount(o, weights=w_in, minlength=n)
    return acc


def nearest_object(points: np.ndarray, centres: np.ndarray, radii: np.ndarray, periods
                   ) -> tuple[np.ndarray, np.ndarray]:
    """For each of ``points`` (m, 3) the object whose centre is nearest
    (periodic minimum image when the box is) and the distance to it; the
    object is -1 (distance NaN) where that distance is not below the object's
    own radius, or no object has a finite centre. A point's nearest object is
    found among all of them, then tested against its radius: a smaller object
    nearer does not give way to a larger one farther (the group's "association
    of each black hole to the closest subhalo")."""
    from scipy.spatial import cKDTree   # noqa: PLC0415
    valid = np.flatnonzero(np.isfinite(centres).all(axis=1))
    owner = np.full(len(points), -1, dtype=np.int64)
    dist = np.full(len(points), np.nan)
    if not valid.size or not len(points):
        return owner, dist
    box = None
    if any(periods):
        if len({float(p) for p in periods}) != 1 or not periods[0]:
            raise ValueError("A search over a periodic box needs the same period on the three "
                             "axes.")
        box = float(periods[0])
    ok = np.isfinite(points).all(axis=1)
    pts = np.asarray(points, dtype=np.float64)[ok]
    cen = np.asarray(centres, dtype=np.float64)[valid]
    if box is not None:
        pts, cen = np.mod(pts, box), np.mod(cen, box)
        # np.mod can return exactly the box for a tiny negative value.
        pts[pts >= box], cen[cen >= box] = 0.0, 0.0
    d, j = cKDTree(cen, boxsize=box).query(pts)
    obj = valid[j]
    near = d < np.asarray(radii, dtype=np.float64)[obj]
    where = np.flatnonzero(ok)
    owner[where[near]] = obj[near]
    dist[where[near]] = d[near]
    return owner, dist


def _first_of_each(obj: np.ndarray, d2: np.ndarray, primary: np.ndarray | None = None
                   ) -> np.ndarray:
    """Index of the first row of each object once sorted by ``primary`` (then
    ``d2``): one per distinct object."""
    keys = (d2, obj) if primary is None else (d2, primary, obj)
    order = np.lexsort(keys)
    _, at = np.unique(obj[order], return_index=True)
    return order[at]


# ── The catalogue's own order: centrals and the most massive ─────────────────

def central_flags(rank_in_group: np.ndarray | None, group: np.ndarray | None, n: int
                  ) -> tuple[np.ndarray, str]:
    """Which subhalos are the central of their group: rank 0 in the group when
    the catalogue stores it (``SubhaloRankInGr``), else the first subhalo
    listed of each group (SubFind lists a group's subhalos central first).
    Raises ValueError when neither is known."""
    if rank_in_group is not None:
        return np.asarray(rank_in_group) == 0, "rank 0 in its group (SubhaloRankInGr)"
    if group is not None:
        g = np.asarray(group)
        first = np.zeros(n, dtype=bool)
        _, at = np.unique(g, return_index=True)
        first[at] = True
        return first, "the first subhalo listed of its group (SubFind lists the central first)"
    raise ValueError("The catalogue has neither a rank in the group nor a group number, so the "
                     "central subhalos cannot be told from the satellites.")


# ── The box the objects live in (issue #602) ─────────────────────────────────

#: The particle types a zoom-in simulation uses for its low-resolution dark
#: matter (Gadget's boundary types 2 and 3): a full cosmological box has
#: none (a tracer type 3 of some suites looks the same, and the note says so).
LOW_RESOLUTION_TYPES = (2, 3)


def box_volume(snapshot: dict) -> dict:
    """The comoving volume of the box a snapshot describes (its
    ``describe()``), in Mpc^3 and (Mpc/h)^3, and whether it is a zoom-in.

    The box is ``box_size`` in the snapshot's length unit, comoving when the
    run is cosmological. The h of the Mpc/h figure is the header's; the Mpc
    figure divides by it only when the lengths are stored in kpc/h. A zoom-in
    simulates one region at high resolution inside a larger low-resolution
    box: the objects found are not a fair sample of that box, so its volume
    must not normalise a number density (``zoom_suspected``)."""
    units = snapshot.get("units") or {}
    box = float(snapshot.get("box_size") or 0.0)
    length_cm = float(units.get("length_cm") or 0.0)
    if box <= 0.0 or length_cm <= 0.0:
        raise ValueError("The snapshot states no box size: there is no volume to normalise by.")
    comoving = bool(units.get("comoving"))
    header_h = float(snapshot.get("hubble_param") or 0.0)
    hubble_units = bool(units.get("hubble_units"))
    # A header with no h is read as h = 1, as the reader does for its own conversions.
    divide_by = header_h if hubble_units and header_h > 0.0 else 1.0
    edge_kpc = box * length_cm / 3.085678e21
    edge_mpc = edge_kpc / 1.0e3 / divide_by
    out = {"cosmological": comoving, "box_size_code": box,
           "box_length_unit": units.get("length") or "", "hubble_units": hubble_units,
           "hubble_param": header_h, "redshift": snapshot.get("redshift"),
           "scale_factor": snapshot.get("scale_factor"),
           "edge_mpc": edge_mpc, "volume_mpc3": edge_mpc ** 3}
    if header_h > 0.0:
        out["edge_mpc_h"] = edge_mpc * header_h
        out["volume_mpc_h3"] = (edge_mpc * header_h) ** 3
    counts = list(snapshot.get("npart_total") or [])
    low = {t: int(counts[t]) for t in LOW_RESOLUTION_TYPES if t < len(counts) and counts[t] > 0}
    out["low_resolution_particles"] = {str(t): n for t, n in low.items()}
    out["zoom_suspected"] = bool(low)
    notes = []
    if low:
        notes.append("The snapshot has particles of type " + " and ".join(str(t) for t in low)
                     + " (" + ", ".join(f"{n:,}" for n in low.values()) + "): the low-resolution "
                     "dark matter of a zoom-in simulation (or a tracer type). In a zoom-in the "
                     "objects of the high-resolution region are not a sample of the box: a "
                     "number density needs the volume of that region.")
    if hubble_units and header_h <= 0.0:
        notes.append("The snapshot's lengths are in kpc/h but its header has no h: h = 1 is "
                     "assumed.")
    if not comoving:
        notes.append("The coordinates are not comoving (not a cosmological run): the box edge is "
                     "taken as stored.")
    out["notes"] = notes
    return out


# ── The table and its files ──────────────────────────────────────────────────

#: Every column a table can have: (unit, description). A table has those it
#: could compute.
TABLE_COLUMNS = {
    "index": ("", "row of the object in the catalogue"),
    "group": ("", "index of the object's FoF group (subhalo catalogues)"),
    "central": ("", "1 for the central subhalo of its group, 0 for a satellite"),
    "x": ("table units", "centre of the object, the catalogue's x"),
    "y": ("table units", "centre of the object, the catalogue's y"),
    "z": ("table units", "centre of the object, the catalogue's z"),
    "catalogue_mass_msun": ("Msun", "total mass of the object in the catalogue"),
    "stellar_mass_msun": ("Msun", "stellar mass by the chosen definition"),
    "gas_mass_msun": ("Msun", "gas mass by the chosen definition"),
    "sfr_msun_yr": ("Msun/yr", "instantaneous star formation rate"),
    "bh_mass_msun": ("Msun", "mass of the black hole by the chosen rule (sum for 'sum')"),
    "bh_total_mass_msun": ("Msun", "sum of the black-hole mass of every black hole counted"),
    "bh_id": ("", "id of the black hole the rule picked"),
    "bh_distance_kpc": ("kpc", "physical distance of that black hole from the centre"),
    "bh_distance_table": ("table units", "distance of that black hole from the centre, in the "
                                         "table's own length unit (comoving kpc/h for a "
                                         "cosmological Gadget snapshot)"),
    "star_mass_from_ids": ("", "1 when the stellar mass is the stars of the subhalo's own ID "
                               "list within the central aperture, 0 for the catalogue's own"),
    "centre_shift_kpc": ("kpc", "physical distance the centre moved from the catalogue's "
                                "(stellar centre)"),
    "n_star": ("", "star particles counted"),
    "n_gas": ("", "gas particles counted"),
    "n_bh": ("", "black-hole particles counted"),
    "aperture_kpc": ("kpc", "physical aperture radius used for the object"),
    "half_mass_radius_kpc": ("kpc", "stellar half-mass radius of the object, physical"),
}
_INTEGER = {"index", "group", "central", "n_star", "n_gas", "n_bh", "star_mass_from_ids"}


def table_names(table: dict) -> list[str]:
    return [name for name in TABLE_COLUMNS if name in table]


def write_table_fits(path, table: dict, *, cards=(), notes=()) -> None:
    """The object table as a FITS binary table (extension OBJECTS), the
    provenance in its header cards and HISTORY lines. Integer columns are
    64-bit integers, every other a double (NaN where it is not known)."""
    from astropy.io import fits  # noqa: PLC0415
    columns = []
    for name in table_names(table):
        unit, _ = TABLE_COLUMNS[name]
        integer = name in _INTEGER
        array = np.asarray(table[name], dtype=np.int64 if integer else np.float64)
        columns.append(fits.Column(name=name.upper(), format="K" if integer else "D",
                                   unit=unit or None, array=array))
    hdu = fits.BinTableHDU.from_columns(columns, name="OBJECTS")
    for i, name in enumerate(table_names(table), start=1):
        hdu.header.comments[f"TTYPE{i}"] = _ascii(TABLE_COLUMNS[name][1])[:46]
    for key, value, *comment in cards:
        value = _ascii(value)
        hdu.header[key] = (value, *comment) if comment else value
    for text in notes:
        for line in _wrap(_ascii(text)):
            hdu.header["HISTORY"] = line
    primary = fits.PrimaryHDU()
    primary.header["CREATOR"] = "VisIVO Visual Analytics object properties"
    fits.HDUList([primary, hdu]).writeto(str(path), overwrite=True)


def write_table_csv(path, table: dict, *, comments=()) -> None:
    """The object table as CSV: ``#`` lines with the provenance and the unit
    of each column, a header row, then one row per object (empty where the
    value is not known)."""
    names = table_names(table)
    with open(path, "w", encoding="utf-8", newline="") as out:
        for line in comments:
            out.write("# " + " ".join(str(line).split()) + "\n")
        for name in names:
            unit, text = TABLE_COLUMNS[name]
            out.write(f"# {name} [{unit or 'dimensionless'}]: {text}\n")
        out.write(",".join(names) + "\n")
        n = len(table[names[0]]) if names else 0
        for i in range(n):
            out.write(",".join(_cell(table[name][i], name in _INTEGER) for name in names) + "\n")


def _cell(value, integer: bool) -> str:
    if integer:
        return str(int(value))
    value = float(value)
    return repr(value) if math.isfinite(value) else ""


__all__ = ["Accumulators", "BH_RULES", "ObjectGrid", "ProfileCancelled", "aperture_pass",
           "central_flags", "members_pass", "potential_minimum_centres", "refine_centres",
           "stellar_half_mass_radius",
           "write_table_csv", "write_table_fits"]
