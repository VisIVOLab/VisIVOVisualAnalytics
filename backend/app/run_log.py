"""Plain-text run logs of a Gadget-3 / OpenGadget simulation (issue #595).

A run writes, besides its snapshots, small text files with one line per time
step: the star-formation log (``sfr.txt``), the global black-hole log
(``blackholes.txt``) and others. The simulators plot one column against
another to see how a run is going. This module reads such a file (whitespace
separated, an optional ``#`` header) and gives its columns in physical units;
the client plots them.

* **Layout.** Names come, in order, from the ones the user gave, the file's own
  header, the documented layout of the code for the logs it is known for
  (:data:`PRESETS`), else ``col1, col2 ...``. Every column has a *kind* that says
  what unit conversion it needs (``time``, ``mass``, ``rate``, ``msun_yr``,
  ``count``, ``value``).
* **Units.** The time column of a cosmological run is a scale factor: redshift
  and cosmic time are added as columns, with the run's cosmology from its
  parameter file (:func:`bh_details.resolve_units`, the one the black-hole
  histories use). Masses and mass rates go from code units to Msun and Msun/yr.
* **Following a run.** ``read`` takes the byte offset the caller has read up to
  and answers with the rows after it only; a line without its newline is waited
  for, so a line the code is still writing is never half-read. A file that is
  shorter than the offset, or whose first bytes are not the ones seen before, is
  read again from its start (``reset``).

Nothing of a real run is kept here: the layouts are the documented ones of the
code's source, and the columns of a log that does not match say so instead of
being guessed.
"""
from __future__ import annotations

import hashlib
import math
import os
import re
import time
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

#: The most bytes read from a file in one call; a longer tail is read in several
#: (the answer says ``more``).
CHUNK_BYTES = 64 << 20
#: How much of the start of a file is looked at for its header and column count.
HEAD_BYTES = 64 << 10
#: Bytes of the start of the file whose hash tells that the file is the same one.
FINGERPRINT_BYTES = 4096
#: A last line without a newline is taken as complete when the file has not
#: changed for this long and the line has every column.
QUIET_SECONDS = 5.0

KINDS = ("time", "mass", "rate", "msun_yr", "count", "value")
TIME_KINDS = ("auto", "scale_factor", "code_time", "none")

#: Names a column of a header is taken as the time of the run by.
_TIME_NAMES = {"time", "t", "a", "scale_factor", "scalefactor", "expansion_factor",
               "scale", "aexp"}


@dataclass(frozen=True)
class Col:
    name: str
    kind: str = "value"
    label: str = ""
    #: The unit of a column that is not converted (``count``, ``value``, ``msun_yr``).
    unit: str = ""


@dataclass(frozen=True)
class Suggestion:
    """A plot to offer for a known log: the x column, the y columns and the axes."""
    title: str
    x: tuple[str, ...]          # the first of these the run can give is used
    y: tuple[str, ...]
    logy: bool = True
    logx: bool = False


@dataclass(frozen=True)
class Preset:
    key: str
    description: str
    columns: tuple[Col, ...]
    plots: tuple[Suggestion, ...] = ()
    #: Said with the layout: where it is from, and that it is the documented one.
    note: str = ""


#: ``sfr.txt`` as ``sfr.c`` of Gadget-2/3 writes it: ``fprintf(FdSfr, "%g %g %g %g %g\n",
#: All.Time, total_sm, totsfrrate, rate_in_msunperyear, total_sum_mass_stars)``.
_SFR = Preset(
    key="sfr",
    description="Star-formation log (sfr.txt)",
    columns=(
        Col("time", "time", "Time"),
        Col("stars_formed", "mass", "Stellar mass formed in the step"),
        Col("sfr_gas", "msun_yr", "Star formation rate of the gas", "Msun/yr"),
        Col("sfr_formed", "msun_yr", "Star formation rate of the step", "Msun/yr"),
        Col("stellar_mass", "mass", "Total stellar mass"),
    ),
    plots=(
        Suggestion("Star formation rate against redshift", ("redshift", "time"), ("sfr_gas",)),
        Suggestion("Star formation rate against cosmic time",
                   ("time_gyr", "time"), ("sfr_gas",)),
        Suggestion("Stellar mass against cosmic time",
                   ("time_gyr", "time"), ("stellar_mass",)),
    ),
    note="Columns of the star-formation log as the code's source documents them (time, stellar "
         "mass formed in the step, SFR of the gas, SFR of the step, total stellar mass). If your "
         "code writes another layout, name the columns once.")

