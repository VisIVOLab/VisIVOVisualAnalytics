"""Read a CASA image (a casacore table directory) without casacore (issue #495).

CASA writes an image as a casacore *table*: a directory with ``table.dat``
(the table description, the keywords that hold the coordinate system, the
beam and the unit, and the header of the tiled storage manager) and
``table.f0_TSM0`` (the pixels, in tiles). A pixel mask is a second table in a
sub-directory (``mask0``) whose booleans are packed eight to a byte.

Why this reads the files itself instead of calling python-casacore or
casatools: python-casacore has wheels for Linux only (macOS and Windows build
the C++ library from source) and casatools is a 70 MB per-platform binary, so
neither could travel in the release bundles that ship their own Python. The
part of the format an *image* needs is small and documented by casacore's own
sources (AipsIO objects, ``RecordDesc``, ``TiledStMan``/``TSMCube``), and a
reader in a few hundred lines runs wherever this backend runs, on any HPC site
as well.

What it does not read: complex images, tabulated spectral axes, expression and
region images (``LatticeExpr`` / ``ImageExpr``), and masks other than a paged
mask. Each is refused with a message that names it.

Everything here is pure: the caller (``radio_image_dirs``) turns the result
into an ordinary FITS file in the workspace cache, so every reader of this
backend sees a FITS file.
"""
from __future__ import annotations

import os
import struct
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterator

import numpy as np

from .radio_image_common import (
    ImageSourceError, ISO_PRECISION, SPECSYS_OF_CASA, STOKES_CODE, angle_to_deg, open_inside,
    resolve_inside)

#: casacore ``DataType`` numbers (casa/Utilities/DataType.h) the readers need.
_TP_BOOL, _TP_FLOAT, _TP_DOUBLE, _TP_COMPLEX, _TP_DCOMPLEX, _TP_STRING = 0, 7, 8, 9, 10, 11
_TP_TABLE, _TP_RECORD = 12, 25
_SCALAR = {0: ">?", 1: ">b", 2: ">B", 3: ">h", 4: ">H", 5: ">i", 6: ">I", 7: ">f", 8: ">d",
           29: ">q"}
_MAGIC = b"\xbe\xbe\xbe\xbe"


class CasaImageError(ImageSourceError):
    """A CASA image this reader cannot open, said in the user's terms."""


# ── AipsIO ───────────────────────────────────────────────────────────────────


class _Aips:
    """A cursor over an AipsIO stream: canonical (big-endian) integers, strings
    as a length and the bytes, objects as ``[length][type][version]`` where the
    length counts its own four bytes (so an object can be skipped)."""

    def __init__(self, data: bytes, pos: int = 0) -> None:
        self.data, self.pos = data, pos

    def _take(self, fmt: str):
        size = struct.calcsize(fmt)
        if self.pos + size > len(self.data):
            raise CasaImageError("table.dat is shorter than its own structure: the image is "
                                 "damaged or truncated.")
        value = struct.unpack_from(fmt, self.data, self.pos)
        self.pos += size
        return value[0] if len(value) == 1 else value

    def u32(self) -> int:
        return self._take(">I")

    def i32(self) -> int:
        return self._take(">i")

    def i64(self) -> int:
        return self._take(">q")

    def boolean(self) -> bool:
        return bool(self._take(">B"))

    def string(self) -> str:
        n = self.u32()
        if n > len(self.data) - self.pos:
            raise CasaImageError("table.dat holds a string longer than the file: damaged.")
        text = self.data[self.pos:self.pos + n].decode("latin-1")
        self.pos += n
        return text

    def start(self) -> tuple[str, int, int]:
        """``(type, version, end)`` of the object that begins here."""
        begin = self.pos
        length = self.u32()
        name = self.string()
        return name, self.u32(), begin + length

    def finish(self, end: int) -> None:
        if self.pos != end:
            raise CasaImageError("table.dat has an object of an unexpected length: this "
                                 "casacore version writes something this reader does not know.")

    def ipos(self) -> list[int]:
        _name, _version, end = self.start()
        values = [self.i32() for _ in range(self.u32())]
        self.finish(end)
        return values


