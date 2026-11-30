"""The celestial system cards (RADESYS, EQUINOX) reach the client, so an
equatorial image is not read as Galactic (issue #575)."""

from __future__ import annotations

import numpy as np
import pytest
from astropy.io import fits


def _open(tmp_path, cards):
    from app.fits_dataset import ScientificFitsDataset

    header = fits.Header()
    header["CTYPE1"] = "RA---TAN"
    header["CTYPE2"] = "DEC--TAN"
    header["CRVAL1"] = 83.82
    header["CRVAL2"] = -5.39
    header["CRPIX1"] = 2.0
    header["CRPIX2"] = 2.0
    header["CDELT1"] = -0.001
    header["CDELT2"] = 0.001
    header["CUNIT1"] = "deg"
    header["CUNIT2"] = "deg"
    for key, value in cards.items():
        header[key] = value
    path = tmp_path / "sky.fits"
    fits.PrimaryHDU(np.zeros((4, 4), dtype=np.float32), header=header).writeto(
        str(path), overwrite=True)
    return ScientificFitsDataset(str(path))


@pytest.mark.parametrize("cards, expected", [
    ({"RADESYS": "FK5", "EQUINOX": 2000.0}, ("FK5", 2000.0)),
    ({"RADESYS": "icrs"}, ("ICRS", None)),
    ({"RADESYS": "FK4", "EQUINOX": 1950.0}, ("FK4", 1950.0)),
    # The pre-paper-II spellings.
    ({"RADECSYS": "FK4", "EPOCH": 1950.0}, ("FK4", 1950.0)),
    # An EPOCH beside a RADESYS is the observation date, not the equinox.
    ({"RADESYS": "FK5", "EPOCH": 2015.3}, ("FK5", None)),
    # Neither card: the client applies the standard's default.
    ({}, ("", None)),
])
def test_system_cards_are_reported_as_written(tmp_path, cards, expected):
    ds = _open(tmp_path, cards)
    assert ds.sky_system_cards() == expected
    geometry = ds.geometry_metadata()
    assert (geometry["radesys"], geometry["equinox"]) == expected


def test_an_unreadable_equinox_is_absent(tmp_path):
    ds = _open(tmp_path, {"RADESYS": "FK5", "EQUINOX": "J2000"})
    assert ds.sky_system_cards() == ("FK5", None)


def test_the_open_response_carries_them():
    from app.schemas import OpenDatasetResponse

    response = OpenDatasetResponse(valid=True, error="", radesys="FK5", equinox=2000.0)
    assert response.model_dump()["radesys"] == "FK5"
    assert response.model_dump()["equinox"] == 2000.0
    # A dataset without them (a catalogue, a VBT) leaves the defaults.
    assert OpenDatasetResponse(valid=True, error="").equinox is None
