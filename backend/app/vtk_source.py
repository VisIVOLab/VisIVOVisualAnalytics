"""VTK files read in place: volumes and points (issue #553).

The legacy format (``.vtk``, ASCII or binary) and the XML formats (``.vti``
image data, ``.vtr`` rectilinear grid, ``.vts`` structured grid, ``.vtp``
polydata, ``.vtu`` unstructured grid) are parsed here by small readers, with no
dependency on the ``vtk`` package (the backend's cluster images do not all
carry one, and a reader that maps the file where it lies needs none).

What a file opens as
--------------------
* **Image data, rectilinear and structured grids are volumes.** Each array of
  point data or cell data with one component, or each component of a vector,
  is a field of the cube, a (z, y, x) array with x fastest, as every other
  volume of the app (app/volume_source.py RawField). A cell-centred array has
  the cells of the grid, a point array its points. A field is *mapped in
  place* when its samples are one run of the file (a legacy binary file, or the
  appended raw data of an XML file that is not compressed, one component):
  nothing is read when it opens, and the brick pyramid and the render sessions
  take it as a PLUTO variable. Anything else (ASCII, base64, zlib, a vector's
  component) is written once to a raw file of the workspace cache, a block of
  planes at a time, and that is mapped (the same cache and limit as an HDF5
  dataset's copy, app/hdf5_source.py).
* **A rectilinear grid whose spacing is not uniform is resampled** onto a
  uniform grid, axis by axis: the same number of samples as the file's, from
  the first to the last coordinate (cell centres for cell data), each by linear
  interpolation between the two source samples that surround it (separable, so
  a plane at a time, in float64). An axis whose spacing is uniform within the
  precision the coordinates are written with is not touched. Nothing else is
  resampled: values on a stretched axis are interpolated, not conserved, so
  integrate a field on the file's own cells where that matters.
* **A structured grid** has a point for each cell corner, placed anywhere (a
  polar or spherical run written in Cartesian coordinates, PLUTO's way): the
  cube is the data on its *logical* indices, one unit a cell, the axes saying
  so (``VTKGRD = INDEX``).
* **Polydata and unstructured grids are points**: the grid's points with their
  point data (cell data too when the file has one value per point) as a table
  of the particle seam (app/point_table.py COMPONENT_FORMATS), the columns
  mapped where they lie when the file is binary.

References are plain strings, so they pickle to the pyramid workers and render
sessions: ``<file>::vtk=<field>`` (a volume), ``<file>::vtk-points=points`` (the
points).

PLUTO
-----
PLUTO writes its output as a legacy ``.vtk``: a rectilinear grid (a structured
grid for polar and spherical runs), cell data, one ``SCALARS`` or ``VECTORS``
array per variable, in one file (``data.0061.vtk``) or one file per variable
(``rho.0061.vtk``), the time as a field array ``TIME`` (and in ``vtk.out`` when
the run has one). A file whose title says PLUTO, or whose name is
``<name>.NNNN.vtk`` beside a ``vtk.out``, opens as a simulation volume like a
``.dbl``: the run's ``definitions.h`` gives its code units (app/physical_units.py
reads the run's files for either), the output number comes from the name, and
the outputs of the run are a series (app/volume_series.py).
"""
from __future__ import annotations

import base64
import hashlib
import logging
import math
import os
import re
import threading
import zlib
from dataclasses import dataclass, field
from collections import OrderedDict
from pathlib import Path
from xml.etree import ElementTree

import numpy as np

logger = logging.getLogger(__name__)

VOLUME_SEP = "::vtk="
POINTS_SEP = "::vtk-points="
POINTS_NAME = "points"
SUFFIXES = (".vtk", ".vti", ".vtr", ".vts", ".vtp", ".vtu")
LEGACY_MAGIC = b"# vtk DataFile"
#: A rectilinear axis whose cell widths differ by less than this (relative to
#: the mean), and than what its coordinates' own digits resolve, is uniform.
UNIFORM_RTOL = 1e-4
#: Coordinates are often written as float32: this much of their size is noise.
FLOAT32_EPS = 6e-8
#: More components than this in one array are not offered as fields.
MAX_COMPONENTS = 9
#: Bytes read at a time while looking for the appended data of an XML file.
CHUNK = 8 << 20
#: What zlib can at most turn one compressed byte into (deflate's bound is 1032).
MAX_RATIO = 1040
#: A decoded array may take this much of the memory still free.
ROOM_FRACTION = 0.6

_LEGACY_TYPES = {"bit": None, "char": "i1", "signed_char": "i1", "unsigned_char": "u1",
                 "short": "i2", "unsigned_short": "u2", "int": "i4", "unsigned_int": "u4",
                 "long": "i8", "unsigned_long": "u8", "vtktypeint64": "i8",
                 "vtktypeuint64": "u8", "vtkidtype": "i8", "float": "f4", "double": "f8",
                 "long_long": "i8", "unsigned_long_long": "u8"}
_XML_TYPES = {"Int8": "i1", "UInt8": "u1", "Int16": "i2", "UInt16": "u2", "Int32": "i4",
              "UInt32": "u4", "Int64": "i8", "UInt64": "u8", "Float32": "f4", "Float64": "f8"}
_PLUTO_NAME = re.compile(r"^(?P<var>.+)\.(?P<num>\d+)\.vtk$")
_COMPONENT_SUFFIX = {3: ("_x", "_y", "_z")}


# ── references ───────────────────────────────────────────────────────────────

def is_volume_ref(path) -> bool:
    base, found, _ = str(path).rpartition(VOLUME_SEP)
    return bool(found and base)


def is_points_ref(path) -> bool:
    return POINTS_SEP in str(path)


def is_ref(path) -> bool:
    return is_volume_ref(path) or is_points_ref(path)


def split_volume_ref(path) -> tuple[str, str | None]:
    base, found, name = str(path).rpartition(VOLUME_SEP)
    return (base, name) if found and base else (str(path), None)


def split_ref(path) -> tuple[str, str | None]:
    """``(file, what is named)`` of a points reference, as every component
    module offers it (app/point_table.py)."""
    text = str(path)
    base, found, rest = text.rpartition(POINTS_SEP)
    return (base, rest) if found else (text, None)


def ref_base(path) -> str:
    for sep in (POINTS_SEP, VOLUME_SEP):
        base, found, _ = str(path).rpartition(sep)
        if found and base:
            return base
    return str(path)


def volume_ref(base, name: str) -> str:
    return f"{base}{VOLUME_SEP}{name}"


def points_ref(base) -> str:
    return f"{base}{POINTS_SEP}{POINTS_NAME}"


def looks_vtk(path) -> bool:
    """Whether the file is named as VTK writes (``.vtk``, ``.vti`` ...) or
    begins like a legacy file or a ``VTKFile`` element; a few bytes, nothing
    parsed."""
    p = Path(str(path))
    if p.suffix.lower() in SUFFIXES:
        return True
    try:
        with open(p, "rb") as fh:
            head = fh.read(512)
    except OSError:
        return False
    return head.startswith(LEGACY_MAGIC) or (head.lstrip().startswith(b"<") and b"<VTKFile" in head)


# ── what a file holds ────────────────────────────────────────────────────────

@dataclass(eq=False)
class Array:
    """A data array of a file: its values are at ``offset`` of the file
    (``dtype`` carries the byte order), or come from ``loader``."""
    name: str
    assoc: str                      # "point" | "cell" | "field"
    ncomp: int
    ntuples: int
    dtype: np.dtype
    offset: int = -1
    loader: object = None           # callable -> flat ndarray (native order)
    values: np.ndarray | None = None

    @property
    def in_place(self) -> bool:
        return self.offset >= 0


