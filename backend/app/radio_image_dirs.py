"""CASA image directories and MIRIAD datasets, opened as FITS (issue #495).

Both formats are directories, and neither can be read the way this backend
reads everything else, by memory-mapping one file: CASA stores tiles (and the
mask apart), MIRIAD big-endian floats behind a header. Every reader here (the
previews, slices, moments, the brick pyramid, the render processes, SODA, the
copilot) maps a FITS file, and teaching each of them two more layouts would
leave every feature to work on one format and not the other. So the dataset is
converted **once** into an ordinary FITS file in the workspace cache, by the
mechanism that already decompresses ``.fits.gz`` and fpack files
(:mod:`app.compressed_fits`: the cache, its eviction, the locks, the progress
and cancel of ``/v1/tasks/decompress``); this module is what that mechanism asks
of a directory: what it is, how big the FITS file will be, and how to write it.

The conversion keeps what FITS can say: the pixels (a masked CASA pixel is
NaN, as CASA's own exporter writes it), the WCS of every axis, the unit, the
beam (one, or one per channel as the ``BEAMS`` table CASA writes), the rest
frequency and the spectral frame. The spectral axis stays in the unit the data
are stored in (frequency for CASA, a radio velocity for MIRIAD's ``VELO``);
every reader of this backend already converts between them.

The readers are in :mod:`app.casa_image` and :mod:`app.miriad_image`, pure
Python, so the same files open on a laptop, in a release bundle and on an HPC
node.
"""
from __future__ import annotations

import hashlib
import os
from pathlib import Path
from types import SimpleNamespace
from typing import Callable, Union

import numpy as np

from .casa_image import CasaImage, is_casa_image
from .miriad_image import MiriadImage, is_miriad_image
from .radio_image_common import ImageSourceError

KINDS = ("casa", "miriad")
_BLOCK = 2880
_SLAB_BYTES = 16 * 1024 * 1024
#: Names a dataset directory usually carries, dropped from the FITS file's name.
_SUFFIXES = (".image", ".im", ".mir", ".miriad", ".pbcor", ".residual", ".psf", ".model", ".mask",
             ".pb")

Source = Union[CasaImage, MiriadImage]


def kind_of(path: str | Path) -> str | None:
    """``"casa"``, ``"miriad"`` or None for a directory; None for a file. Two
    small reads at most, so the file browser can ask of every folder it lists."""
    directory = Path(path)
    try:
        if not directory.is_dir():
            return None
    except OSError:
        return None
    if is_casa_image(directory):
        return "casa"
    if is_miriad_image(directory):
        return "miriad"
    return None


def open_source(path: str | Path, kind: str) -> Source:
    return CasaImage(path) if kind == "casa" else MiriadImage(path)


LABELS = {"casa": "CASA image", "miriad": "MIRIAD image"}


def header_hdus(path: str | Path, kind: str) -> list:
    """The converted file's primary header as a list of header-only HDUs, the
    form the classifier and the previews take: nothing but the directory's
    header is read, no pixel."""
    from .compressed_fits import HeaderOnlyHdu  # noqa: PLC0415
    return [HeaderOnlyHdu(open_source(path, kind).header, True)]


def fits_name(directory: Path) -> str:
    """``cube.image`` -> ``cube.fits``: the name products derived from the
    converted file carry."""
    name = directory.name
    lower = name.lower()
    for suffix in _SUFFIXES:
        if lower.endswith(suffix) and len(name) > len(suffix):
            name = name[: -len(suffix)]
            break
    return f"{name}.fits"