#: ``blackholes.txt`` of the Gadget-3 black-hole module: time, number of black holes, their
#: total (dynamical) mass, the accretion rate, the total mass of the black holes' own
#: variable and the Eddington rate.
_BLACKHOLES = Preset(
    key="blackholes",
    description="Black-hole log (blackholes.txt)",
    columns=(
        Col("time", "time", "Time"),
        Col("n_bh", "count", "Number of black holes"),
        Col("bh_mass", "mass", "Total black-hole mass"),
        Col("bh_mdot", "rate", "Total accretion rate"),
        Col("bh_mass_real", "mass", "Total black-hole dynamical mass"),
        Col("bh_mdot_edd", "rate", "Total Eddington accretion rate"),
    ),
    plots=(
        Suggestion("Black-hole mass against cosmic time",
                   ("time_gyr", "time"), ("bh_mass",)),
        Suggestion("Black-hole accretion rate against cosmic time",
                   ("time_gyr", "time"), ("bh_mdot", "bh_mdot_edd")),
        Suggestion("Number of black holes against redshift",
                   ("redshift", "time"), ("n_bh",), logy=False),
    ),
    note="Columns of the global black-hole log as the Gadget-3 module documents them (time, "
         "number, total mass, accretion rate, dynamical mass, Eddington rate). If your code "
         "writes another layout, name the columns once.")

PRESETS = {p.key: p for p in (_SFR, _BLACKHOLES)}

#: The names of the files the codes write, to the preset: ``sfr.txt``, ``sfr_1.txt``,
#: ``blackholes.txt`` ... (not ``blackhole_details``, one file per task, which is another
#: reader: :mod:`bh_details`).
_NAME = re.compile(r"^(sfr|blackholes)([_.-]?\d*)(\.(txt|dat|log))?$", re.I)


def preset_key_for(name: str) -> str | None:
    """The preset a file name is of the logs of (``sfr.txt`` -> ``"sfr"``), or None."""
    m = _NAME.match(Path(name).name)
    return m.group(1).lower() if m else None


def looks_like_run_log(path: str | Path, head: bytes) -> bool:
    """Whether a text file is one of the logs by name and has numbers in its first line: what
    the classifier asks, so that no table is taken for a log by its content alone."""
    if preset_key_for(Path(path).name) is None:
        return False
    for line in head.decode("utf-8", errors="replace").splitlines():
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        return _floats(line) is not None and len(line.split()) >= 2
    return False


# ── Reading ──────────────────────────────────────────────────────────────────

def _floats(line: str) -> list[float] | None:
    try:
        return [float(t) for t in line.replace(",", " ").split()]
    except ValueError:
        return None


def _header_names(comments: list[str], ncols: int) -> list[str] | None:
    """The column names of the last comment line before the data that has one name per
    column (``# time sfr`` or ``# time, sfr``)."""
    for text in reversed(comments):
        names = [t for t in re.split(r"[\s,;]+", text.lstrip("#").strip()) if t]
        if len(names) == ncols and all(not _is_number(t) for t in names):
            return names
    return None


def _is_number(text: str) -> bool:
    try:
        float(text)
    except ValueError:
        return False
    return True


def _clean_names(names: list[str]) -> list[str]:
    out: list[str] = []
    for i, raw in enumerate(names):
        name = re.sub(r"[^\w.\-+]+", "_", raw.strip()).strip("_") or f"col{i + 1}"
        base, k = name, 2
        while name in out:
            name, k = f"{base}_{k}", k + 1
        out.append(name)
    return out


@dataclass
class Layout:
    ncols: int
    columns: list[Col]
    source: str                    # "given", "header", "preset" or "generic"
    preset: str | None = None
    note: str = ""
    header_lines: int = 0


def _kind_of_name(name: str) -> str:
    return "time" if name.lower() in _TIME_NAMES else "value"


