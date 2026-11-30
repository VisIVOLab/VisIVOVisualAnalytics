"""Whether a Gadget snapshot is whole, still being written, or broken
(issue #601).

A simulation that is running writes its snapshots one after the other, and
the files of one snapshot (``snapdir_011/snap_011.0`` ... ``.63``) one after
the other or in parallel: a snapshot listed in the series may be a first file
with the others missing, a last file cut short, or an HDF5 file whose
superblock is not yet on disk. Opened as it is, it either fails with a
message about markers, or (worse) opens with fewer particles than it will
have. This module answers from stat calls and headers only, so a client can
poll the series every half minute on a parallel file system:

* ``complete``: every file the header announces is there, each frames its
  records, the counts agree with the header, and nothing changed for
  ``settle`` seconds (VISIVO_SNAPSHOT_SETTLE_S, default 30);
* ``being_written``: the structure is not whole yet (a file missing, a block
  cut short, a block size that disagrees with the header counts, an HDF5 file
  that does not open or lacks a dataset) and something changed in the last
  ``abandoned`` seconds (VISIVO_SNAPSHOT_ABANDONED_S, default 900), or the
  structure is whole but a file was modified (or grew between two calls) in
  the last ``settle`` seconds;
* ``broken``: the structure is not whole and nothing has changed for
  ``abandoned`` seconds: a run that stopped, a file lost;
* ``unknown``: not a Gadget snapshot (a series of another kind of file).

The modification time is a hint, the structure is the proof: a file whose
last block is missing but whose framing is intact is only caught by the
header counts and the other files, so the checks below compare against the
header and, across files, require every block a file has particles for.
``incomplete`` says whether the structure itself is not whole (as opposed to
a whole one still settling): opening refuses only the former, so a snapshot
that is whole is never refused for being recent.
"""
from __future__ import annotations

import os
import re
import struct
import threading
import time
from collections import OrderedDict
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

from . import gadget_snapshot as gs

SETTLE_ENV = "VISIVO_SNAPSHOT_SETTLE_S"
ABANDONED_ENV = "VISIVO_SNAPSHOT_ABANDONED_S"
#: A header announcing more files than this is garbage, not a snapshot.
MAX_FILES = 100_000
DEFAULT_SETTLE_S = 30.0
DEFAULT_ABANDONED_S = 900.0

COMPLETE = "complete"
BEING_WRITTEN = "being_written"
BROKEN = "broken"
UNKNOWN = "unknown"

#: Files whose layout is kept between two calls (structure by stat signature).
_STRUCTURE_CACHE = 256
#: Sizes seen at the last call, per snapshot, to notice a file that grows
#: between two polls whatever its modification time says.
_SEEN_MAX = 4096
_SEEN: "OrderedDict[str, tuple[int, float | None]]" = OrderedDict()
_SEEN_LOCK = threading.Lock()

_HDF5_MAGIC = b"\x89HDF\r\n\x1a\n"


@dataclass(frozen=True)
class SnapshotState:
    state: str
    reason: str = ""
    #: The structure itself is not whole (what opening refuses).
    incomplete: bool = False
    #: Newest modification time of the snapshot's files, seconds since the epoch.
    mtime: float | None = None
    files_found: int = 0
    files_expected: int = 0
    time: float | None = None
    redshift: float | None = None

    def as_dict(self, now: float | None = None) -> dict:
        now = time.time() if now is None else now
        return {"state": self.state, "reason": self.reason, "mtime": self.mtime,
                "age_s": None if self.mtime is None else max(0.0, now - self.mtime),
                "files": self.files_found, "files_expected": self.files_expected,
                "time": self.time, "redshift": self.redshift}


def _env_seconds(name: str, default: float) -> float:
    try:
        value = float(os.environ.get(name, ""))
    except ValueError:
        return default
    return value if value >= 0 else default


def settle_seconds() -> float:
    return _env_seconds(SETTLE_ENV, DEFAULT_SETTLE_S)


def abandoned_seconds() -> float:
    return _env_seconds(ABANDONED_ENV, DEFAULT_ABANDONED_S)


# ── Which files ──────────────────────────────────────────────────────────────

_FILE_NUMBER = re.compile(r"^(?P<base>.*)\.(?P<k>\d+)(?P<ext>\.hdf5|\.h5)?$")


