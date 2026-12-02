"""Read a MIRIAD image dataset without MIRIAD (issue #495).

A MIRIAD image is a directory. Its small items live in ``header``, 16-byte
records (a NUL-padded name, the item's size in the last byte) each followed by
the item's bytes, rounded up to 16; an item bigger than 64 bytes is a file of
its own, and for an image that is ``image``: the pixels, preceded by the 4-byte
item header every item has, as big-endian IEEE floats, the first axis running
fastest. Every item starts with that 4-byte header, a type code
(``hio.h``: 1 byte, 2 int, 3 int16, 4 real, 5 double, 6 text, 7 complex,
8 int64; a header string is marked as bytes, 1), then its values in big-endian. The layout is the one casacore's
``MIRIADImage`` reads (offset 4, 32-bit floats), and a dataset written to it
opens in casacore with the same shape, coordinates and pixels (the tests build
one the same way).

MIRIAD stores angles in radians, frequencies in GHz and velocities in km/s;
this writes the FITS conventions the rest of the backend reads: degrees, Hz and
a radio velocity axis in m/s (or, for the ``FELO`` frequency-linear optical
axis, the frequency it is linear in).

Not read: a ``mask`` item (MIRIAD marks blanked pixels there; the pixels are
shown as stored and the header says the mask was not applied), and ``uv``
datasets (visibilities, not images).
"""
from __future__ import annotations

import os
import struct
from pathlib import Path
from typing import Iterator

import numpy as np

from .radio_image_common import ImageSourceError, open_inside, resolve_inside

_C_KMS = 299792.458
_RECORD = 16
_TYPES = {2: (">i", 4), 3: (">h", 2), 4: (">f", 4), 5: (">d", 8), 8: (">q", 8)}
#: Markers of a string: H_BYTE (what ``wrhda_c`` writes for a header string) and
#: H_TXT (line-oriented items such as ``history``).
_STRING_MARKERS = (1, 6)
_ITEM_HEADER = 4
#: A MIRIAD velocity axis's reference frame (the suffix of ``VELO-LSR``) as SPECSYS.
_FRAME = {"LSR": "LSRK", "LSD": "LSRD", "HEL": "BARYCENT", "BAR": "BARYCENT",
          "OBS": "TOPOCENT", "GEO": "GEOCENTR", "LGR": "LOCALGRP"}
_SKY = ("RA--", "DEC-", "GLON", "GLAT", "ELON", "ELAT")


class MiriadImageError(ImageSourceError):
    """A MIRIAD dataset this reader cannot open, said in the user's terms."""


def is_miriad_image(path: str | Path) -> bool:
    """A directory with a ``header`` and an ``image``, which is how MIRIAD
    stores a cube or a map (a ``visdata`` dataset has no ``image``)."""
    directory = Path(path)
    try:
        return ((directory / "header").is_file() and (directory / "image").is_file()
                and not (directory / "visdata").exists())
    except OSError:
        return False


