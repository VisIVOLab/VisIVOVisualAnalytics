"""A reduced copy of a Gadget snapshot: the particles of a region or of a
SubFind object, written as a Gadget HDF5 file that opens like the original
(issue #601).

The use: the snapshot lives on a cluster, next to the run; a region of it is
small enough for a laptop. The copy keeps what the original says about the
particles, so that the desktop reads the same physical values:

* the header's time, redshift, box, cosmology, mass table and flags, with
  ``NumPart_ThisFile`` / ``NumPart_Total`` (and the high word) set to what was
  kept and one file;
* the units (``Units`` group, and ``Parameters/ComovingIntegrationOn``,
  ``Config/PERIODIC``) as the original snapshot resolved them, parameter file
  and ``VISIVO_GADGET_UNITS`` included, so the copy needs neither beside it;
* every block of the chosen types (or the chosen blocks, with the positions,
  the ids and the masses of types the mass table leaves to MASS always kept),
  values and dtype as stored, particle ids included, rows in the original's
  order; an entropic function in U (``Flag_Entropy_ICs``) is written as the
  internal energy it stands for, with the flag cleared, so temperatures agree.

It is read in two passes over the chosen types so that memory stays bounded
whatever the snapshot's size: the first counts what is kept (the *plan*: rows
and bytes per type, before anything is written, with a limit on the size),
the second writes into datasets of exactly that size, a chunk of rows at a
time. The selection is chosen by the caller (:func:`crop_snapshot` takes a
per-type matcher), so a box, a sphere or any filter of the table routes
selects the same rows here as in a diagnostic; a SubFind object is its
members' runs of rows (:func:`subfind_runs`, Gadget-4 HDF5 catalogues, whose
snapshot is sorted by group).

Not kept: a periodic box's wrap is not undone (positions stay as stored, the
box size stays the original's, so a region that straddles the box face is
split across it as in the original); the original's parameter file and
snapshot files are not copied; derived columns are computed again on opening.
"""
from __future__ import annotations

import datetime
import os
from dataclasses import dataclass
from pathlib import Path
from typing import Callable

import numpy as np

from . import gadget_snapshot as gs

#: The largest copy written unless the caller gives another limit (bytes).
MAX_BYTES_ENV = "VISIVO_CROP_MAX_BYTES"
DEFAULT_MAX_BYTES = 8 << 30
#: Rows read and written at a time.
CHUNK_ROWS = 1_000_000
SCHEMA = "visivo-crop/1"
#: Blocks every copy keeps: the points themselves, and the ids that name them.
ALWAYS_KEPT = ("POS", "ID")


class CropCancelled(Exception):
    """The crop stopped between two chunks (its task was cancelled)."""


class CropTooLarge(ValueError):
    """The copy would exceed the size limit; ``plan`` says what it would hold."""

    def __init__(self, message: str, plan: dict):
        super().__init__(message)
        self.plan = plan


def max_bytes_default() -> int:
    try:
        value = int(float(os.environ.get(MAX_BYTES_ENV, "")))
    except ValueError:
        return DEFAULT_MAX_BYTES
    return value if value > 0 else DEFAULT_MAX_BYTES


#: HDF5 dataset names by block (the reader's table, reversed).
_DATASET_OF = {block: name for name, block in gs.HDF5_BLOCKS.items()}

#: ``matcher_for(component, ptype)`` -> ``(matching, lo, hi)``: ``matching(start,
#: stop)`` gives the selected global rows of ``[start, stop)``; only ``[lo, hi)``
#: is looked at.
Matcher = Callable[[object, int], tuple[Callable[[int, int], np.ndarray], int, int]]


@dataclass
class _TypeJob:
    ptype: int
    component: object
    matching: Callable[[int, int], np.ndarray]
    lo: int
    hi: int
    blocks: list[tuple[str, int, np.dtype]]
    rows: int = 0

    @property
    def bytes_per_row(self) -> int:
        return sum(dims * dt.itemsize for _, dims, dt in self.blocks)