def _first_file(path: Path) -> Path | None:
    """The first file of the snapshot ``path`` names (a file, the base name of
    a multi-file one, or its folder), without requiring it to be readable."""
    if path.is_dir():
        found = gs.first_in_dir(path)
        if found is not None:
            return found
        # Nothing readable yet: the writer's first file may be empty or cut.
        try:
            names = sorted(e.name for e in os.scandir(path) if e.is_file())
        except OSError:
            return None
        for name in names:
            if re.search(r"\.0(\.hdf5|\.h5)?$|^snap", name):
                return path / name
        return None
    if not path.exists():
        for suffix in (".0", ".0.hdf5"):
            cand = path.with_name(path.name + suffix)
            if cand.is_file():
                return cand
    return path


def _expected_files(first: Path, num_files: int) -> tuple[list[Path] | None, str]:
    if num_files <= 1:
        return [first], ""
    if num_files > MAX_FILES:
        return None, f"the header announces {num_files} files: not a snapshot header"
    m = _FILE_NUMBER.match(first.name)
    if m is None:
        return None, (f"{first.name}: its header says {num_files} files, but the name "
                      "does not end in .<number>")
    ext = m.group("ext") or ""
    return [first.with_name(f"{m.group('base')}.{k}{ext}") for k in range(num_files)], ""


def _signature(files: list[Path]) -> tuple:
    out = []
    for f in files:
        try:
            st = f.stat()
        except OSError:
            continue
        out.append((str(f), st.st_size, st.st_mtime_ns))
    return tuple(out)


# ── The checks ───────────────────────────────────────────────────────────────

def _looks_like_format1_start(head: bytes, size: int) -> bool:
    """A format-1 file cut inside its header record: it opens with the 256
    marker (either byte order) but has no closing marker yet."""
    if len(head) < 4 or size >= 4 + gs.HEADER_BYTES + 4:
        return False
    return any(struct.unpack(e + "i", head[:4])[0] == gs.HEADER_BYTES for e in ("<", ">"))


def _could_start_gadget(head: bytes) -> bool:
    """Whether a file of under 16 bytes may be the beginning of a Gadget
    file (or an HDF5 one) that a writer has only just started: empty, or a
    prefix of what one opens with."""
    if not head:
        return True
    starts = [_HDF5_MAGIC]
    for e in ("<", ">"):
        starts += [struct.pack(e + "i", gs.HEADER_BYTES), struct.pack(e + "i", 8) + b"HEAD"]
    return any(start.startswith(head) or head.startswith(start) for start in starts)


def _first_problem(first: Path) -> tuple[str, gs.Header | None, str]:
    """``(verdict, header, error)`` for the first file: verdict "gadget" with
    its header, "unknown" when it is not a Gadget file, "incomplete" with the
    error when it is one that cannot be read yet."""
    try:
        size = first.stat().st_size
        with open(first, "rb") as fh:
            head = fh.read(16)
    except OSError as exc:
        return "incomplete", None, f"{first.name} cannot be read: {exc.strerror or exc}"
    if head.startswith(_HDF5_MAGIC):
        try:
            import h5py  # noqa: PLC0415
            with h5py.File(first, "r") as f:
                if "Header" not in f:
                    return "unknown", None, ""
                attrs = f["Header"].attrs
                if "NumPart_ThisFile" not in attrs and "Ngroups_ThisFile" not in attrs:
                    return "incomplete", None, f"{first.name}: the Header group has no particle counts yet"
        except OSError as exc:
            return "incomplete", None, f"{first.name}: the HDF5 file cannot be opened ({exc})"
        try:
            return "gadget", gs.read_header(first), ""
        except (OSError, ValueError, KeyError) as exc:
            return "incomplete", None, f"{first.name}: {exc}"
    if (size < 16 and _could_start_gadget(head)) or _looks_like_format1_start(head, size):
        return "incomplete", None, f"{first.name} holds {size} bytes: the header is not written yet"
    if gs.detect(first) is None:
        return "unknown", None, ""
    try:
        return "gadget", gs.read_header(first), ""
    except (OSError, ValueError) as exc:
        return "incomplete", None, f"{first.name}: {exc}"


def _bytes_per_float(layout: gs.FileLayout, n: int) -> int | None:
    pos = next((b for b in layout.blocks if b.name == "POS"), None)
    if pos is None or n == 0:
        return None
    return pos.nbytes // (3 * n) if pos.nbytes % (3 * n) == 0 else 0


def _is_crop(path: str) -> bool:
    """A reduced copy written by app/snapshot_crop.py: it keeps the blocks its
    maker chose (POS and ID always), so it is whole without the others."""
    try:
        import h5py  # noqa: PLC0415
        with h5py.File(path, "r") as f:
            return "VisIVO_Crop" in f
    except (OSError, ImportError):
        return False