def directory_stat(directory: Path) -> SimpleNamespace:
    """What ``stat`` gives a file, for a directory that is one dataset: the total
    size and newest modification time of the files under it, and a
    ``fingerprint`` of every member (relative path, size, modification time). The
    conversion cache keys on the fingerprint: a directory's own mtime does not
    move when a file in it is rewritten, and totals alone miss a member replaced
    by one of the same size with an older timestamp. CASA's ``table.lock`` is
    left out (opening a table touches it)."""
    size, newest = 0, directory.stat().st_mtime_ns
    members = []
    for root, _dirs, files in os.walk(directory):
        for name in files:
            if name == "table.lock":
                continue
            full = os.path.join(root, name)
            try:
                st = os.stat(full)
            except OSError:
                continue
            size += st.st_size
            newest = max(newest, st.st_mtime_ns)
            members.append(f"{os.path.relpath(full, directory)}\0{st.st_size}\0{st.st_mtime_ns}")
    digest = hashlib.sha256("\n".join(sorted(members)).encode("utf-8", "surrogateescape"))
    return SimpleNamespace(st_size=size, st_mtime_ns=newest, fingerprint=digest.hexdigest())


def _padded(n: int) -> int:
    return -(-n // _BLOCK) * _BLOCK


def _beams_extension(source: Source) -> bytes | None:
    """The ``BEAMS`` binary-table HDU of a per-channel beam image, as FITS
    bytes, or None. It is the table CASA writes: ``BMAJ`` and ``BMIN`` in
    arcsec, ``BPA`` in degrees, the channel and the polarisation of each row.
    astropy writes it (its in-memory rows are not the file's big-endian bytes);
    the empty primary HDU it puts first is cut off."""
    rows = getattr(source, "beams", None)
    if not rows:
        return None
    import io  # noqa: PLC0415

    from astropy.io import fits  # noqa: PLC0415
    columns = fits.ColDefs([
        fits.Column(name="BMAJ", format="E", unit="arcsec", array=np.array([r[2] for r in rows])),
        fits.Column(name="BMIN", format="E", unit="arcsec", array=np.array([r[3] for r in rows])),
        fits.Column(name="BPA", format="E", unit="deg", array=np.array([r[4] for r in rows])),
        fits.Column(name="CHAN", format="J", array=np.array([r[0] for r in rows])),
        fits.Column(name="POL", format="J", array=np.array([r[1] for r in rows]))])
    hdu = fits.BinTableHDU.from_columns(columns, name="BEAMS")
    hdu.header["NCHAN"] = int(max(r[0] for r in rows)) + 1
    hdu.header["NPOL"] = int(max(r[1] for r in rows)) + 1
    buffer = io.BytesIO()
    fits.HDUList([fits.PrimaryHDU(), hdu]).writeto(buffer)
    return buffer.getvalue()[_BLOCK:]


def _primary_header(source: Source, has_extension: bool):
    header = source.header.copy()
    if has_extension and "EXTEND" not in header:
        header.set("EXTEND", True, after=f"NAXIS{len(source.shape)}")
    return header


def estimate_bytes(path: str | Path, kind: str) -> int:
    """The size of the FITS file, from the headers alone."""
    source = open_source(path, kind)
    table = _beams_extension(source)
    return (_padded(len(_primary_header(source, table is not None).tostring()))
            + _padded(source.nbytes) + (len(table) if table else 0))


def write_fits(path: str | Path, kind: str, write: Callable[..., None]) -> int:
    """Write the dataset as FITS through ``write(bytes, fraction)`` (the
    cache's writer: it counts bytes, polls the stop request and checks the
    free space). Returns the bytes written. Raises
    :class:`ImageSourceError` for a dataset that cannot be converted."""
    source = open_source(path, kind)
    table = _beams_extension(source)
    head = _primary_header(source, table is not None).tostring().encode("ascii")
    written = len(head)
    write(head, 0.0)
    plane = max(1, source.plane_bytes())
    planes = max(1, _SLAB_BYTES // plane)
    done = 0
    total = max(1, source.nbytes)
    for block in source.planes(planes):
        raw = np.ascontiguousarray(block).tobytes()
        done += len(raw)
        write(raw, done / total)
        written += len(raw)
    if done != source.nbytes:
        raise ImageSourceError(f"{Path(path).name}: the pixels read ({done} bytes) are not the "
                               f"image's size ({source.nbytes}).")
    pad = _padded(done) - done
    write(b"\0" * pad, 1.0)
    written += pad
    if table is not None:
        write(table, 1.0)
        written += len(table)
    return written
