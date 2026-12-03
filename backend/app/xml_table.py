"""The legacy VisIVO Importer's XML table: an index of binary fields, read in
place (issue #553).

The importer's XML source (``Importers/xmlsource.cpp``, read for its layout
only) takes a VOTable whose rows do not hold data: each row *describes one
field of a binary file*, and the rows of one species are the columns of one
table. The first resource and its first table are used. The table declares
these columns (``FIELD name="..."``, matched by exact name, in any order)::

    Species    which table the field belongs to (``gas``, ``dark``...)
    Arraysize  elements of the field, up to three integers ("1000" or "64 64 64");
               the product is the row count, the same for every field of a species
    Field      the column's name
    Precision  bytes of one element
    Type       float | double | int | long int | long long int (any case)
    Stride     bytes between the end of an element and the start of the next
    Offset     bytes from the start of the file to the first element
    Format     the file's format (not used when the binary layout is complete)
    href       the file: a path (relative to the XML's folder, or absolute)
    Endianism  ``big`` or ``little`` (anything with a ``b`` is big)
    Rank       components of the field (3 for a position): column names are
               ``<Field>__1`` .. ``<Field>__<Rank>``

The components of a field of rank R are interleaved: component k of element j
sits at ``Offset + k*Precision + j*(Precision + Stride)`` (the importer reads each
component by seeking to ``Offset + k*Precision`` and stepping by the stride, so
a stride of ``(R-1)*Precision`` is an interleaved vector).

Read as the importer reads it, with the differences stated here: a row whose
``Precision`` is not the size of its ``Type`` here (4 for float and int, 8 for
double, long int and long long int), whose ``Type`` is ``long double``, or whose
``Arraysize`` has more than three integers, is skipped, and the table says which
and why (``describe()['skipped']``); a remote ``href`` (``http://``, ``ftp://``,
``sftp://``) is not fetched and its rows are skipped; a field whose file is too
short for its layout is refused. Nothing is converted: a column is a strided
view of the file's own map, in the byte order the row declares.

A species is a table of the particle seam (app/point_table.py
COMPONENT_FORMATS), one component of the XML, named by a plain string reference
(it pickles to the render sessions): ``<xml file>::xml-species=<species>``. A
species whose ``Arraysize`` is a mesh (several integers above 1) is read as the
table of its mesh points, one row per point, x fastest, as the importer wrote
it; the geometry is stated in ``describe()``.
"""
from __future__ import annotations

import os
import re
import threading
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path
from xml.etree import ElementTree

import numpy as np

REF_SEP = "::xml-species="
REQUIRED = ("Species", "Arraysize", "Field", "Precision", "Type", "Stride", "Offset",
            "Format", "href", "Endianism", "Rank")
#: Most components a field may have (3 is a position, 9 a tensor): a larger
#: Rank would build that many columns for one row of a file.
MAX_RANK = 16
_REMOTE = ("http://", "https://", "ftp://", "sftp://")
#: The importer's spellings of a type (its first letter in either case is
#: enough, and all capitals), by what they are: (kind, byte sizes accepted).
_TYPES = {"float": ("f", (4,)), "double": ("f", (8,)), "int": ("i", (4,)),
          "long int": ("i", (8,)), "long long int": ("i", (8,))}
_SNIFF = 1 << 18
_FIELD_NAME = re.compile(rb"<FIELD\b[^>]*?\bname\s*=\s*[\"']([^\"']*)[\"']", re.IGNORECASE)


# ── references ───────────────────────────────────────────────────────────────

def xml_ref(path, species: str) -> str:
    return f"{path}{REF_SEP}{species}"


def split_ref(path) -> tuple[str, str | None]:
    text = str(path)
    base, sep, name = text.rpartition(REF_SEP)
    return (base, name) if sep and base and name else (text, None)


def sniff(head: bytes) -> bool:
    """Whether the first bytes of a file declare the columns of this table:
    every name of :data:`REQUIRED` as a ``FIELD`` of a VOTable."""
    if b"VOTABLE" not in head.upper():
        return False
    names = {m.group(1).decode("utf-8", "replace") for m in _FIELD_NAME.finditer(head)}
    return all(r in names for r in REQUIRED)


def is_table_file(path) -> bool:
    try:
        with open(path, "rb") as fh:
            first = fh.read(512)
            # Not XML (after an optional byte-order mark): nothing more is read.
            if not first.removeprefix(b"\xef\xbb\xbf").lstrip().startswith(b"<"):
                return False
            return sniff(first + fh.read(_SNIFF - len(first)))
    except OSError:
        return False


# ── the index ────────────────────────────────────────────────────────────────

def _local(tag: str) -> str:
    return tag.rsplit("}", 1)[-1]


@dataclass(frozen=True)
class FieldRow:
    species: str
    field: str
    dtype: np.dtype            # one element, in the byte order of the row
    stride: int                # bytes from one element's start to the next's
    offset: int
    rank: int
    count: int                 # elements
    dims: tuple[int, ...]
    href: str                  # as written
    path: str                  # resolved
    line: int


@dataclass(frozen=True)
class Column:
    name: str
    row: FieldRow
    component: int