def _missing_required(layout: gs.FileLayout, have, name: str, count) -> str:
    """The blocks a whole file has for the types it holds: positions,
    velocities and ids, the masses of a type the mass table leaves to MASS,
    and the gas's internal energy. A file cut right after POS frames cleanly
    and has the right POS: only what is absent says it is cut."""
    crop = layout.kind == "hdf5" and _is_crop(layout.path)
    for t in range(gs.NTYPES):
        if not count(t):
            continue
        need = ["POS", "ID"] if crop else ["POS", "VEL", "ID"]
        if layout.header.mass[t] == 0 and not crop:
            need.append("MASS")
        if t == 0 and not crop:
            need.append("U")
        absent = [b for b in need if b not in have(t)] if callable(have) else \
            [b for b in need if b not in have]
        if absent:
            return f"{name}: no {', '.join(absent)} block for the {count(t)} type-{t} particles"
    return ""


def _check_binary_blocks(layout: gs.FileLayout) -> str:
    """The blocks of one binary file against its own header counts: positions
    and velocities are three floats per particle, ids one integer."""
    name = Path(layout.path).name
    n = sum(layout.header.npart)
    # A group catalogue counts groups, not particles (blocks GPOS, SPOS ...).
    if n == 0 or any(b.name in ("GPOS", "SPOS") for b in layout.blocks):
        return ""
    pos = next((b for b in layout.blocks if b.name == "POS"), None)
    if pos is None:
        return f"{name}: no POS block for {n} particles"
    if pos.nbytes % (3 * n) or pos.nbytes // (3 * n) not in (4, 8):
        return (f"{name}: POS holds {pos.nbytes} bytes; the header counts {n} particles "
                "(3 floats each)")
    fsize = pos.nbytes // (3 * n)
    problem = _missing_required(layout, {b.name for b in layout.blocks}, name,
                                lambda t: layout.header.npart[t])
    if problem:
        return problem
    for block in layout.blocks:
        if block.name == "VEL" and block.nbytes != 3 * n * fsize:
            return f"{name}: VEL holds {block.nbytes} bytes; {3 * n * fsize} are needed for {n} particles"
        if block.name == "ID" and block.nbytes not in (4 * n, 8 * n):
            return f"{name}: ID holds {block.nbytes} bytes; {4 * n} or {8 * n} are needed for {n} particles"
    return ""


def _check_hdf5_blocks(layout: gs.FileLayout) -> str:
    name = Path(layout.path).name
    n = layout.header.npart
    present = {}
    for b in layout.blocks:
        present.setdefault(b.ptype, set()).add(b.name)
        if b.shape[0] != n[b.ptype]:
            return (f"{name}: {b.dataset} has {b.shape[0]} rows; the header announces "
                    f"{n[b.ptype]} PartType{b.ptype} particles")
    # (A group catalogue's datasets are not particle blocks.)
    if not layout.producer:
        return _missing_required(layout, lambda t: present.get(t, set()), name,
                                 lambda t: n[t])
    return ""


def _check_missing_blocks(layouts: list[gs.FileLayout]) -> str:
    """A file cut between two blocks frames cleanly, but lacks a block that
    another file has for a type it holds particles of. Blocks of unknown
    name are not judged."""
    # Format 1 has no block names: they are inferred from the sizes, which a
    # file with fewer types could shift; only named (format 2) blocks are judged.
    if len(layouts) < 2 or layouts[0].kind != "binary" or layouts[0].fmt != 2:
        return ""
    mass = layouts[0].header.mass
    names: list[str] = []
    for lay in layouts:
        for b in lay.blocks:
            if b.name not in names:
                names.append(b.name)
    for lay in layouts:
        have = {b.name for b in lay.blocks}
        for name in names:
            if name in have or name not in gs.BLOCKS or name == "INFO":
                continue
            try:
                types = gs._known_types(name, lay.header.npart, mass)
            except (KeyError, ValueError):
                continue
            if any(lay.header.npart[t] for t in types):
                return f"{Path(lay.path).name} has no {name} block, which the other files have"
    return ""


@lru_cache(maxsize=_STRUCTURE_CACHE)
def _structure(signature: tuple, expected: int) -> str:
    """The first structural problem of the files, "" when whole. Cached by the
    files' sizes and modification times: a poll of a quiet series is stats."""
    layouts: list[gs.FileLayout] = []
    for path, _size, _mtime in signature:
        try:
            layouts.append(gs.scan_file(path))
        except (OSError, ValueError, KeyError) as exc:
            return f"{Path(path).name}: {exc}"
    first = layouts[0].header
    for lay in layouts:
        if lay.header.num_files != first.num_files or lay.header.npart_total != first.npart_total:
            return f"{Path(lay.path).name} belongs to another snapshot (its header differs)"
        problem = (_check_hdf5_blocks(lay) if lay.kind == "hdf5" else _check_binary_blocks(lay))
        if problem:
            return problem
    if len(layouts) == expected and any(first.npart_total):
        totals = [sum(lay.header.npart[t] for lay in layouts) for t in range(gs.NTYPES)]
        if totals != list(first.npart_total):
            return (f"the files hold {totals} particles per type; the header announces "
                    f"{list(first.npart_total)}")
    return _check_missing_blocks(layouts)