def _jobs(snapshot: gs.Snapshot, matcher_for: Matcher, types, blocks) -> list[_TypeJob]:
    if snapshot.is_subfind or snapshot.lightcone:
        raise ValueError("A group catalogue holds no particles to crop; give the particle "
                         "snapshot (and the catalogue as the object's).")
    counts = snapshot.counts()
    chosen = [t for t in range(gs.NTYPES) if counts[t]] if types is None else \
        sorted({int(t) for t in types})
    for t in chosen:
        if not 0 <= t < gs.NTYPES or not counts[t]:
            raise ValueError(f"The snapshot has no particles of type {t}.")
    wanted = None if blocks is None else set(blocks) | set(ALWAYS_KEPT)
    if wanted is not None:
        known = set(snapshot.blocks)
        unknown = sorted(set(blocks) - known)
        if unknown:
            raise ValueError(f"Unknown block {unknown[0]!r}; the snapshot has "
                             + ", ".join(sorted(known)) + ".")
    jobs = []
    for t in chosen:
        component = snapshot.component(t)
        have = component.raw_blocks()
        # The mass of a type whose mass table entry is zero lives in MASS only.
        extra = {"MASS"} if snapshot.header.mass[t] == 0 else set()
        kept = [b for b in have if wanted is None or b[0] in wanted or b[0] in extra]
        if snapshot.header.flag_entropy_instead_u and any(b[0] == "U" for b in kept) \
                and t == 0 and "rho" not in component.names:
            raise ValueError("U holds the entropic function (Flag_Entropy_ICs) and the "
                             "snapshot has no RHO to turn it into an energy; leave U out.")
        if not any(b[0] == "POS" for b in kept):
            raise ValueError(f"Type {t} has no positions.")
        matching, lo, hi = matcher_for(component, t)
        jobs.append(_TypeJob(t, component, matching, int(lo), int(hi), kept))
    return jobs


def _scan(jobs, progress, stop, rows_total: int, lo_frac: float, hi_frac: float,
          chunk: int, write=None) -> None:
    """One pass over the chosen types' windows: count each type's selected
    rows, or hand each chunk's rows to ``write(job, rows)``."""
    done = 0
    for job in jobs:
        for start in range(job.lo, job.hi, chunk):
            if stop is not None and stop.is_set():
                raise CropCancelled()
            end = min(job.hi, start + chunk)
            rows = job.matching(start, end)
            if write is None:
                job.rows += int(rows.size)
            elif rows.size:
                write(job, rows)
            done += end - start
            if progress is not None:
                progress(lo_frac + (hi_frac - lo_frac) * done / max(1, rows_total))


def plan_of(jobs: list[_TypeJob], names, limit: int) -> dict:
    per_type = {}
    for j in jobs:
        if not j.rows:
            continue
        per_type[str(j.ptype)] = {
            "name": names[j.ptype], "source_rows": int(j.component.num_rows), "rows": j.rows,
            "bytes_per_row": j.bytes_per_row, "bytes": j.rows * j.bytes_per_row,
            "blocks": [b[0] for b in j.blocks]}
    total = sum(v["bytes"] for v in per_type.values())
    return {"types": per_type, "rows": sum(v["rows"] for v in per_type.values()),
            "bytes": total, "max_bytes": limit, "exceeds_limit": total > limit}


def crop_snapshot(snapshot: gs.Snapshot, out_path: str | Path, matcher_for: Matcher, *,
                  types=None, blocks=None, max_bytes: int | None = None,
                  plan_only: bool = False, selection: list[str] | None = None,
                  progress=None, stop=None, chunk_rows: int | None = None) -> dict:
    """Write the selected particles of ``snapshot`` to ``out_path`` (Gadget
    HDF5) and return ``{"plan", "written"}``; with ``plan_only`` nothing is
    written. ``CropTooLarge`` (with the plan) when the copy would exceed
    ``max_bytes``; ``ValueError`` when nothing is selected."""
    limit = max_bytes_default() if not max_bytes or max_bytes <= 0 else int(max_bytes)
    chunk_rows = chunk_rows or CHUNK_ROWS
    jobs = _jobs(snapshot, matcher_for, types, blocks)
    rows_total = sum(max(0, j.hi - j.lo) for j in jobs)
    names = gs.TYPE_NAMES
    _scan(jobs, progress, stop, rows_total, 0.0, 0.99 if plan_only else 0.3, chunk_rows)
    plan = plan_of(jobs, names, limit)
    if plan_only:
        return {"plan": plan, "written": None}
    if plan["rows"] == 0:
        raise ValueError("The selection holds no particles.")
    if plan["exceeds_limit"]:
        raise CropTooLarge(
            f"The copy would hold {plan['rows']} particles, {plan['bytes']} bytes; the limit "
            f"is {limit} bytes. Narrow the region or choose fewer types or blocks.", plan)
    import h5py  # noqa: PLC0415
    kept = [j for j in jobs if j.rows]
    with h5py.File(out_path, "w") as f:
        _write_attributes(f, snapshot, {j.ptype: j.rows for j in kept}, selection, plan)
        targets = {}
        for j in kept:
            group = f.create_group(f"PartType{j.ptype}")
            for name, dims, dtype in j.blocks:
                shape = (j.rows,) if dims == 1 else (j.rows, dims)
                targets[(j.ptype, name)] = group.create_dataset(
                    _DATASET_OF.get(name, name), shape=shape, dtype=dtype)
        position = {j.ptype: 0 for j in kept}
        entropic = bool(snapshot.header.flag_entropy_instead_u)

        def write(job: _TypeJob, rows: np.ndarray) -> None:
            at = position[job.ptype]
            if at + rows.size > job.rows:
                raise ValueError("The snapshot changed while it was being cropped.")
            for name, dims, _dtype in job.blocks:
                values = job.component.take_block(name, rows)
                if name == "U" and entropic and job.ptype == 0:
                    values = _energy_from_entropy(snapshot, job.component, rows, values)
                targets[(job.ptype, name)][at:at + rows.size] = \
                    values[:, 0] if dims == 1 else values
            position[job.ptype] = at + int(rows.size)

        _scan(kept, progress, stop, rows_total, 0.3, 0.99, chunk_rows, write)
        if any(position[j.ptype] != j.rows for j in kept):
            raise ValueError("The snapshot changed while it was being cropped.")
    return {"plan": plan, "written": {"rows": plan["rows"], "bytes": os.path.getsize(out_path)}}


