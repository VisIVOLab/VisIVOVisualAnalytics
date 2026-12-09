"""Writing a cube product from a 4-axis file (the HI cubes with a STOKES axis of
length 1): the output is a 3-axis file whose header says so, whichever FITS axis
the degenerate one is. A crop used to copy the source header whole, so a 4-axis
cube came back with NAXIS = 3 and NAXIS4/CTYPE4 still there, which astropy
refuses: "NAXISj keyword out of range ('NAXIS4' when NAXIS == 3)"."""
from __future__ import annotations

import numpy as np
import pytest
from astropy.io import fits
from astropy.wcs import WCS

from app.compute import (worker_baseline, worker_cube_save_channel_2d,
                         worker_cube_save_subregion)
from app.fits_dataset import ScientificFitsDataset

NX, NY, NZ = 12, 9, 7

# FITS axis order (axis 1 first); the numpy shape is the reverse
LAYOUTS = {
    "stokes_last": ("RA---SIN", "DEC--SIN", "FREQ", "STOKES"),     # numpy (1, Z, Y, X)
    "stokes_third": ("RA---SIN", "DEC--SIN", "STOKES", "FREQ"),    # numpy (Z, 1, Y, X), CASA
}
# CRVAL, CDELT, CRPIX, CUNIT
AXES = {
    "RA---SIN": (NX, 150.0, -0.01, 6.0, "deg"),
    "DEC--SIN": (NY, 2.0, 0.01, 5.0, "deg"),
    "FREQ": (NZ, 1.4e9, 1.0e5, 1.0, "Hz"),
    "STOKES": (1, 1.0, 1.0, 1.0, ""),
}


def _cube4(tmp_path, layout):
    ctypes = LAYOUTS[layout]
    shape = tuple(AXES[c][0] for c in reversed(ctypes))
    data = np.random.default_rng(3).normal(size=shape).astype(np.float32)
    hdr = fits.Header()
    for i, c in enumerate(ctypes, start=1):
        _, crval, cdelt, crpix, cunit = AXES[c]
        hdr[f"CTYPE{i}"], hdr[f"CRVAL{i}"], hdr[f"CDELT{i}"], hdr[f"CRPIX{i}"] = c, crval, cdelt, crpix
        if cunit:
            hdr[f"CUNIT{i}"] = cunit
    hdr["BUNIT"] = "Jy/beam"
    path = tmp_path / f"{layout}.fits"
    fits.PrimaryHDU(data, header=hdr).writeto(path)
    return path, np.squeeze(data)


def _axis_of(header, ctype_start):
    return next(i for i in range(1, int(header["NAXIS"]) + 1)
                if str(header[f"CTYPE{i}"]).startswith(ctype_start))


def _assert_consistent(path, shape):
    """The file is 3-axis in every keyword; returns its WCS and header."""
    with fits.open(path) as hdul:
        header = hdul[0].header.copy()
        assert header["NAXIS"] == 3
        assert "NAXIS4" not in header
        assert tuple(header[f"NAXIS{i}"] for i in (3, 2, 1)) == shape
        assert hdul[0].data.shape == shape
        for key in ("CTYPE4", "CRVAL4", "CDELT4", "CRPIX4", "CUNIT4"):
            assert key not in header
        assert "STOKES" not in [str(header.get(f"CTYPE{i}")) for i in (1, 2, 3)]
    wcs = WCS(header)
    assert wcs.naxis == 3
    return wcs, header


@pytest.mark.parametrize("layout", list(LAYOUTS))
def test_crop_of_a_four_axis_cube_is_a_consistent_three_axis_file(tmp_path, layout):
    src, cube = _cube4(tmp_path, layout)
    out = tmp_path / "crop.fits"
    result = worker_cube_save_subregion(str(src), str(out), 2, 9, 1, 6, 1, 5)
    assert (result["width"], result["height"], result["depth"]) == (8, 6, 5)
    wcs, header = _assert_consistent(out, (5, 6, 8))

    with fits.open(out) as hdul:
        np.testing.assert_array_equal(hdul[0].data, cube[1:6, 1:7, 2:10])

    # The crop's WCS gives the source's coordinates at a sample pixel: crop
    # pixel (x, y, z) is source pixel (x + 2, y + 1, z + 1).
    source = ScientificFitsDataset(str(src))
    s_ra, s_freq = _axis_of(source.header, "RA"), _axis_of(source.header, "FREQ")
    for x, y, z in ((0, 0, 0), (3, 2, 4), (7, 5, 1)):
        got = wcs.pixel_to_world_values(x, y, z)
        pix = [0.0] * source.naxis
        pix[s_ra - 1], pix[s_ra], pix[s_freq - 1] = x + 2, y + 1, z + 1
        want = source.wcs.pixel_to_world_values(*pix)
        np.testing.assert_allclose(got[0], want[s_ra - 1], rtol=0, atol=1e-9)
        np.testing.assert_allclose(got[1], want[s_ra], rtol=0, atol=1e-9)
        np.testing.assert_allclose(got[2], want[s_freq - 1], rtol=1e-12)
    assert header["BUNIT"] == "Jy/beam"
    assert header["CTYPE3"] == "FREQ"
    # What the dropped axis said survives as provenance.
    assert any("STOKES=1" in str(line) for line in header["HISTORY"])

    # The app's own reader opens it as the same cube.
    reopened = ScientificFitsDataset(str(out))
    assert reopened.naxis == 3 and reopened.axis_sizes == [8, 6, 5]
    assert reopened.degenerate_axes == []
    assert reopened.wcs is not None
    hdul, raw = reopened.open_memmap()
    try:
        assert reopened.squeeze_to_3d(raw).shape == (5, 6, 8)
    finally:
        hdul.close()


