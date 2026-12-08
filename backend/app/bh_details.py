"""Black-hole histories from the ``blackhole_details`` logs of a Gadget run
(issue #708, part of the Gadget epic #398).

A Gadget-3 run (OpenGadget3) with black holes writes, at every time step of
every black hole, a ``BHGROWTH`` line to the ``blackhole_details`` file of the
MPI task that owns it: the id, the position, the time (the scale factor of a
comoving run), the mass, the local gas properties, the accretion rates and the
Eddington rate. The same files carry other tagged lines: ``DYNFRIC`` and
``VERBOSE_DYNFRIC`` (the dynamical friction), ``BHSEED`` (a seeding: the time
and the position of the group, no id) and ``SWALLOW`` (a merger attempt). A
black hole moves between the tasks, so its history is spread over many files.

The line (one per black hole per step; wrapped here for reading)::

    BHGROWTH: idBH=<id> (<x> <y> <z>) time=<t> mbh=<m> ( rho=<rho>
      (cold:  mdot=<> rho=<> csnd=<> bhvel=<>  hot:  mdot=<> rho=<> csnd=<> bhvel=<> )
      MdotEdd=<> EpsTotFeed=<> EpsTot=<> dt=<> mdot=<> Mnow=<>

The mass at the next step is the ``Mnow`` of this one (accretion is added at
the end of the step), so a mass that is higher than the last ``Mnow`` is mass
that came from elsewhere: a swallowed gas particle or a swallowed black hole.

What this module does, in the order of a request:

* ``build_index`` streams every task file once, in parallel and out of core
  (byte ranges of a file are separate jobs; a block of 8 MiB is read at a time
  and a shard of at most ``SHARD_ROWS`` rows is in memory per worker). Each
  shard is a ``.npy`` of the rows sorted by (id, time) in the cache; the index
  proper is a table of *segments* (one id in one shard: where its rows are,
  its first and last time, mass and position), the mass jumps that are not
  accretion, the seeding lines and the completed swallow lines. A black hole's
  history is then a binary search in the segment table and a slice of a few
  memory-mapped shards, whatever the size of the logs.
* A second request is a stat of the files. A file that grew (a run in
  progress) is read again only from where the last complete line ended: a
  last line that has no newline yet is left for the next time, never parsed
  (a truncated number would be a wrong number).
* ``Index.listing`` and ``Index.series`` answer from the index, with the units
  of ``resolve_units``: masses in Msun when the run's Hubble parameter is
  known (a snapshot of the run, or typed) and in Msun/h otherwise, accretion
  rates in Msun/yr (h cancels), redshift, cosmic time (the snapshot's own
  Omega_0, Omega_Lambda and h, as the star formation history does) and the
  Eddington ratio (``mdot / MdotEdd``, both in code units).
* ``Index.mergers`` says where a black hole ends: an id that stops before the
  logs do while another black hole, near it, jumps in mass by that mass. This
  is an inference from the logs (the BHGROWTH lines do not say who swallowed
  whom); a completed ``SWALLOW`` line, when the run writes one, is a record.

The analysis code of the simulation group reads BHGROWTH
lines only and writes one file per id with 20 columns; ``COLUMNS`` keeps its
column order so a history can be compared with theirs.
"""
from __future__ import annotations

import hashlib
import json
import math
import os
import re
import threading
import time
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor, wait, FIRST_COMPLETED
from collections.abc import Mapping
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable

import numpy as np

try:   # POSIX: serialises two backends (or tasks) indexing the same logs
    import fcntl
except ImportError:   # pragma: no cover - Windows
    fcntl = None

#: Format of the cache; a different one is rebuilt, never read. 2: the gas columns
#: are double precision (single flushed densities below 1.2e-38 to zero). 3: rows at
#: an equal time are ordered by mass in the shards, and the segment table keeps the
#: first ``mnow`` and the last ``mbh`` so that the endpoints use the same order. 4: the rows
#: of each black hole are also kept together, in time order, in a few large group files
#: (``grouped/``) with a table of where each id is, so a history is one read.
VERSION = 4
#: Bytes read at a time from a log.
BLOCK_BYTES = 8 << 20
#: A file is cut into jobs of about this many bytes (at line boundaries), so
#: that one huge file is read by every worker and the jobs are balanced.
RANGE_BYTES = 256 << 20
#: Rows of a shard at most: its memory in a worker is ``SHARD_ROWS`` x 168 B.
SHARD_ROWS = 2_000_000
#: A mass above the previous step's ``Mnow`` by more than this fraction is an
#: event (the logs print six digits, so rounding is far below).
EVENT_REL = 1e-3
#: An id is "stopped" when its last row is more than this many of its own steps
#: before the end of the logs; the swallowing step of another black hole may be
#: this many steps from it, either way.
STOPPED_STEPS = 3.0
#: A step longer than this fraction of the time is a gap in the log, not a step.
EVENT_MAX_GAP = 0.01

#: The simulation group's analysis code writes 20 columns, in this order. The cold
#: gas ``mdot`` comes before its ``rho`` in the line and in their output; the
#: README of that code swaps the two labels.
COLUMNS = ("x", "y", "z", "time", "mbh", "rho", "cold_mdot", "cold_rho", "cold_csnd",
           "cold_bhvel", "hot_mdot", "hot_rho", "hot_csnd", "hot_bhvel", "mdot_edd",
           "eps_feed", "eps_tot", "dt", "mdot", "mnow")

#: What a row keeps: the identity and every column in double precision. The gas
#: properties were single: a cold-gas density or rate below 1.2e-38 (code units, which
#: reach far below that in a quiet halo) fell to zero or lost its digits. Double costs
#: 168 B a row instead of 124, 0.34 GB per 2 million rows, which a shard bounds.
ROW = np.dtype([
    ("id", "<u8"), ("time", "<f8"), ("mbh", "<f8"), ("mnow", "<f8"), ("mdot", "<f8"),
    ("mdot_edd", "<f8"), ("dt", "<f8"), ("x", "<f8"), ("y", "<f8"), ("z", "<f8"),
    ("rho", "<f8"), ("cold_mdot", "<f8"), ("cold_rho", "<f8"), ("cold_csnd", "<f8"),
    ("cold_bhvel", "<f8"), ("hot_mdot", "<f8"), ("hot_rho", "<f8"), ("hot_csnd", "<f8"),
    ("hot_bhvel", "<f8"), ("eps_feed", "<f8"), ("eps_tot", "<f8")])

SEGMENT = np.dtype([
    ("id", "<u8"), ("file", "<i4"), ("shard", "<i4"), ("start", "<i8"), ("count", "<i8"),
    ("t_first", "<f8"), ("t_last", "<f8"), ("mbh_first", "<f8"), ("mnow_last", "<f8"),
    ("mbh_max", "<f8"), ("step_last", "<f8"),
    ("x_first", "<f8"), ("y_first", "<f8"), ("z_first", "<f8"),
    ("x_last", "<f8"), ("y_last", "<f8"), ("z_last", "<f8"),
    ("mnow_first", "<f8"), ("mbh_last", "<f8")])

#: Where the rows of one black hole are in the group files: ``file`` indexes the manifest's
#: ``grouped`` list; the rows are in time order, repeated steps already dropped (``repeated``).
GROUP = np.dtype([("id", "<u8"), ("file", "<i4"), ("offset", "<i8"), ("count", "<i8"),
                  ("repeated", "<i8")])

#: Rows of a group file at most (a black hole with more is a file of its own): a worker holds
#: this many rows, 168 B each, plus the copy of one black hole it orders.
GROUP_ROWS = 2_000_000
#: Shards a group worker reads at once: a cold open of a file on a parallel file system is
#: a round trip, so the latency is overlapped; the copies are disjoint slices of one array.
GROUP_READERS = 8

EVENT = np.dtype([
    ("id", "<u8"), ("file", "<i4"), ("t_prev", "<f8"), ("t_next", "<f8"), ("jump", "<f8"),
    ("mnow_prev", "<f8"), ("x", "<f8"), ("y", "<f8"), ("z", "<f8")])

SEED = np.dtype([("file", "<i4"), ("time", "<f8"), ("x", "<f8"), ("y", "<f8"), ("z", "<f8")])

SWALLOW = np.dtype([("file", "<i4"), ("time", "<f8"), ("absorber", "<u8"), ("absorbed", "<u8")])

# One number as ``printf("%g")`` writes it (nan and inf included).
_V = rb"([-+]?(?:\d+\.?\d*(?:[eE][-+]?\d+)?|\.\d+(?:[eE][-+]?\d+)?|nan|inf))"
_S = rb"[ \t]+"
_O = rb"[ \t]*"

#: The BHGROWTH line: 21 groups, the id and the 20 numbers of ``_GROUPS``.
_GROWTH = re.compile(
    rb"^BHGROWTH:" + _S + rb"idBH=(\d+)" + _S + rb"\(" + _O + _V + _S + _V + _S + _V + _O
    + rb"\)" + _S + rb"time=" + _V + _S + rb"mbh=" + _V + _S + rb"\(" + _O + rb"rho=" + _V
    + _S + rb"\(" + _O + rb"cold:" + _O + rb"mdot=" + _V + _S + rb"rho=" + _V + _S + rb"csnd="
    + _V + _S + rb"bhvel=" + _V + _S + rb"hot:" + _O + rb"mdot=" + _V + _S + rb"rho=" + _V + _S
    + rb"csnd=" + _V + _S + rb"bhvel=" + _V + _O + rb"\)" + _S + rb"MdotEdd=" + _V + _S
    + rb"EpsTotFeed=" + _V + _S + rb"EpsTot=" + _V + _S + rb"dt=" + _V + _S + rb"mdot=" + _V
    + _S + rb"Mnow=" + _V + rb"[ \t\r]*$", re.M)
_GROUPS = ("x", "y", "z", "time", "mbh", "rho", "cold_mdot", "cold_rho", "cold_csnd",
           "cold_bhvel", "hot_mdot", "hot_rho", "hot_csnd", "hot_bhvel", "mdot_edd",
           "eps_feed", "eps_tot", "dt", "mdot", "mnow")
_SEED = re.compile(rb"BHSEED:" + _O + rb"At time:?" + _O + _V + _S + rb"Seeding BH in group at "
                   + rb"\(" + _O + _V + rb"," + _O + _V + rb"," + _O + _V + _O + rb"\)(.*)")
_REFUSED = re.compile(rb"\bbut\b")
#: A completed merger, if the run writes one: "time=T" ... "id=A" ... a verb ...
#: "B". Not seen in any log so far (the lines of the sample are all refusals);
#: written to the pattern of the refusal line and not relied upon.
_SWALLOW_DONE = re.compile(
    rb"time=" + _V + rb"[^\n]*?\bid=(\d+)[^\n]*?\b(?:swallow\w*|merg\w*|absorb\w*)\W+(?:\w+=)?(\d+)")


# ── The cache ────────────────────────────────────────────────────────────────

def cache_root() -> Path:
    """Where the indexes live, the same for the backend and for the command line
    (``python -m app.bh_details``), so an index built once is found by the backend:

    1. ``VISIVO_BH_CACHE_DIR``, an explicit folder;
    2. ``.bh_histories`` in the backend's Workspace Exports: ``VISIVO_EXPORTS_DIR``
       (the SLURM launcher sets it to ``<workspace>/exports`` inside the job), else
       ``~/.visivo/exports``, the backend's default.

    The command line adds ``--workspace`` (or the launcher's ``VISIVO_WORKSPACE``)
    for a login node, where the backend's own variables are not set. The backend's
    settings module is not imported here: it makes a token and writes the token
    file, which a command line must not."""
    explicit = os.environ.get("VISIVO_BH_CACHE_DIR", "").strip()
    if explicit:
        return Path(explicit).expanduser()
    exports = os.environ.get("VISIVO_EXPORTS_DIR", "").strip()
    if not exports:
        exports = str(Path.home() / ".visivo" / "exports")
    return Path(exports).expanduser() / ".bh_histories"


