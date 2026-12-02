"""What the CASA and MIRIAD image readers share (issue #495): the error, the
Stokes and spectral-frame tables, angle units, and the one way to open a file
of a dataset directory."""
from __future__ import annotations

import os
from pathlib import Path
from typing import BinaryIO

#: Milliseconds kept in DATE-OBS (the FITS files these images come from carry
#: three decimals).
ISO_PRECISION = 3

#: FITS Stokes codes (the STOKES axis values), by the names CASA stores.
STOKES_CODE = {"I": 1, "Q": 2, "U": 3, "V": 4, "RR": -1, "LL": -2, "RL": -3, "LR": -4,
               "XX": -5, "YY": -6, "XY": -7, "YX": -8}

#: CASA's spectral reference frames as the FITS ``SPECSYS`` names.
SPECSYS_OF_CASA = {"LSRK": "LSRK", "LSRD": "LSRD", "BARY": "BARYCENT", "GEO": "GEOCENTR",
                   "TOPO": "TOPOCENT", "GALACTO": "GALACTOC", "LGROUP": "LOCALGRP",
                   "CMB": "CMBDIPOL", "REST": "SOURCE"}

_DEG_PER_UNIT = {"deg": 1.0, "rad": 57.29577951308232, "arcsec": 1 / 3600.0, "arcmin": 1 / 60.0,
                 "mas": 1 / 3.6e6, "marcsec": 1 / 3.6e6}


class ImageSourceError(ValueError):
    """A CASA image or MIRIAD dataset this backend cannot convert, said in the
    user's terms (the open route shows it as it is)."""


def angle_to_deg(quantity: dict) -> float:
    """A CASA quantity record (``{"value": 1.5, "unit": "arcsec"}``) in degrees."""
    unit = str(quantity.get("unit", "deg")).strip()
    try:
        return float(quantity["value"]) * _DEG_PER_UNIT[unit]
    except (KeyError, TypeError, ValueError) as exc:
        raise ImageSourceError(f"An angle with the unit {unit!r} is not one this reader "
                               f"converts.") from exc


def resolve_inside(directory: Path, name: str) -> str:
    """The real path of ``directory/name``, refusing a file that leaves the
    dataset directory: the directory passed the data-roots check, and a link
    inside it must not carry a read to somewhere that did not."""
    real = os.path.realpath(directory / name)
    root = os.path.realpath(directory)
    if os.path.commonpath([real, root]) != root:
        raise ImageSourceError(f"{directory.name}/{name} is a link to a file outside the "
                               f"image's directory; it is not read.")
    return real


def open_inside(directory: Path, name: str) -> BinaryIO:
    """Open ``directory/name`` for reading (see :func:`resolve_inside`)."""
    return open(resolve_inside(directory, name), "rb")
