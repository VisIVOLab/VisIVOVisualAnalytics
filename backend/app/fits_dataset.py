from __future__ import annotations

import contextlib
import logging
import math
from dataclasses import dataclass
from pathlib import Path
import re
from typing import Any

import numpy as np
from astropy.io import fits
from astropy import units as u
from astropy.wcs import WCS

from .display_units import default_spectral_unit, spectral_unit_spelling

logger = logging.getLogger("visivo.fits")


def cube_axes(shape) -> tuple[int, ...]:
    """The numpy axes of an array of ``shape`` that form its cube, in order.

    The one rule for which three axes of a FITS array are the cube (issue
    #506), shared by the dataset (``ScientificFitsDataset``: its
    ``active_axes`` and ``display_fits_axes``), the brick pyramid, the render
    session and the volume source: the axes longer than one, wherever they
    sit, so a size-1 STOKES axis is ignored whether it is before or after
    FREQ. With more than three, the last three (the FITS-first ones): the
    others, the leading ones in numpy order, keep their first plane. Two axes
    are an image, fewer are no cube."""
    active = [i for i, n in enumerate(shape) if int(n) > 1]
    return tuple(active[-3:])


def cube_index(shape) -> tuple:
    """The index that views an array of ``shape`` as its cube: a full slice on
    each axis of :func:`cube_axes`, plane 0 on every other. A basic index, so
    on a memory map or a tile-compressed ``section`` it reads nothing."""
    axes = cube_axes(shape)
    return tuple(slice(None) if i in axes else 0 for i in range(len(shape)))


def cube_shape(shape) -> tuple[int, ...]:
    """The shape :func:`cube_index` gives: ``(z, y, x)``, or two entries for an
    image, fewer for no cube."""
    return tuple(int(shape[i]) for i in cube_axes(shape))


def cube_layout(shape) -> str:
    """What makes a pyramid of a file of ``shape`` another one than the last
    three axes read as a cube (the rule before #506): ``axes=a,b,c`` when
    :func:`cube_axes` is not the file's last three axes (nor, for an image,
    its last two: the old rule read those as one plane deep too), else "" (same
    data, same pyramid, no rebuild)."""
    axes, n = cube_axes(shape), len(shape)
    unchanged = axes == tuple(range(n - len(axes), n)) and len(axes) in (2, 3)
    return "" if unchanged else "axes=" + ",".join(str(a) for a in axes)


@dataclass(frozen=True)
class BeamMetadata:
    major: float | None
    minor: float | None
    pa: float | None


# Descriptive keywords an archive puts in the (empty) primary header of a
# multi-extension product; copied onto the image header when it lacks them.
# Spellings of one quantity are one entry, so a primary RESTFRQ never lands
# beside the extension's own RESTFREQ (the reader prefers the first spelling).
_PRIMARY_DESCRIPTIVE_KEYS = (("OBJECT",), ("TELESCOP",), ("INSTRUME",), ("OBSERVER",),
                             ("DATE-OBS",), ("BUNIT",), ("RESTFRQ", "RESTFREQ"), ("SPECSYS",))


def image_hdu_index(hdul) -> int:
    """Index of the HDU that holds the image.

    The primary when it has at least a 2-D array, otherwise the first image
    extension with one: ESO phase-3 and APEX products keep the primary empty
    (``NAXIS = 0``) and the cube in ``DATA_EXT``, with the variance cube in
    ``STAT_EXT`` beside it, and reading ``hdul[0]`` on those gave an image of
    shape ``()``. Headers only — no data is touched. 0 when nothing qualifies,
    so callers fail where they always did.
    """
    for index, hdu in enumerate(hdul):
        if not getattr(hdu, "is_image", False):
            continue
        header = hdu.header
        naxis = int(header.get("NAXIS", 0))
        if naxis >= 2 and sum(int(header.get(f"NAXIS{k}", 1)) > 1 for k in range(1, naxis + 1)) >= 2:
            return index
    return 0


@dataclass(frozen=True)
class MFImageSubbands:
    """The sub-band planes of an Obit MFImage cube, as its header lists them."""

    offset: int                   # file plane (0-based) of the first sub-band
    freq_hz: np.ndarray           # FREQnnnn: each sub-band's centre frequency
    low_hz: np.ndarray | None     # FRELnnnn / FREHnnnn: its edges, when every
    high_hz: np.ndarray | None    # sub-band has both and they bracket the centre


def mfimage_subbands(header, n_planes: int, source: str = "") -> MFImageSubbands | None:
    """The sub-band table of an Obit MFImage cube whose spectral axis has
    ``n_planes`` planes, or None when the header does not describe that layout.

    MFImage does not write a linear spectral axis. It writes NTERM fitted
    planes first — total flux, spectral index, … — then NSPEC sub-band planes,
    and gives each sub-band's frequency in its own FREQnnnn keyword (with its
    edges in FRELnnnn / FREHnnnn). The WCS keywords on that axis describe none
    of it: on the real MeerKAT G000.0+2.5 release, NTERM = 2 and NSPEC = 14
    with sub-bands running 908 → 1656 MHz, while CRVAL3 / CDELT3 describe
    1284 → 2147 MHz over all 16 planes. Every reader of these cubes (RM
    synthesis, the SODA BAND cut) takes the frequencies from here, so they
    agree with each other and with Obit.

    Header only, no data: ``source`` only names the file in the log.
    """
    try:
        n_spec = int(header.get("NSPEC", 0))
        n_term = int(header.get("NTERM", 0))
    except (TypeError, ValueError):
        return None
    if n_spec <= 0:
        return None

    def table(prefix: str) -> np.ndarray | None:
        values = [header.get(f"{prefix}{i:04d}") for i in range(1, n_spec + 1)]
        if any(v is None for v in values):
            return None
        try:
            return np.asarray([float(v) for v in values], dtype=np.float64)
        except (TypeError, ValueError):
            return None

    freq = table("FREQ")
    if freq is None:
        return None            # incomplete: not this layout, or unusable

    # The planes have to fit: NTERM + NSPEC is the whole spectral axis for a
    # well-formed MFImage cube. Anything else means the file is not what these
    # keywords claim, and guessing an offset would be worse than the WCS.
    offset = max(0, n_term)
    if offset + n_spec != n_planes:
        logger.warning(
            "[mfimage] %s: NTERM=%s + NSPEC=%s does not match the %s planes on the "
            "spectral axis; the sub-band keywords are not used.",
            source or "header", n_term, n_spec, n_planes)
        return None
    if not np.all(np.isfinite(freq)) or np.any(freq <= 0.0):
        return None

    # Edges are optional (older MFImage writes FREQnnnn only) and dropped
    # whole when any of them is missing or does not bracket its centre.
    low, high = table("FREL"), table("FREH")
    if (low is None or high is None or not np.all(np.isfinite(low) & np.isfinite(high))
            or np.any(low <= 0.0) or np.any(low > freq) or np.any(high < freq)):
        low = high = None
    return MFImageSubbands(offset=offset, freq_hz=freq, low_hz=low, high_hz=high)


def pixel_to_icrs(wcs, axis_map: dict[int, int], x: float, y: float,
                  z: float = 0.0) -> dict[str, Any] | None:
    """The ICRS position of the 0-based viewer pixel (x, y, z) through the
    file's full WCS (projection, rotation, CD/PC, distortions), or None when
    the dataset has no sky axes or the pixel is off the projection.

    ``axis_map`` is the dataset's ``client_axis_to_fits_axis``: every FITS axis
    gets a pixel, the viewer's x, y, z where they map and 0 on a degenerate
    axis, so a cube whose sky axes depend on the channel is handled too. One
    conversion for the desktop's SAMP coord.pointAt.sky and the selection
    centroids. Returns ``{ra_deg, dec_deg, frame, lon_deg, lat_deg}``.
    """
    from astropy.coordinates import SkyCoord  # noqa: PLC0415
    from app.regions import celestial_frame  # noqa: PLC0415

    if wcs is None or not wcs.has_celestial:
        return None
    pixel = [0.0] * wcs.pixel_n_dim
    for client_axis, value in ((1, x), (2, y), (3, z)):
        fits_axis = axis_map.get(client_axis)
        if fits_axis is not None and fits_axis - 1 < len(pixel):
            pixel[fits_axis - 1] = float(value)
    world = wcs.all_pix2world(np.array([pixel], dtype=np.float64), 0)[0]
    lon = float(world[wcs.wcs.lng])
    lat = float(world[wcs.wcs.lat])
    if not (np.isfinite(lon) and np.isfinite(lat)):
        return None
    frame = celestial_frame(wcs.celestial)   # ecliptic grids too, not only astropy's frames
    sky = SkyCoord(lon * u.deg, lat * u.deg, frame=frame).icrs
    return {"ra_deg": float(sky.ra.deg), "dec_deg": float(sky.dec.deg), "frame": frame.name,
            "lon_deg": lon % 360.0, "lat_deg": lat}


#: Placeholder for an intensity unit no header keyword gives: a moment-0 map
#: of such a cube is "(unknown) × km/s", never plain "km/s".
UNKNOWN_INTENSITY_UNIT = "(unknown)"