def _record_desc(io: _Aips) -> list[tuple[str, int, Any]]:
    name, _version, end = io.start()
    if name != "RecordDesc":
        raise CasaImageError(f"table.dat: expected a RecordDesc, found {name}.")
    fields = []
    for _ in range(io.u32()):
        field, kind = io.string(), io.i32()
        extra: Any = None
        if kind == _TP_RECORD:
            extra = _record_desc(io)
        elif 13 <= kind <= 24 or kind == 30:
            extra = io.ipos()
        elif kind == _TP_TABLE:
            extra = io.string()
        io.string()                      # the field's comment
        fields.append((field, kind, extra))
    io.finish(end)
    return fields


def _scalar(io: _Aips, kind: int):
    if kind == _TP_STRING:
        return io.string()
    if kind == _TP_COMPLEX:
        return complex(*io._take(">ff"))
    if kind == _TP_DCOMPLEX:
        return complex(*io._take(">dd"))
    if kind in _SCALAR:
        return io._take(_SCALAR[kind])
    raise CasaImageError(f"table.dat: a keyword of an unsupported type ({kind}).")


def _array(io: _Aips, kind: int):
    """An ``Array<T>`` object: rank, shape, element count, elements in
    column-major order (the first axis runs fastest)."""
    _name, _version, end = io.start()
    rank = io.u32()
    shape = [io.u32() for _ in range(rank)]
    count = io.u32()
    if kind == 24:                                             # Array<String>
        values: Any = [io.string() for _ in range(count)]
    elif kind == 13:                                           # Array<Bool>
        values = [io.boolean() for _ in range(count)]
    else:
        element = {14: 1, 15: 2, 16: 3, 17: 4, 18: 5, 19: 6, 20: 7, 21: 8, 30: 29}.get(kind)
        if element is None:
            raise CasaImageError(f"table.dat: a keyword array of an unsupported type ({kind}).")
        values = np.array([io._take(_SCALAR[element]) for _ in range(count)])
    io.finish(end)
    if kind in (24, 13):
        return values if rank <= 1 else np.array(values, dtype=object).reshape(shape, order="F")
    return values.reshape(shape, order="F") if values.size else values


def _record(io: _Aips) -> dict[str, Any]:
    """A ``Record`` or ``TableRecord``: its description, then the values. A
    sub-record is written as its own object when its description is empty,
    inline when the description says what it holds."""
    name, _version, end = io.start()
    if name not in ("Record", "TableRecord"):
        raise CasaImageError(f"table.dat: expected a Record, found {name}.")
    desc = _record_desc(io)
    io.i32()                                                   # record type
    out = _record_data(io, desc)
    io.finish(end)
    return out


def _record_data(io: _Aips, desc) -> dict[str, Any]:
    out: dict[str, Any] = {}
    for field, kind, extra in desc:
        if kind == _TP_RECORD:
            out[field] = _record(io) if not extra else _record_data(io, extra)
        elif kind == _TP_TABLE:
            out[field] = io.string()                           # a reference, by path
        elif 13 <= kind <= 24 or kind == 30:
            out[field] = _array(io, kind)
        else:
            out[field] = _scalar(io, kind)
    return out


# ── The table ───────────────────────────────────────────────────────────────


@dataclass(frozen=True)
class _Cube:
    """The one hypercube of a tiled storage manager: its shape and tiling, and
    where its tiles start in the ``_TSM0`` file."""
    shape: tuple[int, ...]            # casacore order: the first axis runs fastest
    tile: tuple[int, ...]
    offset: int
    big_endian: bool
    dtype: int                        # casacore DataType of the element


@dataclass(frozen=True)
class _Table:
    directory: Path
    keywords: dict[str, Any]
    cube: _Cube
    data_name: str                    # the tiles' file, inside ``directory``


_TILED_MARKER = b"\x00\x00\x00\x0aTiledStMan"