def head_layout(path: Path, given: list[Col] | None = None) -> Layout:
    """The columns of a file, from the start of it (see the module text for the order)."""
    with open(path, "rb") as fh:
        head = fh.read(HEAD_BYTES)
    comments: list[str] = []
    ncols = 0
    headerish: list[str] | None = None
    for raw in head.decode("utf-8", errors="replace").splitlines():
        line = raw.strip()
        if not line:
            continue
        if line.startswith("#"):
            comments.append(line)
            continue
        if _floats(line) is not None:
            ncols = len(line.replace(",", " ").split())
            break
        # A header without the comment sign: words, then numbers below.
        headerish = [t for t in re.split(r"[\s,;]+", line) if t]
        comments.append("# " + line)
    key = preset_key_for(path.name)
    if given and ncols and len(given) == ncols:
        return Layout(ncols, list(given), "given", key, header_lines=len(comments))
    if given and ncols:
        note = (f"The {len(given)} column names given do not fit the {ncols} columns of the "
                f"file and were not used.")
    else:
        note = ""
    if not ncols:
        ncols = len(headerish) if headerish else 0
    named = _header_names(comments, ncols) if ncols else None
    if named:
        cols = [Col(n, _kind_of_name(n)) for n in _clean_names(named)]
        return Layout(ncols, cols, "header", key, note, len(comments))
    preset = PRESETS.get(key) if key else None
    if preset is not None and len(preset.columns) == ncols:
        return Layout(ncols, list(preset.columns), "preset", key,
                      (note + " " + preset.note).strip(), len(comments))
    if preset is not None and ncols:
        note = (note + f" This looks like the {preset.description.lower()} but has {ncols} "
                f"columns where the documented layout has {len(preset.columns)}: name them "
                f"once.").strip()
    cols = [Col(f"col{i + 1}") for i in range(ncols)]
    return Layout(ncols, cols, "generic", key, note, len(comments))


def fingerprint(path: Path, upto: int) -> str:
    """The identity of the start of a file: its first bytes (at most
    :data:`FINGERPRINT_BYTES` and ``upto``) hashed, with how many, and the file's inode
    (a log replaced by a longer one that starts the same is another file)."""
    n = max(0, min(FINGERPRINT_BYTES, upto))
    with open(path, "rb") as fh:
        digest = hashlib.sha1(fh.read(n)).hexdigest()
    return f"{n}:{digest}:{os.stat(path).st_ino}"


def _fingerprint_matches(path: Path, value: str) -> bool:
    try:
        n_text, digest, *rest = value.split(":")
        n = int(n_text)
    except ValueError:
        return False
    # The count is the caller's: never read more than a fingerprint covers.
    if not 0 <= n <= FINGERPRINT_BYTES:
        return False
    if rest and rest[0] != str(os.stat(path).st_ino):
        return False
    with open(path, "rb") as fh:
        return hashlib.sha1(fh.read(n)).hexdigest() == digest


def _parse(text: str, ncols: int) -> tuple[np.ndarray, int]:
    """The rows of ``text`` that have ``ncols`` numbers, and how many lines were skipped
    (comments and empty lines are not counted)."""
    rows: list[list[float]] = []
    skipped = 0
    for raw in text.splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        values = _floats(line)
        if values is None or len(values) != ncols:
            skipped += 1
            continue
        rows.append(values)
    if not rows:
        return np.empty((0, ncols)), skipped
    return np.asarray(rows, dtype=np.float64), skipped


@dataclass
class Chunk:
    rows: np.ndarray                 # (n, ncols)
    next_offset: int
    size: int
    mtime: float
    reset: bool
    more: bool
    skipped: int
    stride: int
    waiting_bytes: int               # a started line without its newline, not read yet
    fingerprint: str
    #: Byte where the last row starts when that row was taken without its newline (-1: none).
    #: The caller asks again from there: the line may have been finished since, and then the
    #: row it holds is replaced by the complete one.
    tentative_start: int = -1


