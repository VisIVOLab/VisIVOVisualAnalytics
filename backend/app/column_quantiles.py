"""Percentiles of a column read in chunks, in bounded memory (issue #414).

A selection of a cosmological snapshot has millions to billions of rows, so
its median cannot come from sorting them. Two passes over the rows read the
percentiles to far better than a histogram bin: a coarse histogram of
``BINS`` bins over the column's range, then, for the bin each percentile
falls in, a histogram of ``BINS`` sub-bins of that bin alone. The percentile
is placed linearly inside its sub-bin, so its error is below the column's
range divided by ``BINS`` squared (about 6e-8 of it), on the axis the bins
are made on: log10 when every value is positive and the column spans more
than a factor ``LOG_SPAN``, linear otherwise (a mass or a density spans
decades; a coordinate does not).

The passes belong to the caller, which already reads the rows for the
moments and the histogram (routers/catalogue.py): it feeds ``add_coarse`` the
finite values of each chunk of the second pass, calls ``plan``, and feeds
``add_fine`` the same chunks again.
"""
from __future__ import annotations

import numpy as np

#: Bins of the coarse histogram and, inside one of them, of the fine one.
BINS = 4096
#: A positive column spanning more than this factor is binned on log10.
LOG_SPAN = 100.0


class QuantileSketch:
    """Percentiles of ``count`` finite values between ``lo`` and ``hi``
    (the column's own extremes), asked as ``fractions`` of the population,
    each in (0, 1)."""

    def __init__(self, lo: float, hi: float, count: int, fractions) -> None:
        self.lo, self.hi, self.count = float(lo), float(hi), int(count)
        self.fractions = [float(f) for f in fractions]
        # A column of one value has nothing to bin: every percentile is it.
        self.constant = not (self.hi > self.lo) or self.count < 1
        self.log = self.lo > 0.0 and self.hi / self.lo > LOG_SPAN
        self._t_lo = self._axis(self.lo)
        self._width = self._axis(self.hi) - self._t_lo
        self._coarse = np.zeros(BINS, dtype=np.float64)
        self._bins: list[int] = []        # per percentile: its coarse bin
        self._before: list[float] = []    # the values below that bin
        self._fine: dict[int, np.ndarray] = {}

    def _axis(self, values):
        return np.log10(values) if self.log else values

    def _position(self, values) -> np.ndarray:
        """Each value's place on [0, BINS) over the coarse axis."""
        with np.errstate(invalid="ignore", divide="ignore"):
            frac = (self._axis(np.asarray(values, dtype=np.float64)) - self._t_lo) / self._width
        return np.clip(frac * BINS, 0.0, BINS - 1e-9)

    def add_coarse(self, values) -> None:
        if self.constant or not len(values):
            return
        self._coarse += np.bincount(np.floor(self._position(values)).astype(np.int64),
                                    minlength=BINS)

    def plan(self) -> None:
        """Pick the coarse bin of each percentile, once every chunk has been
        through ``add_coarse``."""
        if self.constant:
            return
        cumulative = np.cumsum(self._coarse)
        for f in self.fractions:
            target = f * self.count
            g = min(int(np.searchsorted(cumulative, target, side="left")), BINS - 1)
            self._bins.append(g)
            self._before.append(float(cumulative[g - 1]) if g else 0.0)
            self._fine.setdefault(g, np.zeros(BINS, dtype=np.float64))

    def add_fine(self, values) -> None:
        if self.constant or not len(values):
            return
        position = self._position(values)
        coarse = np.floor(position).astype(np.int64)
        for g, fine in self._fine.items():
            inside = coarse == g
            if inside.any():
                sub = np.clip(np.floor((position[inside] - g) * BINS), 0, BINS - 1)
                fine += np.bincount(sub.astype(np.int64), minlength=BINS)

    def values(self) -> list[float]:
        """The percentiles, in the order of ``fractions``."""
        if self.constant:
            return [self.lo] * len(self.fractions)
        out = []
        for f, g, before in zip(self.fractions, self._bins, self._before, strict=True):
            fine = self._fine[g]
            cumulative = np.cumsum(fine)
            need = f * self.count - before
            s = min(int(np.searchsorted(cumulative, need, side="left")), BINS - 1)
            below = float(cumulative[s - 1]) if s else 0.0
            share = (need - below) / fine[s] if fine[s] > 0 else 0.5
            where = g + (s + min(max(share, 0.0), 1.0)) / BINS
            t = self._t_lo + where * self._width / BINS
            value = float(10.0 ** t) if self.log else float(t)
            out.append(min(max(value, self.lo), self.hi))
        return out