def _energy_from_entropy(snapshot: gs.Snapshot, component, rows, values: np.ndarray) -> np.ndarray:
    """Specific internal energy (code units) from the entropic function the
    U block holds when the header says ``flag_entropy_instead_u``, with the
    reader's own relation (Component._u_cgs): u = A rho^(gamma-1) / (gamma-1),
    rho the code density over a^3. The copy is written as InternalEnergy,
    which the HDF5 reader takes for an energy, with the flag cleared."""
    rho = np.asarray(component.take("rho", rows), dtype=np.float64) / snapshot.scale_factor ** 3
    # values is (rows, 1) and rho (rows,): one density per row, not a product grid.
    u = np.asarray(values, dtype=np.float64) * (
        rho[:, None] ** (gs.GAMMA - 1.0) / (gs.GAMMA - 1.0))
    return u.astype(values.dtype)


def _write_attributes(f, snapshot: gs.Snapshot, counts: dict[int, int],
                      selection: list[str] | None, plan: dict) -> None:
    """The header, units and provenance of the copy (see the module's list)."""
    import h5py  # noqa: PLC0415
    h, units = snapshot.header, snapshot.units
    n = [int(counts.get(t, 0)) for t in range(gs.NTYPES)]
    head = f.create_group("Header")
    a = head.attrs
    a["NumPart_ThisFile"] = np.array(n, dtype=np.int32)
    a["NumPart_Total"] = np.array([v & 0xFFFFFFFF for v in n], dtype=np.uint32)
    a["NumPart_Total_HighWord"] = np.array([v >> 32 for v in n], dtype=np.uint32)
    a["MassTable"] = np.array(h.mass, dtype=np.float64)
    a["Time"], a["Redshift"] = h.time, h.redshift
    a["BoxSize"], a["Omega0"] = h.box_size, h.omega0
    a["OmegaLambda"], a["HubbleParam"] = h.omega_lambda, h.hubble
    a["NumFilesPerSnapshot"] = 1
    for key, value in (("Flag_Sfr", h.flag_sfr), ("Flag_Feedback", h.flag_feedback),
                       ("Flag_Cooling", h.flag_cooling), ("Flag_StellarAge", h.flag_stellarage),
                       ("Flag_Metals", h.flag_metals), ("Flag_DoublePrecision", h.flag_doubleprecision),
                       # U is written as an energy (see _energy_from_entropy).
                       ("Flag_Entropy_ICs", 0)):
        a[key] = int(value)
    u = f.create_group("Units").attrs
    u["UnitLength_in_cm"] = units.length_cm
    u["UnitMass_in_g"] = units.mass_g
    u["UnitVelocity_in_cm_per_s"] = units.velocity_cm_s
    u["VisIVO_HubbleUnits"] = int(bool(units.hubble_units))
    # What the gas's electron abundance is (the NE block, or a fully ionised
    # gas): the copy keeps it, or its temperatures would change on reopening.
    u["VisIVO_Ionisation"] = units.ionisation
    f.create_group("Parameters").attrs["ComovingIntegrationOn"] = int(bool(units.comoving))
    # Config's presence states whether the box wraps (as the reader takes it).
    config = f.create_group("Config")
    # By the reader's own rule (Component.periods), which also drops a guessed
    # box the positions outgrow: the copy must not state what the source did not.
    # Every copied type has to keep the box: one that rejects it would wrap
    # in the copy, though in the source it did not.
    copied = [t for t in range(gs.NTYPES) if counts.get(t)]
    if units.periodic if units.periodic is not None else bool(copied) and all(
            snapshot.component(t).periods() for t in copied):
        config.attrs["PERIODIC"] = 1
    c = f.create_group("VisIVO_Crop").attrs
    c["schema"] = SCHEMA
    c["source"] = Path(snapshot.path).name
    c["source_format"] = snapshot.fmt
    c["source_npart_total"] = np.array(snapshot.header.npart_total, dtype=np.uint64)
    c["created_utc"] = datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds")
    c["selection"] = np.array(selection or ["all particles"], dtype=h5py.string_dtype())
    c["units_source"] = units.source


