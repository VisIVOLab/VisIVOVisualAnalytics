"""Percentiles of a column read in chunks, in bounded memory (issue #414).

The definition is numpy's default (``np.percentile``): linear between the
order statistics at ``floor(f * (n - 1))`` and the next one.

A selection that fits in memory (``EXACT_ROWS`` finite values, 32 MB of
float64) is kept while the moments are read and answered exactly with numpy,
with no further pass. A larger one (a cosmological snapshot's millions to
billions of rows) cannot be sorted, so two more passes read the order
statistics each percentile needs: a coarse histogram of ``BINS`` bins over
the column's range, then, for the bin each of them falls in, a histogram of
``BINS`` sub-bins of that bin alone. An order statistic is placed at the
middle of its sub-bin (the column's own minimum and maximum exactly), so its
error is at most half the column's range divided by ``BINS`` squared (about
3e-8 of it), on the axis the bins are made on: log10 when every value is
positive and the column spans more than a factor ``LOG_SPAN``, linear
otherwise (a mass or a density spans decades; a coordinate does not).

The passes belong to the caller, which already reads the rows for the
moments and the histogram (routers/catalogue.py): it feeds ``keep`` the
finite values of each chunk of the first pass, then (if ``exact`` is None)
``add_coarse`` those of the second, calls ``plan``, and feeds ``add_fine`` the
same chunks again.
"""
from __future__ import annotations

import math

import numpy as np

#: Bins of the coarse histogram and, inside one of them, of the fine one.
BINS = 4096
#: A positive column spanning more than this factor is binned on log10.
LOG_SPAN = 100.0
#: Finite values kept for an exact answer: 32 MB of float64. The diagnostics
#: already hold a chunk of a million rows at a time, so this is a few chunks'
#: worth, one per running request (a session runs a few at once).
EXACT_ROWS = 4_000_000


class QuantileSketch:
    """Percentiles of ``count`` finite values between ``lo`` and ``hi``
    (the column's own extremes), asked as ``fractions`` of the population,
    each in (0, 1)."""

    def __init__(self, fractions) -> None:
        self.fractions = [float(f) for f in fractions]
        self._kept: list[np.ndarray] | None = []
        self._kept_rows = 0
        self.exact: list[float] | None = None
        self.count = 0
        self.lo = self.hi = 0.0

    # -- the first pass: keep the values while they fit --------------------
    def keep(self, values) -> None:
        if self._kept is None or not len(values):
            return
        self._kept_rows += len(values)
        if self._kept_rows > EXACT_ROWS:
            self._kept = None        # too large to sort: the passes below
        else:
            self._kept.append(np.asarray(values, dtype=np.float64))

    def start(self, lo: float, hi: float, count: int) -> bool:
        """After the first pass. True when the percentiles are already exact
        (the values were kept); False when two more passes are needed."""
        self.lo, self.hi, self.count = float(lo), float(hi), int(count)
        if self._kept is not None:
            every = np.concatenate(self._kept) if self._kept else np.empty(0)
            self._kept = None
            self.exact = [float(v) for v in np.percentile(every, [f * 100.0 for f in self.fractions])]
            return True
        # A column of one value has nothing to bin: every percentile is it.
        self.constant = not (self.hi > self.lo)
        self.log = self.lo > 0.0 and self.hi / self.lo > LOG_SPAN
        self._t_lo = self._axis(self.lo)
        self._width = self._axis(self.hi) - self._t_lo
        self._coarse = np.zeros(BINS, dtype=np.float64)
        self._ranks: list[int] = []                # the order statistics needed
        self._bin_of: dict[int, tuple[int, float]] = {}   # rank -> coarse bin, values below it
        self._fine: dict[int, np.ndarray] = {}
        return False

    def _axis(self, values):
        return np.log10(values) if self.log else values

    def _position(self, values) -> np.ndarray:
        """Each value's place on [0, BINS) over the coarse axis."""
        with np.errstate(invalid="ignore", divide="ignore"):
            frac = (self._axis(np.asarray(values, dtype=np.float64)) - self._t_lo) / self._width
        return np.clip(frac * BINS, 0.0, BINS - 1e-9)

    # -- the second and third passes ---------------------------------------
    def add_coarse(self, values) -> None:
        if self.exact is not None or self.constant or not len(values):
            return
        self._coarse += np.bincount(np.floor(self._position(values)).astype(np.int64),
                                    minlength=BINS)

    def _ranks_of(self, fraction: float) -> tuple[int, int, float]:
        """The two order statistics (0-based ranks) a percentile lies between,
        and its weight on the upper one."""
        position = fraction * (self.count - 1)
        k = min(max(int(math.floor(position)), 0), self.count - 1)
        return k, min(k + 1, self.count - 1), position - k

    def plan(self) -> None:
        """Pick the coarse bin of each order statistic needed, once every
        chunk has been through ``add_coarse``."""
        if self.exact is not None or self.constant:
            return
        cumulative = np.cumsum(self._coarse)
        for f in self.fractions:
            for rank in self._ranks_of(f)[:2]:
                if rank in self._bin_of:
                    continue
                g = min(int(np.searchsorted(cumulative, rank, side="right")), BINS - 1)
                self._bin_of[rank] = (g, float(cumulative[g - 1]) if g else 0.0)
                self._fine.setdefault(g, np.zeros(BINS, dtype=np.float64))

    def add_fine(self, values) -> None:
        if self.exact is not None or self.constant or not len(values):
            return
        position = self._position(values)
        coarse = np.floor(position).astype(np.int64)
        for g, fine in self._fine.items():
            inside = coarse == g
            if inside.any():
                sub = np.clip(np.floor((position[inside] - g) * BINS), 0, BINS - 1)
                fine += np.bincount(sub.astype(np.int64), minlength=BINS)

    def _order_statistic(self, rank: int) -> float:
        if rank <= 0:
            return self.lo
        if rank >= self.count - 1:
            return self.hi
        g, before = self._bin_of[rank]
        cumulative = np.cumsum(self._fine[g])
        s = min(int(np.searchsorted(cumulative, rank - before, side="right")), BINS - 1)
        t = self._t_lo + (g + (s + 0.5) / BINS) * self._width / BINS
        value = float(10.0 ** t) if self.log else float(t)
        return min(max(value, self.lo), self.hi)

    def values(self) -> list[float]:
        """The percentiles, in the order of ``fractions``."""
        if self.exact is not None:
            return self.exact
        if self.constant:
            return [self.lo] * len(self.fractions)
        out = []
        for f in self.fractions:
            k, k1, weight = self._ranks_of(f)
            below, above = self._order_statistic(k), self._order_statistic(k1)
            out.append(below + weight * (above - below))
        return out