@dataclass(eq=False)
class VtkFile:
    path: str
    fmt: str                        # "legacy" | "xml"
    dataset: str                    # image | rectilinear | structured | polydata | unstructured
    title: str = ""
    dims: tuple[int, int, int] = (0, 0, 0)          # points per axis (x, y, z)
    origin: tuple[float, float, float] = (0.0, 0.0, 0.0)
    spacing: tuple[float, float, float] = (1.0, 1.0, 1.0)
    coords: list | None = None      # rectilinear: three coordinate arrays
    points: Array | None = None
    npoints: int = 0
    ncells: int = 0
    arrays: list = field(default_factory=list)      # point and cell data
    fielddata: dict = field(default_factory=dict)   # name -> flat float array
    _decoded: dict = field(default_factory=dict)
    _lock: threading.Lock = field(default_factory=threading.Lock)

    @property
    def is_volume(self) -> bool:
        return self.dataset in ("image", "rectilinear", "structured")

    def cells(self) -> tuple[int, int, int]:
        return tuple(max(int(n) - 1, 1) for n in self.dims)   # type: ignore[return-value]

    def shape_of(self, assoc: str) -> tuple[int, int, int]:
        """(z, y, x) of the samples of cell or point data."""
        nx, ny, nz = self.cells() if assoc == "cell" else self.dims
        return int(nz), int(ny), int(nx)

    def values(self, a: Array) -> np.ndarray:
        """The flat values of an array, mapped when in place, else decoded
        once and kept (:func:`release` drops them)."""
        if a.in_place:
            return np.memmap(self.path, dtype=a.dtype, mode="r", offset=a.offset,
                             shape=(a.ntuples * a.ncomp,))
        if a.values is not None:
            return a.values
        with self._lock:
            key = id(a)
            if key not in self._decoded:
                _check_room(a)
                self._decoded[key] = np.asarray(a.loader())
            return self._decoded[key]

    def decode(self, a: Array) -> np.ndarray:
        """The values of an array that is not in place, decoded now and not
        kept (a volume being copied does not stay in memory)."""
        if a.in_place:
            return self.values(a)
        if a.values is not None:
            return a.values
        _check_room(a)
        return np.asarray(a.loader())


class TooLargeToDecode(ValueError, MemoryError):
    """An array that would not fit in the free memory once decoded. A
    ValueError too, so a reader's callers (classify, the routes) report its
    message like any other file they cannot read."""


def _room_for(need: int, what: str) -> None:
    """Refuse to decode ``need`` bytes that do not fit in the memory still free:
    a compressed or base64 array is decoded whole, and a file that declares a
    grid of terabytes in a few kilobytes must not take the backend down."""
    from .node_status import available_memory_bytes   # noqa: PLC0415
    room = available_memory_bytes()
    if room is not None and need > ROOM_FRACTION * room:
        raise TooLargeToDecode(
            f"{what} is {need >> 20} MB once decoded and {room >> 20} MB of memory is free: "
            "it is compressed or text-encoded and is decoded whole. Write the file "
            "uncompressed with raw appended data (read in place) or as a smaller grid.")


def _check_room(a: Array) -> None:
    need = a.ntuples * a.ncomp * a.dtype.itemsize
    _room_for(need * (1 if a.dtype.isnative else 2), f"The array {a.name!r}")


# ── legacy ───────────────────────────────────────────────────────────────────

class _Legacy:
    def __init__(self, path: str):
        self.path = path
        self.size = os.stat(path).st_size
        self.fh = open(path, "rb")
        self.binary = False

    def line(self) -> bytes | None:
        while True:
            raw = self.fh.readline()
            if not raw:
                return None
            raw = raw.strip()
            if raw:
                return raw

    def skip(self, count: int, dtype: np.dtype) -> int:
        """The offset of ``count`` values of ``dtype`` and past them (binary)."""
        if count < 0:
            raise ValueError(f"{Path(self.path).name} states a negative count of values.")
        at = self.fh.tell()
        end = at + count * dtype.itemsize
        if end > self.size:
            raise ValueError(f"{Path(self.path).name} is truncated: {count} values of "
                             f"{dtype.name} do not fit.")
        self.fh.seek(end)
        return at

    def ascii(self, count: int, dtype: np.dtype) -> np.ndarray:
        if count < 0:
            raise ValueError(f"{Path(self.path).name} states a negative count of values.")
        got, parts = 0, []
        while got < count:
            raw = self.fh.readline()
            if not raw:
                raise ValueError(f"{Path(self.path).name} ends inside an array of {count} values.")
            if not raw.strip():
                continue
            # In the array's own type: an integer id above 2**53 is not rounded
            # through a float.
            values = np.fromstring(raw.decode("ascii", "replace"), dtype=dtype.newbyteorder("="),
                                   sep=" ")
            got += values.size
            parts.append(values)
        out = np.concatenate(parts) if parts else np.empty(0)
        if out.size != count:
            raise ValueError(f"an array of {count} values holds {out.size} in {Path(self.path).name}.")
        return out.astype(dtype.newbyteorder("="))

    def array(self, name: str, assoc: str, ncomp: int, ntuples: int, vtype: str) -> Array:
        kind = _LEGACY_TYPES.get(vtype.lower())
        if kind is None:
            raise ValueError(f"VTK array {name!r} has the type {vtype!r}, which is not read.")
        if ncomp < 1 or ntuples < 0:
            raise ValueError(f"VTK array {name!r} has {ncomp} components and {ntuples} tuples.")
        count = ncomp * ntuples
        if self.binary:
            dtype = np.dtype(">" + kind)
            return Array(name, assoc, ncomp, ntuples, dtype, offset=self.skip(count, dtype))
        values = self.ascii(count, np.dtype(kind))
        return Array(name, assoc, ncomp, ntuples, values.dtype, values=values)

    def skip_connectivity(self, words: list[bytes]) -> None:
        """The cell lists of polydata and unstructured grids are not needed:
        stepped over, in the 4.x layout (one list of ``size`` integers) and in
        5.x (``OFFSETS`` and ``CONNECTIVITY`` arrays)."""
        first, second = int(words[1]), int(words[2])
        mark = self.fh.tell()
        nxt = self.line()
        if nxt is not None and nxt.upper().startswith(b"OFFSETS"):
            self._skip_block(nxt, first)
            conn = self.line()
            if conn is None or not conn.upper().startswith(b"CONNECTIVITY"):
                raise ValueError("a 5.x cell list has OFFSETS without CONNECTIVITY.")
            self._skip_block(conn, second)
            return
        self.fh.seek(mark)
        self._skip_block(None, second, dtype=np.dtype(">i4"))

    def _skip_block(self, header: bytes | None, count: int, dtype=None) -> None:
        if dtype is None:
            kind = _LEGACY_TYPES.get(header.split()[1].decode("ascii").lower(), "i8")
            dtype = np.dtype(">" + kind)
        if self.binary:
            self.skip(count, dtype)
        else:
            self.ascii(count, dtype)


def _three(words: list[bytes], key: str) -> list[bytes]:
    if len(words) < 4:
        raise ValueError(f"{key} needs three values, the line has {len(words) - 1}.")
    return words[1:4]