def read_chunk(path: Path, layout: Layout, offset: int = 0, known: str | None = None,
               max_rows: int = 100000, now: float | None = None) -> Chunk:
    """The complete lines of the file after byte ``offset`` (see the module text). ``known``
    is the fingerprint of the file as it was last read. ``max_rows`` thins a long read
    (every k-th row and the last). The last line of a file that has been still for
    :data:`QUIET_SECONDS` counts without its newline, as a *tentative* row: ``tentative_start``
    says where it starts, so that a writer that paused mid-number and finishes it later has
    that row read again, not skipped."""
    st = os.stat(path)
    size = st.st_size
    reset = False
    if offset and (offset > size or (known and not _fingerprint_matches(path, known))):
        offset, reset = 0, True
    ncols = layout.ncols
    with open(path, "rb") as fh:
        fh.seek(offset)
        data = fh.read(min(CHUNK_BYTES, max(0, size - offset)))
    more = offset + len(data) < size
    cut = data.rfind(b"\n") + 1
    complete, tail = data[:cut], data[cut:]
    rows, skipped = _parse(complete.decode("utf-8", errors="replace"), ncols) if ncols else (
        np.empty((0, 0)), 0)
    consumed = len(complete)
    waiting = len(tail)
    tentative = -1
    if tail and not more and ncols:
        # The code's own last line may have no newline when the run has ended: taken when it
        # has every column and the file has been still for a while.
        age = (now if now is not None else time.time()) - st.st_mtime
        last = _floats(tail.decode("utf-8", errors="replace"))
        if age >= QUIET_SECONDS and last is not None and len(last) == ncols:
            rows = np.vstack([rows, np.asarray([last])]) if len(rows) else np.asarray([last])
            tentative = offset + cut
            consumed, waiting = len(data), 0
    stride = 1
    if len(rows) > max_rows > 0:
        stride = int(math.ceil(len(rows) / max_rows))
        keep = np.unique(np.concatenate([np.arange(0, len(rows), stride), [len(rows) - 1]]))
        rows = rows[keep]
    nxt = offset + consumed
    # The identity covers what comes before a tentative row only: that row may change.
    return Chunk(rows, nxt, size, st.st_mtime, reset, more, skipped, stride, waiting,
                 fingerprint(path, tentative if tentative >= 0 else nxt), tentative)


# ── Units and the answer ─────────────────────────────────────────────────────

_UNITS_CACHE: dict[tuple, object] = {}


def _units(parameters: Path | None, request_cosmology: tuple, comoving: bool, a_max: float):
    from . import bh_details  # noqa: PLC0415 - light: numpy only

    key = (str(parameters), parameters.stat().st_mtime_ns if parameters else 0,
           request_cosmology, comoving, a_max)
    hit = _UNITS_CACHE.get(key)
    if hit is None:
        omega0, omega_lambda, hubble = request_cosmology
        hit = bh_details.resolve_units(
            None, omega0=omega0, omega_lambda=omega_lambda, hubble=hubble, comoving=comoving,
            t_max=a_max, parameters=parameters)
        if len(_UNITS_CACHE) >= 32:
            _UNITS_CACHE.clear()
        _UNITS_CACHE[key] = hit
    return hit


def _on_valid(convert, t: np.ndarray, allow_zero: bool = False) -> np.ndarray | None:
    """``convert`` of the times that are finite and above zero (zero too for a code time: an
    isolated run starts at TimeBegin = 0), NaN elsewhere (the cosmic clock cannot take a NaN
    or an infinity, and a scale factor is above zero); None when the run cannot give it."""
    ok = np.isfinite(t) & ((t >= 0) if allow_zero else (t > 0))
    probe = convert(t[ok][:1] if ok.any() else np.asarray([1.0]))
    if probe is None:
        return None
    out = np.full(t.shape, np.nan)
    if ok.any():
        out[ok] = convert(t[ok])
    return out


def _json_list(values: np.ndarray) -> list:
    a = np.asarray(values, dtype=np.float64)
    return [v if math.isfinite(v) else None for v in a.tolist()]


@dataclass
class Answer:
    layout: Layout
    chunk: Chunk
    columns: list[dict]
    data: dict[str, list]
    time_kind: str
    units: dict
    notes: list[str] = field(default_factory=list)
    suggested: list[dict] = field(default_factory=list)


def _time_column(layout: Layout) -> int | None:
    for i, col in enumerate(layout.columns):
        if col.kind == "time":
            return i
    return None