def _tiled_header(raw: bytes) -> _Cube:
    """The cube of the ``TiledStMan`` object in a storage manager's header file
    (casacore ``TiledStMan::headerFilePut`` and ``TSMCube::putObject``)."""
    marker = raw.rfind(_TILED_MARKER)
    io = _Aips(raw, marker - 4)
    _name, version, end = io.start()
    big = io.boolean() if version >= 2 else True
    wide = version >= 3
    count = io.i64 if wide else io.u32
    io.u32()                                                   # storage manager sequence
    count()                                                    # rows
    dtypes = [io.i32() for _ in range(io.u32())]
    io.string()                                                # hypercolumn name
    count()                                                    # max cache size
    io.u32()                                                   # rank
    for _ in range(count()):                                   # the files
        if io.boolean():
            file_version = io.u32()
            io.u32()
            io.i64() if file_version >= 2 else io.u32()
    cubes = count()
    if cubes != 1:
        raise CasaImageError(f"The image's pixel table holds {cubes} hypercubes; an image "
                             f"holds one.")
    cube_version = io.i32()
    _record(io)                                                # the id values
    io.boolean()                                               # extensible
    io.u32()
    shape, tile = io.ipos(), io.ipos()
    io.i32()                                                   # file sequence number
    offset = io.i64() if cube_version >= 2 else io.u32()
    del end
    if len(dtypes) != 1:
        raise CasaImageError("The image's pixel table has more than one data column.")
    return _Cube(tuple(shape), tuple(tile), int(offset), big, dtypes[0])


def _read_table(directory: Path) -> _Table:
    with open_inside(directory, "table.dat") as handle:
        raw = handle.read()
    if raw[:4] != _MAGIC:
        raise CasaImageError(f"{directory.name}/table.dat is not a casacore table.")
    io = _Aips(raw, 4)
    name, _version, _end = io.start()
    if name != "Table":
        raise CasaImageError(f"{directory.name}/table.dat is not a casacore table.")
    io.u32()                                                   # rows
    io.u32()                                                   # format
    io.string()                                                # table type
    desc_name, _desc_version, _desc_end = io.start()
    if desc_name != "TableDesc":
        raise CasaImageError(f"{directory.name}/table.dat has no table description.")
    for _ in range(3):                                         # name, version, comment
        io.string()
    keywords = _record(io)
    # The tiled manager keeps its own header in ``table.f<N>`` and the pixels in
    # ``table.f<N>_TSM0``; N is 0 for the images CASA writes, but a table may
    # also hold a standard manager, so look for the one with the tiles.
    for number in range(8):
        header_name = f"table.f{number}"
        if not (directory / header_name).is_file():
            continue
        with open_inside(directory, header_name) as handle:
            blob = handle.read()
        if _TILED_MARKER in blob:
            return _Table(directory, keywords, _tiled_header(blob), f"{header_name}_TSM0")
    raise CasaImageError(f"{directory.name} is a casacore table without tiled data, so it "
                         f"holds no image (an image stores its pixels in tiles).")


def is_casa_image(path: str | Path) -> bool:
    """Whether ``path`` is a casacore image directory: ``table.dat`` and a
    ``table.info`` that says ``Type = Image``. Two small reads."""
    directory = Path(path)
    try:
        # Through the containment check: a link out of the directory is no
        # table.info, and the file browser asks this of every folder it lists.
        with open_inside(directory, "table.info") as handle:
            info = handle.read(4096).decode("utf-8", errors="replace")
        resolve_inside(directory, "table.dat")
        return ((directory / "table.dat").is_file()
                and any(line.split("=", 1)[0].strip() == "Type"
                        and line.split("=", 1)[1].strip() == "Image"
                        for line in info.splitlines() if "=" in line))
    except (OSError, ImageSourceError):
        return False


# ── Pixels ───────────────────────────────────────────────────────────────────


