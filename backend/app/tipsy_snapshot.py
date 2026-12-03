"""Tipsy binary snapshots (ChaNGa, Gasoline, PKDGRAV) read in place (issue #553).

A Tipsy file is a header and the particles of three families, one record each,
no record markers: ``gas`` first, then ``dark`` matter, then ``star``. Nothing
in it is a magic number, so a file is recognised the way Tipsy itself reads it:
the header's dimension is 1 to 3, the counts add up, and the size of the file
is exactly what the header and the records need.

Header: ``double time`` (the expansion factor in a cosmological run), ``int
nbodies, ndim, nsph, ndark, nstar``, and in the standard file one padding
``int`` more (32 bytes; some writers leave it out, 28 bytes). Both are read; the
size says which. The byte order is big-endian (XDR) in the standard file and
the host's in ChaNGa's native output: both are tried, and the size and the
counts must agree for one of them.

Records (``float``, packed)::

    gas   mass x y z vx vy vz rho temp hsmooth metals phi
    dark  mass x y z vx vy vz eps phi
    star  mass x y z vx vy vz metals tform eps phi

ChaNGa writes positions (and, with ``bDoubleVel``, velocities) as ``double``
when its parameters say so; the parameter file is not read, the file's size
chooses among the three layouts (floats, double positions, double positions
and velocities). A column is a field of the file's own memory map: nothing is
read when a snapshot opens, and a family's columns are its records' fields,
strided views, never a copy.

**ChaNGa auxiliary arrays** are files beside the snapshot named
``<snapshot>.<name>`` (``.iord``, ``.igasorder``, ``.HI``, ``.massform`` ...)
holding one value per particle of the whole file, gas then dark then star:

* binary: an ``int`` count (the snapshot's byte order), then that many 4-byte
  values, or 8-byte values when the file's size says so. ``float`` unless the
  name is one of :data:`INT_ARRAYS` (particle orders), then ``int``;
* ASCII: the count on the first line, then one value a line.

Each valid array is a column of the families it covers (the slice of its
family). A file that is neither (a ``.param``, a ``.log``, a ``.starlog``)
is not an array and is left out. An ASCII array is parsed once, when first
read, and kept until the dataset is closed; a binary one is mapped.

The references are plain strings (they pickle to the pyramid workers and the
render sessions): ``<snapshot>::tipsy-family=gas|dark|star``.

The file states no units and no box: positions, velocities and masses show as
the file's numbers (code units), and nothing is periodic here.
"""
from __future__ import annotations

import os
import re
import threading
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

import numpy as np

REF_SEP = "::tipsy-family="
#: slug -> (label, record fields); a field is ``(name, "pos" | "vel" | "f")``.
FAMILIES: dict[str, tuple[str, tuple[tuple[str, str], ...]]] = {
    "gas": ("gas", (("mass", "f"), ("x", "pos"), ("y", "pos"), ("z", "pos"), ("vx", "vel"),
                    ("vy", "vel"), ("vz", "vel"), ("rho", "f"), ("temp", "f"),
                    ("hsmooth", "f"), ("metals", "f"), ("phi", "f"))),
    "dark": ("dark matter", (("mass", "f"), ("x", "pos"), ("y", "pos"), ("z", "pos"),
                             ("vx", "vel"), ("vy", "vel"), ("vz", "vel"), ("eps", "f"),
                             ("phi", "f"))),
    "star": ("stars", (("mass", "f"), ("x", "pos"), ("y", "pos"), ("z", "pos"), ("vx", "vel"),
                       ("vy", "vel"), ("vz", "vel"), ("metals", "f"), ("tform", "f"),
                       ("eps", "f"), ("phi", "f"))),
}
SLUGS = tuple(FAMILIES)
#: The sample type of positions and velocities in each layout the file's size
#: can show: (name, position dtype, velocity dtype).
LAYOUTS = (("float", "f4", "f4"), ("double positions", "f8", "f4"),
           ("double positions and velocities", "f8", "f8"))
#: Auxiliary arrays of integers (particle orders); every other one is real.
INT_ARRAYS = frozenset({"iord", "iorder", "igasorder", "iorderGas", "iordgas", "ngasorder"})
#: At most this many files beside a snapshot are looked at as arrays.
MAX_AUX = 128
_AUX_NAME = re.compile(r"^[A-Za-z0-9_]+$")
_HEADER_PADDED, _HEADER_PLAIN = 32, 28


# ── references ───────────────────────────────────────────────────────────────

def tipsy_ref(path: str | Path, slug: str) -> str:
    return f"{path}{REF_SEP}{slug}"


