"""The open response's ``origin`` is the linear value at pixel 0 on each axis,
CRVAL - CDELT * (CRPIX - 1): it names the grid, and on a projected sky it is
not the sky position of pixel 0 (issue #741). The client compares it between
views and never reads it as a coordinate; a sky position comes from the
header's WCS or ``/v1/datasets/pixel_to_sky``."""

from __future__ import annotations

import math

import numpy as np
from astropy.io import fits
from astropy.wcs import WCS


def _sfl_cube(tmp_path):
    header = fits.Header()
    header["CTYPE1"], header["CTYPE2"], header["CTYPE3"] = "RA---SFL", "DEC--SFL", "VRAD"
    header["CRVAL1"], header["CRVAL2"], header["CRVAL3"] = 210.0, 45.0, 1.0e5
    header["CRPIX1"], header["CRPIX2"], header["CRPIX3"] = 121.0, 121.0, 1.0
    header["CDELT1"], header["CDELT2"], header["CDELT3"] = -1.6667e-3, 1.6667e-3, 5.0e3
    header["CUNIT1"], header["CUNIT2"], header["CUNIT3"] = "deg", "deg", "m/s"
    header["RADESYS"], header["EQUINOX"] = "FK5", 2000.0
    path = tmp_path / "sfl.fits"
    fits.PrimaryHDU(np.zeros((4, 241, 241), dtype=np.float32), header=header).writeto(
        str(path), overwrite=True)
    return path, header


def test_origin_is_the_linear_value_at_pixel_zero(tmp_path):
    from app.fits_dataset import ScientificFitsDataset

    path, header = _sfl_cube(tmp_path)
    origin = ScientificFitsDataset(str(path)).geometry_metadata()["origin"]
    for i in range(3):
        n = i + 1
        expected = header[f"CRVAL{n}"] - header[f"CDELT{n}"] * (header[f"CRPIX{n}"] - 1.0)
        assert math.isclose(origin[i], expected, rel_tol=0, abs_tol=1e-9)


def test_origin_is_not_the_sky_position_of_pixel_zero_on_a_projected_sky(tmp_path):
    from app.fits_dataset import ScientificFitsDataset

    path, header = _sfl_cube(tmp_path)
    origin = ScientificFitsDataset(str(path)).geometry_metadata()["origin"]
    lon, lat = (float(v) for v in WCS(header).celestial.pixel_to_world_values(0.0, 0.0))
    # Tens of pixels apart at the corner of an SFL cube at +45: the reason the
    # client places pixels through the header's projection, not through origin.
    dlon = (origin[0] - lon) * math.cos(math.radians(lat))
    off_px = math.hypot(dlon, origin[1] - lat) / header["CDELT2"]
    assert off_px > 30.0