def _decide_time_kind(requested: str, parameters: Path | None, rows: np.ndarray,
                      tcol: int | None, notes: list[str]) -> str:
    """``scale_factor`` or ``code_time`` (or ``none`` without a time column), from what was
    asked, else the parameter file's ComovingIntegrationOn, else "no time above 1"."""
    if tcol is None:
        return "none"
    if requested in ("scale_factor", "code_time", "none"):
        return requested
    if parameters is not None:
        from . import gadget_snapshot as gs  # noqa: PLC0415

        flag = gs.parameter_values(parameters).get("ComovingIntegrationOn")
        if flag is not None:
            return "code_time" if flag.strip() in ("0", "") else "scale_factor"
    t = rows[:, tcol] if len(rows) else np.empty(0)
    t = t[np.isfinite(t)]
    if len(t) and float(t.max()) > 1.0 + 1e-6:
        notes.append("No parameter file and a time above 1: the time is taken as code time, "
                     "not as a scale factor.")
        return "code_time"
    notes.append("No parameter file: the time of the log is taken as a scale factor (a "
                 "cosmological run) because no entry is above 1. If the run is not "
                 "cosmological, choose Code time.")
    return "scale_factor"


def build_answer(path: Path, chunk: Chunk, layout: Layout, *, parameters: Path | None,
                 cosmology: tuple = (None, None, None), time_kind: str = "auto",
                 physical: bool = True) -> Answer:
    """The columns of the rows read, in physical units when asked, and the derived ones."""
    notes: list[str] = []
    if layout.note:
        notes.append(layout.note)
    rows = chunk.rows
    tcol = _time_column(layout)
    kind = _decide_time_kind(time_kind, parameters, rows, tcol, notes)
    comoving = kind == "scale_factor"
    units = None
    if physical or (kind != "none" and tcol is not None):
        finite_t = rows[:, tcol][np.isfinite(rows[:, tcol])] if tcol is not None and len(rows) \
            else np.empty(0)
        t_max = float(finite_t.max()) if len(finite_t) else 1.0
        # A step of 0.5 above 1 keeps the clock the same from one call to the next.
        a_max = max(1.0, math.ceil(t_max * 2.0) / 2.0)
        try:
            units = _units(parameters, cosmology, comoving, a_max)
        except ValueError as exc:
            notes.append(f"Units not applied: {exc}")
    if units is not None:
        notes.extend(n for n in units.notes if n not in notes)
    columns: list[dict] = []
    data: dict[str, list] = {}
    for i, col in enumerate(layout.columns):
        values = rows[:, i] if len(rows) else np.empty(0)
        unit = col.unit
        label = col.label or col.name
        if col.kind == "time":
            label = "Scale factor a" if comoving else (
                "Time" if kind != "none" else (col.label or col.name))
            unit = "" if comoving else "code units"
        elif col.kind in ("mass", "rate") and physical and units is not None:
            factor = units.mass_factor if col.kind == "mass" else units.rate_factor
            values = values * factor
            unit = units.mass_unit if col.kind == "mass" else "Msun/yr"
        elif col.kind in ("mass", "rate"):
            unit = "code mass" if col.kind == "mass" else "code mass / code time"
        columns.append({"name": col.name, "kind": col.kind, "label": label, "unit": unit,
                        "derived": False})
        data[col.name] = _json_list(values)
    if tcol is not None and units is not None and kind != "none":
        t = rows[:, tcol] if len(rows) else np.empty(0)
        z = _on_valid(units.redshift, t) if comoving else None
        if z is not None:
            columns.append({"name": "redshift", "kind": "derived", "label": "Redshift z",
                            "unit": "", "derived": True})
            data["redshift"] = _json_list(z)
        gyr = _on_valid(units.time_gyr, t, allow_zero=not comoving)
        if gyr is not None:
            columns.append({"name": "time_gyr", "kind": "derived", "derived": True,
                            "label": "Cosmic time" if comoving else "Time", "unit": "Gyr"})
            data["time_gyr"] = _json_list(gyr)
        elif comoving:
            notes.append("No cosmic time: the parameter file (or typed values) gives no "
                         "Omega_0, Omega_Lambda and Hubble parameter.")
    available = {c["name"] for c in columns}
    suggested = []
    preset = PRESETS.get(layout.preset or "")
    if preset is not None and layout.source in ("preset", "given", "header"):
        for plot in preset.plots:
            x = next((name for name in plot.x if name in available), None)
            y = [name for name in plot.y if name in available]
            if x and y:
                suggested.append({"title": plot.title, "x": x, "y": y,
                                  "logx": plot.logx, "logy": plot.logy})
    return Answer(layout, chunk, columns, data, kind,
                  units.describe() if units is not None else {}, notes, suggested)