def split_ref(path: str | Path) -> tuple[str, str | None]:
    """``(file, family slug)`` of a family reference; ``(path, None)`` for any
    other string."""
    text = str(path)
    base, sep, value = text.rpartition(REF_SEP)
    if sep and value in FAMILIES:
        return base, value
    return text, None


# ── the file ─────────────────────────────────────────────────────────────────

@dataclass(frozen=True)
class Header:
    time: float
    n: int
    ndim: int
    counts: dict            # slug -> particles
    order: str              # ">" | "<"
    padded: bool
    layout: str             # a LAYOUTS name
    pos: str
    vel: str

    @property
    def size(self) -> int:
        return _HEADER_PADDED if self.padded else _HEADER_PLAIN


def _record(slug: str, pos: str, vel: str, order: str) -> np.dtype:
    kinds = {"pos": pos, "vel": vel, "f": "f4"}
    return np.dtype([(name, order + kinds[kind]) for name, kind in FAMILIES[slug][1]])


def _parse(buf: bytes, order: str) -> tuple[float, int, int, tuple[int, int, int]] | None:
    if len(buf) < _HEADER_PLAIN:
        return None
    time = np.frombuffer(buf[:8], dtype=order + "f8")[0]
    n, ndim, ng, nd, ns = (int(v) for v in np.frombuffer(buf[8:28], dtype=order + "i4"))
    if not np.isfinite(time) or not 1 <= ndim <= 3 or min(n, ng, nd, ns) < 0:
        return None
    if n != ng + nd + ns or n == 0:
        return None
    return float(time), n, ndim, (ng, nd, ns)


def detect(path: str | Path) -> Header | None:
    """The header of ``path`` when it is a Tipsy file, else None: judged by the
    counts and the exact size, from the first 32 bytes and the file's size
    only."""
    try:
        size = os.stat(path).st_size
        with open(path, "rb") as fh:
            buf = fh.read(_HEADER_PADDED)
    except OSError:
        return None
    if size < _HEADER_PLAIN + 36:
        return None
    for order in (">", "<"):
        parsed = _parse(buf, order)
        if parsed is None:
            continue
        time, n, ndim, counts = parsed
        for padded in (True, False):
            head = _HEADER_PADDED if padded else _HEADER_PLAIN
            for name, pos, vel in LAYOUTS:
                need = head + sum(c * _record(s, pos, vel, order).itemsize
                                  for s, c in zip(SLUGS, counts))
                if need == size:
                    return Header(time, n, ndim, dict(zip(SLUGS, counts)), order, padded,
                                  name, pos, vel)
    return None


def is_tipsy(path: str | Path) -> bool:
    return detect(path) is not None


def aux_candidates(path: str | Path) -> list[Path]:
    """The files beside a snapshot that may be its arrays (``<name>.<array>``),
    from the directory listing alone: nothing is read."""
    path = Path(path)
    prefix = path.name + "."
    out: list[Path] = []
    try:
        with os.scandir(path.parent) as it:
            for entry in it:
                suffix = entry.name[len(prefix):]
                if (entry.name.startswith(prefix) and _AUX_NAME.match(suffix)
                        and entry.is_file()):
                    out.append(path.parent / entry.name)
                    if len(out) >= MAX_AUX:
                        break
    except OSError:
        return []
    return sorted(out)


@dataclass(frozen=True)
class AuxArray:
    name: str
    path: str
    kind: str               # "binary" | "ascii"
    dtype: np.dtype         # of the values, in the file's byte order
    offset: int             # bytes before the first value (binary)


def _read_aux(path: Path, header: Header) -> AuxArray | None:
    """The array a file is, or None when it is not one of this snapshot."""
    n = header.n
    name = path.name.rsplit(".", 1)[1]
    try:
        size = path.stat().st_size
        with open(path, "rb") as fh:
            first = fh.read(64)
    except OSError:
        return None
    if len(first) < 4:
        return None
    line = first.split(b"\n", 1)[0].strip()
    if line.isdigit() and int(line) == n:
        return AuxArray(name, str(path), "ascii", np.dtype("i8" if name in INT_ARRAYS else "f8"), 0)
    count = int(np.frombuffer(first[:4], dtype=header.order + "i4")[0])
    if count != n:
        return None
    item = (size - 4) / n
    if item not in (4, 8):
        return None
    integer = name in INT_ARRAYS
    kind = ("i" if integer else "f") + str(int(item))
    return AuxArray(name, str(path), "binary", np.dtype(header.order + kind), 4)