def _legacy(path: str) -> VtkFile:
    rd = _Legacy(path)
    try:
        head = rd.fh.readline().strip()
        if not head.lower().startswith(b"# vtk datafile"):
            raise ValueError(f"{Path(path).name} is not a legacy VTK file.")
        title = rd.fh.readline().decode("utf-8", "replace").strip()
        mode = rd.fh.readline().strip().upper()
        if mode not in (b"ASCII", b"BINARY"):
            raise ValueError(f"{Path(path).name}: the data type is {mode.decode(errors='replace')!r}, "
                             "not ASCII or BINARY.")
        rd.binary = mode == b"BINARY"
        vf = VtkFile(path, "legacy", "", title)
        coords: dict[str, np.ndarray] = {}
        assoc, count = "field", 0
        while True:
            raw = rd.line()
            if raw is None:
                break
            words = raw.split()
            key = words[0].upper().decode("ascii", "replace")
            if key == "DATASET":
                vf.dataset = {"STRUCTURED_POINTS": "image", "RECTILINEAR_GRID": "rectilinear",
                              "STRUCTURED_GRID": "structured", "POLYDATA": "polydata",
                              "UNSTRUCTURED_GRID": "unstructured"}.get(
                    words[1].upper().decode(), words[1].decode().lower())
            elif key == "DIMENSIONS":
                vf.dims = tuple(int(w) for w in _three(words, "DIMENSIONS"))  # type: ignore[assignment]
                if min(vf.dims) < 1:
                    raise ValueError(f"{Path(path).name}: DIMENSIONS {vf.dims} must be positive.")
                vf.npoints = int(np.prod(vf.dims))
                vf.ncells = int(np.prod(vf.cells()))
            elif key == "ORIGIN":
                vf.origin = tuple(float(w) for w in _three(words, "ORIGIN"))   # type: ignore[assignment]
            elif key in ("SPACING", "ASPECT_RATIO"):
                vf.spacing = tuple(float(w) for w in _three(words, key))  # type: ignore[assignment]
            elif key in ("X_COORDINATES", "Y_COORDINATES", "Z_COORDINATES"):
                a = rd.array(key, "field", 1, int(words[1]), words[2].decode())
                coords[key[0]] = np.array(vf.values(a), dtype=np.float64)
            elif key == "POINTS":
                vf.points = rd.array("points", "field", 3, int(words[1]), words[2].decode())
                vf.npoints = int(words[1])
            elif key in ("CELLS", "POLYGONS", "VERTICES", "LINES", "TRIANGLE_STRIPS"):
                rd.skip_connectivity(words)
            elif key == "CELL_TYPES":
                rd._skip_block(None, int(words[1]), np.dtype(">i4"))
            elif key in ("POINT_DATA", "CELL_DATA"):
                assoc, count = ("point" if key == "POINT_DATA" else "cell"), int(words[1])
                if assoc == "cell":
                    vf.ncells = count
                else:
                    vf.npoints = vf.npoints or count
            elif key == "SCALARS":
                ncomp = int(words[3]) if len(words) > 3 else 1
                table = rd.line()          # LOOKUP_TABLE name
                if table is None or not table.upper().startswith(b"LOOKUP_TABLE"):
                    raise ValueError(f"SCALARS {words[1].decode()} has no LOOKUP_TABLE line.")
                vf.arrays.append(rd.array(words[1].decode(), assoc, ncomp, count, words[2].decode()))
            elif key in ("VECTORS", "NORMALS"):
                vf.arrays.append(rd.array(words[1].decode(), assoc, 3, count, words[2].decode()))
            elif key == "TENSORS":
                vf.arrays.append(rd.array(words[1].decode(), assoc, 9, count, words[2].decode()))
            elif key == "TEXTURE_COORDINATES":
                vf.arrays.append(rd.array(words[1].decode(), assoc, int(words[2]), count,
                                          words[3].decode()))
            elif key == "COLOR_SCALARS":
                ncomp = int(words[2])
                if rd.binary:
                    rd.skip(count * ncomp, np.dtype("u1"))
                else:
                    rd.ascii(count * ncomp, np.dtype("f4"))
            elif key == "LOOKUP_TABLE":
                rd._skip_block(None, 4 * int(words[2]), np.dtype("u1" if rd.binary else "f4"))
            elif key == "FIELD":
                for _ in range(int(words[2])):
                    spec = rd.line().split()
                    arr = rd.array(spec[0].decode(), "field", int(spec[1]), int(spec[2]),
                                   spec[3].decode())
                    if spec[3].lower() != b"string":
                        # Field data is dataset-level (a time); attached to a
                        # point or cell count it is data of the grid.
                        if assoc != "field" and arr.ntuples == count and assoc in ("point", "cell"):
                            arr.assoc = assoc
                            vf.arrays.append(arr)
                        else:
                            vf.fielddata[arr.name] = np.asarray(vf.values(arr), dtype=np.float64)
            elif key == "METADATA":
                while True:
                    blank = rd.fh.readline()
                    if not blank or not blank.strip():
                        break
            else:
                raise ValueError(f"{Path(path).name}: the keyword {key!r} is not part of the "
                                 "legacy VTK format this reads.")
        if coords:
            vf.coords = [coords.get(a, np.zeros(1)) for a in "XYZ"]
            vf.dims = tuple(int(c.size) for c in vf.coords)     # type: ignore[assignment]
            vf.npoints = int(np.prod(vf.dims))
            vf.ncells = int(np.prod(vf.cells()))
        if not vf.dataset:
            raise ValueError(f"{Path(path).name} names no DATASET.")
        return vf
    finally:
        rd.fh.close()


# ── XML ──────────────────────────────────────────────────────────────────────