def intensity_unit_from_header(header) -> tuple[str, str]:
    """``(unit, note)`` of the pixel values: ``BUNIT`` when present, else K
    when ``TEMPSCAL`` names a temperature scale or ``BTYPE``/``LABEL`` say
    temperature, else ``""``. ``note`` is empty when ``BUNIT`` gave the unit
    and otherwise says where the unit came from, so a derived product can
    record it.

    Single-dish line cubes from JCMT/ACSIS (CHIMPS, issue #416) carry no
    BUNIT, only ``TEMPSCAL = 'TA*'`` and a Starlink ``LABEL`` ending in
    "corrected antenna temperature"; without this their moment-0 map was
    labelled and saved as ``km/s``."""
    bunit = str(header.get("BUNIT", "") or "").strip()
    if bunit:
        return bunit, ""
    scale = str(header.get("TEMPSCAL", "") or "").strip()
    if scale:
        if scale.upper().startswith("T"):
            return "K", (f"Source has no BUNIT: its intensities were taken as K on the "
                         f"{scale} scale (TEMPSCAL), not converted.")
        return "", (f"Source has no BUNIT and TEMPSCAL = '{scale}' is not a temperature "
                    f"scale: the intensity unit is unknown.")
    for key in ("BTYPE", "LABEL"):
        text = str(header.get(key, "") or "").strip()
        if _names_temperature(text):
            return "K", (f"Source has no BUNIT: its intensities were taken as K from "
                         f"{key} (a temperature), not converted.")
    return "", "Source has no BUNIT, TEMPSCAL, BTYPE or LABEL: the intensity unit is unknown."


#: COMMENT on a product whose beam was typed (``/v1/datasets/beam``).
USER_BEAM_NOTE = "Beam typed by the user: the source header has no complete BMAJ/BMIN."
#: COMMENT on a product whose intensity unit was typed (``/v1/datasets/intensity_unit``).
USER_UNIT_NOTE = "Intensity unit typed by the user: the source header has no BUNIT."


def apply_typed_intensity_unit(header, path) -> bool:
    """Write the intensity unit the user typed for ``path`` (issue #742) into
    ``header`` - a copy the caller owns - when it has no BUNIT, with the comment
    that says whose word the unit is. True when it was applied. Every reader of
    the header of a file that is not a :class:`ScientificFitsDataset` calls this
    too, so a product written from it carries the unit."""
    if str(header.get("BUNIT", "") or "").strip():
        return False
    from . import beam_override_store  # noqa: PLC0415
    typed = beam_override_store.get_intensity_unit(path)
    if not typed:
        return False
    header["BUNIT"] = typed
    header.add_comment(USER_UNIT_NOTE)
    return True


def write_typed_intensity_unit(dest_path, src_path) -> bool:
    """Write the unit the user typed for ``src_path`` into the FITS file
    ``dest_path`` (a copy of it) as BUNIT with the note saying it was typed,
    so the copy carries what the override, keyed to the original path, would
    otherwise keep. True when written; False when nothing is typed, the copy
    has a BUNIT already or is compressed (astropy cannot update those)."""
    if str(dest_path).lower().endswith((".gz", ".fz", ".bz2")):
        return False
    from . import beam_override_store  # noqa: PLC0415
    if not beam_override_store.get_intensity_unit(src_path):
        return False
    import os  # noqa: PLC0415
    import stat  # noqa: PLC0415
    # copy2 keeps the source's permissions: a read-only original gives a
    # read-only copy, which is the user's to write.
    os.chmod(dest_path, os.stat(dest_path).st_mode | stat.S_IWUSR)
    with fits.open(str(dest_path), mode="update", memmap=False) as hdul:
        written = apply_typed_intensity_unit(hdul[image_hdu_index(hdul)].header, src_path)
        if written:
            hdul.flush()
    return written


def write_display_unit(dest_path, display_unit: str | None) -> bool:
    """Write the FITS file ``dest_path`` (a copy of a dataset's file) in the
    brightness unit ``display_unit`` (a unit the file offers, issue #582): the
    image multiplied by the factor, BUNIT saying so, a HISTORY line. Pure
    scaling; the original is never touched. True when written; False for the
    file's own unit or a file with no image. ValueError when the file offers no
    such unit or is compressed (astropy cannot update those: better said than
    left in the file's unit under a name that claims the other)."""
    if not (display_unit or "").strip():
        return False
    if str(dest_path).lower().endswith((".gz", ".fz", ".bz2")):
        raise ValueError("A compressed file cannot be written in another brightness unit: "
                         "export it without choosing a unit, or save it uncompressed first.")
    from .compute._common import scaled_f32  # noqa: PLC0415
    from .display_units import brightness_conversion  # noqa: PLC0415
    with fits.open(str(dest_path), mode="update", memmap=False) as hdul:
        hdu = hdul[image_hdu_index(hdul)]
        if hdu.data is None:
            return False
        # The unit the viewer works from: BUNIT, else the K that TEMPSCAL/BTYPE
        # say (a unit typed by the user was written into the copy as BUNIT by
        # write_typed_intensity_unit, which the export runs first).
        file_bunit = intensity_unit_from_header(hdu.header)[0]
        conversion = brightness_conversion(file_bunit, display_unit)
        if conversion is None:
            return False
        scale, bunit = conversion
        origin = "" if str(hdu.header.get("BUNIT", "") or "").strip() else ", from TEMPSCAL/BTYPE"
        # The data as astropy reads it (BSCALE applied) goes back as float32: the
        # scaling cards would scale it a second time.
        raw = np.asarray(hdu.data)
        if np.issubdtype(raw.dtype, np.integer) and "BLANK" in hdu.header:
            # An integer image with no scaling cards keeps its blank as a value: it
            # is a blank (NaN) here, not a brightness to multiply.
            values = raw.astype(np.float32)
            values[raw == hdu.header["BLANK"]] = np.nan
        elif raw.dtype.kind == "f" and raw.dtype.itemsize == 8:
            # FITS float64 is big-endian (>f8): by kind and size, not by the
            # native dtype, or it is cut to float32 and 1e40 Jy becomes inf in mJy.
            values = raw.astype(np.float64, copy=False)
        else:
            values = raw.astype(np.float32, copy=False)
        for key in ("BSCALE", "BZERO", "BLANK"):
            hdu.header.remove(key, ignore_missing=True)
        hdu.data = (values * scale) if values.dtype == np.float64 else scaled_f32(values, scale)
        hdu.header["BUNIT"] = bunit
        hdu.header.add_history(f"Brightness shown in {bunit}: values multiplied by {scale:g} "
                               f"(file unit {file_bunit.strip()}{origin})")
        hdul.flush()
    return True


def copy_intensity_provenance(src_header, out_header, skip_note: bool = False) -> None:
    """Carry onto a derived product the cards that say what its intensities
    are when the source has no BUNIT: TEMPSCAL (and ETAL) as machine-readable
    cards, and the note naming the keyword the unit came from."""
    if str(src_header.get("BUNIT", "") or "").strip():
        # A unit typed by the user (issue #742) is in the dataset's header copy
        # with its note: the product says whose word the unit is.
        if not skip_note and any(str(c) == USER_UNIT_NOTE for c in src_header.get("COMMENT", [])):
            out_header.add_comment(USER_UNIT_NOTE)
        return
    for key in ("TEMPSCAL", "ETAL"):
        if key in src_header and key not in out_header:
            out_header[key] = src_header[key]
    note = intensity_unit_from_header(src_header)[1]
    if note and not skip_note:
        out_header.add_comment(note)


_TEMPERATURE_TOKENS = frozenset({"tb", "t_b", "tmb", "t_mb", "ta", "ta*", "t_a", "t_a*",
                                 "tr*", "t_r*"})


def _names_temperature(text: str) -> bool:
    """A BTYPE or LABEL that names a brightness or antenna temperature: the
    word, or the short symbols (Tb, Tmb, Ta*, ...). "Surface brightness"
    alone is an MJy/sr map, not a temperature."""
    low = text.lower()
    if "temperature" in low:
        return True
    return any(tok in _TEMPERATURE_TOKENS for tok in re.split(r"[\s,;()\[\]]+", low))


_SKY_AXES = frozenset({"RA", "DEC", "GLON", "GLAT", "ELON", "ELAT", "HLON", "HLAT",
                       "SLON", "SLAT", "TLON", "TLAT"})


def _sky_ctype(ctype: str) -> bool:
    """A CTYPE naming a celestial longitude or latitude, with or without a
    projection code ("RA---SIN", "GLON", "DEC")."""
    return (ctype or "").strip().upper().split("-")[0] in _SKY_AXES


def _beam_complete(beam: BeamMetadata) -> bool:
    """Both beam axes present, finite and positive."""
    return all(v is not None and np.isfinite(v) and v > 0 for v in (beam.major, beam.minor))


def _open_fits(path, **kwargs):
    # A FITS file, or a field of a VBT volume read in place (issue #83).
    from .volume_source import open_fits  # noqa: PLC0415
    return open_fits(path, **kwargs)


def _refuse_truncated(path: str) -> None:
    """Raise :class:`app.fits_truncation.FitsTruncatedError` when the file is
    shorter than its headers declare (issue #118): otherwise it opens, and
    fails at the first data read as "buffer is too small for requested
    array". Headers and ``os.stat`` only; a VBT field is not a FITS file."""
    from .fits_truncation import check_not_truncated  # noqa: PLC0415
    from .volume_source import is_field_ref  # noqa: PLC0415
    if not is_field_ref(path):
        check_not_truncated(path)


# ── Scaled integers (BSCALE / BZERO / BLANK, issue #574) ─────────────────────
# Astropy refuses to scale the data of a file opened with an explicit
# ``memmap=True`` ("Cannot load a memory-mapped image: BZERO/BSCALE/BLANK header
# keywords present"), and ``memmap=False`` reads the whole cube. GILDAS and
# other pipelines write scaled integers (BITPIX 16/32), so the one place that
# opens a cube for reading (``open_image_data``) keeps the stored integers
# memory-mapped and hands back a :class:`ScaledArray`, which scales and blanks
# what is read. An unscaled file takes the path it always had.

#: (BSCALE, BZERO, BLANK) of a stored image; BLANK is None for float data.
Scaling = tuple[float, float, "int | None"]