def _tile_grid(cube: _Cube) -> tuple[int, ...]:
    return tuple(-(-n // t) for n, t in zip(cube.shape, cube.tile))


def _bucket_bytes(cube: _Cube) -> int:
    pixels = int(np.prod(cube.tile))
    if cube.dtype == _TP_BOOL:
        return (pixels + 7) // 8
    return pixels * (8 if cube.dtype == _TP_DOUBLE else 4)


def _read_slab(table: _Table, last: slice) -> np.ndarray:
    """The planes ``last`` of the last (slowest) axis as a C-order array
    ``(planes, ..., axis 1, axis 0)``, with the padding of the edge tiles cut
    off. Tiles are stored with the first axis fastest, one after the other, so
    the file is, reshaped, an array over the reversed tile grid and the
    reversed tile shape; swapping the two kinds of axes pairwise gives the
    image."""
    cube = table.cube
    grid, bucket = _tile_grid(cube), _bucket_bytes(cube)
    ntiles = int(np.prod(grid))
    size = cube.offset + ntiles * bucket
    try:
        real = resolve_inside(table.directory, table.data_name)
        have = os.path.getsize(real)
    except FileNotFoundError as exc:
        raise CasaImageError(f"{table.directory.name} has no {table.data_name}.") from exc
    if have < size:
        raise CasaImageError(f"{table.directory.name}/{table.data_name} is shorter than the "
                             f"image's tiles ({have} of {size} bytes): the image is truncated.")
    rank = len(cube.shape)
    first_tile, last_tile = last.start // cube.tile[-1], -(-last.stop // cube.tile[-1])
    if cube.dtype == _TP_BOOL:
        flat = np.memmap(real, dtype=np.uint8, mode="r", offset=cube.offset,
                         shape=(ntiles, bucket))
        per = ntiles // grid[-1]
        block = np.unpackbits(np.asarray(flat[first_tile * per:last_tile * per]), axis=1,
                              bitorder="little")[:, :int(np.prod(cube.tile))].astype(bool)
    else:
        element = np.dtype((">" if cube.big_endian else "<") + ("f8" if cube.dtype == _TP_DOUBLE
                                                               else "f4"))
        flat = np.memmap(real, dtype=element, mode="r", offset=cube.offset,
                         shape=(ntiles, int(np.prod(cube.tile))))
        per = ntiles // grid[-1]
        block = np.asarray(flat[first_tile * per:last_tile * per])
    rev_grid, rev_tile = grid[::-1][1:], cube.tile[::-1]
    block = block.reshape((last_tile - first_tile, *rev_grid, *rev_tile))
    # (T_last, T_n-2 .. T_0, t_last, t_n-2 .. t_0) -> pair each grid axis with its tile axis
    order = [0, rank]
    for k in range(1, rank):
        order += [k, rank + k]
    block = block.transpose(order)
    shape = [(last_tile - first_tile) * cube.tile[-1]]
    shape += [grid[::-1][k] * cube.tile[::-1][k] for k in range(1, rank)]
    block = block.reshape(shape)
    base = first_tile * cube.tile[-1]
    crop = (slice(last.start - base, last.stop - base),) + tuple(
        slice(0, n) for n in cube.shape[::-1][1:])
    return block[crop]


# ── The image ────────────────────────────────────────────────────────────────


class CasaImage:
    """A CASA image opened for conversion: its FITS header, shape, beams, and
    the pixels by planes of the slowest axis, masked pixels as NaN."""

    kind = "casa"

    def __init__(self, directory: str | Path) -> None:
        self.directory = Path(directory)
        if not is_casa_image(self.directory):
            raise CasaImageError(f"{self.directory.name} is not a CASA image directory.")
        table = _read_table(self.directory)
        self._table = table
        if table.cube.dtype in (_TP_COMPLEX, _TP_DCOMPLEX):
            raise CasaImageError("This CASA image holds complex values; the viewers show real "
                                 "images. Export amplitude or phase with CASA first.")
        if table.cube.dtype not in (_TP_FLOAT, _TP_DOUBLE):
            raise CasaImageError(f"This CASA image stores its pixels as type "
                                 f"{table.cube.dtype}, not as floating point.")
        self.shape = table.cube.shape                 # casacore order: axis 0 fastest
        self.bitpix = -64 if table.cube.dtype == _TP_DOUBLE else -32
        self._mask = self._open_mask()
        self.header, self.beams = _fits_header(table.keywords, self.shape, self.bitpix)
        if self._mask is None and _has_masks(table.keywords):
            self.header["HISTORY"] = "CASA mask not applied (not a paged mask)."

    @property
    def nbytes(self) -> int:
        return int(np.prod(self.shape)) * abs(self.bitpix) // 8

    def _open_mask(self) -> _Table | None:
        keywords = self._table.keywords
        name = keywords.get("Image_defaultmask")
        record = (keywords.get("masks") or {}).get(name) if name else None
        if not name or not isinstance(record, dict):
            return None
        if record.get("name") != "LCPagedMask" or "/" in name or name.startswith("."):
            return None
        # The mask table is a sub-directory: it must not be a link out of the
        # image's directory, and its own files are then held to it.
        sub = Path(resolve_inside(self.directory, name))
        if not (sub / "table.dat").is_file():
            return None
        mask = _read_table(sub)
        if mask.cube.dtype != _TP_BOOL or mask.cube.shape != self.shape:
            return None
        return mask

    def planes(self, step: int) -> Iterator[np.ndarray]:
        """The pixels in blocks of ``step`` planes of the slowest axis, big-endian
        floats as FITS stores them, masked pixels NaN."""
        total = self.shape[-1]
        tile = self._table.cube.tile[-1]
        step = -(-step // tile) * tile        # whole tiles: a tile is read once, not twice
        for start in range(0, total, step):
            block = slice(start, min(total, start + step))
            data = np.array(_read_slab(self._table, block), dtype=">f8" if self.bitpix == -64
                            else ">f4")
            if self._mask is not None:
                data[~_read_slab(self._mask, block)] = np.nan
            yield data

    def plane_bytes(self) -> int:
        return int(np.prod(self.shape[:-1])) * abs(self.bitpix) // 8


def _has_masks(keywords: dict[str, Any]) -> bool:
    return bool(keywords.get("masks")) and keywords.get("Image_defaultmask") not in (None, "")


# ── Coordinate system -> FITS ────────────────────────────────────────────────


_LONLAT = {"GALACTIC": ("GLON", "GLAT"), "ECLIPTIC": ("ELON", "ELAT"),
           "SUPERGAL": ("SLON", "SLAT")}      # every other system is equatorial: RA, DEC
_RADESYS = {"J2000": ("FK5", 2000.0), "B1950": ("FK4", 1950.0), "ICRS": ("ICRS", None),
            "B1950_VLA": ("FK4", 1950.0), "JNAT": ("FK5", 2000.0)}


def _floats(value) -> list[float]:
    return [float(x) for x in np.atleast_1d(np.asarray(value, dtype=float))]


def _axis_coordinates(keywords: dict[str, Any], rank: int) -> list[tuple[str, dict, int]]:
    """For each pixel axis, ``(kind, coordinate record, component)``: which
    coordinate covers it (``pixelmapN``) and which of its components it is
    (the rank of the world axis ``worldmapN`` assigns, among the coordinate's)."""
    coords = keywords.get("coords")
    if not isinstance(coords, dict):
        raise CasaImageError("The image has no coordinate system keyword.")
    found: dict[int, tuple[str, dict, int]] = {}
    index = 0
    while f"pixelmap{index}" in coords:
        kind = next((k for k in ("direction", "spectral", "stokes", "linear", "tabular")
                     if isinstance(coords.get(f"{k}{index}"), dict)), None)
        if kind is None:
            raise CasaImageError(f"Coordinate {index} of the image is of a kind this reader "
                                 f"does not know.")
        pixel = [int(p) for p in np.atleast_1d(coords[f"pixelmap{index}"])]
        world = [int(w) for w in np.atleast_1d(coords[f"worldmap{index}"])]
        rank_of = {w: r for r, w in enumerate(sorted(world))}
        for p, w in zip(pixel, world):
            if p >= 0:
                found[p] = (kind, coords[f"{kind}{index}"], rank_of[w])
        index += 1
    missing = [p for p in range(rank) if p not in found]
    if missing:
        raise CasaImageError(f"Axes {missing} of the image have no coordinate (a removed "
                             f"axis); this reader needs every axis described.")
    return [found[p] for p in range(rank)]


def _fits_header(keywords: dict[str, Any], shape: tuple[int, ...], bitpix: int):
    """The FITS header ``image2fits`` would give this image, with the spectral
    axis left in frequency (the unit CASA stores it in), and the per-plane
    beams as a table when the image has them."""
    from astropy.io import fits  # noqa: PLC0415
    from astropy.time import Time  # noqa: PLC0415

    rank = len(shape)
    header = fits.Header()
    header["SIMPLE"] = True
    header["BITPIX"] = bitpix
    header["NAXIS"] = rank
    for n, size in enumerate(shape, 1):
        header[f"NAXIS{n}"] = int(size)
    axes = _axis_coordinates(keywords, rank)
    coords = keywords["coords"]
    pending: dict[str, Any] = {}
    for n, (kind, record, part) in enumerate(axes, 1):
        crpix = _floats(record.get("crpix", record.get("wcs", {}).get("crpix", [0.0])))
        crval = _floats(record.get("crval", record.get("wcs", {}).get("crval", [0.0])))
        cdelt = _floats(record.get("cdelt", record.get("wcs", {}).get("cdelt", [1.0])))
        if kind == "direction":
            _direction_axis(header, pending, n, part, record, crpix, crval, cdelt, axes)
        elif kind == "spectral":
            _spectral_axis(header, pending, n, record)
        elif kind == "stokes":
            _stokes_axis(header, n, record)
        elif kind == "linear":
            name = str((record.get("axes") or ["LINEAR"])[part])
            unit = str((record.get("units") or [""])[part])
            header[f"CTYPE{n}"] = name.upper()[:8]
            header[f"CRVAL{n}"], header[f"CDELT{n}"] = crval[part], cdelt[part]
            header[f"CRPIX{n}"] = crpix[part] + 1.0
            if unit:
                header[f"CUNIT{n}"] = unit
        else:
            raise CasaImageError("The image has a tabulated axis (a coordinate given by a "
                                 "table of values); this reader does not convert those.")
    for key, value in pending.items():
        header[key] = value

    unit = keywords.get("units")
    if isinstance(unit, str) and unit.strip():
        header["BUNIT"] = unit.strip()
    info = keywords.get("imageinfo") or {}
    beams: list[tuple[int, int, float, float, float]] | None = None
    beam = info.get("restoringbeam")
    if isinstance(beam, dict) and "major" in beam:
        header["BMAJ"] = angle_to_deg(beam["major"])
        header["BMIN"] = angle_to_deg(beam["minor"])
        header["BPA"] = angle_to_deg(beam.get("positionangle", {"value": 0.0, "unit": "deg"}))
    per_plane = info.get("perplanebeams")
    if isinstance(per_plane, dict):
        beams = _plane_beams(per_plane)
    if info.get("imagetype"):
        header["BTYPE"] = str(info["imagetype"])
    if info.get("objectname"):
        header["OBJECT"] = str(info["objectname"])
    if coords.get("telescope"):
        header["TELESCOP"] = str(coords["telescope"])
    observer = str(coords.get("observer") or "")
    if observer and observer.upper() != "UNKNOWN":
        header["OBSERVER"] = observer
    obsdate = coords.get("obsdate")
    try:
        mjd = float(obsdate["m0"]["value"]) * (1.0 if obsdate["m0"]["unit"] == "d" else 1 / 86400)
        if mjd > 0:
            header["DATE-OBS"] = Time(mjd, format="mjd", scale="utc",
                                      precision=ISO_PRECISION).isot
    except (KeyError, TypeError, ValueError):
        pass
    return header, beams


def _direction_axis(header, pending, n, part, record, crpix, crval, cdelt, axes) -> None:
    names = [str(a).lower() for a in record.get("axes", [])]
    if part >= len(names) or not any(k in names[part] for k in ("ascension", "declination",
                                                                 "longitude", "latitude")):
        raise CasaImageError(f"Direction axis {names[part:part + 1]} is not a sky axis this "
                             f"reader knows (right ascension, declination, galactic, "
                             f"ecliptic).")
    is_lon = "ascension" in names[part] or "longitude" in names[part]
    # The native frame (``system``) is the one crval, cdelt and pc are in;
    # ``conversionSystem`` is only the frame CASA would display them in.
    system = str(record.get("system", "J2000")).upper()
    pair = _LONLAT.get(system, ("RA", "DEC"))
    projection = str(record.get("projection", "SIN")).strip().upper()
    header[f"CTYPE{n}"] = pair[0 if is_lon else 1].ljust(4, "-") + "-" + projection
    units = [str(u) for u in record.get("units", ["rad", "rad"])]
    scale = angle_to_deg({"value": 1.0, "unit": units[part]})
    header[f"CRVAL{n}"] = crval[part] * scale
    header[f"CDELT{n}"] = cdelt[part] * scale
    header[f"CRPIX{n}"] = crpix[part] + 1.0
    header[f"CUNIT{n}"] = "deg"
    if system in _RADESYS:
        radesys, equinox = _RADESYS[system]
        pending["RADESYS"] = radesys
        if equinox is not None:
            pending["EQUINOX"] = equinox
    if not is_lon:
        # The pole is the latitude axis's: casacore writes it with that axis.
        if "latpole" in record:
            pending["LATPOLE"] = float(record["latpole"])
        for m, value in enumerate(_floats(record.get("projection_parameters", [])), 1):
            if value != 0.0:
                pending[f"PV{n}_{m}"] = value
    else:
        if "longpole" in record:
            pending["LONPOLE"] = float(record["longpole"])
    matrix = record.get("pc")
    if matrix is not None:
        pc = np.atleast_2d(np.asarray(matrix, dtype=float))
        others = [i for i, (kind, rec, _p) in enumerate(axes, 1) if rec is record]
        if len(others) == pc.shape[0] and not np.allclose(pc, np.eye(pc.shape[0])):
            # casacore keeps the matrix transposed with respect to FITS.
            ordered = sorted(others, key=lambda i: axes[i - 1][2])
            for a, wi in enumerate(ordered):
                for b, pj in enumerate(ordered):
                    pending[f"PC{wi}_{pj}"] = float(pc[b, a])


def _spectral_axis(header, pending, n, record) -> None:
    wcs = record.get("wcs") or {}
    if "tabular" in record or not wcs:
        raise CasaImageError("The image's spectral axis is tabulated (channel frequencies "
                             "given by a table, not a regular grid); this reader does not "
                             "convert that.")
    unit = str(record.get("unit", "Hz"))
    factor = 1.0
    if unit != "Hz":
        from astropy import units as u  # noqa: PLC0415
        factor = float(u.Unit(unit).to(u.Hz))
    header[f"CTYPE{n}"] = "FREQ"
    header[f"CRVAL{n}"] = float(np.atleast_1d(wcs["crval"])[0]) * factor
    header[f"CDELT{n}"] = float(np.atleast_1d(wcs["cdelt"])[0]) * factor
    header[f"CRPIX{n}"] = float(np.atleast_1d(wcs["crpix"])[0]) + 1.0
    header[f"CUNIT{n}"] = "Hz"
    rest = float(record.get("restfreq") or 0.0)
    if rest > 0:
        pending["RESTFRQ"] = rest
    system = SPECSYS_OF_CASA.get(str(record.get("system", "")).upper())
    if system:
        pending["SPECSYS"] = system


def _stokes_axis(header, n, record) -> None:
    names = [str(s).strip() for s in np.atleast_1d(record.get("stokes", ["I"]))]
    try:
        codes = [STOKES_CODE[s.upper()] for s in names]
    except KeyError as exc:
        raise CasaImageError(f"Stokes value {exc.args[0]} is not one this reader knows.") from exc
    step = codes[1] - codes[0] if len(codes) > 1 else 1
    if any(b - a != step for a, b in zip(codes, codes[1:])):
        raise CasaImageError(f"The Stokes axis {names} is not a regular sequence, which FITS "
                             f"cannot describe; re-export the image in order.")
    header[f"CTYPE{n}"] = "STOKES"
    header[f"CRVAL{n}"], header[f"CDELT{n}"], header[f"CRPIX{n}"] = float(codes[0]), float(step), 1.0


def _plane_beams(record: dict[str, Any]) -> list[tuple[int, int, float, float, float]]:
    """``(chan, pol, major, minor, pa)`` rows, major and minor in arcsec, from
    ``perplanebeams`` (casacore's ImageBeamSet: the keys ``*0``, ``*1``... run
    over channel first, then Stokes)."""
    nchan, npol = int(record.get("nChannels", 1)), int(record.get("nStokes", 1))
    rows = []
    for index in range(nchan * npol):
        beam = record.get(f"*{index}")
        if not isinstance(beam, dict):
            continue
        rows.append((index % nchan, index // nchan,
                     angle_to_deg(beam["major"]) * 3600.0, angle_to_deg(beam["minor"]) * 3600.0,
                     angle_to_deg(beam.get("positionangle", {"value": 0.0, "unit": "deg"}))))
    return rows