class TipsySnapshot:
    """A Tipsy file: its header, the families it holds and its auxiliary
    arrays."""

    def __init__(self, path: str | Path):
        self.path = str(path)
        header = detect(path)
        if header is None:
            raise ValueError(f"{Path(path).name} is not a Tipsy file (counts and size do not "
                             "agree for any byte order and record layout).")
        self.header = header
        starts = {}
        at = header.size
        for slug in SLUGS:
            dtype = self.record_dtype(slug)
            starts[slug] = at
            at += header.counts[slug] * dtype.itemsize
        self._offset = starts
        first = 0
        self._first: dict[str, int] = {}
        for slug in SLUGS:
            self._first[slug] = first
            first += header.counts[slug]
        self.aux: dict[str, AuxArray] = {}
        for candidate in aux_candidates(path):
            found = _read_aux(candidate, header)
            if found is not None and found.name not in self.aux:
                self.aux[found.name] = found
        self._maps: dict[str, np.ndarray] = {}
        self._ascii: dict[str, np.ndarray] = {}
        self._lock = threading.Lock()

    # -- layout ----------------------------------------------------------

    def record_dtype(self, slug: str) -> np.dtype:
        h = self.header
        return _record(slug, h.pos, h.vel, h.order)

    def families(self) -> dict[str, int]:
        """Slug -> particles, for the families that have some."""
        return {s: c for s, c in self.header.counts.items() if c}

    def first_row(self, slug: str) -> int:
        """Where the family's particles start in the whole file's order."""
        return self._first[slug]

    def records(self, slug: str) -> np.ndarray:
        """The family's records, mapped (a structured array: its fields are
        the columns)."""
        with self._lock:
            if slug not in self._maps:
                self._maps[slug] = np.memmap(
                    self.path, dtype=self.record_dtype(slug), mode="r",
                    offset=self._offset[slug], shape=(self.header.counts[slug],))
            return self._maps[slug]

    def aux_values(self, name: str, slug: str) -> np.ndarray:
        """The slice of array ``name`` that belongs to family ``slug``."""
        a = self.aux[name]
        lo = self._first[slug]
        hi = lo + self.header.counts[slug]
        if a.kind == "binary":
            with self._lock:
                if name not in self._maps:
                    self._maps[name] = np.memmap(a.path, dtype=a.dtype, mode="r",
                                                 offset=a.offset, shape=(self.header.n,))
                return self._maps[name][lo:hi]
        with self._lock:
            if name not in self._ascii:
                with open(a.path, "r", encoding="ascii", errors="replace") as fh:
                    tokens = fh.read().split()
                if len(tokens) - 1 != self.header.n:
                    raise ValueError(f"{Path(a.path).name} lists {len(tokens) - 1} values for "
                                     f"{self.header.n} particles.")
                # The dtype the array was declared with: an order stays exact
                # (a float64 holds integers only to 2**53).
                values = np.array(tokens[1:], dtype=a.dtype.newbyteorder("="))
                self._ascii[name] = values
            return self._ascii[name][lo:hi]

    def release(self) -> int:
        """Drop the parsed ASCII arrays and the maps; the bytes of the arrays
        freed. A reader that still has one reads it again."""
        with self._lock:
            freed = sum(int(v.nbytes) for v in self._ascii.values())
            self._ascii, self._maps = {}, {}
        return freed

    def identity_files(self) -> list[str]:
        return [self.path, *[a.path for a in self.aux.values()]]

    def component(self, slug: str) -> "Component":
        if slug not in self.families():
            raise ValueError(f"{Path(self.path).name} has no {slug!r} particles.")
        return Component(self, slug)

    def describe(self) -> dict:
        h = self.header
        return {"format": "tipsy", "file": Path(self.path).name, "time": h.time,
                "ndim": h.ndim, "byte_order": "big" if h.order == ">" else "little",
                "header_bytes": h.size, "layout": h.layout,
                "counts": dict(h.counts), "arrays": sorted(self.aux),
                "periodic": False, "catalogue_kind": "particles"}