def _is_task_name(name: str) -> bool:
    """Whether a file name is a task file's: ``blackhole*`` or ``bh*``, not an array,
    table export or image (the one rule for the listing, the classifier and the folder)."""
    return (name.lower().startswith(("blackhole", "bh"))
            and Path(name).suffix.lower() not in (".npy", ".json", ".gz", ".png"))


def source_files(source: str | Path, sniff: bool = True) -> list[Path]:
    """The task files of ``source``: the file itself, or the files of the
    ``blackhole_details`` folder (those named ``blackhole*`` or ``bh*``; when
    none is and ``sniff`` is set, every regular file that holds a BHGROWTH line
    in its first MiB)."""
    p = Path(source)
    if p.is_file():
        return [p]
    if not p.is_dir():
        raise ValueError(f"{p} is neither a black-hole details file nor a folder of them.")
    # scandir: the type comes with the directory entry, so a folder of thousands of task
    # files costs one listing, not one stat each (a metadata round trip per file on Lustre).
    with os.scandir(p) as entries:
        every = sorted(Path(e.path) for e in entries
                       if not e.name.startswith(".") and e.is_file())
    named = [f for f in every if _is_task_name(f.name)]
    if named or not sniff:
        if not named:
            raise ValueError(f"{p} holds no black-hole details file (blackhole_details_N).")
        return named
    found = []
    for f in every:
        try:
            with open(f, "rb") as fh:
                if b"BHGROWTH" in fh.read(1 << 20):
                    found.append(f)
        except OSError:
            continue
    if not found:
        raise ValueError(f"{p} holds no black-hole details file (blackhole_details_N, "
                         f"with BHGROWTH lines).")
    return found


#: A log line's tag, at the start of a line: what makes a file one of these logs.
_LOG_TAGS = re.compile(rb"^(?:BHGROWTH|DYNFRIC|VERBOSE_DYNFRIC|BHSEED):", re.M)


def looks_like_details(head: bytes) -> bool:
    """Whether the start of a text file is a ``blackhole_details`` log."""
    return _LOG_TAGS.search(head) is not None


#: How far a folder is looked into to decide it holds logs: this many task files (an early
#: task with no black hole writes an empty file, so the first is not enough), of this many
#: leading bytes, out of this many directory entries (a folder of a network disk is not
#: walked to its end for a name check).
SNIFF_FILES = 8
SNIFF_HEAD = 1 << 16
SCAN_ENTRIES = 20000


def folder_has_logs(folder: str | Path) -> bool:
    """Whether a folder holds ``blackhole_details`` logs: one of its first few task files
    (by name, ``SNIFF_FILES`` of them) starts with a log line. The file browser and the
    classifier both ask this, so a folder that is listed as logs is one that opens."""
    candidates: list[Path] = []
    try:
        with os.scandir(folder) as entries:
            for seen, entry in enumerate(entries):
                if seen >= SCAN_ENTRIES:
                    break
                if _is_task_name(entry.name) and not entry.name.startswith(".") \
                        and entry.is_file():
                    candidates.append(Path(entry.path))
                    if len(candidates) >= SNIFF_FILES:
                        break
        for path in sorted(candidates):
            with open(path, "rb") as handle:
                if looks_like_details(handle.read(SNIFF_HEAD)):
                    return True
    except OSError:
        return False
    return False


def _task_pattern(name: str) -> tuple[str, str] | None:
    """The shape of a task file's name, ``blackhole_details_<N>.txt`` -> (prefix, suffix);
    None when the name carries no task number."""
    m = re.match(r"^(.*?)\d+(\.[^.\d][^.]*)?$", name)
    return (m.group(1), m.group(2) or "") if m else None


def details_folder(path: str | Path) -> Path | None:
    """The folder of task files a log file belongs to: the file's parent when the file is
    one of its task files and the parent holds more than one file of the same numbered
    name (``blackhole_details_0``, ``_1``, ...); None for a lone file, one that is not a
    task file (``mylog.txt``), or one beside unrelated ``bh_*`` tables."""
    p = Path(path)
    shape = _task_pattern(p.name)
    if shape is None or not _is_task_name(p.name):
        return None
    try:
        with open(p, "rb") as handle:
            if not looks_like_details(handle.read(SNIFF_HEAD)):
                return None
        same = [f for f in source_files(p.parent, sniff=False) if _task_pattern(f.name) == shape]
    except (OSError, ValueError):
        return None
    return p.parent if len(same) > 1 and p in same else None


#: What the file browser lists as one dataset: the folder of a run's task files.
FOLDER_KIND = "bh_details"


def folder_kind(path: str | Path) -> str | None:
    """``"bh_details"`` for a directory that is a run's ``blackhole_details`` folder
    (named ``blackhole*`` or ``bh*``, with task files of that name in it that start with a
    log line), else None. The name is checked first: the file browser asks of every folder
    it lists, and a folder of a network disk is not read for nothing."""
    p = Path(path)
    if not p.name.lower().startswith(("blackhole", "bh")):
        return None
    return FOLDER_KIND if folder_has_logs(p) else None


_CANON: dict[tuple, Path] = {}
_CANON_MAX = 256


def canonical_source(path: str | Path) -> Path:
    """The source an index is made for and looked up by: one task file of a folder of
    several is that folder (a black hole's history is spread over all of them), anything
    else is itself. The routes and the command line both go through it, so an index made
    from either is found by the other. The answer is kept per (file, folder modification
    time): a series request asks it again and again and must not re-read the folder."""
    p = Path(path)
    if not p.is_file():
        return p
    try:
        key = (str(p), p.stat().st_mtime_ns, p.parent.stat().st_mtime_ns)
    except OSError:
        return p
    hit = _CANON.get(key)
    if hit is None:
        hit = details_folder(p) or p
        if len(_CANON) >= _CANON_MAX:
            _CANON.clear()
        _CANON[key] = hit
    return hit


def guess_logs(snapshot: str | Path) -> Path | None:
    """Where a run keeps its ``blackhole_details`` folder, from one of its
    snapshots: a folder of that name beside the snapshot, in the folder that
    holds it (a ``snapdir``) or in the one above."""
    p = Path(snapshot)
    start = p if p.is_dir() else p.parent
    for folder in (start, start.parent, start.parent.parent):
        for name in ("blackhole_details", "blackhole_details/", "bh_details"):
            candidate = folder / name
            if candidate.is_dir():
                try:
                    source_files(candidate, sniff=False)
                except ValueError:
                    continue
                return candidate
    return None


def _key(source: Path) -> str:
    return hashlib.sha1(str(source.resolve()).encode()).hexdigest()[:20]


def _head_hash(path: Path, length: int) -> str:
    """The hash of the first ``length`` bytes: what a log that only grows never changes."""
    with open(path, "rb") as fh:
        return hashlib.sha1(fh.read(length)).hexdigest()


def _atomic_json(path: Path, value) -> None:
    # Process and thread: two readers saving the same summary must not share a temporary file.
    tmp = path.with_name(path.name + f".{os.getpid()}.{threading.get_ident()}.tmp")
    tmp.write_text(json.dumps(value))
    os.replace(tmp, path)


def _atomic_npy(path: Path, array: np.ndarray) -> None:
    tmp = path.with_name(path.name + f".{os.getpid()}.{threading.get_ident()}.tmp")
    with open(tmp, "wb") as fh:
        np.save(fh, array)
    os.replace(tmp, path)


# ── Reading one range of one file (runs in a worker) ─────────────────────────

def _rows_of(growth: list, counts: dict) -> np.ndarray:
    """The rows of the BHGROWTH lines ``growth``; a line that carries the tag
    but not the layout is counted, not guessed."""
    counts["tagged"] += len(growth)
    found = _GROWTH.findall(b"\n".join(growth)) if growth else []
    counts["rows"] += len(found)
    if not found:
        return np.empty(0, ROW)
    table = np.array(found, dtype="S48")
    values = table[:, 1:].astype(np.float64)
    out = np.empty(len(found), ROW)
    out["id"] = table[:, 0].astype(np.uint64)
    for column, name in enumerate(_GROUPS):
        out[name] = values[:, column]
    return out


def _other_lines(lines: list, file: int, seeds: list, swallows: list, counts: dict) -> None:
    """The seeding lines and the swallow lines among ``lines``."""
    for line in lines:
        if line.startswith(b"BHSEED"):
            m = _SEED.match(line)
            if m and b"DONE" in m.group(5):
                seeds.append((file, float(m.group(1)), float(m.group(2)), float(m.group(3)),
                              float(m.group(4))))
        elif line.startswith(b"SWALLOW"):
            if _REFUSED.search(line):
                counts["refused"] += 1
                continue
            done = _SWALLOW_DONE.search(line)
            if done:
                swallows.append((file, float(done.group(1)), int(done.group(2)),
                                 int(done.group(3))))


def _summaries(rows: np.ndarray, shard: int, file: int):
    """Segments and mass events of one shard of rows in ``_time_ordered`` order (id first).

    A row repeated exactly (a step logged twice) is left out of what is read between two
    rows (the last step, the mass jumps): it would make a zero step. The segment still
    counts it, as the shard holds it."""
    ids_all = rows["id"]
    edge = np.flatnonzero(ids_all[1:] != ids_all[:-1]) + 1
    all_start = np.concatenate(([0], edge))
    all_stop = np.concatenate((edge, [len(rows)]))
    if len(rows) > 1:
        rows = rows[~_same_as_previous(rows)]
    ids = rows["id"]
    edge = np.flatnonzero(ids[1:] != ids[:-1]) + 1
    start = np.concatenate(([0], edge))
    stop = np.concatenate((edge, [len(rows)]))
    seg = np.empty(len(start), SEGMENT)
    seg["id"], seg["file"], seg["shard"] = ids[start], file, shard
    seg["start"], seg["count"] = all_start, all_stop - all_start
    first, last = rows[start], rows[stop - 1]
    seg["t_first"], seg["t_last"] = first["time"], last["time"]
    seg["mbh_first"], seg["mnow_last"] = first["mbh"], last["mnow"]
    seg["mnow_first"], seg["mbh_last"] = first["mnow"], last["mbh"]
    seg["mbh_max"] = np.maximum.reduceat(rows["mbh"], start)
    # The last step in the units of the time column (the ``dt`` the line prints
    # is the code's time step, not a difference of scale factors).
    seg["step_last"] = np.where(stop - start > 1, last["time"] - rows["time"][np.maximum(stop - 2, 0)],
                                np.nan)
    for axis in "xyz":
        seg[axis + "_first"], seg[axis + "_last"] = first[axis], last[axis]
    # Mass that did not come from accretion: this step's mass above the last one's Mnow.
    same = ids[1:] == ids[:-1]
    jump = rows["mbh"][1:] - rows["mnow"][:-1]
    gap = rows["time"][1:] - rows["time"][:-1]
    keep = (same & np.isfinite(jump) & (jump > EVENT_REL * np.abs(rows["mnow"][:-1]))
            & (gap <= EVENT_MAX_GAP * rows["time"][1:]))
    at = np.flatnonzero(keep)
    events = np.empty(len(at), EVENT)
    events["id"], events["file"] = ids[at], file
    events["t_prev"], events["t_next"] = rows["time"][at], rows["time"][at + 1]
    events["jump"], events["mnow_prev"] = jump[at], rows["mnow"][at]
    for axis in "xyz":
        events[axis] = rows[axis][at + 1]
    return seg, events


