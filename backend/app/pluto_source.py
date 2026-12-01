"""PLUTO's native binary output read in place as volumes (issue #315).

PLUTO writes each output as raw samples with two text files beside them:

* ``dbl.out`` / ``flt.out``: one line per output, ``index time dt step mode
  endianness var1 var2 ...``. ``mode`` is ``single_file`` (every variable of
  the output in ``data.NNNN.dbl``, one after the other) or ``multiple_files``
  (one ``<var>.NNNN.dbl`` per variable). ``.dbl`` holds float64 samples,
  ``.flt`` float32.
* ``grid.out``: a ``#`` header (``DIMENSIONS``, ``GEOMETRY``) and, for each of
  the three directions, the cell count and one ``i x_left x_right`` line per
  cell.

A variable is ``nx1 * nx2 * nx3`` samples with x1 fastest: a C array of shape
(nx3, nx2, nx1), the (z, y, x) convention of the cube path and of VBT volumes
(app/volume_source.py). It is memory-mapped at its offset, never converted, so
a 32 GB density field opens from its headers alone.

A variable is named by a reference, ``<data file>::pluto-var=<name>``, which
is a plain string: it pickles to the pyramid's worker processes and the render
sessions, which reopen it. In a pyramid signature the variable is its index in
the ``.out`` line (the "HDU" of the cube path).

What PLUTO writes is taken at its word only where the files agree: a data file
whose size is not the one the grid and the variables describe is refused, and
in ``multiple_files`` mode only the variables whose files are present are
offered (a 2048^3 run is often copied one variable at a time).

The files beside the data are looked for where users keep them (issue #585):
``dbl.out`` / ``flt.out`` and ``grid.out`` in the data folder, its parent and
the run root above it; ``definitions.h`` / ``pluto.ini`` there too and in the
data folder's siblings. When they are not there the user chooses them
(:func:`remember_companions`); the choice is kept per data folder, so the next
output of the run opens at once, and every reader finds it from the reference
alone. A single-variable file (``rho.0000.dbl``) with no ``.out`` is read from
its name, its size checked against the grid (:func:`_deduced_record`).
"""
from __future__ import annotations

import json
import logging
import os
import re
import threading
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

import numpy as np

#: The data file's extension -> (its ``.out`` file, its sample type).
EXTENSIONS = {".dbl": ("dbl.out", "f8"), ".flt": ("flt.out", "f4")}
OUT_NAMES = tuple(out for out, _ in EXTENSIONS.values())
GRID_NAME = "grid.out"
MODES = ("single_file", "multiple_files")
ENDIANS = ("little", "big")

logger = logging.getLogger(__name__)

#: ``<data file>`` + REF_SEP + variable name.
REF_SEP = "::pluto-var="

#: Cell widths equal to this relative tolerance make a uniform axis, on top of
#: what grid.out's printed digits cannot resolve (PlutoAxis.quantum): a domain
#: far from zero printed with few digits has widths that differ by whole
#: percents without the cells being stretched.
UNIFORM_RTOL = 1e-6

_DATA_NAME = re.compile(r"^(?P<var>.+)\.(?P<num>\d+)\.(?P<ext>dbl|flt)$")
#: Face-centred magnetic (and electric) fields of a constrained-transport run:
#: one more sample along their own direction, so they are not cells of the
#: grid. They take their room in a single_file output and are not offered.
_STAGGERED = re.compile(r"^[BE]x(?P<dir>[123])s$")


# ── dbl.out / flt.out ────────────────────────────────────────────────────────

@dataclass(frozen=True)
class PlutoOutput:
    """One line of ``dbl.out`` / ``flt.out``."""
    index: int
    time: float
    dt: float
    step: int
    mode: str
    endian: str
    variables: tuple[str, ...]
    #: Made from a data file's name and size because no ``.out`` was found:
    #: the time and step are unknown (zero).
    deduced: bool = False


def parse_out(path: str | Path) -> list[PlutoOutput]:
    """Every output ``dbl.out`` / ``flt.out`` lists, in file order. A last
    line that does not parse and has no newline is one a running simulation
    is still writing (on a parallel file system the write need not be
    atomic): skipped, so the outputs before it still open."""
    records = []
    with open(path, "r", encoding="ascii", errors="replace") as fh:
        lines = fh.readlines()
    for number, line in enumerate(lines, start=1):
        tokens = line.split()
        if not tokens or tokens[0].startswith("#"):
            continue
        try:
            records.append(_out_line(path, number, line, tokens))
        except ValueError:
            if number == len(lines) and not line.endswith("\n"):
                break
            raise
    return records


def _out_line(path, number: int, line: str, tokens: list[str]) -> PlutoOutput:
    """One line of the .out as a record; ValueError when it is not one."""
    if len(tokens) < 7:
        raise ValueError(f"{path}, line {number}: expected 'index time dt step mode "
                         f"endianness variables...', got {line.strip()!r}")
    try:
        index, time, dt, step = int(tokens[0]), float(tokens[1]), \
            float(tokens[2]), int(tokens[3])
    except ValueError as exc:
        raise ValueError(f"{path}, line {number}: {exc}") from None
    mode, endian = tokens[4].lower(), tokens[5].lower()
    if mode not in MODES:
        raise ValueError(f"{path}, line {number}: unknown output mode {tokens[4]!r}")
    if endian not in ENDIANS:
        raise ValueError(f"{path}, line {number}: unknown endianness {tokens[5]!r}")
    return PlutoOutput(index, time, dt, step, mode, endian, tuple(tokens[6:]))