def fits_scaling(header) -> Scaling | None:
    """What turns the stored samples of an image HDU into its values, read from
    its header; None when the samples are the values (no BSCALE/BZERO, and no
    BLANK on integers), the case that is read exactly as it is stored.
    BZERO = 2**(bits - 1) on signed integers is the unsigned convention."""
    bscale = float(header.get("BSCALE", 1.0) or 1.0)
    bzero = float(header.get("BZERO", 0.0) or 0.0)
    blank = header.get("BLANK") if int(header.get("BITPIX", -32)) > 0 else None
    blank = None if blank is None else int(blank)
    if bscale == 1.0 and bzero == 0.0 and blank is None:
        return None
    return bscale, bzero, blank


#: The keywords that describe how samples are stored: not those of values.
SCALING_KEYS = ("BSCALE", "BZERO", "BLANK")


def apply_scaling(raw, scaling: Scaling | None, dtype=np.float32) -> np.ndarray:
    """The values of stored samples ``raw`` as ``dtype`` (float32 by default):
    BLANK samples are NaN (decided on the stored value, before the scaling),
    the rest ``BZERO + BSCALE * raw``, computed in double precision. A scalar
    in, a scalar out."""
    raw = np.asarray(raw)
    if scaling is None:
        return raw.astype(dtype, copy=False)
    bscale, bzero, blank = scaling
    if (raw.dtype.kind == "i" and bscale == 1.0
            and bzero == float(2 ** (8 * raw.dtype.itemsize - 1))):
        # Unsigned data stored as signed (BZERO = 2**(bits-1)): restore it
        # with integer arithmetic, exact at every width, uint64 included.
        native = raw.dtype.newbyteorder("=")
        unsigned = native.str.replace("i", "u")
        values = raw.astype(native, copy=False).view(unsigned) \
            ^ np.array(1 << (8 * raw.dtype.itemsize - 1), dtype=unsigned)
        # Straight to the result: through float64 a uint64 would be rounded
        # twice on its way to float32.
        out = values.astype(dtype)
    else:
        out = np.array(raw, dtype=np.float64)     # a copy: scaled in place
        if bscale != 1.0:
            out *= bscale
        if bzero != 0.0:
            out += bzero
        out = out.astype(dtype, copy=False)
    if blank is not None and raw.dtype.kind in "iu":
        out = np.asarray(out)
        out[raw == blank] = np.nan
    return out[()] if out.ndim == 0 else out


class ScaledArray:
    """A stored integer (or scaled float) image, read as its values.

    ``raw`` is the memory-mapped array as stored; every read through
    ``__getitem__`` or ``np.asarray`` goes to ``raw`` first and scales only
    what it returns (NaN where the stored value is BLANK, float32; float64 for
    float64 data), so a cube larger than memory is read slab by slab. The
    indexing is numpy's own (``raw[index]``), basic or advanced. :meth:`view`
    is the lazy form for a basic index: another ``ScaledArray``, nothing read.
    """

    def __init__(self, raw, scaling: Scaling, dtype=None) -> None:
        self.raw = raw
        self.scaling = scaling
        self.dtype = np.dtype(dtype) if dtype is not None else (
            np.dtype(np.float64) if np.dtype(raw.dtype).itemsize == 8
            and np.dtype(raw.dtype).kind == "f" else np.dtype(np.float32))

    shape = property(lambda self: tuple(self.raw.shape))
    ndim = property(lambda self: self.raw.ndim)
    size = property(lambda self: int(self.raw.size))

    def __len__(self) -> int:
        return len(self.raw)

    def __getitem__(self, index):
        return apply_scaling(self.raw[index], self.scaling, self.dtype)

    def __array__(self, dtype=None, copy=None):
        # The dtype asked for goes straight to the scaling: through float32
        # first, 16777217 would come back as 16777216 in float64.
        return apply_scaling(self.raw, self.scaling, self.dtype if dtype is None else dtype)

    def view(self, index) -> "ScaledArray":
        """The part of the array ``index`` (a basic index) selects, still
        lazy: no sample is read."""
        return ScaledArray(self.raw[index], self.scaling, self.dtype)

    def squeeze(self, axis=None) -> "ScaledArray":
        """``np.squeeze`` of the array, still lazy (what ``np.squeeze(a)`` calls)."""
        return ScaledArray(np.squeeze(self.raw, axis=axis), self.scaling, self.dtype)

    def __repr__(self) -> str:
        return f"ScaledArray(shape={self.shape}, stored={self.raw.dtype}, scaling={self.scaling})"


def lazy_index(array, index):
    """``array[index]`` for a basic ``index`` as a view: on a
    :class:`ScaledArray` another ScaledArray (nothing is read, where its
    ``[]`` scales at once), on a memory map numpy's own."""
    return array.view(index) if isinstance(array, ScaledArray) else array[index]


def open_image_data(path, hdu_index=None, opener=None):
    """``(hdul, data)``: the image of ``path`` (HDU ``hdu_index``: an index, a
    function of the HDU list returning one, or None for the first image HDU),
    memory-mapped, for the caller to close ``hdul``. For
    a file whose samples are not the values (:func:`fits_scaling`) the data is
    a :class:`ScaledArray` over the stored samples; anything else is astropy's
    own memory map, as before. ``data`` is None for an HDU with no image.
    ``opener`` (default ``fits.open``) opens the file: a VBT field or a
    PLUTO variable too (``volume_source.open_fits``)."""
    opener = opener or fits.open
    hdul = opener(path, memmap=True, mode="readonly")
    try:
        index = (image_hdu_index(hdul) if hdu_index is None
                 else hdu_index(hdul) if callable(hdu_index) else int(hdu_index))
        hdu = hdul[index]
        # A tile-compressed image is scaled by its decompression (ZSCALE).
        scaling = None if isinstance(hdu, fits.CompImageHDU) else fits_scaling(hdu.header)
        if scaling is not None:
            hdul.close()
            hdul = opener(path, memmap=True, mode="readonly", do_not_scale_image_data=True)
            hdu = hdul[index]
        data = hdu.data
        if data is not None and scaling is not None:
            data = ScaledArray(data, scaling)
    except BaseException:
        hdul.close()
        raise
    return hdul, data


@contextlib.contextmanager
def image_data(path, hdu_index=None, opener=None):
    """:func:`open_image_data` as a ``with`` block yielding ``(hdul, data)``,
    closing ``hdul`` on the way out."""
    hdul, data = open_image_data(path, hdu_index, opener=opener)
    try:
        yield hdul, data
    finally:
        hdul.close()


# Angular units a celestial axis may carry, as degrees per unit, matched
# case-insensitively. WCSLIB refuses several spellings as written ('DEGREE',
# 'ARCSEC', 'RAD'...), and the clients' own libwcs reads CRVAL/CDELT as degrees
# whatever CUNIT says, so the header repair and the geometry published to the
# clients both convert to degrees (issue #710). The table is the one of the
# client (src/FitsHeaderString.h, degreesPerAngularUnit): the same units are
# converted on both sides, and any other unit is left as written on both.
_ANGULAR_UNIT_SPELLINGS: dict[str, float] = {
    "deg": 1.0, "degree": 1.0, "degrees": 1.0,
    "arcmin": 1.0 / 60.0, "arcminute": 1.0 / 60.0, "arcminutes": 1.0 / 60.0,
    "arcsec": 1.0 / 3600.0, "arcsecond": 1.0 / 3600.0, "arcseconds": 1.0 / 3600.0,
    "mas": 1.0 / 3.6e6,
    "rad": 180.0 / math.pi, "radian": 180.0 / math.pi, "radians": 180.0 / math.pi,
}


def _degrees_per_unit(unit: str) -> float | None:
    """Degrees in one ``unit`` of a celestial axis, or None when it is not one
    of the units converted (an empty one included: nothing to convert)."""
    return _ANGULAR_UNIT_SPELLINGS.get((unit or "").strip().lower())