def _text(td) -> str:
    return (td.text or "").strip()


def _read_index(path: str) -> tuple[list[FieldRow], list[str]]:
    try:
        root = ElementTree.parse(path).getroot()
    except ElementTree.ParseError as exc:
        raise ValueError(f"{Path(path).name} is not valid XML: {exc}") from exc
    table = next((e for e in root.iter() if _local(e.tag) == "TABLE"), None)
    if table is None:
        raise ValueError(f"{Path(path).name} has no TABLE.")
    names = [f.get("name", "") for f in table if _local(f.tag) == "FIELD"]
    missing = [r for r in REQUIRED if r not in names]
    if missing:
        raise ValueError(f"{Path(path).name} is not an importer XML table: no FIELD named "
                         + ", ".join(missing) + ".")
    where = {n: names.index(n) for n in REQUIRED}
    rows, skipped = [], []
    trs = [e for e in table.iter() if _local(e.tag) == "TR"]
    base = Path(path).parent
    for number, tr in enumerate(trs, start=1):
        cells = [_text(td) for td in tr if _local(td.tag) == "TD"]
        if len(cells) < len(names):
            skipped.append(f"row {number}: {len(cells)} cells for {len(names)} columns")
            continue
        get = lambda key: cells[where[key]]   # noqa: E731
        species, field = get("Species"), get("Field")
        try:
            dims = tuple(int(v) for v in get("Arraysize").split())
            precision, stride = int(get("Precision")), int(get("Stride"))
            offset, rank = int(get("Offset")), int(get("Rank"))
        except ValueError:
            skipped.append(f"row {number} ({species}/{field}): Arraysize, Precision, Stride, "
                           "Offset or Rank is not an integer")
            continue
        if not 1 <= len(dims) <= 3 or min(dims) < 1:
            skipped.append(f"row {number} ({species}/{field}): Arraysize {get('Arraysize')!r} "
                           "is not one to three positive integers")
            continue
        type_name = " ".join(get("Type").lower().split())
        spec = _TYPES.get(type_name)
        if spec is None:
            skipped.append(f"row {number} ({species}/{field}): the type {get('Type')!r} is "
                           "not read")
            continue
        if precision not in spec[1]:
            skipped.append(f"row {number} ({species}/{field}): {precision} bytes is not the "
                           f"size of a {type_name} here ({spec[1][0]})")
            continue
        if min(stride, offset) < 0 or not 1 <= rank <= MAX_RANK:
            skipped.append(f"row {number} ({species}/{field}): a negative stride or offset, or "
                           f"a rank outside 1..{MAX_RANK}")
            continue
        href = get("href")
        if href.lower().startswith(_REMOTE):
            skipped.append(f"row {number} ({species}/{field}): {href} is remote and is not fetched")
            continue
        order = ">" if "b" in get("Endianism").lower() else "<"
        full = Path(href) if os.path.isabs(href) else base / href
        rows.append(FieldRow(species, field, np.dtype(f"{order}{spec[0]}{precision}"),
                             precision + stride, offset, rank, int(np.prod(dims)), dims, href,
                             str(full), number))
    if not rows:
        raise ValueError(f"{Path(path).name} lists no field that can be read"
                         + (": " + "; ".join(skipped[:3]) if skipped else "."))
    return rows, skipped


class XmlTable:
    """The index: the species it lists, each a table."""

    def __init__(self, path: str):
        self.path = path
        self.rows, self.skipped = _read_index(path)
        self.species: dict[str, list[FieldRow]] = {}
        for r in self.rows:
            self.species.setdefault(r.species, []).append(r)
        for name, group in list(self.species.items()):
            counts = {r.dims for r in group}
            if len(counts) != 1:
                raise ValueError(f"species {name!r} has fields of different Arraysize "
                                 f"({', '.join(' x '.join(map(str, c)) for c in sorted(counts))}): "
                                 "a table has one row count.")

    def files(self, species: str | None = None) -> list[str]:
        rows = self.rows if species is None else self.species[species]
        return sorted({r.path for r in rows})


@lru_cache(maxsize=8)
def _cached(path: str, _stamp: tuple) -> XmlTable:
    return XmlTable(path)


def open_index(path) -> XmlTable:
    base = split_ref(path)[0]
    st = os.stat(base)
    return _cached(base, (st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns))