def _out_records(path: str | Path) -> list[PlutoOutput]:
    st = os.stat(path)
    return _cached_out(str(Path(path).resolve()), st.st_size, st.st_mtime_ns)


@lru_cache(maxsize=32)
def _cached_out(path: str, _size: int, _mtime_ns: int) -> list[PlutoOutput]:
    return parse_out(path)


def output_record(out_path: str | Path, index: int) -> PlutoOutput | None:
    """The line of output ``index``; the last one when a restart wrote it again."""
    found = None
    for record in _out_records(out_path):
        if record.index == index:
            found = record
    return found


# ── grid.out ─────────────────────────────────────────────────────────────────

@dataclass(frozen=True)
class PlutoAxis:
    """One direction of the grid: its cells' edges and what follows from them."""
    left: np.ndarray
    right: np.ndarray
    #: The resolution grid.out printed the edges at, in code units (0: exact).
    #: An edge is only known to half of it, so a width to one.
    quantum: float = 0.0

    @property
    def n(self) -> int:
        return int(self.left.size)

    @property
    def centres(self) -> np.ndarray:
        return 0.5 * (self.left + self.right)

    @property
    def uniform(self) -> bool:
        widths = self.right - self.left
        mean = (self.right[-1] - self.left[0]) / self.n
        # Two widths differ by up to two printing steps with no stretch at all.
        if not np.all(np.abs(widths - mean) <= UNIFORM_RTOL * mean + 2.0 * self.quantum):
            return False
        # A slow stretch keeps every width within that and still drifts: each
        # edge must also sit on the uniform lattice the axis will be drawn on,
        # to within its own printing (half a step) and the same relative slack.
        lattice = self.left[0] + mean * np.arange(self.n + 1)
        edges = np.concatenate([self.left, self.right[-1:]])
        span = abs(self.right[-1] - self.left[0])
        return bool(np.all(np.abs(edges - lattice) <= UNIFORM_RTOL * span + self.quantum))

    @property
    def spacing(self) -> float:
        """The cell width of a uniform axis (the mean width otherwise)."""
        return float((self.right[-1] - self.left[0]) / self.n)

    @property
    def origin(self) -> float:
        """The first cell's centre."""
        return float(self.centres[0])


@dataclass(frozen=True)
class PlutoGrid:
    dimensions: int
    geometry: str
    axes: tuple[PlutoAxis, PlutoAxis, PlutoAxis]   # x1, x2, x3

    @property
    def shape(self) -> tuple[int, int, int]:
        """(nx3, nx2, nx1): the C shape of one variable, x1 fastest."""
        return (self.axes[2].n, self.axes[1].n, self.axes[0].n)

    @property
    def cells(self) -> int:
        return self.axes[0].n * self.axes[1].n * self.axes[2].n

    def index_reason(self) -> str:
        """Why the grid is shown on cell indices, "" when it is not: a
        non-Cartesian geometry, or a direction whose cells differ in width."""
        if self.geometry != "CARTESIAN":
            return f"{self.geometry.lower()} geometry"
        stretched = [f"x{d + 1}" for d, axis in enumerate(self.axes)
                     if axis.n > 1 and not axis.uniform]
        return f"non-uniform cells along {', '.join(stretched)}" if stretched else ""


_NUMBER = re.compile(r"^[+-]?\d*\.?(\d*)(?:[eEdD]([+-]?\d+))?$")


def _printed_quantum(rows: list[str], columns: tuple[int, ...]) -> float:
    """The coarsest step the edges in ``columns`` of ``rows`` were printed at:
    ``1.000000e+02`` is known to 1e-4, ``100.0039`` to 1e-4. The largest over
    the edges, so a printing that keeps fewer digits only widens the margin
    the uniform test allows. A token with no decimal point or exponent ("0",
    "-1") says nothing about the precision of the others and is skipped."""
    quantum = 0.0
    for row in rows:
        tokens = row.split()
        for col in columns:
            match = _NUMBER.match(tokens[col]) if col < len(tokens) else None
            if match and ("." in tokens[col] or match.group(2) is not None):
                quantum = max(quantum, 10.0 ** (int(match.group(2) or 0) - len(match.group(1))))
    return quantum


def parse_grid(path: str | Path) -> PlutoGrid:
    """The grid ``grid.out`` describes. The three directions are always there
    (a direction the run does not have is one cell); a file listing fewer gets
    one-cell directions for the missing ones."""
    st = os.stat(path)
    return _cached_grid(str(Path(path).resolve()), st.st_size, st.st_mtime_ns)