class _Xml:
    """What the decoders of an XML file need: its byte order, its size
    integers, its compressor and where the appended data begins.

    A file is not trusted for how much it inflates to: every decoder takes
    ``limit``, the bytes the array may hold (what the grid it belongs to
    declares), refuses a header that states more, and a block that does not
    inflate to exactly the size its header gives."""

    #: Bytes allowed to an array no grid size declares (field data).
    UNDECLARED = 64 << 20

    def __init__(self, path: str, root: ElementTree.Element, appended: tuple | None):
        self.path = path
        self.size = os.stat(path).st_size
        self.order = "<" if root.get("byte_order", "LittleEndian") == "LittleEndian" else ">"
        self.int = np.dtype(self.order + ("u8" if root.get("header_type", "UInt32") == "UInt64"
                                          else "u4"))
        comp = root.get("compressor", "")
        if comp and "ZLib" not in comp:
            raise ValueError(f"{Path(path).name} is compressed with {comp}: only zlib and no "
                             "compression are read (write it with the zlib compressor).")
        self.compressed = bool(comp)
        self.appended = appended        # (offset of the first data byte, "raw" | "base64")

    def region(self, start: int, length: int) -> bytes:
        if start < 0 or length < 0 or start + length > self.size:
            raise ValueError(f"{Path(self.path).name} is truncated: {length} bytes at {start} "
                             "are past the end of the file.")
        with open(self.path, "rb") as fh:
            fh.seek(start)
            return fh.read(length)

    # -- blocks -----------------------------------------------------------

    def _chars(self, count: int) -> int:
        """Characters of ``count`` header integers written as base64."""
        return 4 * math.ceil(self.int.itemsize * count / 3)

    def _first(self, raw: bytes, limit: int) -> tuple[int, int, int, int]:
        """(blocks, block size, last block size, bytes inflated) of the first
        three header integers; refused when that many blocks cannot be in this
        file or the total is more than ``limit``."""
        blocks, size, last = (int(v) for v in np.frombuffer(raw, dtype=self.int)[:3])
        if blocks * self.int.itemsize > self.size:
            raise ValueError(f"{Path(self.path).name}: a header of {blocks} blocks does not "
                             "fit in the file.")
        if blocks and (size < 1 or last > size):
            raise ValueError(f"{Path(self.path).name}: a block size of {size} (last block "
                             f"{last}) is not one a writer produces.")
        total = 0 if blocks == 0 else ((blocks - 1) * size + last if last else blocks * size)
        if total > limit:
            raise ValueError(f"{Path(self.path).name}: an array inflates to {total} bytes, "
                             f"more than the {limit} its grid holds.")
        return blocks, size, last, total

    def _plan(self, head: np.ndarray, limit: int) -> tuple[int, list[int], list[int]]:
        """(bytes inflated, compressed size of each block, inflated size of each)
        from the header alone, refused when a block states more than zlib can
        expand to or more compressed bytes than its own inflated size could
        need: the payload is read only after this, so a header cannot ask for
        an allocation larger than what its grid holds."""
        name = Path(self.path).name
        blocks, size, last, total = self._first(head[:3].tobytes(), limit)
        sizes = [int(n) for n in head[3:3 + blocks]]
        wants = [last if (i == blocks - 1 and last) else size for i in range(blocks)]
        for n, want in zip(sizes, wants):
            if want > MAX_RATIO * n + 1024:
                raise ValueError(f"{name}: a block of {n} bytes cannot inflate to the {want} "
                                 "its header gives.")
            if n > want + want // 100 + 1024:          # deflate stores, at worst, with ~0.03% overhead
                raise ValueError(f"{name}: a block of {n} bytes is more than its {want} "
                                 "inflated bytes could need.")
        return total, sizes, wants

    def _unblock(self, head: np.ndarray, payload: bytes, limit: int) -> bytes:
        """The data of a compressed array: ``head`` = (blocks, block size,
        last block size, compressed sizes...), ``payload`` the blocks. Each
        block is inflated no further than its declared size and must end
        there."""
        name = Path(self.path).name
        total, sizes, wants = self._plan(head, limit)
        out = bytearray(total)
        at = pos = 0
        for n, want in zip(sizes, wants):
            inflater = zlib.decompressobj()
            try:
                part = inflater.decompress(payload[at:at + n], want)
                more = inflater.decompress(inflater.unconsumed_tail, 1)
            except zlib.error as exc:
                raise ValueError(f"{name}: a compressed block is damaged ({exc}).") from exc
            if len(part) != want or more or not inflater.eof:
                raise ValueError(f"{name}: a compressed block does not inflate to the {want} "
                                 "bytes its header gives.")
            out[pos:pos + want] = part
            at += n
            pos += want
        return out        # type: ignore[return-value]

    def decode_text(self, fetch, limit: int) -> bytes:
        """The bytes of an array written as base64; ``fetch(start, n)`` gives
        characters. Uncompressed, the size integer and the data are one base64
        stream; compressed, the header (sizes of the blocks) is encoded on its
        own and the compressed blocks follow."""
        size = self.int.itemsize
        if not self.compressed:
            nbytes = self.text_size(fetch)
            if nbytes > limit:
                raise ValueError(f"{Path(self.path).name}: an array of {nbytes} bytes, more "
                                 f"than the {limit} its grid holds.")
            _room_for(nbytes, "An array")
            chars = 4 * math.ceil((size + nbytes) / 3)
            return base64.b64decode(fetch(0, chars))[size:size + nbytes]
        blocks, size_, _, inflated = self._first(base64.b64decode(fetch(0, self._chars(3))), limit)
        chars = self._chars(3 + blocks)
        head = np.frombuffer(base64.b64decode(fetch(0, chars)), dtype=self.int)
        self._plan(head, limit)
        _room_for(inflated + min(size_, inflated), "An array")     # the output and one block
        total = sum(int(n) for n in head[3:3 + blocks])
        if total > self.size:
            raise ValueError(f"{Path(self.path).name}: compressed blocks of {total} bytes do "
                             "not fit in the file.")
        payload = base64.b64decode(fetch(chars, 4 * math.ceil(total / 3)))[:total]
        return self._unblock(head, payload, limit)

    def text_size(self, fetch) -> int:
        """The byte count an uncompressed base64 array states."""
        size = self.int.itemsize
        head = base64.b64decode(fetch(0, 4 * math.ceil(size / 3)))[:size]
        return int(np.frombuffer(head, dtype=self.int)[0])

    def raw_size(self, base: int) -> int:
        """The byte count an uncompressed raw appended array at ``base`` states,
        refused when the data is not all in the file."""
        size = self.int.itemsize
        nbytes = int(np.frombuffer(self.region(base, size), dtype=self.int)[0])
        if base + size + nbytes > self.size:
            raise ValueError(f"{Path(self.path).name} is truncated: an array of {nbytes} bytes "
                             "does not fit in the file.")
        return nbytes

    def decode_raw(self, offset: int, limit: int) -> bytes:
        """The bytes of an array of the raw appended data at ``offset``."""
        base = self.appended[0] + offset
        size = self.int.itemsize
        if not self.compressed:
            nbytes = self.raw_size(base)
            if nbytes > limit:
                raise ValueError(f"{Path(self.path).name}: an array of {nbytes} bytes, more "
                                 f"than the {limit} its grid holds.")
            _room_for(nbytes, "An array")
            return self.region(base + size, nbytes)
        blocks, size_, _, inflated = self._first(self.region(base, 3 * size), limit)
        head = np.frombuffer(self.region(base, size * (3 + blocks)), dtype=self.int)
        self._plan(head, limit)
        _room_for(inflated + min(size_, inflated), "An array")     # the output and one block
        total = sum(int(n) for n in head[3:3 + blocks])
        return self._unblock(head, self.region(base + size * (3 + blocks), total), limit)