def read_items(directory: Path) -> dict[str, object]:
    """The items of ``header`` by name: text as ``str``, one number as a
    ``float`` or ``int``, several as a list."""
    with open_inside(directory, "header") as handle:
        raw = handle.read()
    items: dict[str, object] = {}
    pos = 0
    while pos < len(raw):
        if pos + _RECORD > len(raw):
            if raw[pos:].strip(b"\0"):
                raise MiriadImageError("The MIRIAD header ends inside a record: the file is "
                                       "truncated.")
            break                                      # only padding is left
        name = raw[pos:pos + _RECORD - 1].split(b"\0", 1)[0].decode("latin-1")
        size = raw[pos + _RECORD - 1]
        body = raw[pos + _RECORD:pos + _RECORD + size]
        if len(body) < size:
            raise MiriadImageError(f"The MIRIAD header item {name or '?'} is cut short "
                                   f"({len(body)} of {size} bytes): the file is truncated.")
        pos += _RECORD + -(-size // _RECORD) * _RECORD
        if not name or len(body) < _ITEM_HEADER:
            continue
        code = struct.unpack_from(">i", body)[0]
        if code in _STRING_MARKERS:
            items[name] = body[_ITEM_HEADER:].rstrip(b"\0\n").decode("latin-1")
        elif code in _TYPES:
            fmt, width = _TYPES[code]
            first = -(-_ITEM_HEADER // width) * width     # the marker, rounded up to the value's size
            room = len(body) - first
            if room < width or room % width:
                raise MiriadImageError(f"The MIRIAD header item {name} holds {len(body)} bytes, "
                                       f"which is not a whole number of values: damaged or "
                                       f"truncated.")
            values = [struct.unpack_from(fmt, body, first + i * width)[0]
                      for i in range(room // width)]
            items[name] = values[0] if len(values) == 1 else values
    return items


class MiriadImage:
    """A MIRIAD image opened for conversion (the interface :class:`CasaImage` has)."""

    kind = "miriad"
    beams = None

    def __init__(self, directory: str | Path) -> None:
        self.directory = Path(directory)
        if not is_miriad_image(self.directory):
            raise MiriadImageError(f"{self.directory.name} is not a MIRIAD image directory "
                                   f"(it has no header and image).")
        items = read_items(self.directory)
        try:
            rank = int(items["naxis"])  # type: ignore[arg-type]
            self.shape = tuple(int(items[f"naxis{i}"]) for i in range(1, rank + 1))  # type: ignore[arg-type]
        except (KeyError, TypeError, ValueError) as exc:
            raise MiriadImageError("The MIRIAD header does not give the image's axes "
                                   "(naxis, naxis1...).") from exc
        if not self.shape or min(self.shape) < 1:
            raise MiriadImageError("The MIRIAD image has an empty axis.")
        self.bitpix = -32
        self._path = resolve_inside(self.directory, "image")
        need = _ITEM_HEADER + int(np.prod(self.shape)) * 4
        if os.path.getsize(self._path) < need:
            raise MiriadImageError(f"The MIRIAD image file holds {os.path.getsize(self._path)} "
                                   f"bytes of the {need} its axes need: it is truncated.")
        self.header = _fits_header(items, self.shape)
        if (self.directory / "mask").exists():
            self.header["HISTORY"] = "MIRIAD mask item not applied."

    @property
    def nbytes(self) -> int:
        return int(np.prod(self.shape)) * 4

    def plane_bytes(self) -> int:
        return int(np.prod(self.shape[:-1])) * 4

    def planes(self, step: int) -> Iterator[np.ndarray]:
        pixels = np.memmap(self._path, dtype=">f4", mode="r", offset=_ITEM_HEADER,
                           shape=self.shape[::-1])
        for start in range(0, self.shape[-1], step):
            yield np.array(pixels[start:start + step])


def _number(items: dict[str, object], key: str, default: float = 0.0) -> float:
    value = items.get(key, default)
    try:
        return float(value)  # type: ignore[arg-type]
    except (TypeError, ValueError):
        return default


def _fits_header(items: dict[str, object], shape: tuple[int, ...]):
    from astropy.io import fits  # noqa: PLC0415
    from astropy.time import Time  # noqa: PLC0415
    from .radio_image_common import ISO_PRECISION  # noqa: PLC0415

    header = fits.Header()
    header["SIMPLE"], header["BITPIX"], header["NAXIS"] = True, -32, len(shape)
    for n, size in enumerate(shape, 1):
        header[f"NAXIS{n}"] = int(size)
    rest = _number(items, "restfreq") * 1e9                       # GHz -> Hz
    specsys = None
    for n in range(1, len(shape) + 1):
        ctype = str(items.get(f"ctype{n}", "")).strip().upper()
        crval, cdelt = _number(items, f"crval{n}"), _number(items, f"cdelt{n}", 1.0)
        crpix = _number(items, f"crpix{n}", 1.0)
        unit, frame = "", ctype[-3:]
        if ctype.startswith(_SKY):
            crval, cdelt, unit = np.degrees(crval), np.degrees(cdelt), "deg"
        elif ctype.startswith("FELO"):
            if rest <= 0:
                raise MiriadImageError("The image has a FELO velocity axis but no restfreq, "
                                       "so its frequencies cannot be worked out.")
            # Linear in frequency, labelled in optical velocity (km/s): the frequency
            # at the reference and the step in frequency, exactly.
            nu = rest / (1.0 + crval / _C_KMS)
            cdelt = -nu * nu / (rest * _C_KMS) * cdelt
            crval, unit, ctype = nu, "Hz", "FREQ"
            specsys = _FRAME.get(frame, specsys)
        elif ctype.startswith("VELO"):
            crval, cdelt, unit = crval * 1e3, cdelt * 1e3, "m/s"
            specsys = _FRAME.get(frame, specsys)
            ctype = "VRAD"
        elif ctype.startswith("FREQ"):
            crval, cdelt, unit, ctype = crval * 1e9, cdelt * 1e9, "Hz", "FREQ"
        header[f"CTYPE{n}"] = ctype
        header[f"CRVAL{n}"], header[f"CDELT{n}"], header[f"CRPIX{n}"] = crval, cdelt, crpix
        if unit:
            header[f"CUNIT{n}"] = unit
    for key, card in (("bunit", "BUNIT"), ("object", "OBJECT"), ("telescop", "TELESCOP"),
                      ("observer", "OBSERVER"), ("btype", "BTYPE")):
        if str(items.get(key, "")).strip():
            header[card] = str(items[key]).strip()
    bmaj, bmin = _number(items, "bmaj"), _number(items, "bmin")
    if bmaj > 0 and bmin > 0:
        header["BMAJ"], header["BMIN"] = np.degrees(bmaj), np.degrees(bmin)
        header["BPA"] = _number(items, "bpa")
    if rest > 0:
        header["RESTFRQ"] = rest
    if specsys:
        header["SPECSYS"] = specsys
    epoch = _number(items, "epoch", 2000.0)
    header["RADESYS"], header["EQUINOX"] = ("FK4", 1950.0) if abs(epoch - 1950.0) < 0.5 else (
        "FK5", 2000.0)
    if _number(items, "crota2"):
        header["CROTA2"] = _number(items, "crota2")
    obstime = _number(items, "obstime")
    if obstime > 2400000.5:                                       # a Julian date
        header["DATE-OBS"] = Time(obstime, format="jd", scale="utc", precision=ISO_PRECISION).isot
    return header