@lru_cache(maxsize=8)
def _cached_grid(path: str, _size: int, _mtime_ns: int) -> PlutoGrid:
    dimensions, geometry = 0, "CARTESIAN"
    body: list[str] = []
    with open(path, "r", encoding="ascii", errors="replace") as fh:
        for line in fh:
            text = line.strip()
            if not text:
                continue
            if text.startswith("#"):
                key, _, value = text.lstrip("#").partition(":")
                key = key.strip().upper()
                if key == "DIMENSIONS":
                    dimensions = int(value.split()[0])
                elif key == "GEOMETRY":
                    geometry = value.strip().split()[0].upper() if value.strip() else geometry
                continue
            body.append(text)
    axes: list[PlutoAxis] = []
    pos = 0
    while pos < len(body) and len(axes) < 3:
        try:
            n = int(body[pos].split()[0])
        except ValueError:
            raise ValueError(f"{path}: expected a cell count, got {body[pos]!r}") from None
        rows = body[pos + 1: pos + 1 + n]
        if n < 1 or len(rows) != n:
            raise ValueError(f"{path}: direction x{len(axes) + 1} announces {n} cells "
                             f"and lists {len(rows)}")
        # One parse of the whole block: 2048 lines per direction in a few ms.
        values = np.array(" ".join(rows).split(), dtype=np.float64)
        if values.size % n:
            raise ValueError(f"{path}: the cells of x{len(axes) + 1} have uneven columns")
        table = values.reshape(n, values.size // n)
        if table.shape[1] == 3:        # i  x_left  x_right (PLUTO 4)
            left, right = table[:, 1], table[:, 2]
        elif table.shape[1] == 5:      # i  x_left  x_centre  x_right  dx (PLUTO 3)
            left, right = table[:, 1], table[:, 3]
        else:
            raise ValueError(f"{path}: cells of x{len(axes) + 1} have {table.shape[1]} "
                             "columns; expected 'i x_left x_right'")
        if np.any(right <= left):
            raise ValueError(f"{path}: x{len(axes) + 1} has a cell with no width")
        edge_cols = (1, 2) if table.shape[1] == 3 else (1, 3)
        axes.append(PlutoAxis(left.copy(), right.copy(),
                              _printed_quantum(rows, edge_cols)))
        pos += 1 + n
    if not axes:
        raise ValueError(f"{path} lists no cells.")
    while len(axes) < 3:
        axes.append(PlutoAxis(np.zeros(1), np.ones(1)))
    return PlutoGrid(dimensions or sum(1 for a in axes if a.n > 1), geometry, tuple(axes))


# ── Data files ───────────────────────────────────────────────────────────────

@dataclass(frozen=True)
class PlutoVariable:
    """One variable of one output, where its samples are."""
    data_path: str          # the file holding it
    name: str
    index: int              # its place in the .out line
    offset: int             # bytes
    dtype: np.dtype         # sample type, byte order included
    shape: tuple[int, int, int]
    out_path: str
    grid_path: str
    record: PlutoOutput
    grid: PlutoGrid


def _parts(path: str | Path):
    """``(directory, variable or 'data', output index, extension)`` of a data
    file's name, or None for a name PLUTO does not write."""
    path = Path(path)
    match = _DATA_NAME.match(path.name)
    if match is None:
        return None
    return path.parent, match["var"], int(match["num"]), "." + match["ext"]


def _variable_shape(grid: PlutoGrid, name: str) -> tuple[int, int, int]:
    shape = list(grid.shape)
    staggered = _STAGGERED.match(name)
    if staggered:
        direction = int(staggered["dir"])
        if direction <= max(grid.dimensions, 1):
            shape[3 - direction] += 1
    return tuple(shape)


def is_cell_variable(name: str) -> bool:
    """A cell-centred variable: not a face-centred (staggered) field."""
    return _STAGGERED.match(name) is None


# ── The files beside the data (issue #585) ───────────────────────────────────

#: The three companions of a data file: what the reader needs to know the
#: variables (``out``), the grid (``grid``) and the units (``definitions``).
ROLES = ("out", "grid", "definitions")
LABELS = {"out": "dbl.out / flt.out", "grid": "grid.out",
          "definitions": "definitions.h / pluto.ini"}
#: How many folders beside the data folder are looked into for definitions.h.
SIBLING_LIMIT = 64


@dataclass(frozen=True)
class Found:
    """One companion: where it is (None: nowhere) and how it was found:
    ``chosen`` in this request, ``saved`` from an earlier choice for this run
    folder, ``found`` by the search, "" when it is missing."""
    path: Path | None
    how: str = ""


def _near_dirs(directory: Path) -> list[Path]:
    """The folders a companion is looked for in, nearest first: the data
    folder, its parent and the run root above that (``out/`` of a run, whose
    ``grid.out`` or ``pluto.ini`` is in the run folder). The data folder as
    given first, then with symlinks resolved (a run linked into a scratch area
    keeps its files where the link points)."""
    found: list[Path] = []
    for start in (directory, directory.resolve()):
        for d in (start, *list(start.parents)[:2]):
            if d not in found:
                found.append(d)
    return found


def _siblings(directory: Path) -> list[Path]:
    """The data folder's sibling folders (the source folder of a run beside
    its ``out/``), in name order, at most :data:`SIBLING_LIMIT`; never hidden."""
    here = directory.resolve()
    try:
        with os.scandir(here.parent) as scan:
            names = sorted(e.name for e in scan
                           if not e.name.startswith(".") and e.is_dir(follow_symlinks=False))
    except OSError:
        return []
    return [here.parent / n for n in names[:SIBLING_LIMIT] if here.parent / n != here]


def _usable_definitions(path: Path) -> bool:
    from .physical_units import parse_definitions  # noqa: PLC0415
    try:
        return bool(parse_definitions(path.read_text("utf-8", errors="replace")))
    except OSError:
        return False


def _search(role: str, directory: Path, ext: str, gate=None) -> Path | None:
    """The nearest file that plays ``role`` for a data file of ``ext`` in
    ``directory``; definitions are also looked for in the data folder's
    siblings. A definitions file counts only when it sets a usable ``UNIT_*``.
    The data-roots check does not choose among candidates (:func:`find_companion`
    applies it to the one file found), so a process with the check and one
    without it find the same file; but it comes before any candidate is READ:
    a definitions file ``gate`` refuses (a symlink to outside the roots
    included) is returned unopened, to be refused by the caller."""
    if role == "out":
        names = (EXTENSIONS[ext][0],)
    elif role == "grid":
        names = (GRID_NAME,)
    else:
        from .physical_units import DEFINITIONS_NAMES  # noqa: PLC0415
        names = DEFINITIONS_NAMES
    folders = _near_dirs(directory)
    if role == "definitions":
        folders = [*folders, *_siblings(directory)]
    for folder in folders:
        for name in names:
            candidate = folder / name
            try:
                if not candidate.is_file():
                    continue
            except OSError:
                continue
            if role == "definitions":
                if gate is not None and not gate(str(candidate)):
                    return candidate
                if not _usable_definitions(candidate):
                    continue
            return candidate
    return None


# What the user chose, kept per data folder in a small JSON file beside the
# physical-units one: the backend's own (a remote backend keeps its own, with
# its own paths), found by every process that resolves a reference.

_STORE_LOCK = threading.Lock()


def companions_store() -> Path:
    explicit = os.environ.get("VISIVO_PLUTO_COMPANIONS")
    if explicit:
        return Path(explicit)
    root = os.environ.get("VISIVO_EXPORTS_DIR", str(Path.home() / ".visivo" / "exports"))
    return Path(root) / ".pluto-companions.json"


def run_folder_key(data_path: str | Path) -> str:
    """What a choice is kept under: the data folder, symlinks resolved."""
    return str(Path(data_path).resolve().parent)


@lru_cache(maxsize=4)
def _read_store(path: str, _size: int, _mtime_ns: int) -> dict:
    try:
        entries = json.loads(Path(path).read_text("utf-8"))
        return entries if isinstance(entries, dict) else {}
    except (OSError, ValueError):
        return {}


def _saved(data_path: str | Path) -> dict[str, str]:
    path = companions_store()
    try:
        st = os.stat(path)
    except OSError:
        return {}
    runs = _read_store(str(path), st.st_size, st.st_mtime_ns).get("runs", {})
    entry = runs.get(run_folder_key(data_path), {})
    return {role: entry[role] for role in ROLES if isinstance(entry.get(role), str)}


def _server_allowed():
    """The data-roots check of the backend process, when this is it: a render
    or pyramid worker never imports app.dependencies, and only resolves the
    references the backend let through."""
    import sys  # noqa: PLC0415
    module = sys.modules.get(f"{__package__}.dependencies")
    return getattr(module, "_within_data_roots", None)


def find_companion(role: str, data_path: str | Path, choice: dict | None = None,
                   allowed=None) -> Found:
    """Where companion ``role`` of ``data_path`` is: the ``choice`` of this
    request first, then the one saved for the run folder (when it is still
    there), then the nearest file the search finds. That one file must pass
    ``allowed(path)``, the data-roots check (the backend's own when None and
    this is the backend process), else the companion counts as not found: a
    candidate outside the roots is never replaced by a farther one, so every
    process resolves the same file."""
    ext = Path(data_path).suffix.lower()
    gate = allowed if allowed is not None else _server_allowed()
    chosen = (choice or {}).get(role)
    if chosen:
        found = Found(Path(chosen), "chosen")
    else:
        saved = _saved(data_path).get(role)
        if saved and Path(saved).is_file():
            found = Found(Path(saved), "saved")
        else:
            nearest = _search(role, Path(data_path).parent,
                              ext if ext in EXTENSIONS else ".dbl", gate)
            found = Found(nearest, "found") if nearest is not None else Found(None)
    if found.path is not None and gate is not None and not gate(str(found.path)):
        return Found(None)
    return found


def find_companions(data_path: str | Path, choice: dict | None = None,
                    allowed=None) -> dict[str, Found]:
    return {role: find_companion(role, data_path, choice, allowed) for role in ROLES}


def _checked_choice(data_path: Path, choice: dict, allowed) -> dict[str, str]:
    """The files ``choice`` names, each checked to be one of its kind: a file
    inside the data roots (a refused one and a missing one answer alike) that
    parses, the ``.out`` listing the data file's output. ValueError, saying
    which, otherwise. An empty path clears its role."""
    clean: dict[str, str] = {}
    parts = _parts(data_path)
    for role in ROLES:
        raw = choice.get(role)
        if raw is None:
            continue
        raw = str(raw).strip()
        if not raw:
            clean[role] = ""
            continue
        try:
            path = Path(raw).expanduser().resolve()
            ok = path.is_file() and (allowed is None or allowed(str(path)))
        except OSError:
            ok = False
        if not ok:
            raise ValueError(f"{LABELS[role]}: {raw} is not a file this backend can read.")
        try:
            if role == "out":
                records = parse_out(path)
                if not records:
                    raise ValueError(f"{path.name} lists no outputs.")
                if parts is not None and not any(r.index == parts[2] for r in records):
                    raise ValueError(f"{path.name} does not list output {parts[2]}.")
            elif role == "grid":
                parse_grid(path)
            elif not _usable_definitions(path):
                raise ValueError(f"{path.name} sets none of UNIT_DENSITY, UNIT_LENGTH or "
                                 "UNIT_VELOCITY to a number.")
        except (OSError, ValueError) as exc:
            raise ValueError(f"{LABELS[role]}: {exc}") from None
        clean[role] = str(path)
    return clean


def remember_companions(data_path: str | Path, choice: dict | None, forget: bool = False,
                        allowed=None, by: str = "") -> dict[str, str]:
    """Keep the files the user chose for the run folder of ``data_path``, so
    its outputs open without asking. Each is checked (:func:`_checked_choice`)
    and, with the others already kept, they must describe the data file: a
    grid or ``.out`` its size does not match is refused and nothing is kept.
    ``forget`` drops what was kept for the folder first; an empty path drops
    one role. Returns what is kept for the folder."""
    data_path = Path(data_path)
    clean = _checked_choice(data_path, choice or {}, allowed)
    if clean and data_path.is_file() and _parts(data_path) is not None:
        effective = {r: v for r, v in {**({} if forget else _saved(data_path)), **clean}.items()
                     if v}
        located = _located(data_path, effective, allowed)
        if isinstance(located, _Mismatch):
            raise ValueError(str(located))
        if not isinstance(located, str):
            pluto_variable(data_path, choice=effective, allowed=allowed)
    from .vbt_byte_order_store import _exclusive, _write  # noqa: PLC0415
    store = companions_store()
    key = run_folder_key(data_path)
    with _STORE_LOCK, _exclusive(store):
        try:
            entries = json.loads(store.read_text("utf-8"))
            if not isinstance(entries, dict):
                entries = {}
        except (OSError, ValueError):
            entries = {}
        runs = entries.setdefault("runs", {})
        if forget:
            runs.pop(key, None)
        kept = runs.setdefault(key, {})
        for role, path in clean.items():
            if path:
                kept[role] = path
            else:
                kept.pop(role, None)
        if not kept:
            runs.pop(key, None)
        result = dict(runs.get(key, {}))
        _write(store, entries)
    logger.info("[pluto-companions] %s: %s by %s", key,
                ", ".join(sorted(clean)) or ("forgotten" if forget else "unchanged"),
                by or "unknown")
    return result


def forget_store() -> None:
    """Forget every choice (tests)."""
    try:
        os.unlink(companions_store())
    except OSError:
        pass


def looks_pluto(path: str | Path) -> bool:
    """Whether ``path`` is named as PLUTO names its data files
    (``<var>.NNNN.dbl|flt``), whatever lies beside it."""
    return _parts(path) is not None


# ── A single variable without its .out ───────────────────────────────────────

class _Mismatch(str):
    """A reason that is a contradiction between files (a size the grid does not
    give), not a file that is missing: a choice that causes it is refused."""


def _deduced_record(data_path: Path, parts, grid: PlutoGrid) -> PlutoOutput | str:
    """The output a single-variable data file (``rho.0000.dbl``) is when no
    ``.out`` is found: ``multiple_files`` mode, the variable its name, the
    sample type its extension, the size checked against the grid. The byte
    order is the one the samples read plausibly in (PLUTO writes the
    machine's own). Time and step are not in the name: zero. A string says why
    it is not one."""
    _directory, var, number, ext = parts
    name = data_path.name
    if var == "data":
        return (f"{name} holds every variable of the output one after the other: the "
                f"variable names are in {EXTENSIONS[ext][0]}, which was not found: choose it.")
    if not is_cell_variable(var):
        return f"{var} is a face-centred field, not one value per cell."
    kind = EXTENSIONS[ext][1]
    itemsize = np.dtype(kind).itemsize
    expected = grid.cells * itemsize
    size = data_path.stat().st_size
    if size != expected:
        as_ = "float64" if itemsize == 8 else "float32"
        other = grid.cells * (4 if itemsize == 8 else 8)
        hint = (f" (it would fit as {'float32' if itemsize == 8 else 'float64'})"
                if size == other else "")
        return _Mismatch(
            f"{name} holds {size} bytes; {GRID_NAME} describes {grid.cells} cells, {expected} "
            f"bytes as one {as_} variable{hint}. It is not one variable of this grid (a file "
            f"of several variables needs its {EXTENSIONS[ext][0]}).")
    try:
        endian = _plausible_endian(data_path, kind)
    except ValueError as exc:
        return _Mismatch(str(exc))
    return PlutoOutput(number, 0.0, 0.0, 0, "multiple_files", endian, (var,), deduced=True)


def _plausible_endian(path: Path, kind: str) -> str:
    """Little or big: the byte order in which a strided sample of the file reads
    as numbers a simulation holds, zero or between 1e-30 and 1e30 in magnitude
    (1e-100 and 1e100 for doubles): a byte-swapped double of ordinary size is a
    denormal or an astronomical number. Only an order that is plausible and the
    other is not is taken; a file that reads as plausible numbers either way
    (a field of one value, 0.1 in float32) is ambiguous and refused, since the
    wrong order would be read as data. A file of zeros reads the same in both.
    ValueError when no order, or both, will do."""
    itemsize = np.dtype(kind).itemsize
    count = os.path.getsize(path) // itemsize
    step = max(1, count // 4096)
    picks = []
    with open(path, "rb") as fh:
        for i in range(0, count, step):
            fh.seek(i * itemsize)
            picks.append(fh.read(itemsize))
    raw = b"".join(picks)
    bound = 1e100 if itemsize == 8 else 1e30
    plausible = {}
    for endian, mark in (("little", "<"), ("big", ">")):
        values = np.abs(np.frombuffer(raw, dtype=np.dtype(mark + kind)).astype(np.float64))
        with np.errstate(invalid="ignore"):
            sane = np.isfinite(values) & ((values == 0) | ((values > 1.0 / bound)
                                                           & (values < bound)))
        plausible[endian] = float(np.mean(sane)) >= 0.9
    if plausible["little"] and plausible["big"]:
        if not any(raw):
            return "little"
        raise ValueError(
            f"{path.name} reads as plausible numbers in either byte order (a field of "
            f"one value, for instance): its byte order is only in the {EXTENSIONS[path.suffix.lower()][0]}, "
            "which is needed.")
    if plausible["little"] or plausible["big"]:
        return "little" if plausible["little"] else "big"
    raise ValueError(f"{path.name} does not read as numbers in either byte order.")


@dataclass(frozen=True)
class _Located:
    out: Path | None
    grid: Path
    record: PlutoOutput
    parts: tuple


def _located(path: str | Path, choice: dict | None = None, allowed=None) -> _Located | str:
    """The ``.out``, grid and record of a data file, or the sentence saying
    what is missing or does not agree. With no ``.out`` the record is deduced
    from the name and the grid when the file is one variable."""
    parts = _parts(path)
    if parts is None:
        return f"{Path(path).name} is not named as PLUTO names its data files " \
               f"(<variable>.NNNN.dbl|flt)."
    _directory, var, number, ext = parts
    out = find_companion("out", path, choice, allowed).path
    grid = find_companion("grid", path, choice, allowed).path
    record = None
    if out is not None:
        try:
            record = output_record(out, number)
        except (OSError, ValueError) as exc:
            return _Mismatch(f"{out}: {exc}")
        if record is None:
            return _Mismatch(f"{out.name} does not list output {number}.")
        if record.mode == "single_file" and var != "data":
            return _Mismatch(f"{out.name} says output {number} is one file "
                             f"(data.{number:04d}{ext}), not {Path(path).name}.")
        if record.mode == "multiple_files" and var not in record.variables:
            return _Mismatch(f"{out.name} does not list the variable {var} for output "
                             f"{number}.")
    if grid is None:
        return (f"The {GRID_NAME} that gives the grid was not found beside the data or in the "
                "folders above it: choose it.")
    if record is None:
        try:
            record = _deduced_record(Path(path), parts, parse_grid(grid))
        except (OSError, ValueError) as exc:
            return _Mismatch(f"{grid}: {exc}")
        if isinstance(record, str):
            return record
    return _Located(out, grid, record, parts)


def _sources(path: str | Path, choice: dict | None = None, allowed=None):
    """``(out file or None, grid file, record, parts)`` of a data file, or None
    when it is not a readable PLUTO output (:func:`why_not_pluto` says why)."""
    located = _located(path, choice, allowed)
    if isinstance(located, str):
        return None
    return located.out, located.grid, located.record, located.parts


def why_not_pluto(path: str | Path, choice: dict | None = None, allowed=None) -> str:
    """The sentence saying what stops ``path`` opening as a PLUTO variable (a
    companion not found, a size that does not match); "" when nothing does."""
    located = _located(path, choice, allowed)
    return located if isinstance(located, str) else ""


def is_pluto(path: str | Path) -> bool:
    """Whether ``path`` is a PLUTO data file whose companions are found: its
    ``.out`` and grid or, for a single variable, its grid alone."""
    return _sources(path) is not None


def companion_status(path: str | Path, choice: dict | None = None, allowed=None) -> dict:
    """What the client shows to choose the files of a PLUTO data file: one row
    per companion with the path found (if any) and how, whether it is needed,
    and whether the output opens as it is (``complete``; else ``reason``).
    ``out`` is not needed for a single-variable file (``rho.0000.dbl``): its
    name and size say what it is."""
    parts = _parts(path)
    found = find_companions(path, choice, allowed)
    single = parts is not None and parts[1] != "data"
    located = _located(path, choice, allowed)
    complete = not isinstance(located, str)
    rows = [{
        "role": role, "label": LABELS[role],
        "required": role == "grid" or (role == "out" and not single),
        "path": str(found[role].path) if found[role].path else "",
        "how": found[role].how,
        "note": ("optional: the variable is read from the file name and size"
                 if role == "out" and single else
                 "optional: gives the physical units" if role == "definitions" else ""),
    } for role in ROLES]
    return {"data": str(path), "complete": complete, "reason": "" if complete else str(located),
            "deduced": complete and located.record.deduced, "files": rows}


def pluto_variable(data_path: str | Path, name: str | None = None,
                   index: int | None = None, choice: dict | None = None,
                   allowed=None) -> PlutoVariable:
    """Variable ``name`` (else number ``index`` of the ``.out`` line, else the
    file's own: ``rho.0000.flt``'s ``rho``, ``data.0000.dbl``'s first) of the
    data file ``data_path``, its file's size checked against the grid."""
    located = _located(data_path, choice, allowed)
    if isinstance(located, str):
        raise ValueError(f"{data_path}: {located}")
    out, grid_path, record, (directory, file_var, number, ext) = located.out, located.grid, \
        located.record, located.parts
    grid = parse_grid(grid_path)
    if name is None:
        if index is not None:
            if not 0 <= int(index) < len(record.variables):
                raise ValueError(f"variable {index} outside 0..{len(record.variables) - 1} "
                                 f"of {data_path}")
            name = record.variables[int(index)]
        else:
            name = record.variables[0] if record.mode == "single_file" else file_var
    if name not in record.variables:
        raise ValueError(f"output {number} has no variable {name!r} "
                         f"(it has {', '.join(record.variables)})")
    if not is_cell_variable(name):
        raise ValueError(f"{name} is a face-centred field, not one value per cell.")
    if record.mode == "multiple_files" and name != file_var:
        raise ValueError(f"{Path(data_path).name} holds {file_var}, not {name}.")
    dtype = np.dtype(("<" if record.endian == "little" else ">") + EXTENSIONS[ext][1])
    shape = _variable_shape(grid, name)
    var_bytes = int(np.prod(shape)) * dtype.itemsize
    if record.mode == "single_file":
        offset = sum(int(np.prod(_variable_shape(grid, v))) * dtype.itemsize
                     for v in record.variables[: record.variables.index(name)])
        expected = sum(int(np.prod(_variable_shape(grid, v))) * dtype.itemsize
                       for v in record.variables)
    else:
        offset, expected = 0, var_bytes
    size = Path(data_path).stat().st_size
    if size != expected:
        raise ValueError(f"{data_path} holds {size} bytes; {GRID_NAME} and "
                         f"{out.name if out else 'its name'} describe {expected}.")
    return PlutoVariable(str(data_path), name, record.variables.index(name), offset, dtype,
                         shape, str(out) if out else "", str(grid_path), record, grid)


def pluto_field(data_path: str | Path, name: str | None = None) -> np.memmap:
    """Variable ``name`` memory-mapped in place as a (z, y, x) array."""
    var = pluto_variable(data_path, name)
    return np.memmap(var.data_path, dtype=var.dtype, mode="r", shape=var.shape,
                     offset=var.offset)


def variable_file(record: PlutoOutput, directory: Path, ext: str, name: str) -> Path:
    """The file holding variable ``name`` of output ``record``."""
    stem = "data" if record.mode == "single_file" else name
    return directory / f"{stem}.{record.index:04d}{ext}"


# ── References ───────────────────────────────────────────────────────────────

def pluto_ref(data_path: str | Path, name: str) -> str:
    return f"{split_ref(data_path)[0]}{REF_SEP}{name}"


def split_ref(path: str | Path) -> tuple[str, str | None]:
    """``(data path, variable)`` of a reference; ``(path, None)`` else."""
    text = str(path)
    base, sep, name = text.rpartition(REF_SEP)
    if sep and name:
        return base, name
    return text, None


def is_pluto_ref(path: str | Path) -> bool:
    """Whether ``path`` is a PLUTO variable reference, from the string alone."""
    return split_ref(path)[1] is not None


def resolve(path: str | Path, hdu: int | None = None) -> PlutoVariable | None:
    """The variable ``path`` stands for: a reference, or a data file with
    ``hdu`` the variable's index in the ``.out`` line (None: the file's own).
    None when ``path`` is neither; an error when it is one that cannot be read."""
    base, name = split_ref(path)
    if name is not None:
        return pluto_variable(base, name)
    if _parts(base) is None or not is_pluto(base):
        return None
    return pluto_variable(base, index=hdu)


def _newest_output(out_path: Path) -> PlutoOutput | None:
    records = _out_records(out_path)
    return max(records, key=lambda r: r.index) if records else None


def present_variables(record: PlutoOutput, directory: Path, ext: str) -> list[tuple[str, Path]]:
    """``(name, file)`` of the output's cell variables whose file is there."""
    found = []
    for name in record.variables:
        if not is_cell_variable(name):
            continue
        path = variable_file(record, directory, ext, name)
        if path.is_file():
            found.append((name, path))
    return found


def pluto_dataset_path(path: str | Path, name: str | None = None,
                       choice: dict | None = None, allowed=None) -> str | None:
    """The reference /v1/datasets/open registers for a PLUTO output given by a
    data file, a reference or its ``.out`` (the newest output's first variable
    present); None when ``path`` is none of them or does not open. ``choice``
    and ``allowed`` as for :func:`find_companion`."""
    base, ref_name = split_ref(path)
    name = name or ref_name
    base_path = Path(base)
    if base_path.name in OUT_NAMES:
        if not base_path.is_file():
            return None
        try:
            record = _newest_output(base_path)
        except (OSError, ValueError):
            return None
        if record is None:
            return None
        ext = "." + base_path.name.split(".")[0]
        present = present_variables(record, base_path.parent, ext)
        if name is not None:
            present = [(n, p) for n, p in present if n == name]
        if not present:
            return None
        base_path = present[0][1]
        name = present[0][0]
    try:
        var = pluto_variable(base_path, name, choice=choice, allowed=allowed)
    except (OSError, ValueError):
        return None
    return pluto_ref(var.data_path, var.name)


def pluto_fields(path: str | Path) -> list[dict]:
    """Every cell variable of the output ``path`` (a data file or reference)
    belongs to, whose file is present, with the reference opening it."""
    sources = _sources(split_ref(path)[0])
    if sources is None:
        return []
    _out, _grid, record, (directory, _var, _num, ext) = sources
    return [{"name": name, "path": pluto_ref(file, name)}
            for name, file in present_variables(record, directory, ext)]


# ── As a FITS cube ───────────────────────────────────────────────────────────

def pluto_fits_header(var: PlutoVariable):
    """The header the variable is read with as a FITS cube. A uniform Cartesian
    grid: linear X, Y, Z axes at the cells' spacing, CRVAL the first cell's
    centre. Otherwise the axes count cells (CDELT 1, CRVAL 1 at the first,
    grid.out's numbering), and PLUTOGRD = 'INDEX' with PLUTOWHY say why."""
    from astropy.io import fits  # noqa: PLC0415

    grid = var.grid
    reason = grid.index_reason()
    hdr = fits.Header()
    hdr["SIMPLE"] = True
    hdr["BITPIX"] = -32 if var.dtype.itemsize == 4 else -64
    hdr["NAXIS"] = 3
    for axis, (ax, n, name) in enumerate(zip(grid.axes, var.shape[::-1], "XYZ"), start=1):
        hdr[f"NAXIS{axis}"] = int(n)
        # X/Y/Z on both: the cube viewer then knows the axes are space, not a
        # spectrum, and keeps its spectral tools off.
        hdr[f"CTYPE{axis}"] = name
        hdr[f"CRPIX{axis}"] = 1.0
        if reason:
            hdr[f"CRVAL{axis}"] = 1.0
            hdr[f"CDELT{axis}"] = 1.0
            hdr[f"CNAME{axis}"] = f"x{axis} cell index"
        else:
            hdr[f"CRVAL{axis}"] = ax.origin
            hdr[f"CDELT{axis}"] = ax.spacing
    hdr["OBJECT"] = var.name
    hdr["PLUTOVAR"] = (var.name, "PLUTO variable")
    if not var.record.deduced:      # a file read without its .out has no time or step
        hdr["PLUTOTIM"] = (var.record.time, "PLUTO output time (code units)")
        hdr["PLUTOSTP"] = (var.record.step, "PLUTO integration step")
    hdr["PLUTONUM"] = (var.record.index, "PLUTO output number")
    hdr["PLUTOGEO"] = (grid.geometry, "PLUTO grid geometry")
    if reason:
        hdr["PLUTOGRD"] = ("INDEX", "axes count cells, not coordinates")
        hdr["PLUTOWHY"] = (reason[:60], "why the axes count cells")
    else:
        hdr["PLUTOGRD"] = ("UNIFORM", "axes are coordinates (code units)")
    return hdr


# ── A Cartesian view of a variable (app/compute/pluto_cartesian.py) ──────────

#: A variable resampled onto a uniform Cartesian grid is a FITS cube of this
#: name, its source variable's reference in the card below.
VIEW_SUFFIX = ".pluto-cartesian.fits"
SOURCE_KEY = "PLUTOSRC"


def view_source(path: str | Path) -> str | None:
    """The PLUTO variable reference a Cartesian-view cube was resampled from
    (its ``PLUTOSRC`` card), so its values and coordinates are shown in that
    run's physical units; None for any other file."""
    from .physical_units import view_card  # noqa: PLC0415
    return view_card(path, VIEW_SUFFIX, SOURCE_KEY)