def _xml_array(ctx: _Xml, el: ElementTree.Element, assoc: str, count: int | None = None) -> Array:
    """A DataArray. ``count``: the tuples the grid says it has; no array may
    hold more (a compressed header is not trusted for how much it inflates to).
    None where no grid declares it: :attr:`_Xml.UNDECLARED` bytes at most."""
    kind = _XML_TYPES.get(el.get("type", "Float32"))
    if kind is None:
        raise ValueError(f"DataArray {el.get('Name')!r} has the type {el.get('type')!r}, "
                         "which is not read.")
    ncomp = int(el.get("NumberOfComponents", "1"))
    if ncomp < 1:
        raise ValueError(f"DataArray {el.get('Name')!r} has {ncomp} components.")
    name = el.get("Name") or ("points" if assoc == "field" else "array")
    dtype = np.dtype(ctx.order + kind)
    fmt = el.get("format", "ascii")
    limit = ctx.UNDECLARED if count is None else int(count) * ncomp * dtype.itemsize

    def finish(raw_values: np.ndarray) -> Array:
        return Array(name, assoc, ncomp, raw_values.size // ncomp, dtype, values=raw_values)

    def native(raw: bytes) -> np.ndarray:
        flat = np.frombuffer(raw, dtype=dtype)
        return flat.astype(dtype.newbyteorder("="), copy=False)

    if fmt == "ascii":
        text = (el.text or "").split()
        return finish(np.array(text, dtype=dtype.newbyteorder("=")))
    if fmt == "binary":
        data = (el.text or "").strip()
        return finish(native(ctx.decode_text(lambda start, n: data[start:start + n], limit)))
    if fmt == "appended":
        if ctx.appended is None:
            raise ValueError(f"DataArray {name!r} is appended but the file has no AppendedData.")
        offset = int(el.get("offset", "0"))
        start, encoding = ctx.appended
        if encoding == "raw" and not ctx.compressed:
            nbytes = ctx.raw_size(start + offset)
            if nbytes > limit:
                raise ValueError(f"DataArray {name!r} holds {nbytes} bytes, more than the "
                                 f"{limit} its grid has.")
            return Array(name, assoc, ncomp, nbytes // (dtype.itemsize * ncomp), dtype,
                         offset=start + offset + ctx.int.itemsize)
        if encoding == "raw":
            loader = lambda: native(ctx.decode_raw(offset, limit))  # noqa: E731
        else:
            loader = lambda: native(ctx.decode_text(  # noqa: E731
                lambda s, n: ctx.region(start + offset + s, n).decode("ascii"), limit))
        return _sized(Array(name, assoc, ncomp, 0, dtype, loader=loader), ctx, offset, dtype, limit)
    raise ValueError(f"DataArray {name!r}: the format {fmt!r} is not read.")


def _sized(a: Array, ctx: _Xml, offset: int, dtype: np.dtype, limit: int) -> Array:
    """The tuple count of a compressed or base64 appended array, from its header
    (its first integers): the data is not decoded to know it. A header that
    states more than ``limit`` bytes is refused here, at parse."""
    start, encoding = ctx.appended
    if not ctx.compressed and encoding != "raw":
        total = ctx.text_size(lambda s, n: ctx.region(start + offset + s, n).decode("ascii"))
        if total > limit:
            raise ValueError(f"DataArray {a.name!r} holds {total} bytes, more than the "
                             f"{limit} its grid has.")
        a.ntuples = total // (dtype.itemsize * a.ncomp)
        return a
    if encoding == "raw":
        head = ctx.region(start + offset, ctx.int.itemsize * 3)
    else:
        head = base64.b64decode(ctx.region(start + offset, ctx._chars(3)))
    total = ctx._first(head, limit)[3]
    a.ntuples = total // (dtype.itemsize * a.ncomp)
    return a


def _extent(text: str) -> tuple[tuple[int, int, int], tuple[int, int, int]]:
    """(points per axis, first index per axis) of an ``Extent``."""
    e = [int(v) for v in text.split()]
    return (e[1] - e[0] + 1, e[3] - e[2] + 1, e[5] - e[4] + 1), (e[0], e[2], e[4])


def _split_appended(path: str) -> tuple[bytes, int]:
    """(the XML text, where ``<AppendedData`` begins or -1). The raw appended
    data is binary and may be huge: the file is read in chunks until the tag is
    found, wherever it is, and only what precedes it is kept as text."""
    needle = b"<AppendedData"
    pieces: list[bytes] = []
    tail = b""
    with open(path, "rb") as fh:
        while True:
            chunk = fh.read(CHUNK)
            if not chunk:
                return b"".join(pieces) + tail, -1
            window = tail + chunk
            hit = window.find(needle)
            if hit >= 0:
                text = b"".join(pieces) + window[:hit]
                return text, len(text)
            keep = len(needle) - 1
            pieces.append(window[:-keep] if len(window) > keep else b"")
            tail = window[-keep:] if len(window) > keep else window


def _piece_tuples(vf: VtkFile, piece: ElementTree.Element, assoc: str) -> int:
    """The tuples a piece's point or cell data holds, by what the piece says."""
    if vf.is_volume:
        return vf.npoints if assoc == "point" else vf.ncells
    if assoc == "point":
        return int(piece.get("NumberOfPoints", 0))
    return sum(int(piece.get(k, 0)) for k in ("NumberOfCells", "NumberOfVerts", "NumberOfLines",
                                              "NumberOfStrips", "NumberOfPolys"))


def _xml(path: str) -> VtkFile:
    text, cut = _split_appended(path)
    appended = None
    if cut >= 0:
        with open(path, "rb") as fh:
            fh.seek(cut)
            tag = fh.read(512)
        close = tag.find(b">")
        enc = re.search(rb'encoding\s*=\s*"(\w+)"', tag[:close])
        mark = tag.find(b"_", close)
        if close < 0 or mark < 0:
            raise ValueError(f"{Path(path).name}: AppendedData does not begin with '_'.")
        appended = (cut + mark + 1, (enc.group(1).decode() if enc else "raw"))
        text += b"</VTKFile>"
    try:
        root = ElementTree.fromstring(text)
    except ElementTree.ParseError as exc:
        raise ValueError(f"{Path(path).name} is not valid VTK XML: {exc}") from exc
    if root.tag != "VTKFile":
        raise ValueError(f"{Path(path).name} is not a VTK XML file.")
    ctx = _Xml(path, root, appended)
    kind = root.get("type", "")
    names = {"ImageData": "image", "RectilinearGrid": "rectilinear", "StructuredGrid": "structured",
             "PolyData": "polydata", "UnstructuredGrid": "unstructured"}
    if kind not in names:
        raise ValueError(f"{Path(path).name}: VTK XML type {kind!r} is not read.")
    body = root.find(kind)
    pieces = body.findall("Piece")
    if not pieces:
        raise ValueError(f"{Path(path).name} has no Piece.")
    vf = VtkFile(path, "xml", names[kind])
    if vf.is_volume:
        if len(pieces) != 1:
            raise ValueError(f"{Path(path).name} is written in {len(pieces)} pieces: a grid of "
                             "pieces is not assembled here (write it as one piece).")
        piece = pieces[0]
        whole = body.get("WholeExtent") or piece.get("Extent")
        vf.dims, first = _extent(whole)
        if kind == "ImageData":
            origin = [float(v) for v in body.get("Origin", "0 0 0").split()]
            vf.spacing = tuple(float(v) for v in body.get("Spacing", "1 1 1").split())  # type: ignore[assignment]
            # The origin is where index 0 is; the extent may begin elsewhere.
            vf.origin = tuple(o + s * i for o, s, i in zip(origin, vf.spacing, first))  # type: ignore[assignment]
        vf.npoints = int(np.prod(vf.dims))
        vf.ncells = int(np.prod(vf.cells()))
        if kind == "RectilinearGrid":
            axes = piece.find("Coordinates").findall("DataArray")
            vf.coords = [np.asarray(vf.decode(_xml_array(ctx, a, "field", n)), dtype=np.float64)
                         for a, n in zip(axes, vf.dims)]
        elif kind == "StructuredGrid":
            vf.points = _xml_array(ctx, piece.find("Points").find("DataArray"), "field", vf.npoints)
        sources = [piece]
    else:
        sources = pieces
        vf.npoints = sum(int(p.get("NumberOfPoints", 0)) for p in pieces)
        vf.ncells = sum(int(p.get("NumberOfCells", 0)) + int(p.get("NumberOfVerts", 0))
                        + int(p.get("NumberOfLines", 0)) + int(p.get("NumberOfStrips", 0))
                        + int(p.get("NumberOfPolys", 0)) for p in pieces)
        if len(pieces) == 1:
            vf.points = _xml_array(ctx, pieces[0].find("Points").find("DataArray"), "field",
                                   vf.npoints)
        else:
            parts = [_xml_array(ctx, p.find("Points").find("DataArray"), "field",
                                int(p.get("NumberOfPoints", 0))) for p in pieces]
            vf.points = Array("points", "field", 3, vf.npoints, parts[0].dtype.newbyteorder("="),
                              loader=lambda parts=parts: np.concatenate(
                                  [vf.decode(a) for a in parts]))
    point_sets: dict[str, list] = {}
    for p in sources:
        for assoc, tag in (("point", "PointData"), ("cell", "CellData")):
            node = p.find(tag)
            if node is None:
                continue
            for da in node.findall("DataArray"):
                point_sets.setdefault((assoc, da.get("Name") or "array"), []).append(  # type: ignore[arg-type]
                    _xml_array(ctx, da, assoc, _piece_tuples(vf, p, assoc)))
    for (assoc, name), parts in point_sets.items():     # type: ignore[misc]
        if len(parts) == 1:
            vf.arrays.append(parts[0])
        else:
            vf.arrays.append(Array(name, assoc, parts[0].ncomp, sum(a.ntuples for a in parts),
                                   parts[0].dtype.newbyteorder("="),
                                   loader=lambda parts=parts: np.concatenate(
                                       [vf.decode(a) for a in parts])))
    fd = body.find("FieldData")
    if fd is not None:
        for da in fd.findall("DataArray"):
            if da.get("type") in _XML_TYPES:
                tuples = da.get("NumberOfTuples")
                vf.fielddata[da.get("Name", "")] = np.asarray(
                    vf.decode(_xml_array(ctx, da, "field",
                                         int(tuples) if tuples is not None else None)),
                    dtype=np.float64)
    return vf


# ── opening ──────────────────────────────────────────────────────────────────

#: Parsed files, the last few used, by (path, size, mtime): :func:`release`
#: takes one out, with the arrays it kept decoded.
_FILES: "OrderedDict[tuple, VtkFile]" = OrderedDict()
_FILES_LOCK = threading.Lock()
MAX_FILES = 8


def _parse(path: str) -> VtkFile:
    with open(path, "rb") as fh:
        magic = fh.read(len(LEGACY_MAGIC))
    try:
        vf = _legacy(path) if magic.lower() == LEGACY_MAGIC.lower() else _xml(path)
    except (ValueError, OSError, MemoryError):
        raise
    except Exception as exc:
        # A header the parsers did not expect (a short line, a zero component
        # count, a missing child) is a damaged file, not a bug: one error kind.
        raise ValueError(f"{Path(path).name} is not a readable VTK file "
                         f"({type(exc).__name__}: {exc}).") from exc
    if vf.points is not None and vf.points.ncomp != 3:
        # VTK's points are always (x, y, z); a 2-component array is not padded
        # to z = 0 here: it is not a layout VTK's own writers produce.
        raise ValueError(f"{Path(path).name}: the points have {vf.points.ncomp} components, "
                         "not 3 (x, y, z).")
    if vf.dataset == "rectilinear" and vf.coords is None:
        raise ValueError(f"{Path(path).name}: a rectilinear grid without coordinates.")
    return vf


def open_file(path) -> VtkFile:
    """The file ``path`` (a reference's file) parsed, kept while it is unchanged."""
    base = ref_base(path)
    st = os.stat(base)
    key = (base, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns)
    with _FILES_LOCK:
        if key in _FILES:
            _FILES.move_to_end(key)
            return _FILES[key]
    vf = _parse(base)
    with _FILES_LOCK:
        _FILES[key] = vf
        while len(_FILES) > MAX_FILES:
            _FILES.popitem(last=False)
    return vf


def _held_bytes(vf: VtkFile) -> int:
    """Bytes the parsed file holds in memory: arrays decoded at parse (ASCII,
    base64) or kept after being asked for. Mapped arrays hold none."""
    arrays = [vf.points, *vf.arrays] if vf.points is not None else list(vf.arrays)
    held = sum(int(a.values.nbytes) for a in arrays if a.values is not None)
    held += sum(int(c.nbytes) for c in (vf.coords or []))
    return held + sum(int(v.nbytes) for v in vf._decoded.values())


def release(path) -> int:
    """Forget the parsed file and what it holds in memory (a closed dataset's);
    the bytes freed (what is still referenced by a reader goes with it). The
    next reader parses the file again."""
    base = ref_base(path)
    freed = 0
    with _FILES_LOCK:
        for key in [k for k in _FILES if k[0] == base]:
            vf = _FILES.pop(key)
            freed += _held_bytes(vf)
            with vf._lock:
                vf._decoded = {}
    return freed


# ── volumes ──────────────────────────────────────────────────────────────────

@dataclass(frozen=True)
class Field:
    """One scalar volume of a file: a component of an array."""
    name: str
    array: str
    assoc: str
    comp: int
    ncomp: int


def _field_name(a: Array, c: int) -> str:
    if a.ncomp == 1:
        return a.name
    suffix = _COMPONENT_SUFFIX.get(a.ncomp)
    return a.name + (suffix[c] if suffix else f"_{c}")


def fields(vf: VtkFile) -> list[Field]:
    """The scalar volumes of a grid: each array of point or cell data whose
    tuples fill the grid (an array of anything else is left out), one per
    component."""
    if not vf.is_volume:
        return []
    out = []
    for a in vf.arrays:
        if a.assoc not in ("point", "cell") or a.ncomp > MAX_COMPONENTS:
            continue
        if a.ntuples != int(np.prod(vf.shape_of(a.assoc))):
            continue
        out.extend(Field(_field_name(a, c), a.name, a.assoc, c, a.ncomp) for c in range(a.ncomp))
    # A point array and a cell array may share a name: the later one is told
    # apart by its association, so each has its own reference.
    used = {f.name for f in out}
    seen: set[str] = set()
    for i, f in enumerate(out):
        if f.name in seen:
            name = f"{f.name}_{f.assoc}"
            while name in used:
                name += "_"
            out[i] = Field(name, f.array, f.assoc, f.comp, f.ncomp)
            used.add(name)
        seen.add(out[i].name)
    return out


def _find(vf: VtkFile, name: str) -> tuple[Field, Array]:
    for f in fields(vf):
        if f.name == name:
            return f, next(a for a in vf.arrays if a.name == f.array and a.assoc == f.assoc)
    have = ", ".join(f.name for f in fields(vf)) or "none"
    raise ValueError(f"{Path(vf.path).name} has no volume {name!r} (it has: {have}).")


def volumes(vf: VtkFile) -> list[Field]:
    """The fields of the grid in the order a viewer offers them: the file's
    own order, density first for a PLUTO run."""
    found = fields(vf)
    if is_pluto(vf):
        found.sort(key=lambda f: 0 if f.name.lower() in ("rho", "density") else 1)
    return found


def _axis_world(vf: VtkFile, axis: int, assoc: str) -> np.ndarray | None:
    """World coordinates of the samples of one axis (x, y, z: 0, 1, 2); None
    for a structured grid, whose axes count samples."""
    n = (vf.cells() if assoc == "cell" else vf.dims)[axis]
    if vf.dataset == "image":
        shift = 0.5 if assoc == "cell" and vf.dims[axis] > 1 else 0.0
        return vf.origin[axis] + vf.spacing[axis] * (np.arange(n) + shift)
    if vf.dataset == "rectilinear":
        c = np.asarray(vf.coords[axis], dtype=np.float64)
        d = np.diff(c)
        if c.size > 1 and not (np.all(d > 0) or np.all(d < 0)):
            raise ValueError(f"{Path(vf.path).name}: the {'xyz'[axis]} coordinates of the grid are "
                             "not strictly increasing or decreasing.")
        if assoc == "cell" and c.size > 1:
            return 0.5 * (c[:-1] + c[1:])
        return c
    return None


def _uniform(c: np.ndarray, digits: float) -> bool:
    if c.size < 3:
        return True
    d = np.diff(c)
    mean = float(d.mean())
    tol = max(UNIFORM_RTOL * abs(mean), 4.0 * digits * float(np.abs(c).max()))
    return bool(np.abs(d - mean).max() <= tol)


@dataclass(frozen=True)
class Axis:
    """How one axis of a volume is made: its world origin and step, and, for a
    rectilinear axis that is not uniform, the coordinates it is resampled from."""
    origin: float
    step: float
    n: int
    source: tuple | None = None     # the file's coordinates when resampled


def axes(vf: VtkFile, assoc: str) -> tuple[list[Axis], bool]:
    """The (x, y, z) axes of a volume of ``assoc`` data, and whether they count
    samples (a structured grid) instead of coordinates."""
    out = []
    index = vf.dataset == "structured"
    nx, ny, nz = vf.cells() if assoc == "cell" else vf.dims
    for k, n in enumerate((nx, ny, nz)):
        c = _axis_world(vf, k, assoc)
        if c is None:
            out.append(Axis(1.0, 1.0, int(n)))
            continue
        if _uniform(c, FLOAT32_EPS):
            step = float(c[-1] - c[0]) / (c.size - 1) if c.size > 1 else 1.0
            out.append(Axis(float(c[0]), step, int(n)))
        else:
            step = float(c[-1] - c[0]) / (c.size - 1)
            out.append(Axis(float(c[0]), step, int(n), tuple(float(v) for v in c)))
    return out, index


def resampled_axes(vf: VtkFile, assoc: str) -> str:
    """``"x,z"``: the axes a volume of ``assoc`` data is resampled on; ""."""
    found, _ = axes(vf, assoc)
    return ",".join(name for name, a in zip("xyz", found) if a.source is not None)


def volume_shape(ref) -> tuple[int, int, int]:
    """(z, y, x) of the volume ``ref`` names, from the headers: nothing is
    mapped or copied."""
    base, name = split_volume_ref(ref)
    vf = open_file(base)
    f, _ = _find(vf, name or "")
    return vf.shape_of(f.assoc)


def volume_units(ref) -> str:
    return ""


def volume_siblings(ref) -> list[dict]:
    """Every volume of the file ``ref`` is in, ``{name, path}``."""
    base = ref_base(ref)
    try:
        return [{"name": f.name, "path": volume_ref(base, f.name)} for f in volumes(open_file(base))]
    except (OSError, ValueError):
        return []


def identity_files(ref) -> list[str]:
    return [ref_base(ref)]


@dataclass(frozen=True)
class Placement:
    path: str
    offset: int
    dtype: np.dtype
    shape: tuple[int, int, int]
    sidecars: tuple[str, ...] = ()


def _copy_path(vf: VtkFile, name: str) -> Path:
    from .hdf5_source import copy_dir   # noqa: PLC0415
    st = os.stat(vf.path)
    key = hashlib.sha256(f"{os.path.realpath(vf.path)}\n{name}\nvtk-1\n{st.st_size}\n"
                         f"{st.st_mtime_ns}\n{st.st_ino}\n{st.st_ctime_ns}".encode("utf-8", "surrogateescape")).hexdigest()[:24]
    return copy_dir() / key / "data.bin"


_COPY_LOCKS: dict[str, threading.Lock] = {}
_COPY_GUARD = threading.Lock()


def _interp(c: tuple, n: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """For ``n`` uniform samples over the span of coordinates ``c``: the lower
    source index and the weight of the upper one."""
    coords = np.asarray(c, dtype=np.float64)
    u = np.linspace(coords[0], coords[-1], n)
    if coords[-1] < coords[0]:
        # Decreasing coordinates: search the reversed (increasing) ones and map the
        # index back; the weight below is the same formula for either direction.
        lo = coords.size - 2 - np.clip(np.searchsorted(coords[::-1], u, side="right") - 1,
                                       0, coords.size - 2)
    else:
        lo = np.clip(np.searchsorted(coords, u, side="right") - 1, 0, coords.size - 2)
    w = (u - coords[lo]) / (coords[lo + 1] - coords[lo])
    return lo, np.clip(w, 0.0, 1.0), u


def _out_dtype(src: np.dtype) -> np.dtype:
    small = (src.kind == "f" and src.itemsize <= 4) or src.itemsize <= 2
    return np.dtype("f4") if small else np.dtype("f8")


def _write_copy(vf: VtkFile, f: Field, a: Array, ax: list[Axis], target: Path) -> None:
    """Write the volume to ``target`` a plane at a time: the component taken
    out of its tuples, the axes with a non-uniform spacing resampled."""
    import shutil   # noqa: PLC0415
    nz, ny, nx = (ax[2].n, ax[1].n, ax[0].n)
    sz, sy, sx = vf.shape_of(f.assoc)
    out = _out_dtype(a.dtype)
    target.parent.mkdir(parents=True, exist_ok=True)
    total = nz * ny * nx * out.itemsize
    free = shutil.disk_usage(target.parent).free
    if free < total * 1.05:
        raise OSError(f"Not enough free space in {target.parent} to copy the volume "
                      f"({total >> 20} MB needed, {free >> 20} MB free).")
    values = vf.decode(a).reshape(sz, sy, sx, f.ncomp)[..., f.comp]
    zlo = zw = ylo = yw = xlo = xw = None
    if ax[2].source is not None:
        zlo, zw, _ = _interp(ax[2].source, nz)
    if ax[1].source is not None:
        ylo, yw, _ = _interp(ax[1].source, ny)
    if ax[0].source is not None:
        xlo, xw, _ = _interp(ax[0].source, nx)
    tmp = target.with_name(f"{target.name}.{os.getpid()}.{threading.get_ident()}.tmp")
    try:
        with open(tmp, "wb") as fh:
            for k in range(nz):
                if zlo is None:
                    plane = np.asarray(values[k], dtype=np.float64)
                else:
                    lo = int(zlo[k])
                    plane = ((1 - zw[k]) * np.asarray(values[lo], dtype=np.float64)
                             + zw[k] * np.asarray(values[lo + 1], dtype=np.float64))
                if ylo is not None:
                    plane = plane[ylo, :] * (1 - yw)[:, None] + plane[ylo + 1, :] * yw[:, None]
                if xlo is not None:
                    plane = plane[:, xlo] * (1 - xw)[None, :] + plane[:, xlo + 1] * xw[None, :]
                np.ascontiguousarray(plane, dtype=out).tofile(fh)
        os.replace(tmp, target)
    finally:
        tmp.unlink(missing_ok=True)


def volume_placement(ref) -> Placement:
    """Where the samples of the volume ``ref`` are as (z, y, x): mapped in the
    file when they are one run of it (one component, the axes as written), else
    a raw copy in the workspace cache, made once (resampled where the spacing is
    not uniform)."""
    from .hdf5_source import make_copy_room   # noqa: PLC0415
    base, name = split_volume_ref(ref)
    vf = open_file(base)
    f, a = _find(vf, name or "")
    ax, _ = axes(vf, f.assoc)
    resampled = any(x.source is not None for x in ax)
    shape = (ax[2].n, ax[1].n, ax[0].n)
    if a.in_place and f.ncomp == 1 and not resampled:
        return Placement(vf.path, a.offset, a.dtype, shape)
    target = _copy_path(vf, name or "")
    out = _out_dtype(a.dtype)
    with _COPY_GUARD:
        lock = _COPY_LOCKS.setdefault(str(target), threading.Lock())
    with lock:
        if target.is_file():
            (target.parent / "used").touch()
        else:
            make_copy_room(int(np.prod(shape)) * out.itemsize, target.parent)
            _write_copy(vf, f, a, ax, target)
    return Placement(str(target), 0, out.newbyteorder("="), shape)


def canonical_ref(path, want: str | None = None) -> str | None:
    """The reference the file or reference ``path`` is read by, or None when it
    is no VTK file (or has nothing of the kind asked for). ``want``: ``"table"``
    or ``"volume"`` (None: whichever the file is). A reference is checked
    against the file; a plain file names its first volume (the others are its
    fields). OSError for a file that cannot be read."""
    text = str(path)
    base = ref_base(text)
    if not looks_vtk(base):
        return None
    vf = open_file(base)
    if is_volume_ref(text):
        if want == "table":
            raise ValueError(f"{Path(base).name}: a volume of a VTK file is not a table.")
        _find(vf, split_volume_ref(text)[1] or "")
        return text
    if is_points_ref(text):
        if want == "volume":
            raise ValueError(f"{Path(base).name}: the points of a VTK file are not a volume.")
        _need_points(vf)
        return points_ref(base)
    if vf.is_volume:
        if want == "table":
            return None
        found = volumes(vf)
        if not found:
            raise ValueError(f"{Path(base).name} is a {vf.dataset} grid with no array that fills "
                             "its points or cells.")
        return volume_ref(base, found[0].name)
    if want == "volume":
        return None
    _need_points(vf)
    return points_ref(base)


def _need_points(vf: VtkFile) -> None:
    if vf.points is None or vf.npoints == 0 or vf.points.ntuples == 0:
        raise ValueError(f"{Path(vf.path).name} has no points to open as a table.")


# ── the FITS header a volume is read with ────────────────────────────────────

def fits_header(ref, shape):
    """A volume as a FITS cube: linear X, Y, Z axes at the (uniform or
    resampled) spacing from the first sample, or counting samples for a
    structured grid; the array, where its values sit and, for PLUTO, the output
    number and time."""
    from astropy.io import fits  # noqa: PLC0415

    base, name = split_volume_ref(ref)
    vf = open_file(base)
    f, _ = _find(vf, name or "")
    ax, index = axes(vf, f.assoc)
    hdr = fits.Header()
    hdr["SIMPLE"] = True
    hdr["BITPIX"] = -32
    hdr["NAXIS"] = 3
    for k, (a, label) in enumerate(zip(ax, "XYZ"), start=1):
        hdr[f"NAXIS{k}"] = int(shape[3 - k])
        hdr[f"CTYPE{k}"] = label
        hdr[f"CRPIX{k}"] = 1.0
        hdr[f"CRVAL{k}"] = a.origin
        hdr[f"CDELT{k}"] = a.step
        if index:
            hdr[f"CNAME{k}"] = f"x{k} cell index" if f.assoc == "cell" else f"x{k} point index"
    hdr["OBJECT"] = name[-68:] if name else ""
    hdr["VTKFLD"] = (name[-68:] if name else "", "field of the cube")
    hdr["VTKARR"] = (f.array[-68:], "array of the VTK file")
    hdr["VTKASSO"] = (f.assoc, "point or cell data")
    hdr["VTKTYPE"] = (vf.dataset, "VTK dataset type")
    if index:
        hdr["VTKGRD"] = ("INDEX", "axes count samples, not coordinates")
    resampled = resampled_axes(vf, f.assoc)
    if resampled:
        hdr["VTKRSMP"] = (resampled, "axes resampled to a uniform spacing (linear)")
    if is_pluto(vf):
        number = output_number(vf.path)
        hdr["PLUTOVAR"] = (name[-68:], "PLUTO variable")
        if number is not None:
            hdr["PLUTONUM"] = (number, "PLUTO output number")
        time = output_time(vf)
        if time is not None:
            hdr["PLUTOTIM"] = (time, "PLUTO output time (code units)")
        if index:
            hdr["PLUTOGRD"] = ("INDEX", "axes count cells, not coordinates")
    return hdr


# ── PLUTO ────────────────────────────────────────────────────────────────────

def output_number(path) -> int | None:
    """The output number of ``<name>.NNNN.vtk``, as PLUTO names its files."""
    m = _PLUTO_NAME.match(Path(str(path)).name)
    return int(m.group("num")) if m else None


def _vtk_out(path) -> Path | None:
    p = Path(str(path)).parent / "vtk.out"
    if not p.is_file():
        return None
    # A link that leads out of the file's folder is not the run's companion: it
    # could name a file the data roots do not allow.
    if Path(os.path.realpath(p)).parent != Path(os.path.realpath(p.parent)):
        return None
    return p


def is_pluto_ref(ref) -> bool:
    """Whether ``ref`` names an array of a PLUTO ``.vtk``."""
    if not is_volume_ref(ref):
        return False
    try:
        return is_pluto(open_file(ref_base(ref)))
    except (OSError, ValueError):
        return False


def is_index_grid(ref) -> bool:
    """Whether the volume's axes count samples, not coordinates (a structured grid)."""
    try:
        return open_file(ref_base(ref)).dataset == "structured"
    except (OSError, ValueError):
        return False


def is_pluto(vf: VtkFile) -> bool:
    """A file PLUTO wrote: its title says so, or its name is
    ``<name>.NNNN.vtk`` beside the run's ``vtk.out``."""
    if "pluto" in vf.title.lower():
        return True
    return output_number(vf.path) is not None and _vtk_out(vf.path) is not None


def output_time(vf: VtkFile) -> float | None:
    """The time of a PLUTO output: the ``TIME`` field of the file, else the
    line of the run's ``vtk.out`` for the output number the name carries."""
    for key in ("TIME", "time", "Time"):
        values = vf.fielddata.get(key)
        if values is not None and values.size:
            return float(values[0])
    number = output_number(vf.path)
    out = _vtk_out(vf.path)
    if number is None or out is None:
        return None
    from . import pluto_source   # noqa: PLC0415
    try:
        for record in pluto_source.parse_out(out):
            if record.index == number:
                return float(record.time)
    except (OSError, ValueError):
        return None
    return None


def run_files(path, allowed=None) -> list[tuple[int, str]]:
    """``(output number, file)`` of the outputs of the run ``path`` is one of:
    the files of its folder named like it with another number."""
    p = Path(str(path))
    m = _PLUTO_NAME.match(p.name)
    if m is None:
        return []
    var = m.group("var")
    found = []
    try:
        with os.scandir(p.parent) as it:
            for entry in it:
                mm = _PLUTO_NAME.match(entry.name)
                if mm and mm.group("var") == var and entry.is_file():
                    full = str(p.parent / entry.name)
                    if allowed is None or allowed(full):
                        found.append((int(mm.group("num")), full))
    except OSError:
        return []
    return sorted(found)


# ── points: a component of the particle seam ─────────────────────────────────

class Points:
    """The points of polydata or an unstructured grid, as named columns: the
    interface app/point_table.py asks of a component (``names``, ``num_rows``,
    ``take``, ``columns``, ``column_dtype``, ``units``, ``physical``,
    ``periods``, ``describe``). Binary columns are views of the file's map."""

    def __init__(self, ref):
        self.ref = str(ref)
        self.base = ref_base(ref)
        self.vf = open_file(self.base)
        _need_points(self.vf)
        vf = self.vf
        self.num_rows = int(vf.points.ntuples)
        self._cols: dict[str, tuple[Array, int, int]] = {}
        for c, name in enumerate(("x", "y", "z")):
            self._cols[name] = (vf.points, c, 3)
        for a in vf.arrays:
            if a.ntuples != self.num_rows or a.ncomp > MAX_COMPONENTS:
                continue          # cell data of a mesh has no value at a point
            for c in range(a.ncomp):
                name = _field_name(a, c)
                if name not in self._cols:
                    self._cols[name] = (a, c, a.ncomp)
        self.names = list(self._cols)

    def _view(self, name: str) -> np.ndarray:
        a, c, ncomp = self._cols[name]
        flat = self.vf.values(a)
        return flat.reshape(self.num_rows, ncomp)[:, c]

    def column_dtype(self, name: str) -> np.dtype:
        if name not in self._cols:
            raise KeyError(name)
        return self._cols[name][0].dtype.newbyteorder("=")

    def take(self, name: str, rows) -> np.ndarray:
        if name not in self._cols:
            raise KeyError(name)
        rows = np.asarray(rows, dtype=np.int64)
        scalar = rows.ndim == 0
        index = rows.reshape(-1)
        if index.size and (index.min() < 0 or index.max() >= self.num_rows):
            raise IndexError("row outside the table")
        out = np.asarray(self._view(name)[index]).astype(self.column_dtype(name), copy=False)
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

    def describe(self) -> dict:
        vf = self.vf
        return {"format": "vtk", "file": Path(self.base).name, "dataset": vf.dataset,
                "title": vf.title, "rows": self.num_rows, "cells": int(vf.ncells),
                "catalogue_kind": "table"}


def resolve(path) -> Points:
    return Points(path)


def components(path) -> list[dict]:
    """A table of points is one component."""
    return []


def has_family(path, key) -> bool:
    """Whether the file ``path`` has points (for a series of files)."""
    try:
        vf = open_file(ref_base(path))
        return vf.points is not None and vf.points.ntuples > 0
    except (OSError, ValueError):
        return False


def table_dataset_path(path, allowed=None) -> str | None:
    """The reference the points of a VTK file open by, given a reference or
    the file; None for anything that is no VTK file of points."""
    text = str(path)
    if is_volume_ref(text):
        return None
    base = ref_base(text)
    if not looks_vtk(base):
        return None
    try:
        vf = open_file(base)
    except (OSError, ValueError):
        return None
    if vf.is_volume:
        return None
    return canonical_ref(text, "table")
