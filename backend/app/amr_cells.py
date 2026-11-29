"""The leaf cells of an AMR hierarchy as a table of points (issue #550).

A "gas cells" component sits next to a run's particle families through the
same seam (app/point_table.py: ``Component`` of gadget_snapshot, of
ramses_output): the duck-typed columns, ``take``, units and physical scales
the point renderers, the catalogue tools, the copilot and VR read. It is built
on :class:`app.amr_source.AmrHierarchy`, so a RAMSES output and any other
producer (#554) get it with no code of their own.

Columns
-------
``x y z`` (the cell centre, box units), ``level``, ``dx`` (the cell side, box
units: ``2**-level``), the hydro fields as the producer names them, and
``mass``, the cell's gas mass ``density * dx**3`` in box-unit volumes (the
producer's :meth:`AmrHierarchy.scales` says what a unit of it is physically,
the box length cubed included). ``dx`` and ``mass`` are not stored: they
follow from ``level`` and ``density`` when read.

Rows are the leaves in the order :meth:`AmrHierarchy.leaf_blocks` yields them;
a column is read (one pass over the mesh) when first asked for and kept, so a
renderer that needs ``x y z dx`` and one field never reads the others. A
column costs 8 bytes a cell (``level``: 2).

Memory
------
What is kept is bounded by the cache budget the particle readers use
(``VISIVO_GADGET_CACHE_MB``, gadget_snapshot.piece_cache_bytes), as the HDF5
table source does (hdf5_source.Hdf5Table). A column is kept whole only while it
fits the budget; one that does not is read for the rows asked, in one streamed
pass over the mesh that holds a block at a time (the windowed path of that
source): a 20,000-row preview of a 100-million-cell mesh keeps a few hundred
kilobytes, not the 2.6 GB of geometry and level. The rows gathered are kept
for the next column asked at the same rows (a renderer asks x, y, z, level
and a field in turn), within the same budget. ``kept_bytes()`` says what is
held, and ``release()`` drops it.

Size
----
The component declares ``size_column = "dx"``: a cell is not a point but a
cube, and the renderers (routers/particle_render.py) draw it with that side
as its kernel's size instead of estimating one from its neighbours, with
:func:`app.particle_raytrace.cell_radius_factor` as the conversion.
"""
from __future__ import annotations

import hashlib
import threading
from collections import OrderedDict

import numpy as np

from .amr_source import AmrHierarchy
from .gadget_snapshot import LazyColumns, piece_cache_bytes

#: The column whose values are the cells' sizes (see the module docstring).
SIZE_COLUMN = "dx"

_GEOMETRY = ("x", "y", "z")

#: Row sets whose gathered values are kept (each also bounded by the budget).
_MAX_SAMPLES = 8