@pytest.mark.parametrize("layout", list(LAYOUTS))
def test_baseline_cube_from_a_four_axis_file_keeps_its_spectral_axis(tmp_path, layout):
    src, _ = _cube4(tmp_path, layout)
    out = tmp_path / "baseline.fits"
    worker_baseline(str(src), str(out), 1, 5, 1, [[0, 1], [4, 4]])
    _, header = _assert_consistent(out, (5, 9, 12))
    # channel 1 of the source is channel 0 of the output
    assert header["CRVAL3"] == 1.4e9
    assert header["CRPIX3"] == pytest.approx(0.0)
    assert header["CTYPE3"] == "FREQ"
    assert str(header["CTYPE1"]).startswith("RA")


@pytest.mark.parametrize("layout", list(LAYOUTS))
def test_channel_map_from_a_four_axis_file_names_the_right_spectral_axis(tmp_path, layout):
    src, _ = _cube4(tmp_path, layout)
    out = tmp_path / "chan.fits"
    worker_cube_save_channel_2d(str(src), str(out), 3)
    with fits.open(out) as hdul:
        header = hdul[0].header
        assert header["NAXIS"] == 2 and hdul[0].data.shape == (NY, NX)
        assert WCS(header).naxis == 2
        assert header["SPECTYPE"] == "FREQ"
        assert header["SPECVAL"] == pytest.approx(1.4e9 + 3 * 1.0e5)


def test_three_axis_cube_is_only_cropped(tmp_path):
    data = np.arange(NZ * NY * NX, dtype=np.float32).reshape(NZ, NY, NX)
    hdr = fits.Header()
    for i, c in enumerate(("RA---SIN", "DEC--SIN", "FREQ"), start=1):
        _, crval, cdelt, crpix, _ = AXES[c]
        hdr[f"CTYPE{i}"], hdr[f"CRVAL{i}"], hdr[f"CDELT{i}"], hdr[f"CRPIX{i}"] = c, crval, cdelt, crpix
    src = tmp_path / "plain.fits"
    fits.PrimaryHDU(data, header=hdr).writeto(src)
    out = tmp_path / "crop.fits"
    worker_cube_save_subregion(str(src), str(out), 2, 9, 1, 6, 1, 5)
    _, header = _assert_consistent(out, (5, 6, 8))
    assert (header["CRPIX1"], header["CRPIX2"], header["CRPIX3"]) == (4.0, 4.0, 0.0)
    assert not any("dropped" in str(line) for line in header["HISTORY"])


def test_alternate_wcs_of_a_dropped_layout_is_not_left_describing_the_wrong_axes(tmp_path):
    src, _ = _cube4(tmp_path, "stokes_third")
    with fits.open(src, mode="update") as hdul:
        for i, c in enumerate(LAYOUTS["stokes_third"], start=1):
            hdul[0].header[f"CTYPE{i}A"] = c
            hdul[0].header[f"CRVAL{i}A"] = 1.0
        hdul[0].header["WCSAXESA"] = 4
    out = tmp_path / "crop.fits"
    worker_cube_save_subregion(str(src), str(out), 2, 9, 1, 6, 1, 5)
    _, header = _assert_consistent(out, (5, 6, 8))
    assert not [k for k in header if k.endswith("A") and k.startswith(("CTYPE", "CRVAL", "WCSAXES"))]


def test_channel_map_omits_the_spectral_value_when_the_spectral_axis_is_not_the_one_sliced(tmp_path):
    # RA, DEC, STOKES (3 planes), FREQ (2 planes): the reader keeps RA, DEC and
    # STOKES as the cube and fixes FREQ at plane 0, so channel 1 is a STOKES plane.
    data = np.zeros((2, 3, NY, NX), dtype=np.float32)
    hdr = fits.Header()
    for i, c in enumerate(("RA---SIN", "DEC--SIN", "STOKES", "FREQ"), start=1):
        _, crval, cdelt, crpix, _ = AXES[c]
        hdr[f"CTYPE{i}"], hdr[f"CRVAL{i}"], hdr[f"CDELT{i}"], hdr[f"CRPIX{i}"] = c, crval, cdelt, crpix
    src = tmp_path / "pol.fits"
    fits.PrimaryHDU(data, header=hdr).writeto(src)
    out = tmp_path / "chan.fits"
    worker_cube_save_channel_2d(str(src), str(out), 1)
    with fits.open(out) as hdul:
        assert "SPECVAL" not in hdul[0].header
        assert WCS(hdul[0].header).naxis == 2