# ── A SubFind object's particles ─────────────────────────────────────────────

def check_subfind_pair(catalogue: gs.Snapshot, snapshot: gs.Snapshot, kind: str) -> None:
    """Refuse a catalogue whose offsets cannot index ``snapshot``: ``kind``
    is "group" or "subhalo"; the catalogue must be a Gadget-4 HDF5 one and
    the snapshot the output it was written with."""
    if kind not in ("group", "subhalo"):
        raise ValueError("The object is a 'group' or a 'subhalo'.")
    if catalogue.producer != "gadget4" or catalogue.lightcone:
        raise ValueError("A SubFind object's members are known from a Gadget-4 HDF5 catalogue "
                         "(its offsets index the snapshot); for another catalogue crop a "
                         "sphere or a box round the object instead.")
    if not np.isclose(catalogue.header.time, snapshot.header.time, rtol=1e-5):
        raise ValueError(f"The snapshot is at time {snapshot.header.time:.6g}, the catalogue "
                         f"at {catalogue.header.time:.6g}: not the same output.")


def subfind_run_table(catalogue: gs.Snapshot, snapshot: gs.Snapshot, kind: str
                      ) -> tuple[np.ndarray, np.ndarray]:
    """``(offsets, lengths)``, each ``(objects, 6)``: every group's or
    subhalo's run of rows per particle type in ``snapshot``, as
    :func:`subfind_runs` reads one object's. Refused when a run lies outside
    the snapshot's rows (not its snapshot, or not sorted by group)."""
    check_subfind_pair(catalogue, snapshot, kind)
    table = catalogue.component(1 if kind == "subhalo" else 0)
    names = [f"{kind}{w}type_{t}" for w in ("offset", "len") for t in range(gs.NTYPES)]
    missing = [c for c in names if c not in table.names]
    if missing:
        raise ValueError(f"The catalogue lacks {', '.join(missing[:3])}.")
    rows = np.arange(table.num_rows)
    offsets = np.stack([np.asarray(table.take(f"{kind}offsettype_{t}", rows), dtype=np.int64)
                        for t in range(gs.NTYPES)], axis=1)
    lengths = np.stack([np.asarray(table.take(f"{kind}lentype_{t}", rows), dtype=np.int64)
                        for t in range(gs.NTYPES)], axis=1)
    have = np.asarray(snapshot.counts(), dtype=np.int64)
    bad = (lengths > 0) & ((offsets < 0) | (offsets + lengths > have[None, :]))
    if bad.any():
        obj, t = np.argwhere(bad)[0]
        raise ValueError(f"The {kind} {int(obj)}'s members of type {int(t)} (rows "
                         f"{int(offsets[obj, t])}..{int(offsets[obj, t] + lengths[obj, t])}) "
                         f"lie outside the snapshot's {int(have[t])}: not the snapshot this "
                         "catalogue was written with, or not sorted by group.")
    return offsets, lengths


def subfind_runs(catalogue: gs.Snapshot, snapshot: gs.Snapshot, kind: str,
                 index: int) -> dict[int, tuple[int, int]]:
    """``{type: (first row, count)}`` of the members of group or subhalo
    ``index`` (``kind`` "group" or "subhalo") in ``snapshot``, from a
    Gadget-4 HDF5 catalogue's ``...OffsetType`` and ``...LenType``. The
    snapshot must be the one the catalogue was written with (same time) and
    sorted by group, which Gadget-4 does."""
    check_subfind_pair(catalogue, snapshot, kind)
    table = catalogue.component(1 if kind == "subhalo" else 0)
    prefix = kind
    needed = [f"{prefix}{w}type_{t}" for w in ("offset", "len") for t in range(gs.NTYPES)]
    missing = [c for c in needed if c not in table.names]
    if missing:
        raise ValueError(f"The catalogue lacks {', '.join(missing[:3])}.")
    if not 0 <= index < table.num_rows:
        raise ValueError(f"The catalogue has {table.num_rows} {kind}s; there is no number {index}.")
    runs = {}
    for t in range(gs.NTYPES):
        start = int(table.take(f"{prefix}offsettype_{t}", np.array([index]))[0])
        count = int(table.take(f"{prefix}lentype_{t}", np.array([index]))[0])
        if count <= 0:
            continue
        have = int(snapshot.counts()[t])
        if start < 0 or start + count > have:
            raise ValueError(f"The {kind}'s members of type {t} (rows {start}..{start + count}) "
                             f"lie outside the snapshot's {have}: not the snapshot this "
                             "catalogue was written with, or not sorted by group.")
        runs[t] = (start, count)
    if not runs:
        raise ValueError(f"The {kind} {index} has no particles.")
    return runs