class Component:
    """One family of a Tipsy file as named columns, in the file's units: the
    interface the point tables, the catalogue routes and the renderers read."""

    def __init__(self, snapshot: TipsySnapshot, slug: str):
        self._snap = snapshot
        self.slug = slug
        self.num_rows = snapshot.header.counts[slug]
        fields = [name for name, _ in FAMILIES[slug][1]]
        extra = [a for a in sorted(snapshot.aux) if a not in fields]
        self.names = fields + extra
        self.derived: dict[str, str] = {}
        self._fields = set(fields)

    @property
    def snapshot(self) -> TipsySnapshot:
        return self._snap

    @property
    def name(self) -> str:
        return FAMILIES[self.slug][0]

    def _values(self, name: str) -> np.ndarray:
        if name in self._fields:
            return self._snap.records(self.slug)[name]
        return self._snap.aux_values(name, self.slug)

    def column_dtype(self, name: str) -> np.dtype:
        if name not in self.names:
            raise KeyError(name)
        if name in self._fields:
            return self._snap.record_dtype(self.slug)[name].newbyteorder("=")
        return self._snap.aux[name].dtype.newbyteorder("=")

    def take(self, name: str, rows) -> np.ndarray:
        """Selected rows of a column (an integer array, or one integer)."""
        if name not in self.names:
            raise KeyError(name)
        rows = np.asarray(rows, dtype=np.int64)
        scalar = rows.ndim == 0
        index = rows.reshape(-1)
        if index.size and (index.min() < 0 or index.max() >= self.num_rows):
            raise IndexError("particle row outside the component")
        out = np.asarray(self._values(name)[index]).astype(self.column_dtype(name), copy=False)
        return out[0] if scalar else out

    def column(self, name: str) -> np.ndarray:
        return self.take(name, np.arange(self.num_rows, dtype=np.int64))

    def columns(self):
        from .gadget_snapshot import LazyColumns   # noqa: PLC0415
        return LazyColumns(self)

    def periods(self) -> dict[str, float]:
        return {}

    def units(self) -> dict[str, str]:
        """Each column's unit as stored: the file declares none, so the code's."""
        return {n: "code units (the file states no unit)" for n in self.names}

    def physical(self) -> dict[str, dict]:
        return {}

    def describe(self) -> dict:
        return {"name": self.name, "family": self.slug, "num_rows": self.num_rows,
                "catalogue_kind": "particles", "columns": list(self.names),
                "units": self.units(), "physical": {}, "derived": {},
                "mass_from_table": False}


# ── what a route asks ────────────────────────────────────────────────────────

@lru_cache(maxsize=8)
def _cached(path: str, _stamp: tuple, _aux: tuple) -> TipsySnapshot:
    return TipsySnapshot(path)


def open_snapshot(path: str | Path) -> TipsySnapshot:
    """The snapshot a file or a family reference names, kept while the file
    and the arrays beside it are unchanged."""
    base = split_ref(path)[0]
    st = os.stat(base)
    aux = tuple((str(p), s.st_ino, s.st_size, s.st_mtime_ns, s.st_ctime_ns)
                for p in aux_candidates(base) if p.exists() for s in (os.stat(p),))
    return _cached(base, (st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns), aux)


def resolve(path: str | Path) -> Component:
    base, slug = split_ref(path)
    if slug is None:
        raise ValueError(f"{path} names no Tipsy family.")
    return open_snapshot(base).component(slug)


def release(path: str | Path) -> int:
    try:
        return open_snapshot(path).release()
    except (OSError, ValueError):
        return 0


def default_family(snapshot: TipsySnapshot) -> str | None:
    """The family a file opens on: gas, else dark matter, else stars."""
    return next(iter(snapshot.families()), None)


def components(path: str | Path) -> list[dict]:
    snap = open_snapshot(path)
    return [{"name": FAMILIES[slug][0], "path": tipsy_ref(snap.path, slug), "num_rows": n}
            for slug, n in snap.families().items()]


def has_family(path: str | Path, slug: str) -> bool:
    """Whether the file has particles of the family, from its header alone
    (a series member is checked at every open)."""
    header = detect(split_ref(path)[0])
    return header is not None and header.counts.get(slug, 0) > 0


def tipsy_dataset_path(path: str | Path, allowed=None) -> tuple[str, str] | None:
    """``(reference, "tipsy")`` a Tipsy file opens by, given the file or a
    family reference; None when ``path`` is no Tipsy file. ``allowed`` (path ->
    bool) must pass the arrays beside the file too: one that does not (a link
    out of the data roots) raises PermissionError before any values are read; a file
    beside it that is not an array of the snapshot does not count."""
    base, slug = split_ref(path)
    p = Path(base)
    header = detect(p) if p.is_file() else None
    if header is None:
        return None
    if allowed is not None:
        for aux in aux_candidates(p):
            # Only a file that is one of this snapshot's arrays matters: a stray
            # link beside it (a log, a note) is ignored by the snapshot too, and
            # must not stop it opening. Its first bytes are read to know which.
            if not allowed(str(aux)) and _read_aux(aux, header) is not None:
                raise PermissionError(f"{aux.name}, an array beside this snapshot, lies outside "
                                      "the folders this backend may read.")
    snap = open_snapshot(p)
    if slug is None:
        slug = default_family(snap)
    elif slug not in snap.families():
        raise ValueError(f"{p.name} has no {slug!r} particles.")
    return tipsy_ref(snap.path, slug), "tipsy"