class AmrCells:
    """The leaf cells of ``hierarchy`` as named columns, in box units.

    ``snapshot``: what states the run (``describe()``; a RAMSES output, whose
    ``info`` the projected maps read); ``reference``: the string the table is
    opened by (it keys what the user typed for its units); ``periodic``:
    whether positions wrap at the box."""

    size_column = SIZE_COLUMN

    def __init__(self, hierarchy: AmrHierarchy, snapshot=None, reference: str = "",
                 periodic: bool = True, name: str = "gas cells"):
        self.hierarchy = hierarchy
        self.output = snapshot if snapshot is not None else hierarchy
        self.reference = reference
        self.name = name
        self._periodic = periodic
        self.num_rows = hierarchy.n_leaf()
        self._fields = tuple(hierarchy.fields)
        self.names = ["x", "y", "z", "dx", "level", *self._fields]
        if "density" in self._fields:
            self.names.insert(5, "mass")
        self.derived: dict[str, str] = {"dx": "2^-level"}
        if "mass" in self.names:
            self.derived["mass"] = "density * dx^3"
        self._budget = piece_cache_bytes()
        self._kept: dict[str, np.ndarray] = {}
        self._kept_bytes = 0
        # Values gathered at a set of rows, by the rows' digest, least
        # recently used first: {name: values at the sorted unique rows}.
        self._samples: OrderedDict[tuple, dict[str, np.ndarray]] = OrderedDict()
        self._sample_bytes = 0
        self._lock = threading.RLock()

    @property
    def snapshot(self):
        return self.output

    # ── reading ──

    def column_dtype(self, name: str) -> np.dtype:
        """The dtype of a column, without reading any value."""
        if name == "level":
            return np.dtype(np.int16)
        if name in self.names:
            return np.dtype(np.float64)
        raise KeyError(name)

    @staticmethod
    def _group(name: str) -> tuple[str, ...]:
        """The stored columns one pass over the mesh reads with ``name``: the
        geometry and level go together, a field alone."""
        return (*_GEOMETRY, "level") if name in _GEOMETRY or name == "level" else (name,)

    def kept_bytes(self) -> int:
        """Bytes held in memory for whole columns and gathered rows."""
        with self._lock:
            return self._kept_bytes + self._sample_bytes

    def release(self) -> int:
        """Drop every kept column and sample; the bytes freed. They are read
        again when asked for."""
        with self._lock:
            freed = self._kept_bytes + self._sample_bytes
            self._kept, self._kept_bytes = {}, 0
            self._samples, self._sample_bytes = OrderedDict(), 0
            return freed

    def _whole(self, name: str) -> np.ndarray | None:
        """A stored column (a coordinate, ``level`` or a hydro field) read in
        one pass over the mesh and kept, when the budget allows it; None when
        keeping it would exceed the budget."""
        with self._lock:
            kept = self._kept.get(name)
            if kept is not None:
                return kept
            cost = sum(self.num_rows * self.column_dtype(n).itemsize
                       for n in self._group(name) if n not in self._kept)
            if self._kept_bytes + cost > self._budget:
                return None
            # The gathered rows are a cache: they give way to a whole column.
            while self._samples and self._kept_bytes + self._sample_bytes + cost > self._budget:
                _, old = self._samples.popitem(last=False)
                self._sample_bytes -= sum(v.nbytes for v in old.values())
            self._read([name])
            return self._kept[name]

    def _read(self, wanted: list[str], keep: bool = True) -> dict[str, np.ndarray]:
        """Read the columns ``wanted`` and the geometry (always: a field's
        rows mean nothing without it, and it is one pass); ``keep``: hold them
        (within the budget, which the caller checked)."""
        fields = [n for n in wanted if n in self._fields]
        with_geometry = any(n in _GEOMETRY or n == "level" for n in wanted)
        columns = {n: np.empty(self.num_rows, dtype=np.float64) for n in fields}
        if with_geometry:
            for n in (*_GEOMETRY, "level"):
                # An uncached read returns its own geometry whatever the cache
                # holds now: another thread may fill or release it meanwhile.
                if not keep or n not in self._kept:
                    columns[n] = np.empty(self.num_rows, dtype=np.int16 if n == "level"
                                          else np.float64)
        start = 0
        for block in self.hierarchy.leaf_blocks(fields):
            stop = start + block.size
            if stop > self.num_rows:
                raise ValueError("The mesh holds more leaf cells than it counted.")
            for n in fields:
                columns[n][start:stop] = block.fields[n]
            if "level" in columns:
                columns["level"][start:stop] = block.level
                for d, n in enumerate(_GEOMETRY):
                    columns[n][start:stop] = block.centre[:, d]
            start = stop
        if start != self.num_rows:
            raise ValueError(f"The mesh gave {start} leaf cells, {self.num_rows} were counted.")
        if keep:
            self._kept.update(columns)
            self._kept_bytes += sum(c.nbytes for c in columns.values())
        return columns

    def _gather(self, names: list[str], unique: np.ndarray) -> dict[str, np.ndarray]:
        """``names`` at the sorted distinct rows ``unique``, in one pass over
        the mesh that holds one block at a time and stops at the last row."""
        fields = [n for n in names if n in self._fields]
        out = {n: np.empty(unique.size, dtype=self.column_dtype(n)) for n in names}
        done = start = 0
        for block in self.hierarchy.leaf_blocks(fields):
            stop = start + block.size
            end = int(np.searchsorted(unique, stop, side="left"))
            if end > done:
                local = unique[done:end] - start
                for n in fields:
                    out[n][done:end] = block.fields[n][local]
                if "level" in out:
                    out["level"][done:end] = block.level
                for d, n in enumerate(_GEOMETRY):
                    if n in out:
                        out[n][done:end] = block.centre[local, d]
                done = end
            start = stop
            if done == unique.size:
                break
        if done != unique.size:
            raise ValueError(f"The mesh gave {start} leaf cells, {self.num_rows} were counted.")
        return out

    def _sampled(self, name: str, index: np.ndarray) -> np.ndarray:
        """``name`` at ``index`` for a column too large to keep: gathered at
        the rows, with the level (and, for a coordinate, the other
        coordinates) that go with it, and kept for the next column asked at
        the same rows while the budget allows."""
        if index.size == 0:
            return np.empty(0, dtype=self.column_dtype(name))
        unique, inverse = np.unique(index, return_inverse=True)
        key = (unique.size, hashlib.blake2b(unique.tobytes(), digest_size=16).digest())
        with self._lock:
            entry = self._samples.get(key)
            if entry is not None and name in entry:
                self._samples.move_to_end(key)
                return entry[name][inverse]
            names = [n for n in dict.fromkeys((*self._group(name), "level"))
                     if entry is None or n not in entry]
            got = self._gather(names, unique)
            entry = self._samples.pop(key, None) or {}
            self._sample_bytes -= sum(v.nbytes for v in entry.values())
            entry.update(got)
            self._samples[key] = entry
            self._sample_bytes += sum(v.nbytes for v in entry.values())
            while self._samples and (len(self._samples) > _MAX_SAMPLES
                                     or self._kept_bytes + self._sample_bytes > self._budget):
                _, old = self._samples.popitem(last=False)     # the oldest, this one last
                self._sample_bytes -= sum(v.nbytes for v in old.values())
            return got[name][inverse] if name in got else entry[name][inverse]

    def _stored_at(self, name: str, index: np.ndarray) -> np.ndarray:
        whole = self._whole(name)
        if whole is not None:
            return whole[index]
        if index.size * 4 >= self.num_rows:
            # Most of the column is wanted: read it once, hold only what is asked.
            with self._lock:                  # one pass over the mesh at a time
                return self._read([name], keep=False)[name][index]
        return self._sampled(name, index)

    def take(self, name: str, rows) -> np.ndarray:
        """Selected rows of a column."""
        rows = np.asarray(rows, dtype=np.int64)
        scalar = rows.ndim == 0
        rows = rows.reshape(-1)
        if rows.size and (rows.min() < 0 or rows.max() >= self.num_rows):
            raise IndexError("cell row outside the component")
        if name not in self.names:
            raise KeyError(name)
        if name == "dx":
            out = 2.0 ** -self._stored_at("level", rows).astype(np.float64)
        elif name == "mass":
            out = self._stored_at("density", rows) * self.take("dx", rows) ** 3
        else:
            out = self._stored_at(name, rows)
        return out[0] if scalar else out

    def column(self, name: str) -> np.ndarray:
        """A whole column (a copy). It is read in one pass without building the
        row index; held only while it fits the budget."""
        if name not in self.names:
            raise KeyError(name)
        if name == "dx":
            return 2.0 ** -self.column("level").astype(np.float64)
        if name == "mass":
            return self.column("density") * self.column("dx") ** 3
        whole = self._whole(name)
        if whole is not None:
            return whole.copy()
        with self._lock:
            return self._read([name], keep=False)[name]

    def columns(self) -> LazyColumns:
        return LazyColumns(self)

    # ── description ──

    def periods(self) -> dict[str, float]:
        """Positions wrap at the box (box units) in a periodic run."""
        if not self._periodic:
            return {}
        return {n: float(e) for n, e in zip(_GEOMETRY, self.hierarchy.extent)}

    def units(self) -> dict[str, str]:
        """Each column's unit as stored (code units, stated)."""
        table = {"x": "box units (fraction of the box)", "y": "box units (fraction of the box)",
                 "z": "box units (fraction of the box)",
                 "dx": "box units (the cell side, 2^-level)",
                 "level": "refinement level",
                 "mass": "box-unit volume x code density (density * dx^3)",
                 "density": "code density (unit_d)"}
        return {n: table.get(n, "code units (physical conversion not declared)")
                for n in self.names}

    def physical(self) -> dict[str, dict]:
        """Per column, the factor that makes it physical and the unit then
        (the hierarchy's scales), what the user typed replacing it."""
        from . import physical_units  # noqa: PLC0415
        table = {n: s for n, s in self.hierarchy.scales().items() if n in self.names}
        if not self.reference:
            return table
        return physical_units.with_typed(self.reference, table, columns=tuple(self.names))

    def describe(self) -> dict:
        return {"type": "cells", "name": self.name, "family": "cells",
                "num_rows": self.num_rows, "catalogue_kind": "particles",
                "columns": list(self.names), "units": self.units(),
                "physical": self.physical(), "derived": dict(self.derived),
                "mass_from_table": False, "size_column": SIZE_COLUMN,
                "levels": list(self.hierarchy.levels)}