class Species:
    """One species as named columns: the interface app/point_table.py asks of
    a component. A column is a strided view of the data file's map."""

    def __init__(self, index: XmlTable, name: str):
        if name not in index.species:
            have = ", ".join(sorted(index.species))
            raise ValueError(f"{Path(index.path).name} has no species {name!r} (it has: {have}).")
        self.index, self.species = index, name
        group = index.species[name]
        self.dims = group[0].dims
        self.num_rows = group[0].count
        self._maps: dict[str, np.memmap] = {}
        self._lock = threading.Lock()
        self.columns_list: list[Column] = []
        for r in group:
            if r.rank == 1:
                self.columns_list.append(Column(r.field, r, 0))
            else:
                self.columns_list.extend(Column(f"{r.field}__{k + 1}", r, k)
                                         for k in range(r.rank))
        seen: set[str] = set()
        for c in self.columns_list:
            if c.name in seen:
                raise ValueError(f"species {name!r} has two columns called {c.name!r}.")
            seen.add(c.name)
        self.names = [c.name for c in self.columns_list]
        self._by = {c.name: c for c in self.columns_list}
        for c in self.columns_list:     # a short file is refused when it opens
            self._check(c)

    def _check(self, c: Column) -> None:
        r = c.row
        last = r.offset + c.component * r.dtype.itemsize + (r.count - 1) * r.stride + r.dtype.itemsize
        try:
            size = os.stat(r.path).st_size
        except OSError:
            raise ValueError(f"{r.href}, the file of {c.name!r}, cannot be read.") from None
        if last > size:
            raise ValueError(f"{Path(r.path).name} is too short for {c.name!r}: its layout needs "
                             f"{last} bytes and the file has {size}.")

    def _view(self, c: Column) -> np.ndarray:
        r = c.row
        with self._lock:
            raw = self._maps.get(r.path)
            if raw is None:
                raw = self._maps[r.path] = np.memmap(r.path, dtype=np.uint8, mode="r")
        return np.ndarray(shape=(r.count,), dtype=r.dtype, buffer=raw,
                          offset=r.offset + c.component * r.dtype.itemsize, strides=(r.stride,))

    def column_dtype(self, name: str) -> np.dtype:
        return self._by[name].row.dtype.newbyteorder("=")

    def take(self, name: str, rows) -> np.ndarray:
        c = self._by[name]
        rows = np.asarray(rows, dtype=np.int64)
        scalar = rows.ndim == 0
        index = rows.reshape(-1)
        if index.size and (index.min() < 0 or index.max() >= self.num_rows):
            raise IndexError("row outside the table")
        out = np.asarray(self._view(c)[index]).astype(self.column_dtype(name), copy=False)
        return out[0] if scalar else out

    def column(self, name: str) -> np.ndarray:
        return self.take(name, np.arange(self.num_rows, dtype=np.int64))

    def columns(self):
        from .gadget_snapshot import LazyColumns   # noqa: PLC0415
        return LazyColumns(self)

    def periods(self) -> dict[str, float]:
        return {}

    def units(self) -> dict[str, str]:
        return {}

    def physical(self) -> dict[str, dict]:
        return {}

    def release(self) -> None:
        with self._lock:
            self._maps = {}

    def describe(self) -> dict:
        mesh = sum(1 for n in self.dims if n > 1) > 1
        return {"format": "xmltable", "file": Path(self.index.path).name,
                "species": self.species, "rows": int(self.num_rows),
                "arraysize": list(self.dims), "geometry": "mesh points, x fastest" if mesh else "",
                "files": [Path(f).name for f in self.index.files(self.species)],
                "skipped": list(self.index.skipped), "catalogue_kind": "table"}


@lru_cache(maxsize=16)
def _species(path: str, name: str, _stamp: tuple, _data: tuple) -> Species:
    return Species(open_index(path), name)


def resolve(path) -> Species:
    base, name = split_ref(path)
    if name is None:
        raise ValueError(f"{path} names no species of an XML table.")
    index = open_index(base)
    st = os.stat(base)
    stamp = tuple((f, s.st_ino, s.st_size, s.st_mtime_ns, s.st_ctime_ns)
                  for f in index.files(name) if os.path.exists(f) for s in (os.stat(f),))
    return _species(base, name, (st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns), stamp)


def release(path) -> int:
    """Drop the maps of every species of the table ``path`` names. The session
    calls this when the LAST dataset reading the file closes, and a species closed
    earlier left its maps for the others, so all of them go together."""
    try:
        base = split_ref(path)[0]
        for name in open_index(base).species:
            try:
                resolve(xml_ref(base, name)).release()
            except (OSError, ValueError, KeyError):
                continue
    except (OSError, ValueError, KeyError):
        pass
    return 0


def components(path) -> list[dict]:
    index = open_index(path)
    base = split_ref(path)[0]
    return [{"name": name, "path": xml_ref(base, name), "num_rows": group[0].count}
            for name, group in index.species.items()]


def has_family(path, key) -> bool:
    try:
        return key in open_index(path).species
    except (OSError, ValueError):
        return False


def table_dataset_path(path, allowed=None) -> str | None:
    """``<xml>::xml-species=<species>`` a table of an XML index opens by, given
    the file (its first species) or a reference; None for a file that is not
    one. ``allowed`` (path -> bool) must pass every data file the species
    reads, before any is mapped: one that does not raises PermissionError."""
    base, name = split_ref(path)
    if not Path(base).is_file() or not is_table_file(base):
        return None
    index = open_index(base)
    if name is None:
        name = next(iter(index.species))
    elif name not in index.species:
        raise ValueError(f"{Path(base).name} has no species {name!r} "
                         f"(it has: {', '.join(index.species)}).")
    if allowed is not None:
        for f in index.files(name):
            if not allowed(f):
                raise PermissionError(f"{Path(f).name}, a file of this table, lies outside the "
                                      "folders this backend may read.")
    return xml_ref(base, name)