def scan_range(job: dict) -> dict:
    """Read the lines of ``job["path"]`` that start in [``begin``, ``end``)
    (the last of the file when ``end`` is None), write the shards under
    ``job["shards"]`` and return what the parent needs: the small tables, the
    counts, the byte the last complete line ended at.

    Top-level and picklable: it runs in a spawned worker."""
    path, begin, end = job["path"], job["begin"], job["end"]
    file, tag = job["file"], job["tag"]
    counts = {"tagged": 0, "rows": 0, "refused": 0}
    seeds: list = []
    swallows: list = []
    parts: list[np.ndarray] = []
    held = 0
    names: list[str] = []
    segs: list[np.ndarray] = []
    events: list[np.ndarray] = []

    def flush() -> None:
        nonlocal parts, held
        if not held:
            return
        rows = np.concatenate(parts)
        rows = _time_ordered(rows)
        name = f"{tag}-{len(names):03d}.npy"
        Path(job["shards"]).mkdir(parents=True, exist_ok=True)
        _atomic_npy(Path(job["shards"]) / name, rows)
        seg, ev = _summaries(rows, len(names), file)
        names.append(name)
        segs.append(seg)
        events.append(ev)
        parts, held = [], 0

    nothing = False   # the range lies inside the unfinished last line: it has no line of its own
    with open(path, "rb") as fh:
        position = begin
        fh.seek(begin)
        if begin > 0 and not job.get("aligned", False):
            # A range starts at the first line that starts inside it: when the
            # byte before is no newline, the line it opens is the previous
            # range's (which reads past its own end to finish it).
            fh.seek(begin - 1)
            if fh.read(1) != b"\n":
                skipped = fh.readline()
                position = begin + len(skipped)
                # No newline before the end of the file: that line is not finished, and it
                # is the previous range's to leave for the next look.
                nothing = not skipped.endswith(b"\n")
        fh.seek(position)
        carry = b""
        base = position            # absolute offset of data[0]
        consumed = position
        while True:
            chunk = fh.read(BLOCK_BYTES)
            data = carry + chunk
            cut = data.rfind(b"\n") + 1   # complete lines
            done = not chunk
            if end is not None and end - base < len(data):
                # Lines that start at or after ``end`` are the next range's.
                room = end - base
                if room <= 0:
                    cut, done = 0, True
                else:
                    stop = data.find(b"\n", room - 1)
                    if stop >= 0:
                        cut, done = stop + 1, True
            body = data[:cut]
            if body:
                lines = body.split(b"\n")
                got = _rows_of([ln for ln in lines if ln.startswith(b"BHGROWTH")], counts)
                if len(got):
                    parts.append(got)
                    held += len(got)
                _other_lines(lines, file, seeds, swallows, counts)
                if held >= SHARD_ROWS:
                    flush()
            consumed = base + cut
            carry, base = data[cut:], base + cut
            if done:
                break
    flush()
    return {
        "file": file, "names": names, "consumed": None if nothing else consumed,
        "counts": counts,
        "segments": np.concatenate(segs) if segs else np.empty(0, SEGMENT),
        "events": np.concatenate(events) if events else np.empty(0, EVENT),
        "seeds": np.array(seeds, SEED) if seeds else np.empty(0, SEED),
        "swallows": np.array(swallows, SWALLOW) if swallows else np.empty(0, SWALLOW),
    }


# ── Building the index ───────────────────────────────────────────────────────

class Cancelled(Exception):
    """The caller asked to stop; nothing of this pass is kept."""


_PROCESS_LOCKS: dict[str, threading.Lock] = {}
_PROCESS_LOCKS_GUARD = threading.Lock()


class _locked:
    """One build of an index at a time, across threads and processes."""

    def __init__(self, root: Path):
        self.root = root
        with _PROCESS_LOCKS_GUARD:
            self.thread_lock = _PROCESS_LOCKS.setdefault(str(root), threading.Lock())
        self.handle = None

    def __enter__(self):
        self.thread_lock.acquire()
        try:
            if fcntl is not None:
                # The folder may have just been discarded: a build makes it again.
                self.root.mkdir(parents=True, exist_ok=True)
                self.handle = open(self.root / ".lock", "w")
                fcntl.flock(self.handle, fcntl.LOCK_EX)
        except BaseException:
            # A thread lock kept after a failed open would block every later build.
            if self.handle is not None:
                self.handle.close()
                self.handle = None
            self.thread_lock.release()
            raise
        return self

    def __exit__(self, *exc):
        try:
            if self.handle is not None:
                fcntl.flock(self.handle, fcntl.LOCK_UN)
                self.handle.close()
                self.handle = None
        finally:
            self.thread_lock.release()


#: What one reading process may hold: a block, its parsed rows and a shard being filled.
WORKER_BYTES = 512 * 1024 * 1024