class ScientificFitsDataset:
    """
    Minimal backend-side scientific FITS dataset helper.

    Centralizes:
    - FITS header access
    - WCS
    - active/degenerate axis handling
    - BUNIT
    - beam metadata
    - spectral axis identification for the current cube semantics
    - provenance-friendly metadata
    """

    def __init__(self, path: str | Path) -> None:
        self.path = str(Path(path))
        _refuse_truncated(self.path)
        with _open_fits(self.path, memmap=True, mode="readonly") as hdul:
            self.hdu_index = image_hdu_index(hdul)
            header = hdul[self.hdu_index].header.copy()
            shape = hdul[self.hdu_index].shape
            if self.hdu_index != 0:
                primary = hdul[0].header
                for spellings in _PRIMARY_DESCRIPTIVE_KEYS:
                    if any(key in header for key in spellings):
                        continue
                    for key in spellings:
                        if key in primary:
                            header[key] = primary[key]
                            break
        # An intensity unit typed for a header without BUNIT (issue #742) is
        # written into this copy, so everything derived from the dataset's
        # header - products, exports, colour bars - carries it as if the file
        # had the card. The header of the file is untouched.
        self.intensity_unit_source = "user" if apply_typed_intensity_unit(header, self.path) else ""
        self.header = header
        self.shape = tuple(shape) if shape is not None else ()
        self.naxis = int(header.get("NAXIS", 0))
        self.axis_sizes = [int(header.get(f"NAXIS{i}", 1)) for i in range(1, self.naxis + 1)]
        self.active_axes = [axis for axis, size in enumerate(self.axis_sizes, start=1) if size > 1]
        self.degenerate_axes = [axis for axis, size in enumerate(self.axis_sizes, start=1) if size == 1]
        self.client_axis_to_fits_axis = {idx + 1: axis for idx, axis in enumerate(self.active_axes)}
        self.sanitized_header, self.wcs_sanitized_axes = self._sanitize_header_for_wcs(header)
        self.wcs = self._build_wcs(self.sanitized_header)
        self.wcs_status = self._determine_wcs_status()
        self.wcs_warning_message = self._build_wcs_warning_message()
        self.bunit = str(header.get("BUNIT", "")).strip()
        self.intensity_unit, self.intensity_unit_note = intensity_unit_from_header(header)
        from .volume_source import is_field_ref  # noqa: PLC0415
        if is_field_ref(self.path):
            self.intensity_unit_note = ""
            self.intensity_unit_source = ""
        elif self.intensity_unit_source == "user":
            self.intensity_unit_note = USER_UNIT_NOTE
        elif self.bunit:
            self.intensity_unit_source = "header"
        elif self.intensity_unit:
            self.intensity_unit_source = "inferred"
        else:
            self.intensity_unit_source = "none"
        self.beam = BeamMetadata(
            major=float(header["BMAJ"]) if "BMAJ" in header else None,
            minor=float(header["BMIN"]) if "BMIN" in header else None,
            pa=float(header["BPA"]) if "BPA" in header else None,
        )
        # R-05: per-channel beam table (CASA multi-beam cubes carry a binary-table
        # HDU named "BEAMS" with per-plane BMAJ/BMIN/BPA). Read lazily-safe here so
        # flux/beam-area is correct channel-to-channel on wideband ALMA/SKA cubes.
        self._per_channel_beam: dict[int, BeamMetadata] | None = self._read_beams_table()
        self.beam_source = "header" if (self._per_channel_beam or _beam_complete(self.beam)) \
            else "none"
        self.beam_header_partial = self.beam_source == "none" and (
            "BMAJ" in header or "BMIN" in header)
        if self.beam_source == "none" and (is_field_ref(self.path) or not any(
                _sky_ctype(str(header.get(f"CTYPE{i}", "")))
                for i in range(1, self.naxis + 1))):
            self.beam_source = "not_applicable"
        if self.beam_source == "none":
            from . import beam_override_store  # noqa: PLC0415
            typed = beam_override_store.get(self.path)
            if typed is not None:
                self.beam = BeamMetadata(major=typed[0], minor=typed[1], pa=typed[2])
                self.beam_source = "user"
        self._stokes_planes: dict[str, int] | None = None  # lazy
        self._log_axis_debug()

    def _read_beams_table(self) -> dict[int, BeamMetadata] | None:
        """Read a CASA per-plane beam table (EXTNAME='BEAMS') if present.

        The table has one row per (channel, pol) with columns BMAJ, BMIN (arcsec)
        and BPA (deg), plus a CHAN column. We index by channel (collapsing over
        pol by taking the first row per channel) and store BMAJ/BMIN in **degrees**
        to match the primary-header convention used everywhere else. Returns None
        when there is no such table (the common single-beam case).
        """
        try:
            with _open_fits(self.path, memmap=True, mode="readonly") as hdul:
                beams_hdu = None
                for hdu in hdul[1:]:
                    if str(hdu.header.get("EXTNAME", "")).strip().upper() == "BEAMS":
                        beams_hdu = hdu
                        break
                if beams_hdu is None:
                    return None
                cols = {c.upper(): c for c in beams_hdu.columns.names}
                if not {"BMAJ", "BMIN"} <= set(cols):
                    return None
                data = beams_hdu.data
                bmaj = np.asarray(data[cols["BMAJ"]], dtype=np.float64)
                bmin = np.asarray(data[cols["BMIN"]], dtype=np.float64)
                bpa = (np.asarray(data[cols["BPA"]], dtype=np.float64)
                       if "BPA" in cols else np.zeros_like(bmaj))
                chan = (np.asarray(data[cols["CHAN"]], dtype=np.int64)
                        if "CHAN" in cols else np.arange(bmaj.size, dtype=np.int64))
                # Convert each size column to degrees using ITS OWN unit (BMAJ and
                # BMIN can in principle carry different TUNITs). Default arcsec.
                def _col_to_deg(colname: str) -> float:
                    raw = beams_hdu.columns[cols[colname]].unit or "arcsec"
                    try:
                        return float(u.Unit(raw).to(u.deg))
                    except Exception:  # noqa: BLE001
                        return 1.0 / 3600.0  # assume arcsec on an unparsable unit
                bmaj_to_deg = _col_to_deg("BMAJ")
                bmin_to_deg = _col_to_deg("BMIN")
                out: dict[int, BeamMetadata] = {}
                for i in range(bmaj.size):
                    ch = int(chan[i])
                    if ch in out:
                        continue  # first pol wins
                    out[ch] = BeamMetadata(
                        major=float(bmaj[i]) * bmaj_to_deg,
                        minor=float(bmin[i]) * bmin_to_deg,
                        pa=float(bpa[i]),
                    )
                return out or None
        except Exception as exc:  # noqa: BLE001
            logger.warning("[fits] BEAMS table read failed path=%s: %s", self.path, exc)
            return None

    def beam_for_channel(self, channel: int | None) -> BeamMetadata:
        """Beam for a given channel — the per-plane beam when a BEAMS table is
        present, otherwise the single primary-header beam. R-05."""
        if channel is not None and self._per_channel_beam:
            b = self._per_channel_beam.get(int(channel))
            if b is not None:
                return b
        return self.beam

    @property
    def has_per_channel_beam(self) -> bool:
        return bool(self._per_channel_beam)

    @staticmethod
    def _is_celestial_ctype(ctype: str) -> bool:
        token = (ctype or "").strip().upper()
        if not token:
            return False
        celestial_prefixes = ("RA--", "DEC-", "GLON", "GLAT", "ELON", "ELAT", "HLON", "HLAT", "SLON", "SLAT", "TLON", "TLAT")
        return token.startswith(celestial_prefixes)

    @staticmethod
    def _is_angular_unit(unit: str) -> bool:
        raw = (unit or "").strip()
        if not raw:
            return True
        try:
            parsed = u.Unit(raw)
        except Exception:
            return False
        physical_type = str(parsed.physical_type)
        return physical_type == "angle"

    def _sanitize_header_for_wcs(self, header: fits.Header) -> tuple[fits.Header, list[int]]:
        """A copy of ``header`` that WCSLIB reads and whose celestial axes are in
        degrees: CUNIT repaired to 'deg' and CRVAL, CDELT and the CD row of that
        axis scaled by the unit's degrees (issue #710). ``geometry_metadata()``
        reads this header, so the WCS and every viewer see the same numbers."""
        sanitized = header.copy()
        sanitized_axes: list[int] = []
        for axis in range(1, self.naxis + 1):
            ctype = str(header.get(f"CTYPE{axis}", "")).strip()
            if not self._is_celestial_ctype(ctype):
                continue
            cunit_key = f"CUNIT{axis}"
            cunit = str(header.get(cunit_key, "")).strip()
            factor = _degrees_per_unit(cunit)
            if factor is not None:
                if cunit == "deg":
                    continue
                logger.info("FITS WCS: CUNIT%s='%s' read as 'deg' (x%g).", axis, cunit, factor)
                if factor != 1.0:
                    self._scale_axis_to_degrees(sanitized, axis, factor)
                sanitized[cunit_key] = "deg"
                # Only a spelling WCSLIB refuses is a repair the user is told of;
                # 'arcsec' as written is read by WCSLIB itself and is converted
                # here for the clients alone.
                if factor == 1.0 or not self._is_angular_unit(cunit):
                    sanitized_axes.append(axis)
            elif not self._is_angular_unit(cunit):
                logger.warning(
                    "Malformed FITS WCS: CTYPE%s='%s' with CUNIT%s='%s'. Overriding to 'deg' for compatibility.",
                    axis,
                    ctype,
                    axis,
                    cunit,
                )
                sanitized[cunit_key] = "deg"
                sanitized_axes.append(axis)
        return sanitized, sanitized_axes

    def _scale_axis_to_degrees(self, header: fits.Header, axis: int, factor: float) -> None:
        """Multiply the keywords that carry axis ``axis``' world unit by
        ``factor``: CRVAL, CDELT, the row of the CD matrix (the world axis is
        the first CD index) and the CRDER/CSYER errors. PC is a pure rotation
        and stays."""
        keys = [f"CRVAL{axis}", f"CDELT{axis}", f"CRDER{axis}", f"CSYER{axis}"]
        # CDi_j and the CD00i00j of the 1990s drafts, which WCSLIB reads too.
        cd_keys = [f"CD{axis}_{j}" for j in range(1, self.naxis + 1)]
        cd_keys += [f"CD{axis:03d}{j:03d}" for j in range(1, self.naxis + 1)]
        keys += cd_keys
        # A missing CDELT is 1 of the axis' unit (WCSLIB): 1 arcsec, not 1 deg.
        if f"CDELT{axis}" not in header and not any(key in header for key in cd_keys):
            header[f"CDELT{axis}"] = 1.0
        for key in keys:
            if key in header:
                try:
                    header[key] = float(header[key]) * factor
                except (TypeError, ValueError):
                    pass

    def _build_wcs(self, header: fits.Header) -> WCS | None:
        try:
            return WCS(header, relax=True, fix=True)
        except Exception as exc:
            logger.warning("[fits] WCS build failed for path=%s: %s. Falling back to degraded metadata-only mode.", self.path, exc)
            return None

    def _determine_wcs_status(self) -> str:
        if self.wcs is None:
            return "degraded"
        if self.wcs_sanitized_axes:
            return "sanitized"
        return "ok"

    def _build_wcs_warning_message(self) -> str:
        if self.wcs_status == "ok":
            return ""
        if self.wcs_status == "sanitized":
            axes = ", ".join(str(axis) for axis in self.wcs_sanitized_axes)
            return (
                f"WCS metadata was repaired for compatibility. "
                f"Celestial axis units were corrected on FITS axes: {axes}."
            )
        if self.wcs_sanitized_axes:
            axes = ", ".join(str(axis) for axis in self.wcs_sanitized_axes)
            return (
                f"WCS metadata was repaired on FITS axes {axes}, but full WCS construction still failed. "
                f"Using degraded linear axis metadata."
            )
        return "WCS construction failed. Using degraded linear axis metadata."

    def _log_axis_debug(self) -> None:
        ctype = [str(self.header.get(f"CTYPE{i}", "")).strip() for i in range(1, self.naxis + 1)]
        cunit = [str(self.header.get(f"CUNIT{i}", "")).strip() for i in range(1, self.naxis + 1)]
        logger.info(
            "[fits] path=%s ctype=%s cunit=%s active_axes=%s client_axis_to_fits_axis=%s wcs_status=%s sanitized_axes=%s",
            self.path,
            ctype,
            cunit,
            self.active_axes,
            self.client_axis_to_fits_axis,
            self.wcs_status,
            self.wcs_sanitized_axes,
        )

    def open_memmap(self):
        """``(hdul, data)``: the image memory-mapped (``open_image_data``: a
        scaled-integer file gives a :class:`ScaledArray`, issue #574)."""
        hdul, data = open_image_data(self.path, self.hdu_index, opener=_open_fits)
        if data is None:
            hdul.close()
            raise ValueError("FITS file contains no image data.")
        return hdul, data

    @staticmethod
    def squeeze_to_3d(data: np.ndarray) -> np.ndarray:
        """The cube of ``data``: the axes :func:`cube_axes` picks, as a view
        (nothing is read from a memory map). Fewer than three dimensions for
        an image."""
        if isinstance(data, ScaledArray):
            return ScaledArray(ScientificFitsDataset.squeeze_to_3d(data.raw), data.scaling,
                               data.dtype)
        arr = np.asarray(data)
        axes = cube_axes(arr.shape)
        if not axes:
            return np.squeeze(arr)
        # A non-degenerate axis beyond the three (e.g. a real multi-plane
        # STOKES/FREQ axis) keeps plane 0 only, with no guarantee it is Stokes
        # I (R-10). Warn loudly rather than silently picking a plane.
        dropped = [int(n) for i, n in enumerate(arr.shape) if n > 1 and i not in axes]
        if dropped:
            logger.warning(
                "squeeze_to_3d: keeping only index 0 of the non-degenerate leading "
                "axes %s of shape %s; if one is a STOKES axis the plane may not be "
                "Stokes I.", dropped, arr.shape,
            )
        return arr[cube_index(arr.shape)]

    # Names of the STOKES axis values (FITS standard codes).
    _STOKES_LABELS = {1: "I", 2: "Q", 3: "U", 4: "V", -1: "RR", -2: "LL", -3: "RL", -4: "LR",
                      -5: "XX", -6: "YY", -7: "XY", -8: "YX"}

    def _dropped_active_axes(self) -> list[int]:
        """The non-degenerate FITS axes past the three a cube keeps (the first
        three active ones, as cube_axes): each shows only its first plane."""
        return list(self.active_axes[3:])

    def spectral_axis_dropped(self) -> bool:
        """A spectral axis is among the axes a cube drops. Then the file is not a
        cube of this app: the kept three would be, say, RA, DEC and STOKES (CASA
        order RA, DEC, STOKES, FREQ), and its "channels" would be Stokes planes
        labelled with frequencies, so it is not reported as one."""
        for axis in self._dropped_active_axes():
            ctype = str(self.header.get(f"CTYPE{axis}", "")).strip().upper()
            if ctype.startswith(self._SPECTRAL_CTYPE_PREFIXES):
                return True
        return False

    def not_a_plane_reason(self) -> str:
        """Why a file with more than three non-degenerate axes opens as neither
        an image nor a cube, or "" when it does not apply."""
        if len(self.active_axes) > 3 and self.spectral_axis_dropped():
            names = ", ".join(str(self.header.get(f"CTYPE{a}", f"AXIS{a}")).strip()
                              for a in self.active_axes)
            return (f"This file has {len(self.active_axes)} axes with data ({names}) and its "
                    "spectral axis is not among the first three, so it is neither an image "
                    "nor a cube. Reorder the axes so that the spectral axis comes before "
                    "the Stokes axis (RA, DEC, FREQ, STOKES), for example with CASA "
                    "exportfits or astropy.")
        return ""

    def extra_axes(self) -> list[dict[str, Any]]:
        """The non-degenerate axes a cube drops, each with the plane it shows (the
        first): ``ctype``, ``size``, ``index_shown`` (0-based), the axis
        ``value`` there and, for a STOKES axis, its ``label`` ("I", "Q", ...).
        Empty for an image or a three-axis cube. The client reads the Stokes axis
        of the file itself from here (polarimetry from one file) and says which
        plane the window shows."""
        out: list[dict[str, Any]] = []
        for axis in self._dropped_active_axes():
            ctype = str(self.header.get(f"CTYPE{axis}", "")).strip()
            crval = self._axis_float(f"CRVAL{axis}")
            crpix = self._axis_float(f"CRPIX{axis}", 1.0)
            cdelt = self._axis_float(f"CDELT{axis}", 1.0)
            value = crval + (1.0 - crpix) * cdelt
            label = ""
            if ctype.upper() == "STOKES":
                label = self._STOKES_LABELS.get(int(round(value)), "")
            out.append({"ctype": ctype, "size": int(self.axis_sizes[axis - 1]),
                        "index_shown": 0, "value": value, "label": label})
        return out

    def degenerate_axes_summary(self) -> str:
        entries: list[str] = []
        for axis in self.degenerate_axes:
            name = str(self.header.get(f"CTYPE{axis}", f"AXIS{axis}")).strip()
            val = float(self.header.get(f"CRVAL{axis}", 0.0))
            unit = str(self.header.get(f"CUNIT{axis}", "")).strip()
            label = f"{name}={val:g}"
            if unit and name.upper() != "STOKES":
                label += f" {unit}"
            label += " (1)"
            entries.append(label)
        return f"Collapsed axes: {', '.join(entries)}" if entries else ""

    def _rest_freq_hz(self) -> float | None:
        """RESTFRQ / RESTFREQ in Hz, or None when the header carries neither.

        Both spellings are in the wild (RESTFRQ is the FITS standard, RESTFREQ
        the older AIPS form). A non-positive value means "not set" as surely as
        a missing card, so it is reported as None rather than passed on to a
        client that would divide by it.
        """
        for key in ("RESTFRQ", "RESTFREQ"):
            value = self.header.get(key)
            if value is None:
                continue
            try:
                hz = float(value)
            except (TypeError, ValueError):
                continue
            if hz > 0.0:
                return hz
        return None

    def _axis_float(self, key: str, default: float = 0.0) -> float:
        return float(self.sanitized_header.get(key, default))

    def sky_system_cards(self) -> tuple[str, float | None]:
        """The header's RADESYS (the pre-WCS-paper-II RADECSYS when that is all
        there is) and EQUINOX (the old EPOCH likewise), as written: ``""`` and
        ``None`` when absent. The client decides the frame from them and the
        CTYPEs, as the FITS standard has it (FK4 before 1984, else FK5, ICRS
        with neither), so an equatorial image is not read as Galactic (#575)."""
        radesys = str(self.header.get("RADESYS", self.header.get("RADECSYS", "")) or "")
        raw = self.header.get("EQUINOX")
        # EPOCH was the equinox only before RADESYS existed; beside a RADESYS it
        # is the observation date and must not precess the coordinates.
        if raw is None and "RADESYS" not in self.header:
            raw = self.header.get("EPOCH")
        try:
            equinox = float(raw) if raw is not None else None
        except (TypeError, ValueError):
            equinox = None
        if equinox is not None and not np.isfinite(equinox):
            equinox = None
        return radesys.strip().upper(), equinox

    def display_fits_axes(self) -> list[int]:
        """The FITS axes (1-based) the viewer's x, y, z stand for: the active
        (non-degenerate) axes in order, then the degenerate ones, three of
        them. ``width``, ``height`` and ``depth`` already count the active axes;
        the WCS sent with them must describe the same axes. A CASA export puts
        a size-1 STOKES axis third and FREQ fourth: reading axis 3 there gave
        the viewer a Stokes axis with CDELT 1, so spectra showed channel
        numbers as frequency (issue #498)."""
        order = list(self.active_axes) + list(self.degenerate_axes)
        order += [axis for axis in range(1, 4) if axis not in order]
        return order[:3]

    def _cdelt(self, axis: int) -> float:
        """Degrees (or native units) per pixel along `axis`, CD matrix included.

        ``CDELT`` is optional in FITS: a header may express the whole linear
        transformation as a ``CD`` matrix instead, and GLIMPSE mosaics — and so
        every VLKB cutout of one — do exactly that. Reading only ``CDELT`` gave
        those images a scale of 1.0 **degree** per pixel, which is not a small
        error: a 0.6° cutout was placed across 1800° of longitude, the axes were
        labelled with numbers near -3861, and every catalogue query built from
        those corners asked the VLKB about a region that does not exist. That is
        the "the coordinates are wrong and compact sources find nothing" pair;
        they are one defect.

        For the celestial axes the scale of axis *j* is the norm of **column j**
        of the matrix, not its diagonal element — a 90°-rotated field has zeros
        on the diagonal and perfectly square pixels. The sign is the orientation
        and has to be carried: a negative determinant means the longitude axis
        runs backwards, which is the usual case for sky images.
        """
        def keyword(name: str) -> float | None:
            raw = self.sanitized_header.get(name)
            if raw is None:
                return None
            try:
                value = float(raw)
            except (TypeError, ValueError):
                return None
            return value if np.isfinite(value) and value != 0.0 else None

        def cd(i: int, j: int) -> float | None:
            raw = self.sanitized_header.get(f"CD{i}_{j}")
            if raw is None:
                return None
            try:
                value = float(raw)
            except (TypeError, ValueError):
                return None
            return value if np.isfinite(value) else None

        # When both are written the CD matrix wins, which is what astropy does
        # and so what the rest of this class already assumes. A header carrying
        # both is malformed — the standard makes them exclusive — but they exist,
        # and agreeing with the WCS object beside us matters more than agreeing
        # with the keyword that happens to be read first.
        if axis in (1, 2):
            matrix = [[cd(i, j) for j in (1, 2)] for i in (1, 2)]
            if any(element is not None for row in matrix for element in row):
                m = [[element or 0.0 for element in row] for row in matrix]
                scale = float(np.hypot(m[0][axis - 1], m[1][axis - 1]))
                if scale > 0.0:
                    determinant = m[0][0] * m[1][1] - m[0][1] * m[1][0]
                    # Convention: the handedness flip is attributed to axis 1,
                    # which is how a negative CDELT1 is written when CDELT is.
                    if axis == 1 and determinant < 0.0:
                        return -scale
                    return scale

        written = keyword(f"CDELT{axis}")
        if written is not None:
            return written

        diagonal = cd(axis, axis)
        if diagonal is not None and diagonal != 0.0:
            return diagonal
        return 1.0

    def _wcs_ref_pixel_sky(self, pix_x: float, pix_y: float) -> list[float] | None:
        """Return [lon, lat] in degrees (native WCS frame) for a 0-indexed pixel via astropy."""
        if self.wcs is None:
            return None
        try:
            celestial = self.wcs.celestial
            if celestial is None or celestial.pixel_n_dim < 2:
                return None
            coords = celestial.all_pix2world([[pix_x, pix_y]], 0)
            lon, lat = float(coords[0][0]), float(coords[0][1])
            if not (np.isfinite(lon) and np.isfinite(lat)):
                return None
            return [lon, lat]
        except Exception as exc:
            logger.warning("[fits] WCS ref pixel (%.0f,%.0f) failed for path=%s: %s",
                           pix_x, pix_y, self.path, exc)
            return None

    def effective_cdelt(self) -> list[float] | None:
        """Return [cdelt1_eff, cdelt2_eff] in deg/pix with CORRECT SIGN via astropy WCS.

        Unlike the raw CDELT header keyword (which defaults to 1.0 for CD-matrix FITS),
        this uses a 1-pixel perturbation at the reference pixel to derive the effective
        per-axis pixel scale including the correct algebraic sign.  The sign encodes
        image orientation (e.g. RA-axis is typically negative).
        Returns None when WCS is unavailable.
        """
        if self.wcs is None:
            return None
        try:
            celestial = self.wcs.celestial
            if celestial is None or celestial.pixel_n_dim < 2:
                return None
            crpix1_0 = float(self.header.get("CRPIX1", 1.0)) - 1.0
            crpix2_0 = float(self.header.get("CRPIX2", 1.0)) - 1.0
            # sky at CRPIX (should equal CRVAL)
            sky_ref  = celestial.all_pix2world([[crpix1_0,       crpix2_0      ]], 0)[0]
            # sky at CRPIX + (1,0)  →  cdelt1 direction
            sky_p1x  = celestial.all_pix2world([[crpix1_0+ 1.0,  crpix2_0      ]], 0)[0]
            # sky at CRPIX + (0,1)  →  cdelt2 direction
            sky_p1y  = celestial.all_pix2world([[crpix1_0,        crpix2_0+ 1.0]], 0)[0]
            eff1 = float(sky_p1x[0] - sky_ref[0])
            eff2 = float(sky_p1y[1] - sky_ref[1])
            if not (np.isfinite(eff1) and np.isfinite(eff2)):
                return None
            return [eff1, eff2, self._cdelt(self.display_fits_axes()[2])]
        except Exception as exc:
            logger.warning("[fits] effective_cdelt failed for path=%s: %s", self.path, exc)
            return None

    def is_dynamic_spectrum(self) -> bool:
        """Detect whether the FITS file is a dynamic-spectrum / beamformed
        product, i.e. its axes encode (time, frequency) rather than
        (sky_x, sky_y[, spectral]).

        Recognised CTYPE tokens:
            - TIME-like:  TIME, TIME-OBS, MJD, UTC, T (PSRFITS uses TIME)
            - FREQ-like:  FREQ, FREQUENCY, VRAD, VOPT, WAVE, AWAV
        Beamformed data is matched when the *active* axes contain at least
        one time-like and one frequency-like CTYPE. A pure spectral cube
        (RA, Dec, FREQ) is NOT matched because it has celestial axes too.
        """
        time_tokens = ("TIME", "MJD", "UTC")
        freq_tokens = ("FREQ", "FREQUEN", "WAVE", "AWAV")
        time_axes: list[int] = []
        freq_axes: list[int] = []
        for axis in self.active_axes:
            ctype = str(self.header.get(f"CTYPE{axis}", "")).strip().upper()
            if not ctype:
                continue
            if ctype.startswith(time_tokens):
                time_axes.append(axis)
            elif ctype.startswith(freq_tokens):
                freq_axes.append(axis)
        return bool(time_axes) and bool(freq_axes)

    def _file_size_bytes_safe(self) -> int:
        """Return the dataset file size in bytes, or 0 if unreadable.

        ``self.path`` is a string; we use ``os.path.getsize`` rather than
        a Path method to avoid AttributeError on non-Path inputs and to
        keep the call cheap. Errors (file missing, race with deletion)
        degrade to 0 — the recommended_load_mode falls back to
        ``auto_full`` in that case, matching legacy behaviour.
        """
        import os as _os

        from .volume_source import is_field_ref  # noqa: PLC0415
        if is_field_ref(self.path):
            # A field of a VBT volume or a PLUTO variable: its own bytes, not
            # the whole file's.
            return int(np.prod(self.shape)) * abs(int(self.header.get("BITPIX", -32))) // 8
        try:
            return int(_os.path.getsize(self.path))
        except (OSError, TypeError):
            return 0

    # A full-resolution load sends the cube in a few concurrent slabs, each
    # read and then copied into the reply: about twice the cube is in the
    # backend's memory at once, next to everything else it serves. A quarter
    # of the memory the backend can have keeps that well inside it.
    _FULL_RES_MEMORY_FRACTION = 4

    def _full_res_threshold_bytes(self) -> int:
        """At/above this size the client is told to default to preview-only.

        VISIVO_FULL_RES_THRESHOLD_BYTES sets it outright. Otherwise it is
        4 GiB, or a quarter of the backend's memory (its container's limit,
        or the host's) when that is less: a node with 8 GB cannot serve a
        3 GB cube at full resolution, and used to be killed trying. The user
        can still opt into full resolution (or crop a region) explicitly.
        """
        import os as _os
        explicit = _os.environ.get("VISIVO_FULL_RES_THRESHOLD_BYTES", "").strip()
        if explicit:
            return int(explicit)
        threshold = 4 * 1024 ** 3
        from .node_status import memory_limit_bytes
        limit = memory_limit_bytes()
        if limit:
            threshold = min(threshold, limit // self._FULL_RES_MEMORY_FRACTION)
        return threshold

    def recommended_load_mode(self) -> str:
        """``preview_only`` when the data is at or above the full-resolution
        threshold (the desktop then opens it as a preview, and whole-cube
        passes on it are bounded: ``app.cube_stats``), else ``auto_full``."""
        return self._load_mode(self._file_size_bytes_safe(), self._full_res_threshold_bytes())

    @staticmethod
    def _load_mode(size: int, threshold: int) -> str:
        return "preview_only" if size >= threshold else "auto_full"

    def geometry_metadata(self) -> dict[str, Any]:
        axes = self.display_fits_axes()
        spacing = [self._cdelt(axis) for axis in axes]
        origin = [
            self._axis_float(f"CRVAL{axis}") - step * (self._axis_float(f"CRPIX{axis}", 1.0) - 1.0)
            for axis, step in zip(axes, spacing)
        ]
        squeezed = [size for size in self.axis_sizes if size > 1]
        if len(self.active_axes) == 2:
            width, height, depth = squeezed[0], squeezed[1], 1
            kind = "image"
        elif len(self.active_axes) == 3 or (
                len(self.active_axes) > 3 and not self.spectral_axis_dropped()):
            # Three: the cube. More: the cube is the first three active FITS axes
            # (the last three numpy ones, cube_axes) and any further active axis, a
            # real STOKES axis for one, keeps its first plane (extra_axes says
            # which). Reported as "image" (4 axes fell into the branch below) a
            # polarisation cube was refused by every cube route and by the image
            # routes alike (#875). Not when the spectral axis is one of the
            # dropped ones: see spectral_axis_dropped().
            width, height, depth = squeezed[0], squeezed[1], squeezed[2]
            kind = "cube"
        else:
            width = squeezed[0] if squeezed else 1
            height = squeezed[1] if len(squeezed) > 1 else 1
            depth = 1
            kind = "image"

        # Promote to dynamic-spectrum / beamformed kind when the CTYPE
        # signature is (time, frequency). The client routes 'dynspec' to the
        # image viewer with axis labels and tools adapted for waterfall plots
        # (no beam, no celestial WCS, no catalogue overlay).
        if self.is_dynamic_spectrum():
            kind = "dynspec"
        spectral_axis_type = ""
        spectral_axis_unit = ""
        if kind == "cube" and len(self.active_axes) >= 3:
            try:
                spectral = self.spectral_axis_metadata(0, 0)
                spectral_axis_type = str(spectral.get("axis_type", "") or "")
                spectral_axis_unit = str(spectral.get("axis_unit", "") or "")
            except Exception as exc:
                logger.warning("[fits] spectral metadata unavailable for path=%s: %s", self.path, exc)
        eta_mb_from_header = False
        try:
            # Whether the LTE tool can take the main-beam efficiency from the header or
            # must ask for it, so the client lists it as missing before the first Run (#863).
            from .lte_products import eta_mb_for  # noqa: PLC0415
            eta_mb_for(self.header, None, "")
            eta_mb_from_header = True
        except Exception:
            pass
        return {
            "kind": kind,
            "active_axes": len(self.active_axes),
            "degenerate_axes_summary": self.degenerate_axes_summary(),
            "extra_axes": self.extra_axes() if kind == "cube" else [],
            # Why no viewer can show this file ("" when one can): the client says it
            # before opening a window that would only wait for tiles that never come.
            "not_displayable_reason": self.not_a_plane_reason() if kind == "image" else "",
            "wcs_status": self.wcs_status,
            "wcs_warning_message": self.wcs_warning_message,
            "wcs_sanitized_axes": list(self.wcs_sanitized_axes),
            "spectral_axis_type": spectral_axis_type,
            "spectral_axis_unit": spectral_axis_unit,
            # Rest frequency of the observed transition, in Hz. Already read from
            # the header by the line-fit path (compute/spectral.py); exposed here
            # so a client can place a spectral-line list on a VELOCITY axis, which
            # is impossible without it.
            "rest_freq_hz": self._rest_freq_hz(),
            "width": width,
            "height": height,
            "depth": depth,
            "spacing": spacing,
            "origin": origin,
            "eta_mb_from_header": eta_mb_from_header,
            "bunit": self.bunit,
            # The unit the values are in when BUNIT is missing (TEMPSCAL,
            # BTYPE or LABEL, issue #416); equal to bunit when it is present.
            "intensity_unit": self.intensity_unit,
            "intensity_unit_note": self.intensity_unit_note,
            "intensity_unit_source": self.intensity_unit_source,
            "ctype": [str(self.header.get(f"CTYPE{i}", "")) for i in axes],
            "radesys": self.sky_system_cards()[0],
            "equinox": self.sky_system_cards()[1],
            "cunit": [str(self.sanitized_header.get(f"CUNIT{i}", "")) for i in axes],
            "crval": [self._axis_float(f"CRVAL{i}") for i in axes],
            "crpix": [self._axis_float(f"CRPIX{i}", 1.0) for i in axes],
            "cdelt": spacing,
            # Pixel scale from astropy WCS (handles CD matrix / PC matrix correctly).
            # Clients should prefer this over sqrt(|CDELT1*CDELT2|) * 3600.
            "pixel_scale_arcsec": float(self.spatial_pixel_scale_arcsec()),
            # Effective per-axis CDELT in deg/pix WITH CORRECT SIGN, derived from a
            # 1-pixel perturbation at CRPIX via astropy WCS.  Replaces raw CDELT
            # (which defaults to 1.0 for CD-matrix-only FITS) in TAN sky↔pixel math.
            "effective_cdelt": self.effective_cdelt(),
            # Pre-computed sky coordinates (native frame, degrees) for layer alignment.
            # Computed via astropy WCS pixel_to_world, bypassing CDELT limitations.
            "wcs_ref_sky_00":   self._wcs_ref_pixel_sky(0.0,   0.0),
            "wcs_ref_sky_0100": self._wcs_ref_pixel_sky(0.0, 100.0),
            "beam_major": self.beam.major,
            "beam_minor": self.beam.minor,
            "beam_pa": self.beam.pa,
            # One beam per channel (a CASA BEAMS table): the beam above is the
            # header's, and the viewers say a flux uses it (issue #401).
            "beam_per_channel": self.has_per_channel_beam,
            # "header", "user" (typed for a header without one, issue #416) or "none".
            "beam_source": self.beam_source,
            # File-size aware loading policy (added for Pattern B / SDC2).
            # Client reads ``recommended_load_mode`` to decide whether to
            # auto-fetch full-resolution data or stay in preview-only mode
            # and ask the user explicitly. Threshold is configurable via
            # VISIVO_FULL_RES_THRESHOLD_BYTES; the default 4 GiB is
            # empirically the size above which a 16 GB-RAM laptop starts
            # thrashing on VTK volume rendering of an HI cube, lowered to a
            # quarter of the backend's own memory when that is less (see
            # _full_res_threshold_bytes).
            #
            # NOTE: ``self.path`` is a string (``str(Path(path))``), not a
            # Path. We use ``os.path.getsize`` to avoid an AttributeError.
            # Each read once: the threshold probes the memory limit.
            "file_size_bytes": (size := self._file_size_bytes_safe()),
            "full_res_threshold_bytes": (threshold := self._full_res_threshold_bytes()),
            "recommended_load_mode": self._load_mode(size, threshold),
        }

    # FITS CTYPE prefixes that denote a spectral axis (frequency, velocity,
    # wavelength, energy, …) per FITS WCS Paper III.
    # SPECLNMF is not in Paper III: it is what Obit MFImage writes for the
    # per-sub-band frequency axis of a wide-band image, and it is what every
    # MeerKAT MGCLS cube carries. Without it such a cube only finds its spectral
    # axis through the positional fallback below, which is wrong for any cube
    # whose spectral axis is not last.
    _SPECTRAL_CTYPE_PREFIXES = (
        "FREQ", "ENER", "WAVN", "VRAD", "WAVE", "VOPT", "ZOPT",
        "AWAV", "VELO", "BETA", "FELO", "SPECLNMF",
    )

    def declares_spectral_axis(self) -> bool:
        """Whether one of the active axes is named a spectral coordinate by its
        CTYPE (no positional guess): a radio / line cube, as opposed to a
        simulation volume, a velocity field or any cube whose third axis is
        something else (issue #755: the spikes-against-emission rule reads
        channels, so it applies to spectral cubes only)."""
        for axis in self.active_axes:
            ctype = str(self.header.get(f"CTYPE{axis}", "")).strip().upper()
            if ctype.startswith(self._SPECTRAL_CTYPE_PREFIXES):
                return True
        return False

    def cube_numpy_spectral_fits_axis(self) -> int:
        if len(self.active_axes) < 3:
            raise ValueError("Scientific cube helpers require at least three active FITS axes.")
        # Prefer the axis whose CTYPE actually names a spectral coordinate, so
        # transposed cubes (spectral not in the conventional 3rd slot) are
        # handled correctly. Fall back to the last active axis — the usual
        # position — when no CTYPE matches, preserving prior behaviour.
        for axis in self.active_axes:
            ctype = str(self.header.get(f"CTYPE{axis}", "")).strip().upper()
            if ctype.startswith(self._SPECTRAL_CTYPE_PREFIXES):
                return axis
        return self.active_axes[-1]

    def _linear_axis_coordinates(self, fits_axis: int, start: int, end: int) -> np.ndarray:
        crpix = float(self.sanitized_header.get(f"CRPIX{fits_axis}", 1.0))
        crval = float(self.sanitized_header.get(f"CRVAL{fits_axis}", 0.0))
        cdelt = float(self.sanitized_header.get(f"CDELT{fits_axis}", 1.0))
        pixels = np.arange(start, end + 1, dtype=np.float64)
        return crval + (pixels + 1.0 - crpix) * cdelt

    def spectral_axis_metadata(self, channel_start: int, channel_end: int) -> dict[str, Any]:
        spectral_fits_axis = self.cube_numpy_spectral_fits_axis()
        axis_label = str(self.header.get(f"CTYPE{spectral_fits_axis}", f"AXIS{spectral_fits_axis}")).strip()
        axis_unit = spectral_unit_spelling(str(self.sanitized_header.get(
            f"CUNIT{spectral_fits_axis}", self.header.get(f"CUNIT{spectral_fits_axis}", ""))))

        if self.wcs is None:
            logger.warning(
                "[fits] degraded spectral metadata path=%s fits_axis=%s axis_label=%s axis_unit=%s",
                self.path,
                spectral_fits_axis,
                axis_label,
                axis_unit or "-",
            )
            coords_linear = self._linear_axis_coordinates(spectral_fits_axis, channel_start, channel_end)
            return {
                "coordinates": coords_linear,
                "axis_type": axis_label,
                "axis_unit": axis_unit or default_spectral_unit(axis_label, coords_linear),
                "axis_label": axis_label,
                "fits_axis": spectral_fits_axis,
                "world_axis": max(0, spectral_fits_axis - 1),
            }

        pixel_naxis = int(self.wcs.pixel_n_dim)
        world_naxis = int(self.wcs.world_n_dim)
        if pixel_naxis <= 0 or world_naxis <= 0:
            coords_linear = self._linear_axis_coordinates(spectral_fits_axis, channel_start, channel_end)
            return {
                "coordinates": coords_linear,
                "axis_type": axis_label,
                "axis_unit": axis_unit or default_spectral_unit(axis_label, coords_linear),
                "axis_label": axis_label,
                "fits_axis": spectral_fits_axis,
                "world_axis": max(0, spectral_fits_axis - 1),
            }

        axis_types = [ptype or "" for ptype in (self.wcs.world_axis_physical_types or [])]
        correlation = np.asarray(self.wcs.axis_correlation_matrix, dtype=bool)
        spectral_pixel_index = spectral_fits_axis - 1

        spectral_world_index = None
        preferred_world_indices = [
            idx
            for idx, ptype in enumerate(axis_types)
            if ptype.startswith("em.") or "spect" in ptype or "freq" in ptype or "velo" in ptype
        ]
        for world_index in preferred_world_indices:
            if (
                world_index < correlation.shape[0]
                and spectral_pixel_index < correlation.shape[1]
                and correlation[world_index, spectral_pixel_index]
            ):
                spectral_world_index = world_index
                break
        if spectral_world_index is None:
            for world_index in range(min(correlation.shape[0], world_naxis)):
                if spectral_pixel_index < correlation.shape[1] and correlation[world_index, spectral_pixel_index]:
                    spectral_world_index = world_index
                    break
        if spectral_world_index is None:
            spectral_world_index = min(world_naxis - 1, spectral_pixel_index)

        reference_pixels = []
        for pixel_axis in range(pixel_naxis):
            crpix = float(self.header.get(f"CRPIX{pixel_axis + 1}", 1.0))
            reference_pixels.append(
                np.full(channel_end - channel_start + 1, crpix - 1.0, dtype=np.float64)
            )
        reference_pixels[spectral_pixel_index] = np.arange(
            channel_start, channel_end + 1, dtype=np.float64
        )
        try:
            world_values = self.wcs.pixel_to_world_values(*reference_pixels)
            coordinates = np.asarray(world_values[spectral_world_index], dtype=np.float64)
            if coordinates.ndim != 1 or coordinates.size != (channel_end - channel_start + 1):
                coordinates = np.ravel(coordinates).astype(np.float64, copy=False)
        except Exception as exc:
            logger.warning(
                "[fits] WCS spectral conversion failed path=%s fits_axis=%s error=%s. Falling back to linear header coordinates.",
                self.path,
                spectral_fits_axis,
                exc,
            )
            coordinates = self._linear_axis_coordinates(spectral_fits_axis, channel_start, channel_end)

        # The IVOA physical type (e.g. "em.freq", "spect.dopplerVeloc.radio").
        # Kept as a separate field; ``axis_type`` itself stays the FITS CTYPE so
        # the value is consistent with the WCS-degraded code paths above and
        # with what the desktop client / moment metadata consumers expect.
        axis_physical_type = axis_types[spectral_world_index] if spectral_world_index < len(axis_types) else ""

        # astropy normalises world units to SI (e.g. a "km/s" header axis comes
        # back as "m.s**-1", with pixel_to_world_values in m/s). Radio data is
        # authored and displayed in the header unit (km/s), so keep the header
        # CUNIT and convert the WCS coordinates *into* it — otherwise axis_unit
        # and the coordinate scale would disagree by 1000× and moment M1/M2
        # would be reported in the wrong unit. FREQ cubes (header already Hz)
        # are unaffected: source and target unit match, so nothing is rescaled.
        world_unit = ""
        if hasattr(self.wcs, "world_axis_units") and spectral_world_index < len(self.wcs.world_axis_units):
            world_unit = self.wcs.world_axis_units[spectral_world_index] or ""
        if world_unit and axis_unit and world_unit != axis_unit:
            try:
                import astropy.units as u
                coordinates = (coordinates * u.Unit(world_unit)).to(u.Unit(axis_unit)).value
            except Exception:
                # Header CUNIT not convertible to the WCS unit — trust the WCS.
                axis_unit = world_unit
        elif not axis_unit:
            axis_unit = world_unit
        # One spelling on every route: the header's, WCSLIB's ('m s-1') and
        # astropy's ('m / s') meet in the display name (#582, #742).
        # No CUNIT and no unit from the WCS either (an MFImage SPECLNMF axis): Hz for a
        # frequency axis whose values are plausible in Hz, so a moment 0 is not left in the
        # bare brightness unit.
        axis_unit = (spectral_unit_spelling(axis_unit)
                     or default_spectral_unit(axis_label, coordinates))
        return {
            "coordinates": coordinates,
            "axis_type": axis_label,
            "axis_physical_type": axis_physical_type,
            "axis_unit": axis_unit,
            "axis_label": axis_label,
            "fits_axis": spectral_fits_axis,
            "world_axis": spectral_world_index,
        }

    def spatial_pixel_scale_arcsec(self) -> float:
        """Representative LINEAR spatial pixel scale in arcseconds (mean of the two
        celestial axis scales) — for lengths: aperture radii, box sizes, fitted
        FWHM, PV path length, ℓ. For the pixel SOLID ANGLE (flux / beam-area /
        N_HI / M_HI) use ``spatial_pixel_area_arcsec2()`` instead, which is exact
        even for skewed WCS. Uses proj_plane_pixel_scales on the celestial
        sub-WCS; falls back to |CDELT1| × 3600 when WCS is unusable.
        """
        if self.wcs is not None:
            try:
                from astropy.wcs.utils import proj_plane_pixel_scales
                celestial = self.wcs.celestial
                if celestial is not None and celestial.pixel_n_dim >= 2:
                    scales_deg = proj_plane_pixel_scales(celestial)
                    return float(np.mean(np.abs(scales_deg))) * 3600.0
            except Exception as exc:
                logger.warning("[fits] proj_plane_pixel_scales failed for path=%s: %s. Using CDELT/CD fallback.", self.path, exc)
        return abs(self._cdelt(1)) * 3600.0

    def spatial_pixel_area_arcsec2(self) -> float:
        """EXACT pixel solid angle in arcsec² — the quantity flux/N_HI/M_HI need.

        Uses astropy ``proj_plane_pixel_area`` on the celestial sub-WCS, which is
        the true parallelogram area (|det| of the local CD matrix) and so is
        correct for non-square AND skewed/rotated pixels. Falls back to
        the header's own CDELT (or CD matrix) when the WCS is unusable.
        """
        if self.wcs is not None:
            try:
                from astropy.wcs.utils import proj_plane_pixel_area
                celestial = self.wcs.celestial
                if celestial is not None and celestial.pixel_n_dim >= 2:
                    # Returns deg² for angular-unit WCS.
                    return float(abs(proj_plane_pixel_area(celestial))) * 3600.0 * 3600.0
            except Exception as exc:
                logger.warning("[fits] proj_plane_pixel_area failed for path=%s: %s. Using CDELT fallback.", self.path, exc)
        return abs(self._cdelt(1)) * abs(self._cdelt(2)) * 3600.0 * 3600.0

    # ── Stokes axis detection ─────────────────────────────────────────────────

    @property
    def stokes_planes(self) -> dict[str, int]:
        """Map Stokes plane names (I, Q, U, V) to their 0-based slice index.

        Scans all FITS axes for CTYPE == 'STOKES'.  The pixel value in the
        FITS Stokes convention is:
          1 → I,  2 → Q,  3 → U,  4 → V,
         -1 → RR, -2 → LL, -3 → RL, -4 → LR  (unused here)

        The returned slice index is the 0-based position along the numpy
        array axis that corresponds to the Stokes FITS axis, after the
        standard FITS → numpy axis reversal.
        """
        if self._stokes_planes is not None:
            return self._stokes_planes

        _STOKES_NAMES = {1: "I", 2: "Q", 3: "U", 4: "V"}
        result: dict[str, int] = {}

        stokes_fits_axis: int | None = None
        for axis in range(1, self.naxis + 1):
            ctype = str(self.header.get(f"CTYPE{axis}", "")).strip().upper()
            if ctype == "STOKES":
                stokes_fits_axis = axis
                break

        if stokes_fits_axis is not None:
            n_stokes = self.axis_sizes[stokes_fits_axis - 1]
            crpix  = float(self.header.get(f"CRPIX{stokes_fits_axis}", 1.0))
            crval  = float(self.header.get(f"CRVAL{stokes_fits_axis}", 1.0))
            cdelt  = float(self.header.get(f"CDELT{stokes_fits_axis}", 1.0))
            # numpy axis = naxis - fits_axis  (FITS is Fortran-order, numpy is C-order)
            numpy_axis = self.naxis - stokes_fits_axis
            for pix_0based in range(n_stokes):
                stokes_value = int(round(crval + (pix_0based + 1 - crpix) * cdelt))
                name = _STOKES_NAMES.get(stokes_value)
                if name is not None:
                    result[name] = pix_0based   # slice index along the Stokes numpy axis

        self._stokes_planes = result
        return result

    def stokes_numpy_axis(self) -> int | None:
        """Return the numpy axis index of the Stokes dimension, or None."""
        for axis in range(1, self.naxis + 1):
            ctype = str(self.header.get(f"CTYPE{axis}", "")).strip().upper()
            if ctype == "STOKES":
                return self.naxis - axis
        return None

    def provenance_context(self) -> dict[str, Any]:
        # A compressed dataset is read from its decompressed copy in the
        # workspace cache (issue #57); provenance names the file the user
        # opened, never the cache.
        from .compressed_fits import source_of  # noqa: PLC0415
        return {
            "path": source_of(self.path) or self.path,
            "bunit": self.bunit,
            "beam_major": self.beam.major,
            "beam_minor": self.beam.minor,
            "beam_pa": self.beam.pa,
            "beam_source": self.beam_source,
            "active_axes": list(self.active_axes),
            "degenerate_axes": list(self.degenerate_axes),
            "wcs_status": self.wcs_status,
            "wcs_warning_message": self.wcs_warning_message,
            "wcs_sanitized_axes": list(self.wcs_sanitized_axes),
            "ctype": [str(self.header.get(f"CTYPE{i}", "")) for i in self.display_fits_axes()],
            "cunit": [str(self.header.get(f"CUNIT{i}", "")) for i in self.display_fits_axes()],
        }


def declares_spectral_axis(path: str | Path) -> bool:
    """:meth:`ScientificFitsDataset.declares_spectral_axis` of the file at
    ``path``; False when it is not a FITS image the reader opens (a VBT
    volume, HDF5, a PLUTO output, a particle snapshot...)."""
    try:
        return ScientificFitsDataset(path).declares_spectral_axis()
    except Exception:  # noqa: BLE001 - not a FITS cube: no spectral axis to read
        return False