def _changed_ago(key: str, total_size: int, now: float) -> float | None:
    """Seconds since this snapshot's total size last differed between two
    calls; None when it has not (or this is the first call that saw it)."""
    with _SEEN_LOCK:
        previous = _SEEN.get(key)
        if previous is None:
            entry = (total_size, None)
        elif previous[0] != total_size:
            entry = (total_size, now)
        else:
            entry = previous
        _SEEN[key] = entry
        _SEEN.move_to_end(key)
        while len(_SEEN) > _SEEN_MAX:
            _SEEN.popitem(last=False)
        return None if entry[1] is None else max(0.0, now - entry[1])


# ── The answer ───────────────────────────────────────────────────────────────

def snapshot_state(path: str | Path, settle_s: float | None = None,
                   abandoned_s: float | None = None, now: float | None = None) -> SnapshotState:
    """The state of the snapshot ``path`` names (a file of it, the base name
    of a multi-file one, or its folder). Never raises: what cannot be
    answered is ``unknown`` or ``broken`` with its reason."""
    settle = settle_seconds() if settle_s is None else max(0.0, float(settle_s))
    abandoned = abandoned_seconds() if abandoned_s is None else max(0.0, float(abandoned_s))
    now = time.time() if now is None else now
    try:
        return _state(Path(path), settle, abandoned, now)
    except Exception as exc:   # noqa: BLE001 - a listing must not fail on one snapshot
        return SnapshotState(BROKEN, f"could not be examined: {exc}")


def _state(path: Path, settle: float, abandoned: float, now: float) -> SnapshotState:
    first = _first_file(path)
    if first is None:
        if path.is_dir() and not any(path.iterdir()):
            # A folder the run has made and not yet written into.
            mtime = _dir_mtime(path)
            age = None if mtime is None else max(0.0, now - mtime)
            state = BEING_WRITTEN if age is None or age < abandoned else BROKEN
            return SnapshotState(state, "the folder holds no file yet", True, mtime=mtime)
        return SnapshotState(UNKNOWN, "not a Gadget snapshot")
    if not first.exists():
        return SnapshotState(BROKEN, f"{first.name} does not exist")
    verdict, header, error = _first_problem(first)
    if verdict == "unknown":
        return SnapshotState(UNKNOWN, "not a Gadget snapshot", mtime=_newest_mtime([first]))
    files, files_error = [first], ""
    expected = 1
    if header is not None:
        expected = header.num_files
        found, files_error = _expected_files(first, header.num_files)
        files = found if found is not None else [first]
    present = [f for f in files if f.is_file()]
    mtime = _newest_mtime(present)
    problem = error or files_error
    missing = [f.name for f in files if f not in present]
    if not problem and missing:
        problem = (f"{len(present)} of {len(files)} files written; missing "
                   + ", ".join(missing[:3]) + (" ..." if len(missing) > 3 else ""))
        # A file being created updates its folder too.
        mtime = max(filter(None, [mtime, _dir_mtime(first.parent)]), default=mtime)
    sig = _signature(present)
    if not problem:
        problem = _structure(sig, len(files))
    grown = _changed_ago(str(first), sum(s for _, s, _ in sig), now)
    age = None if mtime is None else max(0.0, now - mtime)
    if grown is not None:
        age = grown if age is None else min(age, grown)
    common = {"mtime": mtime, "files_found": len(present), "files_expected": expected,
              "time": None if header is None else header.time,
              "redshift": None if header is None else header.redshift}
    recent = age is not None and age < settle
    if problem:
        if age is None or age < abandoned:
            return SnapshotState(BEING_WRITTEN, problem, True, **common)
        return SnapshotState(BROKEN, problem, True, **common)
    if recent:
        return SnapshotState(BEING_WRITTEN, f"modified {age:.0f} s ago (settling for "
                                            f"{settle:.0f} s)", False, **common)
    return SnapshotState(COMPLETE, "", False, **common)


def _newest_mtime(files: list[Path]) -> float | None:
    newest = None
    for f in files:
        try:
            m = f.stat().st_mtime
        except OSError:
            continue
        newest = m if newest is None else max(newest, m)
    return newest


def _dir_mtime(folder: Path) -> float | None:
    try:
        return folder.stat().st_mtime
    except OSError:
        return None