def default_workers() -> int:
    """``VISIVO_BH_WORKERS``, else the CPUs this process may use (the job's
    under SLURM), at most 32 and at most what the memory still available
    holds at :data:`WORKER_BYTES` each: the cost is reading text, so past the
    point where the file system is the limit more processes only add parsing."""
    explicit = os.environ.get("VISIVO_BH_WORKERS", "").strip()
    if explicit.isdigit() and int(explicit) > 0:
        return int(explicit)
    try:
        cpus = len(os.sched_getaffinity(0))
    except AttributeError:   # macOS, Windows
        cpus = os.cpu_count() or 1
    from .node_status import available_memory_bytes  # noqa: PLC0415
    room = available_memory_bytes()
    fits = int(room // WORKER_BYTES) if room else cpus
    return max(1, min(32, cpus, fits))


def _worker_init() -> None:   # pragma: no cover - runs in a spawned worker
    from .exit_with_parent import install  # noqa: PLC0415
    install()


def _empty_tables() -> dict[str, np.ndarray]:
    return {"segments": np.empty(0, SEGMENT), "events": np.empty(0, EVENT),
            "seeds": np.empty(0, SEED), "swallows": np.empty(0, SWALLOW)}


def _intact(root: Path, manifest: dict) -> bool:
    """Whether the tables the manifest names can be opened (their headers and lengths are
    read, no more): an index with one missing or cut short is no index."""
    names = _TABLE_NAMES + (("groups",) if manifest.get("grouped") is not None else ())
    for name in names:
        try:
            np.load(root / f"{name}.{manifest['tables']}.npy", mmap_mode="r")
        except (OSError, ValueError, EOFError, KeyError):
            return False
    # The group files: each at least as long as the rows it holds (a stat, sixteen at a time).
    wanted = [(n, r) for n, r in zip(manifest.get("grouped") or [],
                                     manifest.get("grouped_rows") or []) if n]
    try:
        found = stat_files([root / "grouped" / n for n, _ in wanted])
    except OSError:
        return False
    return all(st.st_size >= r * ROW.itemsize for st, (_, r) in zip(found, wanted))


def _read_manifest(root: Path) -> dict | None:
    """The manifest of a finished index, None for none (or for a cache of another format)."""
    try:
        manifest = json.loads((root / "manifest.json").read_text())
    except (OSError, ValueError):
        return None
    if not isinstance(manifest, dict) or manifest.get("version") != VERSION:
        return None
    return manifest


def _read_state(root: Path):
    """The manifest and every table of a finished index, None for none (or for a cache of
    another format). Only a pass that changes the index needs the tables in memory: a reader
    uses :class:`_LazyTables` and the summary instead.

    Read without the build lock: a build that publishes between the manifest
    and the tables removes the tables this manifest names, so a missing file
    is read once more from the manifest that replaced it."""
    for attempt in (0, 1):
        try:
            manifest = json.loads((root / "manifest.json").read_text())
            if manifest.get("version") != VERSION:
                return None
            # The tables of the generation the manifest names: a pass that died after
            # writing its own tables and before its manifest leaves these as they were.
            generation = manifest["tables"]
            tables = {name: np.load(root / f"{name}.{generation}.npy")
                      for name in _empty_tables()}
        except FileNotFoundError:
            if attempt:
                return None
            continue
        except (OSError, ValueError):
            return None
        return manifest, tables
    return None


class _LazyTables(Mapping):
    """The tables of one generation, each read the first time it is asked for: a listing
    needs none of them (the summary has what it shows), a history only the segments of one
    black hole, and the events (tens of millions of rows on a full run) are read only by a
    merger search with other settings than the saved ones."""

    def __init__(self, root: Path, generation: int):
        self.root, self.generation = root, generation
        self._loaded: dict[str, np.ndarray] = {}
        self._mapped: dict[str, np.ndarray] = {}

    def _path(self, name: str) -> Path:
        return self.root / f"{name}.{self.generation}.npy"

    def __getitem__(self, name: str) -> np.ndarray:
        if name not in _TABLE_NAMES and name != "groups":
            raise KeyError(name)
        if name not in self._loaded:
            try:
                self._loaded[name] = np.load(self._path(name))
            except FileNotFoundError:
                raise ValueError("The index was rebuilt while this was read: ask again.") from None
        return self._loaded[name]

    def mapped(self, name: str) -> np.ndarray:
        """The table memory-mapped: only the pages a slice touches are read."""
        if name in self._loaded:
            return self._loaded[name]
        if name not in self._mapped:
            try:
                self._mapped[name] = np.load(self._path(name), mmap_mode="r")
            except FileNotFoundError:
                raise ValueError("The index was rebuilt while this was read: ask again.") from None
        return self._mapped[name]

    def __iter__(self):
        return iter(_TABLE_NAMES)

    def __len__(self):
        return len(_TABLE_NAMES)


_TABLE_NAMES = tuple(_empty_tables())


def _ranges(start: int, size: int) -> list[tuple[int, int | None]]:
    """[begin, end) pieces of the bytes [start, size) of a file; the last is
    open-ended, so what the file gains meanwhile is read too."""
    edges = list(range(start, size, RANGE_BYTES))
    return [(b, e) for b, e in zip(edges, edges[1:] + [None])] or [(start, None)]


#: Threads that stat the task files of a folder at once: a stat is a round trip to the
#: metadata (and, for the size, the storage) servers of a parallel file system, so thousands
#: of them one after the other take minutes where sixteen at a time take a fraction of that.
STAT_THREADS = 16


def stat_files(paths: list[Path]) -> list[os.stat_result]:
    """``os.stat`` of each path, in order, concurrently when there are many."""
    if len(paths) < 2 * STAT_THREADS:
        return [p.stat() for p in paths]
    with ThreadPoolExecutor(STAT_THREADS) as pool:
        return list(pool.map(os.stat, paths))


def _same_inode(rec: dict, st: os.stat_result) -> bool:
    """Whether the file is the one that was read: the inode and the change time, when the
    record has them (an index made before they were kept is trusted on size and time)."""
    return (rec.get("ino", st.st_ino) == st.st_ino
            and rec.get("ctime_ns", st.st_ctime_ns) == st.st_ctime_ns)


def _plan(files: list[Path], manifest: dict, refreshed: list | None = None):
    """What to read: (jobs' file records, the files to drop). A file touched or moved with
    its head as it was keeps its record, with the new inode and change time (said in
    ``refreshed``): its head is then not read again at every look."""
    known = {rec["name"]: rec for rec in manifest["files"]}
    todo, rebuilt = [], []
    seen = set()
    for path, st in zip(files, stat_files(files)):
        seen.add(path.name)
        rec = known.get(path.name)
        same = (rec is not None and st.st_size == rec["size"] and st.st_mtime_ns == rec["mtime_ns"]
                and st.st_size >= rec["offset"])
        if same and _same_inode(rec, st):
            continue                        # unchanged: not even opened (a cold open is slow)
        if rec is not None and (st.st_size < rec["offset"]
                                or _head_hash(path, rec["head_len"]) != rec["head"]):
            rebuilt.append(rec["id"])      # rewritten: read again from the start
            rec = None
        elif same:
            # replaced or touched with its size and time kept, and its head as it was
            rec["ino"], rec["ctime_ns"] = st.st_ino, st.st_ctime_ns
            if refreshed is not None:
                refreshed.append(rec["name"])
            continue
        if rec is None:
            rec = {"name": path.name, "id": manifest["next_file"], "size": -1, "mtime_ns": 0,
                   "head": "", "head_len": 0, "offset": 0, "rows": 0, "tagged": 0, "refused": 0}
            manifest["next_file"] += 1
            manifest["files"] = [r for r in manifest["files"] if r["name"] != path.name] + [rec]
        todo.append((path, rec, st))
    gone = [r["id"] for r in manifest["files"] if r["name"] not in seen]
    manifest["files"] = [r for r in manifest["files"] if r["name"] in seen]
    return todo, rebuilt + gone


def build_index(source: str | Path, *, workers: int | None = None,
                progress: Callable[[float, str | None], None] | None = None,
                stop: threading.Event | None = None) -> "Index":
    """Make (or bring up to date) the index of ``source`` and return it.

    Reads only what is new: every task file whose size or time changed, from
    the end of its last complete line. Parallel over the byte ranges of the
    files in ``workers`` processes (default :func:`default_workers`); with one
    range or one worker it runs here. ``progress(fraction, note)`` is called
    as ranges finish; ``stop`` (a threading.Event) ends it between ranges with
    :class:`Cancelled`, keeping the previous index."""
    src = Path(source)
    files = source_files(src)
    root = cache_root() / _key(src)
    root.mkdir(parents=True, exist_ok=True)
    started = time.perf_counter()
    with _locked(root):
        # The manifest alone decides whether anything changed: the tables (tens of millions of
        # events on a full run) are read only for a pass that has something to fold in.
        manifest = _read_manifest(root)
        if manifest is not None and not _intact(root, manifest):
            manifest = None      # a table is gone or cut short: read the logs again
        had_index = manifest is not None
        if manifest is None:
            manifest = {"version": VERSION, "source": str(src.resolve()),
                        "generation": _generation_floor(root), "tables": 0,
                        "shards": [], "files": [], "next_file": 0}
        published = manifest["generation"]
        manifest["generation"] += 1
        refreshed: list[str] = []
        todo, dropped = _plan(files, manifest, refreshed)
        jobs = []
        for path, rec, st in todo:
            for k, (begin, end) in enumerate(_ranges(rec["offset"], st.st_size)):
                jobs.append({
                    "path": str(path), "begin": begin, "end": end, "file": rec["id"],
                    "aligned": begin == rec["offset"],
                    "tag": f"{manifest['generation']:04d}-{rec['id']:05d}-{k:04d}",
                    "shards": str(root / "shards"), "weight": (st.st_size if end is None
                                                                else end) - begin})
        if not jobs and not dropped:
            # Nothing changed since the last look: the index on disk stays as it is.
            if progress is not None:
                progress(1.0, f"The index of {len(files)} files is up to date")
            if refreshed:
                # Same generation, same tables: only what is known of the files changes.
                manifest["generation"] = published
                _atomic_json(root / "manifest.json", manifest)
            return _warmed(load_index(src))
        # The build lock is held, so nobody publishes another generation under this one.
        tables = ({name: np.load(root / f"{name}.{manifest['tables']}.npy")
                   for name in _empty_tables()} if had_index else _empty_tables())
        total = float(sum(j["weight"] for j in jobs)) or 1.0
        results: list = []
        written: list[str] = []
        old_groups = None
        if had_index and manifest.get("grouped") is not None:
            old_groups = np.load(root / f"groups.{manifest['tables']}.npy")
        try:
            results = _run_jobs(jobs, workers or default_workers(), progress, stop, total)
            if stop is not None and stop.is_set():
                raise Cancelled("Cancelled before the index was written.")
            dirty = _commit(root, manifest, tables, todo, dropped, jobs, results)
            written = _regroup(root, manifest, tables["segments"], dirty, old_groups,
                               workers or default_workers(), progress, stop)
            manifest["indexed_seconds"] = time.perf_counter() - started
            _atomic_json(root / "manifest.json", manifest)
        except BaseException:
            _forget_shards(root, [r for r in results if r is not None])
            for name in written:
                _unlink(root / "grouped" / name)
            raise
        # Only now what the earlier manifest named is reclaimed: the tables of the earlier
        # generations, the shards of rewritten or removed files, and what a pass that died left.
        for old in root.glob("*.npy"):
            if not old.name.endswith(f".{manifest['tables']}.npy"):
                _unlink(old)
        named = {n for n in manifest["shards"] if n}
        if (root / "shards").is_dir():
            for f in (root / "shards").iterdir():
                if f.suffix == ".npy" and f.name not in named:
                    _unlink(f)
        named_groups = {n for n in manifest.get("grouped") or [] if n}
        if (root / "grouped").is_dir():
            for f in (root / "grouped").iterdir():
                if f.suffix == ".npy" and f.name not in named_groups:
                    _unlink(f)
        for old in root.glob("summary.*.json"):
            if old.name != f"summary.{manifest['tables']}.json":
                _unlink(old)
        if progress is not None:
            # Short of 1: the caller owns the end of the bar (the listing that follows).
            progress(0.999, "Listing the black holes and matching the mergers "
                            "(saved with the index)")
        # Under the lock: a later build must not remove these tables before they are summarised.
        return _warmed(load_index(src))


def _warmed(index: "Index | None") -> "Index | None":
    """``index`` with its summary made and saved (a no-op when it already is), so that the
    pass that built the index pays for it, once, and every listing after it does not."""
    if index is not None:
        index.warm()
    return index


def _unlink(path: Path) -> None:
    try:
        path.unlink()
    except OSError:
        pass


def _forget_shards(root: Path, results: list[dict]) -> None:
    """Delete the shards a pass wrote that no manifest names: it was cancelled or failed."""
    for result in results:
        for name in result["names"]:
            try:
                (root / "shards" / name).unlink()
            except OSError:
                pass


def group_bucket(job: dict) -> dict:
    """Gather the rows of some black holes from the shards into one group file, each black
    hole's rows together in time order (as :meth:`Index.rows` orders them), repeated steps
    dropped. ``job["segments"]`` are the segments of those black holes, sorted by id.

    Top-level and picklable: it runs in a spawned worker. Memory: one array of the rows of the
    bucket, and the copy of one black hole being ordered."""
    seg = job["segments"]
    ids, first = np.unique(seg["id"], return_index=True)
    sizes = np.add.reduceat(seg["count"], first)
    base = np.cumsum(sizes) - sizes
    out = np.empty(int(sizes.sum()), ROW)
    # Where each segment lands: after the segments of the same id that come before it.
    owner = np.searchsorted(ids, seg["id"])
    before = np.cumsum(seg["count"]) - seg["count"]
    place = base[owner] + before - before[first][owner]
    by_shard: dict[int, list[int]] = {}
    for i, sh in enumerate(seg["shard"]):
        by_shard.setdefault(int(sh), []).append(i)
    shards = Path(job["shards"])

    def read(item):
        sh, members = item
        try:
            data = np.load(shards / job["names"][sh], mmap_mode="r")
        except FileNotFoundError:
            raise ValueError("The index was rebuilt while this was read: ask again.") from None
        for i in members:
            a, n, at = int(seg["start"][i]), int(seg["count"][i]), int(place[i])
            out[at:at + n] = data[a:a + n]
        del data

    items = sorted(by_shard.items())
    if len(items) < 2:
        for item in items:
            read(item)
    else:
        with ThreadPoolExecutor(GROUP_READERS) as pool:
            list(pool.map(read, items))
    table = np.zeros(len(ids), GROUP)
    table["id"] = ids
    write = 0
    for k in range(len(ids)):
        a = int(base[k])
        rows = _time_ordered(out[a:a + int(sizes[k])])
        same = _same_as_previous(rows) if len(rows) > 1 else np.zeros(len(rows), bool)
        kept = rows[~same] if same.any() else rows
        out[write:write + len(kept)] = kept        # never past what was read: write <= a
        table["offset"][k], table["count"][k] = write, len(kept)
        table["repeated"][k] = int(same.sum())
        write += len(kept)
    _atomic_npy(Path(job["out"]) / job["name"], out[:write])
    return {"name": job["name"], "rows": write, "table": table}


def _regroup(root: Path, manifest: dict, segments: np.ndarray, dirty: np.ndarray,
             old: np.ndarray | None, workers: int, progress, stop) -> list[str]:
    """Write the group files and the ``groups`` table of this generation; returns the names
    of the files written (to remove if the pass fails). Sets ``manifest["grouped"]``.

    Incremental: black holes whose segments did not change (``dirty`` lists those that did:
    new rows, or rows of a file that was rewritten or removed) keep their place in the group
    files of earlier passes; the dirty ones are gathered again into new files. A file that no
    black hole refers to is dropped from the manifest and deleted once it is published. When
    most black holes are dirty, or under half of what the files hold is still in use,
    everything is grouped again, so the space does not grow with the number of passes."""
    ids = np.unique(segments["id"])
    first = np.searchsorted(segments["id"], ids, side="left")
    last = np.searchsorted(segments["id"], ids, side="right")
    rows = (np.add.reduceat(segments["count"], first) if len(segments)
            else np.empty(0, "<i8"))
    files = list(manifest.get("grouped") or [])
    sizes = list(manifest.get("grouped_rows") or [])
    keep = np.zeros(len(ids), bool)
    if old is not None and len(old) and files:
        at = np.minimum(np.searchsorted(old["id"], ids), len(old) - 1)
        have = (old["id"][at] == ids) & ~np.isin(ids, dirty)
        live = int(old["count"][at[have]].sum())
        if have.sum() >= 0.5 * len(ids) and live >= 0.5 * max(1, sum(sizes)):
            keep = have
    if not keep.any():
        files, sizes = [], []
    # Buckets of consecutive black holes of at most GROUP_ROWS rows (one alone with more).
    buckets, current, held = [], [], 0
    for k in np.flatnonzero(~keep):
        if current and held + int(rows[k]) > GROUP_ROWS:
            buckets.append(current)
            current, held = [], 0
        current.append(int(k))
        held += int(rows[k])
    if current:
        buckets.append(current)
    gen = manifest["generation"]
    out_dir = root / "grouped"
    out_dir.mkdir(parents=True, exist_ok=True)
    jobs = []
    for b, members in enumerate(buckets):
        members = np.array(members)
        lens = (last - first)[members]
        index = (np.repeat(first[members] - (np.cumsum(lens) - lens), lens)
                 + np.arange(int(lens.sum())))
        seg = segments[index]
        used = np.unique(seg["shard"])
        jobs.append({"segments": seg, "shards": str(root / "shards"), "out": str(out_dir),
                     "names": {int(i): manifest["shards"][int(i)] for i in used},
                     "name": f"g{gen:04d}-{b:05d}.npy", "weight": int(rows[members].sum())})
    written = [j["name"] for j in jobs]
    try:
        results = _run_jobs(
            jobs, workers, None if progress is None else
            (lambda f, note=None: progress(0.98 + 0.0189 * f, note)),
            stop, float(sum(j["weight"] for j in jobs)) or 1.0,
            func=group_bucket, what="groups of black-hole rows written", ceiling=1.0)
        if stop is not None and stop.is_set():
            raise Cancelled("Cancelled before the index was written.")
        tables = [old[np.isin(old["id"], ids[keep])]] if keep.any() else []
        for result in results:
            table = result["table"].copy()
            table["file"] = len(files)
            files.append(result["name"])
            sizes.append(int(result["rows"]))
            tables.append(table)
        groups = np.concatenate(tables) if tables else np.empty(0, GROUP)
        groups = groups[np.argsort(groups["id"], kind="stable")]
        live_files = set(np.unique(groups["file"]).tolist())
        for i in range(len(files)):
            if i not in live_files:
                files[i], sizes[i] = "", 0     # nobody refers to it: it goes once the manifest is out
        _atomic_npy(root / f"groups.{manifest['tables']}.npy", groups)
    except BaseException:
        for name in written:
            _unlink(out_dir / name)
        raise
    manifest["grouped"], manifest["grouped_rows"] = files, sizes
    return written


def _run_jobs(jobs: list[dict], workers: int, progress, stop, total: float, *,
              func=None, what: str = "parts of the logs read", ceiling: float = 0.98) -> list[dict]:
    func = func or scan_range
    results: list[dict | None] = [None] * len(jobs)
    done_bytes = 0.0

    def finished(i: int, result: dict) -> None:
        nonlocal done_bytes
        results[i] = result
        done_bytes += jobs[i]["weight"]
        if progress is not None:
            progress(min(ceiling, done_bytes / total),
                     f"{sum(r is not None for r in results)} of {len(jobs)} {what}")

    if len(jobs) <= 1 or workers <= 1:
        for i, job in enumerate(jobs):
            if stop is not None and stop.is_set():
                break
            finished(i, func(job))
        return results
    import multiprocessing  # noqa: PLC0415
    pool = ProcessPoolExecutor(max_workers=min(workers, len(jobs)),
                               mp_context=multiprocessing.get_context("spawn"),
                               initializer=_worker_init)
    try:
        pending = {}
        queue = iter(enumerate(jobs))
        while True:
            while len(pending) < 2 * min(workers, len(jobs)) and not (stop and stop.is_set()):
                item = next(queue, None)
                if item is None:
                    break
                pending[pool.submit(func, item[1])] = item[0]
            if not pending:
                break
            finished_now, _ = wait(pending, timeout=0.5, return_when=FIRST_COMPLETED)
            for future in finished_now:
                finished(pending.pop(future), future.result())
            if stop is not None and stop.is_set() and not finished_now and pending:
                break
    finally:
        pool.shutdown(wait=True, cancel_futures=True)
    return results


def _commit(root: Path, manifest: dict, tables: dict, todo, dropped: list[int], jobs, results):
    """Fold the results into the tables, write them, then the manifest last."""
    drop = set(dropped)
    stale_shards: set[int] = set()
    dirty = [np.unique(tables["segments"]["id"][np.isin(tables["segments"]["file"], list(drop))])
             if drop and len(tables["segments"]) else np.empty(0, "<u8")]
    for name, table in tables.items():
        if name == "segments" and len(table):
            stale_shards |= set(np.unique(table["shard"][np.isin(table["file"], list(drop))])
                                .tolist())
        tables[name] = table[~np.isin(table["file"], list(drop))] if len(table) else table
    shards = manifest["shards"]
    parts = {name: [tables[name]] for name in tables}
    by_file = {}
    for job, result in zip(jobs, results):
        base = len(shards)
        shards.extend(result["names"])
        seg = result["segments"].copy()
        seg["shard"] += base
        parts["segments"].append(seg)
        dirty.append(np.unique(seg["id"]))
        for name in ("events", "seeds", "swallows"):
            parts[name].append(result[name])
        by_file.setdefault(job["file"], []).append((job, result))
    for name in tables:
        merged = np.concatenate(parts[name])
        if name == "segments":
            merged = merged[np.lexsort((merged["mnow_first"], merged["mbh_first"],
                                        merged["t_first"], merged["id"]))]
        tables[name] = merged
        _atomic_npy(root / f"{name}.{manifest['generation']}.npy", merged)
    manifest["tables"] = manifest["generation"]
    for path, rec, st in todo:
        group = by_file.get(rec["id"], [])
        for job, result in group:
            rec["rows"] += result["counts"]["rows"]
            rec["tagged"] += result["counts"]["tagged"]
            rec["refused"] += result["counts"]["refused"]
        ends = [res["consumed"] for _, res in group if res["consumed"] is not None]
        if ends:
            rec["offset"] = max(ends)
        rec["size"], rec["mtime_ns"] = st.st_size, st.st_mtime_ns
        rec["ino"], rec["ctime_ns"] = st.st_ino, st.st_ctime_ns
        # The bytes already read stay as they are; their start says it is the same file.
        rec["head_len"] = min(4096, rec["offset"])
        rec["head"] = _head_hash(path, rec["head_len"])
    for i in stale_shards:
        if 0 <= i < len(shards):
            shards[i] = ""   # no longer named; the file goes once the manifest is published
    return np.unique(np.concatenate(dirty))


#: The folder of an index keeps these two across a discard: the lock file, which a
#: process waiting on it has open, and the last generation, so that what is built
#: next never reuses the file names of what was discarded (a reader that still holds
#: the earlier manifest or an earlier Index would otherwise find other data under them).
_KEPT = (".lock", ".generation")


def _generation_floor(root: Path) -> int:
    """The highest generation this folder has ever had."""
    best = 0
    try:
        best = int((root / ".generation").read_text().strip())
    except (OSError, ValueError):
        pass
    try:
        best = max(best, int(json.loads((root / "manifest.json").read_text())["generation"]))
    except (OSError, ValueError, KeyError, TypeError):
        pass
    return best


def discard_index(source: str | Path) -> bool:
    """Delete the cache of ``source``'s index; whether there was one."""
    import shutil  # noqa: PLC0415
    root = cache_root() / _key(Path(source))
    if not root.is_dir():
        with _PROCESS_LOCKS_GUARD:
            _LOADED.pop(str(root), None)
        return False
    with _locked(root):   # not under a build that is writing there
        had = (root / "manifest.json").exists()
        # Written first: if it cannot be, nothing is deleted and the caller hears of it.
        _atomic_json(root / ".generation", _generation_floor(root))
        for entry in list(root.iterdir()):
            if entry.name in _KEPT:
                continue
            if entry.is_dir():
                shutil.rmtree(entry, ignore_errors=True)
            else:
                _unlink(entry)
        with _PROCESS_LOCKS_GUARD:
            _LOADED.pop(str(root), None)
    return had


# ── Reading it ───────────────────────────────────────────────────────────────

_LOADED: dict[str, tuple[tuple, "Index"]] = {}


def _generation_of(root: Path) -> tuple | None:
    """What names the published index: its generation (and when it was made, so
    a folder discarded and built again by another process is another one)."""
    try:
        manifest = json.loads((root / "manifest.json").read_text())
        return manifest["generation"], manifest.get("indexed_seconds")
    except (OSError, ValueError, KeyError):
        return None


def load_index(source: str | Path) -> "Index | None":
    """The finished index of ``source``, None when there is none."""
    src = Path(source)
    root = cache_root() / _key(src)
    stamp = _generation_of(root)
    if stamp is None:
        return None
    with _PROCESS_LOCKS_GUARD:
        hit = _LOADED.get(str(root))
    if hit and hit[0] == stamp:
        return hit[1]
    manifest = _read_manifest(root)
    if manifest is None or not _intact(root, manifest):
        return None
    # Keyed on the manifest the Index was made with, which may be a later one.
    stamp = (manifest["generation"], manifest.get("indexed_seconds"))
    index = Index(src, root, manifest)
    with _PROCESS_LOCKS_GUARD:
        _LOADED[str(root)] = (stamp, index)
    return index


def _pad(*times: float) -> float:
    """A rounding allowance for the search bounds of the merger inference: a relative 1e-9
    of the times involved (the scale factor of a run, or the time of a non-cosmological one)."""
    return 1e-9 * sum(abs(t) for t in times)


# ── One black hole's rows, in time order ─────────────────────────────────────

#: The columns that order rows equal in id, time, mass and ``mnow``.
_ORDER_KEYS = ("id", "time", "mbh", "mnow")


def _rest_keys(rows: np.ndarray) -> tuple:
    """The remaining columns as ``np.lexsort`` keys (last is the most significant)."""
    return tuple(rows[n] for n in reversed(rows.dtype.names) if n not in _ORDER_KEYS)


def _equal_or_both_nan(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    eq = a == b
    if a.dtype.kind == "f":
        eq |= np.isnan(a) & np.isnan(b)
    return eq


def _run_tied(table: np.ndarray, at: np.ndarray, keys: tuple, step: int) -> np.ndarray:
    """For each position ``at`` of ``table``: whether its neighbour ``step`` (+1 or -1) away
    has the same ``keys``."""
    other = at + step
    ok = (other >= 0) & (other < len(table))
    other = np.clip(other, 0, len(table) - 1)
    tied = ok.copy()
    for name in keys:
        tied &= _equal_or_both_nan(table[name][at], table[name][other])
    return tied


def _tied_run(table: np.ndarray, at: int, keys: tuple, step: int) -> np.ndarray:
    """The positions from ``at`` stepping ``step`` while the neighbour has the same keys."""
    out = [at]
    while True:
        nxt = out[-1] + step
        if not 0 <= nxt < len(table) or not all(
                _equal_or_both_nan(table[name][nxt:nxt + 1], table[name][at:at + 1])[0]
                for name in keys):
            return np.array(out)
        out.append(nxt)


def _time_ordered(rows: np.ndarray) -> np.ndarray:
    """``rows`` sorted by id, time, mass, then ``mnow``, so that the mass never goes down
    within one printed time. The logs print the time with six digits: steps of two task files
    (the black hole moved between tasks) or short steps share one, and file order would then
    show a small spurious loss of mass. Rows equal in those four columns are put next to
    each other by the remaining columns, so that a repeated row is always adjacent. One
    order for the shards (so for the first and last row of a segment) and for a history."""
    keys = _ORDER_KEYS
    rows = rows[np.lexsort(tuple(rows[n] for n in reversed(keys)))]
    if len(rows) < 2:
        return rows
    tie = np.ones(len(rows) - 1, dtype=bool)
    for name in keys:
        a, b = rows[name][1:], rows[name][:-1]
        eq = a == b
        if a.dtype.kind == "f":
            eq |= np.isnan(a) & np.isnan(b)   # lexsort puts NaN last, all equal
        tie &= eq
    if not tie.any():
        return rows
    start = np.concatenate(([True], ~tie))
    group = np.cumsum(start)
    in_run = np.flatnonzero(np.concatenate(([False], tie)) | np.concatenate((tie, [False])))
    sub = rows[in_run]
    inner = np.lexsort(_rest_keys(sub) + (group[in_run],))
    rows[in_run] = sub[inner]
    return rows


def _same_as_previous(rows: np.ndarray) -> np.ndarray:
    """True for a row identical in every column to the one before it (a step logged twice:
    a run restarted from an earlier state). Time is printed with six digits, so two real
    short steps can share time, mass and rate: those differ in another column (``dt``, a
    position, the gas) and are kept. NaN equals NaN: an absent value is one value."""
    same = np.ones(len(rows) - 1, dtype=bool)
    for name in rows.dtype.names:
        a, b = rows[name][1:], rows[name][:-1]
        eq = a == b
        if a.dtype.kind == "f":
            eq |= np.isnan(a) & np.isnan(b)
        same &= eq
    return np.concatenate(([False], same))


#: One row per black hole; ``seg_lo:seg_hi`` is where its segments are in the segment table.
_BH = np.dtype([("id", "<u8"), ("n", "<i8"), ("segments", "<i4"), ("t_first", "<f8"),
                ("t_last", "<f8"), ("mbh_first", "<f8"), ("mnow_last", "<f8"),
                ("mbh_max", "<f8"), ("step_last", "<f8"),
                ("x_first", "<f8"), ("y_first", "<f8"), ("z_first", "<f8"),
                ("x_last", "<f8"), ("y_last", "<f8"), ("z_last", "<f8"),
                ("seg_lo", "<i8"), ("seg_hi", "<i8")])


#: Version of the answers saved in ``summary.<generation>.json`` (the mergers and the seed
#: matches). Raise it whenever ``_infer_mergers``, ``_seed_matches`` or the constants they
#: use change what they answer: a file of another format is not read, the answers are worked
#: out again and saved.
EXTRAS_FORMAT = 1

#: The settings of a listing (the ones the window sends): ``(max_separation, mass_tolerance)``.
DEFAULT_MERGER_KEY = (50.0, 0.2)


@dataclass
class Index:
    source: Path
    root: Path
    manifest: dict
    tables: Mapping | None = None
    _table: np.ndarray | None = field(default=None, repr=False)
    _events: np.ndarray | None = field(default=None, repr=False)
    _mergers: dict = field(default_factory=dict, repr=False)
    _extras: dict | None = field(default=None, repr=False)
    _extras_lock: threading.RLock = field(default_factory=threading.RLock, repr=False)

    def __post_init__(self):
        if self.tables is None:
            self.tables = _LazyTables(self.root, self.manifest["tables"])

    # The summary: what a listing shows, saved beside the tables of its generation, so that a
    # listing reads a few megabytes whatever the size of the index (the segments, the events
    # and the shards stay where they are until a history or another search needs them).
    def _summary_file(self, kind: str) -> Path | None:
        generation = self.manifest.get("tables")
        if generation is None or not self.root.is_dir():
            return None
        return self.root / f"summary.{generation}.{kind}"

    def _extra(self, name: str):
        """A saved answer of this generation (``mergers``, ``seeds``), None for none. A file
        of another :data:`EXTRAS_FORMAT` is ignored: what it holds was worked out by code that
        has changed since."""
        with self._extras_lock:
            if self._extras is None:
                self._extras = {}
                path = self._summary_file("json")
                if path is not None:
                    try:
                        loaded = json.loads(path.read_text())
                        if isinstance(loaded, dict) and loaded.get("format") == EXTRAS_FORMAT:
                            self._extras = loaded
                    except (OSError, ValueError):
                        pass
            return self._extras.get(name)

    def _save_extra(self, name: str, value) -> None:
        """Keep an answer with the index. Best effort: a cache that cannot be written (a
        read-only workspace) only costs the next process the work."""
        self._extra(name)    # what is there, read once
        with self._extras_lock:
            self._extras[name] = value
            self._extras["format"] = EXTRAS_FORMAT
            snapshot = dict(self._extras)    # written without the lock held, from a copy
        path = self._summary_file("json")
        if path is not None:
            try:
                _atomic_json(path, snapshot)
            except (OSError, TypeError, ValueError, RuntimeError):
                pass

    def warm(self) -> None:
        """Make and save the summary: the table of black holes, and the mergers and seeds
        with the default settings (the ones a listing asks for)."""
        self.bh_table()
        self.seed_matches()
        self.mergers()

    # What the logs hold.
    def totals(self) -> dict:
        files = self.manifest["files"]
        rows = sum(f["rows"] for f in files)
        tagged = sum(f["tagged"] for f in files)
        return {"files": len(files), "growth_rows": rows, "growth_lines_unparsed": tagged - rows,
                "swallow_refused": sum(f["refused"] for f in files),
                "seeds": int(len(self.tables["seeds"])),
                "swallow_completed": int(len(self.tables["swallows"])),
                "bytes": sum(f["size"] for f in files),
                "indexed_seconds": self.manifest.get("indexed_seconds")}

    def stale(self) -> bool:
        """Whether the files changed since the index was made (a run in progress)."""
        try:
            files = source_files(self.source)
            now = {p.name: st for p, st in zip(files, stat_files(files))}
        except (OSError, ValueError):
            return True
        recorded = {f["name"]: f for f in self.manifest["files"]}
        return (set(now) != set(recorded)
                or any(st.st_size != recorded[n]["size"] or st.st_mtime_ns != recorded[n]["mtime_ns"]
                       for n, st in now.items()))

    # One row per black hole.
    def bh_table(self) -> np.ndarray:
        if self._table is not None:
            return self._table
        path = self._summary_file("npy")
        if path is not None:
            try:
                saved = np.load(path)
                if saved.dtype == _BH:
                    self._table = saved
                    return saved
            except (OSError, ValueError, EOFError):
                pass
        self._table = self._make_bh_table()
        if path is not None:
            try:
                _atomic_npy(path, self._table)
            except OSError:
                pass
        return self._table

    def _make_bh_table(self) -> np.ndarray:
        seg = self.tables["segments"]   # sorted by (id, t_first)
        dt = _BH
        if not len(seg):
            return np.empty(0, dt)
        ids, start = np.unique(seg["id"], return_index=True)
        out = np.empty(len(ids), dt)
        out["id"] = ids
        out["seg_lo"], out["seg_hi"] = start, np.concatenate((start[1:], [len(seg)]))
        out["n"] = np.add.reduceat(seg["count"], start)
        out["segments"] = np.diff(np.concatenate((start, [len(seg)])))
        out["t_first"] = np.minimum.reduceat(seg["t_first"], start)
        out["mbh_max"] = np.maximum.reduceat(seg["mbh_max"], start)
        # The first row is the one of the segment that starts first, the last row the one of
        # the segment that ends last: in the order of ``_time_ordered``. The segment keeps
        # only time, mass and ``mnow``; segments equal in those are told apart by reading
        # their end rows (rare: two task files that print the same step).
        ends = np.concatenate((start[1:], [len(seg)])) - 1
        first_at = start.copy()
        for k in np.flatnonzero(_run_tied(seg, first_at, ("id", "t_first", "mbh_first",
                                                           "mnow_first"), 1)):
            run = _tied_run(seg, int(first_at[k]), ("id", "t_first", "mbh_first", "mnow_first"), 1)
            first_at[k] = self._extreme_segment(seg, run, last=False)
        order = np.lexsort((seg["mnow_last"], seg["mbh_last"], seg["t_last"], seg["id"]))
        keys = ("id", "t_last", "mbh_last", "mnow_last")
        last_at = order[ends].copy()
        ordered = seg[order]
        for k in np.flatnonzero(_run_tied(ordered, ends, keys, -1)):
            run = order[_tied_run(ordered, int(ends[k]), keys, -1)]
            last_at[k] = self._extreme_segment(seg, run, last=True)
        first, last = seg[first_at], seg[last_at]
        for axis in "xyz":
            out[axis + "_first"] = first[axis + "_first"]
        out["mbh_first"] = first["mbh_first"]
        out["t_last"], out["mnow_last"], out["step_last"] = (
            last["t_last"], last["mnow_last"], last["step_last"])
        for axis in "xyz":
            out[axis + "_last"] = last[axis + "_last"]
        return out

    def _extreme_segment(self, seg: np.ndarray, run: np.ndarray, *, last: bool) -> int:
        """Of the segments ``run`` (indices into ``seg``) that tie on id, time, mass and
        ``mnow`` at one end, the index of the one whose end row comes first (or last, with
        ``last``) in the order of the remaining columns."""
        shards = self.manifest["shards"]
        rows = []
        for i in run:
            s = seg[i]
            name = shards[int(s["shard"])]
            try:
                data = np.load(self.root / "shards" / name, mmap_mode="r") if name else None
            except FileNotFoundError:
                raise ValueError("The index was rebuilt while this was read: ask again.") from None
            if data is None:
                raise ValueError("The index was rebuilt while this was read: ask again.")
            at = int(s["start"]) + (int(s["count"]) - 1 if last else 0)
            rows.append(np.array(data[at:at + 1]))
            del data
        rows = np.concatenate(rows)
        order = np.lexsort(_rest_keys(rows))
        return int(run[order[-1] if last else order[0]])

    def _all_events(self) -> np.ndarray:
        """Mass jumps inside the shards, and between the segments of one id that
        follow each other (a black hole that changed task)."""
        if self._events is not None:
            return self._events
        seg = self.tables["segments"]
        extra = np.empty(0, EVENT)
        if len(seg) > 1:
            same = seg["id"][1:] == seg["id"][:-1]
            jump = seg["mbh_first"][1:] - seg["mnow_last"][:-1]
            gap = seg["t_first"][1:] - seg["t_last"][:-1]
            keep = (same & (gap >= 0) & np.isfinite(jump)
                    & (jump > EVENT_REL * np.abs(seg["mnow_last"][:-1]))
                    & (gap <= EVENT_MAX_GAP * seg["t_first"][1:]))
            at = np.flatnonzero(keep)
            extra = np.empty(len(at), EVENT)
            extra["id"], extra["file"] = seg["id"][at], seg["file"][at + 1]
            extra["t_prev"], extra["t_next"] = seg["t_last"][at], seg["t_first"][at + 1]
            extra["jump"], extra["mnow_prev"] = jump[at], seg["mnow_last"][at]
            for axis in "xyz":
                extra[axis] = seg[axis + "_first"][at + 1]
        events = np.concatenate((self.tables["events"], extra))
        self._events = events[np.argsort(events["t_next"], kind="stable")]
        return self._events

    # One black hole's rows.
    def rows(self, bh_id: int) -> tuple[np.ndarray, int]:
        """The rows of ``bh_id`` in time order, and how many repeated rows (the
        same step logged again: a run restarted from an earlier state) were
        dropped. Empty for an id the logs do not hold."""
        table = self.bh_table()
        at = int(np.searchsorted(table["id"], np.uint64(bh_id)))
        if at >= len(table) or int(table["id"][at]) != bh_id:
            return np.empty(0, ROW), 0
        grouped = self._grouped_rows(bh_id)
        if grouped is not None:
            return grouped
        # Only the segments of this black hole are read from the segment table (a mapped
        # file), then only their slices of the shards, a few at a time.
        segments = (self.tables.mapped("segments") if isinstance(self.tables, _LazyTables)
                    else self.tables["segments"])
        seg = np.array(segments[int(table["seg_lo"][at]):int(table["seg_hi"][at])])
        shards = self.manifest["shards"]

        def piece(s):
            name = shards[int(s["shard"])]
            if not name:
                return None
            try:
                data = np.load(self.root / "shards" / name, mmap_mode="r")
            except FileNotFoundError:
                raise ValueError("The index was rebuilt while this was read: ask again.") from None
            # Copied and released at once: a black hole spread over thousands of shards must
            # not hold thousands of mappings (and file descriptors) open.
            out = np.array(data[int(s["start"]):int(s["start"]) + int(s["count"])])
            del data
            return out

        if len(seg) < 2 * STAT_THREADS:
            found = [piece(s) for s in seg]
        else:   # a cold open of a shard is a round trip to the file system: many at a time
            with ThreadPoolExecutor(STAT_THREADS) as pool:
                found = list(pool.map(piece, seg))
        pieces = [p for p in found if p is not None]
        if not pieces:
            return np.empty(0, ROW), 0
        rows = _time_ordered(np.concatenate(pieces))
        if len(rows) > 1:
            same = _same_as_previous(rows)
            if same.any():
                return rows[~same], int(same.sum())
        return rows, 0

    def _grouped_rows(self, bh_id: int) -> tuple[np.ndarray, int] | None:
        """The rows from the group files: one read of one file, whatever the number of shards
        the black hole was spread over. None when the index has none (a table built by hand)."""
        files = self.manifest.get("grouped")
        if files is None:
            return None
        groups = self.tables["groups"]
        at = int(np.searchsorted(groups["id"], np.uint64(bh_id)))
        if at >= len(groups) or int(groups["id"][at]) != bh_id:
            return None
        g = groups[at]
        try:
            data = np.load(self.root / "grouped" / files[int(g["file"])], mmap_mode="r")
        except FileNotFoundError:
            raise ValueError("The index was rebuilt while this was read: ask again.") from None
        rows = np.array(data[int(g["offset"]):int(g["offset"]) + int(g["count"])])
        del data
        return rows, int(g["repeated"])

    # Where a black hole began, and where it ended.
    def seed_matches(self, max_distance: float = 20.0, window: float = 0.01) -> dict[int, dict]:
        """Black hole id -> the seeding line that made it. ``BHSEED`` has no id:
        a black hole whose first row is at the seed's time (within ``window`` of
        it, relative) and the nearest to its position, if that is within
        ``max_distance`` (code length units), is that seed's."""
        default = (max_distance, window) == (20.0, 0.01)
        saved = self._extra("seeds") if default else None
        if saved is not None:
            return {int(i): {"time": t, "distance": d} for i, t, d in saved}
        out = self._seed_matches(max_distance, window)
        if default:
            self._save_extra("seeds", [[i, m["time"], m["distance"]] for i, m in out.items()])
        return out

    def _seed_matches(self, max_distance: float, window: float) -> dict[int, dict]:
        seeds = self.tables["seeds"]
        table = self.bh_table()
        out: dict[int, dict] = {}
        if not len(seeds) or not len(table):
            return out
        position = np.stack([table["x_first"], table["y_first"], table["z_first"]], axis=1)
        for seed in seeds:
            t = seed["time"]
            near = np.flatnonzero((table["t_first"] >= t * (1 - 1e-6))
                                  & (table["t_first"] <= t * (1 + window)))
            if not len(near):
                continue
            d = np.linalg.norm(position[near] - np.array([seed["x"], seed["y"], seed["z"]]),
                               axis=1)
            best = int(np.argmin(d))
            if d[best] <= max_distance:
                out.setdefault(int(table["id"][near[best]]),
                               {"time": float(t), "distance": float(d[best])})
        return out

    # Where one ends.
    def mergers(self, *, max_separation: float = 50.0, mass_tolerance: float = 0.2) -> list[dict]:
        """The black holes that were absorbed by another, in time order.

        Worked out once per (``max_separation``, ``mass_tolerance``) for this
        index, which is replaced when the logs are read again; the caller gets
        its own copy.

        Inferred: an id whose last row is before the logs end (by more than three
        of its own steps) is a candidate, absorbed at the step of a black hole
        that jumped in mass (not by accretion: see ``EVENT_REL``) by what the
        candidate weighed, within ``mass_tolerance`` (relative), at no more than
        ``max_separation`` (code length units) from where the candidate was
        last logged. The best match (mass first, then distance) of each pair
        counts, each jump is used once. Completed ``SWALLOW`` lines, where the
        run has them, are records and come first."""
        key = (float(max_separation), float(mass_tolerance))
        found = self._mergers.get(key)
        if found is None:
            if len(self._mergers) >= 8:   # a few parameter sets, not one per request
                self._mergers.pop(next(iter(self._mergers)))
            saved = self._extra("mergers") if key == DEFAULT_MERGER_KEY else None
            found = self._mergers[key] = (saved if saved is not None
                                          else self._infer_mergers(max_separation, mass_tolerance))
            if saved is None and key == DEFAULT_MERGER_KEY:
                self._save_extra("mergers", found)
        return [dict(m) for m in found]

    def _infer_mergers(self, max_separation: float, mass_tolerance: float) -> list[dict]:
        table = self.bh_table()
        out: list[dict] = []
        known = set()
        by_id = {int(i): k for k, i in enumerate(table["id"])}
        for s in self.tables["swallows"]:
            a, b = int(s["absorbed"]), int(s["absorber"])
            k = by_id.get(a)
            out.append({"time": float(s["time"]), "absorbed": a, "absorber": b,
                        "absorbed_mass": float(table["mnow_last"][k]) if k is not None else None,
                        "mass_jump": None, "separation": None, "source": "swallow line"})
            known.add(a)
        if len(table):
            t_end = float(table["t_last"].max())
            step = np.nan_to_num(table["step_last"], nan=0.0)
            stopped = np.flatnonzero(table["t_last"] < t_end - STOPPED_STEPS * step - 1e-12)
            events = self._all_events()
            pairs = []
            # Contiguous copies: ``events["t_next"]`` is a strided view, which ``searchsorted``
            # copies at every call (a full pass over the events for each candidate: minutes
            # on a full run's tens of millions of events).
            t_next = np.ascontiguousarray(events["t_next"])
            jump = np.ascontiguousarray(events["jump"])
            reach = float(np.max(t_next - events["t_prev"])) if len(events) else 0.0
            by_jump = np.argsort(jump, kind="stable")   # event indices, smallest jump first
            jump_sorted = jump[by_jump]
            for k in stopped:
                if int(table["id"][k]) in known:
                    continue
                ta, ma = float(table["t_last"][k]), float(table["mnow_last"][k])
                if not (ma > 0 and math.isfinite(ma)):
                    continue
                slack = STOPPED_STEPS * float(step[k])
                # Two ways to the same events, the narrower one is taken: the steps around
                # the candidate's end (a fine time step puts a great many events there) or
                # the jumps of about its mass (gas swallowed is far lighter than a black
                # hole). The test below is the same either way.
                # Bounds a little wide (``_pad``): ``t - slack`` rounded up must not leave out
                # an event the exact test below accepts.
                pad = _pad(ta, slack, reach)
                t_lo = np.searchsorted(t_next, ta - slack - pad, side="left")
                t_hi = np.searchsorted(t_next, ta + slack + reach + pad, side="right")
                # An additive allowance of the mass: a tolerance near 1 puts the lower bound
                # near 0, where a relative one is no allowance at all.
                m_pad = 1e-9 * ma
                m_lo = np.searchsorted(jump_sorted, ma * (1 - mass_tolerance) - m_pad,
                                       side="left")
                m_hi = np.searchsorted(jump_sorted, ma * (1 + mass_tolerance) + m_pad,
                                       side="right")
                if m_hi - m_lo < t_hi - t_lo:
                    index = np.sort(by_jump[m_lo:m_hi])
                else:
                    index = np.arange(t_lo, t_hi)
                near = events[index]
                miss = np.abs(near["jump"] - ma) / ma
                ok = ((near["id"] != table["id"][k]) & (miss <= mass_tolerance)
                      & (near["t_prev"] - slack <= ta) & (ta <= near["t_next"] + slack))
                for j in np.flatnonzero(ok):
                    e = near[j]
                    sep = math.sqrt((table["x_last"][k] - e["x"]) ** 2
                                    + (table["y_last"][k] - e["y"]) ** 2
                                    + (table["z_last"][k] - e["z"]) ** 2)
                    if sep <= max_separation:
                        pairs.append((float(miss[j]), sep, int(k), int(index[j])))
            used_events, used_bh = set(), set()
            # The jump of a merger the log records is accounted for: it is not another's.
            for s in self.tables["swallows"]:
                k = by_id.get(int(s["absorbed"]))
                slack = STOPPED_STEPS * float(step[k]) if k is not None else 0.0
                pad = _pad(float(s["time"]), slack, reach)
                lo = np.searchsorted(t_next, s["time"] - slack - pad, side="left")
                hi = np.searchsorted(t_next, s["time"] + slack + reach + pad, side="right")
                near = events[lo:hi]
                hit = np.flatnonzero((near["id"] == s["absorber"])
                                     & (near["t_prev"] - slack <= s["time"])
                                     & (s["time"] <= near["t_next"] + slack))
                used_events.update(lo + int(j) for j in hit)
            for miss, sep, k, j in sorted(pairs):
                if k in used_bh or j in used_events:
                    continue
                used_bh.add(k)
                used_events.add(j)
                e = events[j]
                out.append({"time": float(table["t_last"][k]), "absorbed": int(table["id"][k]),
                            "absorber": int(e["id"]), "absorbed_mass": float(table["mnow_last"][k]),
                            "mass_jump": float(e["jump"]), "separation": float(sep),
                            "source": "inferred from a mass jump"})
        out.sort(key=lambda m: m["time"])
        return out


# ── Units ────────────────────────────────────────────────────────────────────

@dataclass(frozen=True)
class RunUnits:
    """What turns the logs' code units into the ones a plot shows."""
    comoving: bool
    hubble: float | None
    omega0: float | None
    omega_lambda: float | None
    mass_factor: float
    mass_unit: str
    rate_factor: float
    length_factor: float
    length_unit: str
    time_gyr_factor: float | None
    clock: object | None
    source: str
    notes: tuple[str, ...] = ()

    def describe(self) -> dict:
        return {"comoving": self.comoving, "hubble_param": self.hubble, "omega0": self.omega0,
                "omega_lambda": self.omega_lambda, "mass_unit": self.mass_unit,
                "mass_factor": self.mass_factor, "rate_unit": "Msun/yr",
                "rate_factor": self.rate_factor, "length_unit": self.length_unit,
                "length_factor": self.length_factor, "source": self.source,
                "cosmic_time": self.clock is not None or self.time_gyr_factor is not None,
                "notes": list(self.notes)}

    def redshift(self, time: np.ndarray) -> np.ndarray | None:
        if not self.comoving:
            return None
        with np.errstate(divide="ignore", invalid="ignore"):
            return np.where(time > 0, 1.0 / time - 1.0, np.nan)

    def time_gyr(self, time: np.ndarray) -> np.ndarray | None:
        if self.comoving and self.clock is not None:
            return self.clock.time_myr(time) / 1000.0
        if not self.comoving and self.time_gyr_factor is not None:
            return time * self.time_gyr_factor
        return None


def resolve_units(snapshot: str | Path | None = None, *, omega0: float | None = None,
                  omega_lambda: float | None = None, hubble: float | None = None,
                  comoving: bool | None = None, t_max: float = 1.0,
                  parameters: str | Path | None = None) -> RunUnits:
    """The units of the logs: the code units of the run's snapshot (its
    parameter file or the defaults 1e10 Msun/h, kpc/h, km/s) and its
    cosmology, or values typed for a run without one. Without a Hubble
    parameter the masses and lengths are left in units of 1/h and no cosmic
    time is given (the redshift needs none). ``parameters`` is the run's
    parameter file, for logs that have no snapshot beside them (the text logs
    of issue #595): it gives the units, Omega_0, Omega_Lambda, h and whether
    the run is comoving, where the snapshot's header would."""
    from . import gadget_snapshot as gs  # noqa: PLC0415

    notes: list[str] = []
    units = gs.UnitSystem()
    source = "Gadget default units (1e10 Msun/h, kpc/h, km/s)"
    header = None
    if snapshot:
        opened = gs.open_snapshot(snapshot)
        header, units = opened.header, opened.units
        source = f"the run's snapshot ({units.source})"
        omega0 = header.omega0 if omega0 is None else omega0
        omega_lambda = header.omega_lambda if omega_lambda is None else omega_lambda
        hubble = header.hubble if hubble is None else hubble
    elif parameters:
        path = Path(parameters)
        units = gs._from_params(path, units)
        source = f"the run's parameter file ({path.name})"
        values = gs.parameter_values(path)
        for key, name in (("Omega0", "omega0"), ("OmegaLambda", "omega_lambda"),
                          ("HubbleParam", "hubble")):
            try:
                typed = float(values[key])
            except (KeyError, ValueError):
                continue
            if name == "omega0" and omega0 is None:
                omega0 = typed
            elif name == "omega_lambda" and omega_lambda is None:
                omega_lambda = typed
            elif name == "hubble" and hubble is None:
                hubble = typed
    if comoving is None:
        if header is not None:
            comoving = bool(units.comoving)
        elif units.comoving is not None:
            comoving = bool(units.comoving)
        else:
            comoving = t_max <= 1.0 + 1e-6
            notes.append("No snapshot or parameter file given: the time of the logs is taken "
                         "as a scale factor (a comoving run) because no entry is above 1.")
    h = hubble if hubble and hubble > 0 else None
    per_h = bool(units.hubble_units)
    if per_h and h is None:
        notes.append("The Hubble parameter is not known: masses are in Msun/h and lengths in "
                     "kpc/h; give a snapshot of the run to get Msun and kpc.")
    mass_msun = units.mass_g / gs.MSUN_G
    mass_factor = mass_msun / h if per_h and h else mass_msun
    length_kpc = units.length_cm / gs.KPC_CM
    length_factor = length_kpc / h if per_h and h else length_kpc
    time_s = units.length_cm / units.velocity_cm_s       # one code time unit, in s (1/h)
    # Mass per time: the 1/h of the mass and of the time cancel.
    rate_factor = mass_msun / (time_s / gs.YEAR_S)
    clock = None
    gyr = None
    if comoving:
        if omega0 and omega_lambda is not None and h:
            from .star_formation import CosmicClock  # noqa: PLC0415
            clock = CosmicClock(omega0, omega_lambda, h, a_max=max(1.0, t_max))
        else:
            notes.append("No cosmology: the cosmic time is not given, only the redshift.")
    elif h or not per_h:
        gyr = time_s / (h if per_h and h else 1.0) / gs.YEAR_S / 1e9
    return RunUnits(
        comoving=bool(comoving), hubble=h, omega0=omega0, omega_lambda=omega_lambda,
        mass_factor=mass_factor, mass_unit="Msun" if (h or not per_h) else "Msun/h",
        rate_factor=rate_factor, length_factor=length_factor,
        length_unit=("kpc" if (h or not per_h) else "kpc/h") + (" comoving" if comoving else ""),
        time_gyr_factor=gyr, clock=clock, source=source, notes=tuple(notes))


# ── Answers ──────────────────────────────────────────────────────────────────

#: Columns a series can carry besides the raw ones of ``COLUMNS``.
DERIVED = ("redshift", "time_gyr", "mass", "eddington", "mdot_edd_msun_yr")
DEFAULT_COLUMNS = ("time", "redshift", "time_gyr", "mass", "mdot", "mdot_edd", "eddington",
                   "eps_tot")
_MASSES = ("mbh", "mnow")
_RATES = ("mdot", "mdot_edd", "cold_mdot", "hot_mdot")
_LENGTHS = ("x", "y", "z")


def _clean(values) -> list:
    """A JSON list: null where the value is not finite."""
    a = np.asarray(values, dtype=np.float64)
    return [None if not math.isfinite(v) else v for v in a.tolist()]


def _binned(rows: np.ndarray, points: int) -> np.ndarray:
    """``rows`` in ``points`` bins of equal row count: the last row of each
    (masses, positions, times), and for the accretion rates the mean over the
    bin weighted by the step (the mass accreted over the time)."""
    n = len(rows)
    edges = np.unique(np.linspace(0, n, points + 1).astype(np.int64)[:-1])
    out = rows[np.concatenate((edges[1:], [n])) - 1].copy()
    weight = np.where(np.isfinite(rows["dt"]) & (rows["dt"] > 0), rows["dt"], 1.0)
    for name in _RATES:
        out[name] = (np.add.reduceat(np.nan_to_num(rows[name]) * weight, edges)
                     / np.add.reduceat(weight, edges))
    out["dt"] = np.add.reduceat(weight, edges)
    return out


def column(rows: np.ndarray, name: str, units: RunUnits) -> np.ndarray | None:
    """One column of ``rows`` in the units of ``units``; None when the run
    cannot give it (the redshift of a run that is not comoving)."""
    if name == "redshift":
        return units.redshift(rows["time"])
    if name == "time_gyr":
        return units.time_gyr(rows["time"])
    if name == "mass":
        return rows["mbh"] * units.mass_factor
    if name == "eddington":
        with np.errstate(divide="ignore", invalid="ignore"):
            return np.where(rows["mdot_edd"] > 0, rows["mdot"] / rows["mdot_edd"], np.nan)
    if name == "mdot_edd_msun_yr":
        return rows["mdot_edd"] * units.rate_factor
    if name not in ROW.names or name == "id":
        raise ValueError(f"Unknown column {name!r}; known: {', '.join(DERIVED + COLUMNS)}.")
    values = rows[name].astype(np.float64)
    if name in _MASSES:
        return values * units.mass_factor
    if name in _RATES:
        return values * units.rate_factor
    if name in _LENGTHS:
        return values * units.length_factor
    return values


def _converted_mass(code: float | None, units: RunUnits) -> float | None:
    return None if code is None else code * units.mass_factor


def _merger_row(m: dict, units: RunUnits) -> dict:
    t = np.array([m["time"]])
    z, g = units.redshift(t), units.time_gyr(t)
    return {"time": m["time"], "redshift": None if z is None else _clean(z)[0],
            "time_gyr": None if g is None else _clean(g)[0], "absorbed_id": m["absorbed"],
            "absorber_id": m["absorber"],
            "absorbed_mass": _converted_mass(m["absorbed_mass"], units),
            "mass_jump": _converted_mass(m["mass_jump"], units),
            "separation": None if m["separation"] is None else m["separation"] * units.length_factor,
            "source": m["source"]}


SORTS = ("final_mass", "max_mass", "id", "entries", "first_time", "last_time")


def listing(index: Index, units: RunUnits, *, sort: str = "final_mass", descending: bool = True,
            offset: int = 0, limit: int = 500, min_entries: int = 1,
            max_separation: float = 50.0, mass_tolerance: float = 0.2) -> dict:
    """The black holes of the logs: id, entries, time span, final and largest
    mass, where they began (the seed) and were absorbed (the mergers)."""
    if sort not in SORTS:
        raise ValueError(f"Unknown sort {sort!r}; known: {', '.join(SORTS)}.")
    table = index.bh_table()
    mergers = index.mergers(max_separation=max_separation, mass_tolerance=mass_tolerance)
    seeds = index.seed_matches()
    absorbed = {m["absorbed"]: m for m in mergers}
    absorbing: dict[int, int] = {}
    for m in mergers:
        absorbing[m["absorber"]] = absorbing.get(m["absorber"], 0) + 1
    key = {"final_mass": table["mnow_last"], "max_mass": table["mbh_max"], "id": table["id"],
           "entries": table["n"], "first_time": table["t_first"], "last_time": table["t_last"]}
    keep = np.flatnonzero(table["n"] >= max(1, min_entries))
    order = keep[np.argsort(key[sort][keep], kind="stable")]
    if descending:
        order = order[::-1]
    page = order[max(0, offset): max(0, offset) + max(1, limit)]
    rows = []
    for k in page:
        r = table[k]
        bh = int(r["id"])
        z = units.redshift(np.array([r["t_first"], r["t_last"]]))
        g = units.time_gyr(np.array([r["t_first"], r["t_last"]]))
        eaten = absorbed.get(bh)
        rows.append({
            "id": bh, "entries": int(r["n"]), "first_time": float(r["t_first"]),
            "last_time": float(r["t_last"]),
            "first_redshift": None if z is None else _clean(z)[0],
            "last_redshift": None if z is None else _clean(z)[1],
            "first_time_gyr": None if g is None else _clean(g)[0],
            "last_time_gyr": None if g is None else _clean(g)[1],
            "initial_mass": float(r["mbh_first"]) * units.mass_factor,
            "final_mass": float(r["mnow_last"]) * units.mass_factor,
            "max_mass": float(r["mbh_max"]) * units.mass_factor,
            "last_position": [float(r[a + "_last"]) * units.length_factor for a in "xyz"],
            "seed": seeds.get(bh),
            "absorbed_by": None if eaten is None else {
                "id": eaten["absorber"], "time": eaten["time"], "source": eaten["source"]},
            "absorbed_count": absorbing.get(bh, 0)})
    return {"black_holes": int(len(table)), "matching": int(len(keep)), "offset": int(offset),
            "rows": rows, "mergers": [_merger_row(m, units) for m in mergers],
            "time_range": ([float(table["t_first"].min()), float(table["t_last"].max())]
                           if len(table) else None),
            "totals": index.totals(), "stale": index.stale(), "units": units.describe()}


def series(index: Index, units: RunUnits, ids: list[int], *, columns=DEFAULT_COLUMNS,
           max_points: int = 20000, max_separation: float = 50.0,
           mass_tolerance: float = 0.2) -> dict:
    """The history of each black hole of ``ids``: the ``columns`` over its
    steps (binned to ``max_points`` when longer: see :func:`_binned`), and the
    mergers it took part in. An id the logs do not hold has no entry in
    ``missing``."""
    for name in columns:
        if name not in DERIVED and name not in COLUMNS and name != "id":
            raise ValueError(f"Unknown column {name!r}; known: {', '.join(DERIVED + COLUMNS)}.")
    mergers = [m for m in index.mergers(max_separation=max_separation,
                                        mass_tolerance=mass_tolerance)]
    out, missing = [], []
    for bh in ids:
        rows, repeated = index.rows(int(bh))
        if not len(rows):
            missing.append(int(bh))
            continue
        n = len(rows)
        step = 1
        if n > max_points:
            step = int(math.ceil(n / max_points))
            rows = _binned(rows, max_points)
        data = {}
        for name in columns:
            values = column(rows, name, units)
            data[name] = None if values is None else _clean(values)
        mine = [_merger_row(m, units) for m in mergers if bh in (m["absorbed"], m["absorber"])]
        out.append({"id": int(bh), "entries": n, "points": int(len(rows)),
                    "rows_per_point": step, "repeated_rows_dropped": repeated,
                    "columns": data, "mergers": mine})
    return {"series": out, "missing": missing, "units": units.describe(),
            "stale": index.stale(), "columns": list(columns)}


if __name__ == "__main__":   # pragma: no cover - the check to run on a cluster
    import argparse
    import sys

    parser = argparse.ArgumentParser(
        description="Index a blackhole_details folder and print the throughput.")
    parser.add_argument("source", help="the blackhole_details folder (or one file)")
    parser.add_argument("--workers", type=int, default=None)
    parser.add_argument("--cache", help="folder for the index (VISIVO_BH_CACHE_DIR); by default "
                        "the one the backend uses")
    parser.add_argument("--workspace", help="the backend's workspace (the launcher's "
                        "--workspace): the index goes where that backend looks for it")
    args = parser.parse_args()
    workspace = args.workspace or ("" if os.environ.get("VISIVO_EXPORTS_DIR")
                                   else os.environ.get("VISIVO_WORKSPACE", ""))
    if args.cache:
        os.environ["VISIVO_BH_CACHE_DIR"] = args.cache
    elif workspace and not os.environ.get("VISIVO_BH_CACHE_DIR"):
        os.environ["VISIVO_BH_CACHE_DIR"] = str(Path(workspace).expanduser() / "exports"
                                                / ".bh_histories")
    print(f"index folder: {cache_root()}", file=sys.stderr)
    t0 = time.perf_counter()
    built = build_index(canonical_source(args.source), workers=args.workers,
                        progress=lambda f, note: print(f"\r{100 * f:5.1f}%  {note}", end="",
                                                       file=sys.stderr))
    dt = time.perf_counter() - t0
    info = built.totals()
    print(f"\n{info['bytes'] / 1e9:.2f} GB, {info['growth_rows']} BHGROWTH rows, "
          f"{len(built.bh_table())} black holes in {dt:.1f} s "
          f"({info['bytes'] / 1e6 / max(dt, 1e-9):.0f} MB/s)")
    print(json.dumps({k: v for k, v in info.items()}, indent=1))
