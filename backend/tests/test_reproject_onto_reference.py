"""A 2-D map reprojected onto a cube's sky grid (issue #584).

The viewer lays an external map (a continuum image, another band) over the
cube's moment maps and draws regions on it as on a moment map, which holds only
if the map has the cube's shape and a pixel (x, y) of it is the sky of the
cube's pixel (x, y). These tests pin that, for a TAN source on a Galactic CAR
cube (the frame the app's own WCS is wrong for), and the route that does it.
"""
from __future__ import annotations

import os
import tempfile
import unittest

import numpy as np
import pytest
from astropy.io import fits
from astropy.wcs import WCS

_TEST_TOKEN = "test-token-visivo-12345"

pytestmark = pytest.mark.skipif(
    not __import__("importlib").util.find_spec("reproject"),
    reason="reproject not installed",
)


def _cube(path: str, nx: int = 40, ny: int = 30, nchan: int = 4) -> None:
    """A Galactic CAR cube (like a Hi-GAL / CHIMPS cutout), RA-free."""
    data = np.zeros((nchan, ny, nx), dtype=np.float32)
    h = fits.Header()
    h["CTYPE1"] = "GLON-CAR"; h["CRPIX1"] = 20.5; h["CRVAL1"] = 30.0
    h["CDELT1"] = -2.0e-3;    h["CUNIT1"] = "deg"
    h["CTYPE2"] = "GLAT-CAR"; h["CRPIX2"] = 15.5; h["CRVAL2"] = 0.0
    h["CDELT2"] = 2.0e-3;     h["CUNIT2"] = "deg"
    h["CTYPE3"] = "VRAD";     h["CRPIX3"] = 1.0;  h["CRVAL3"] = 0.0
    h["CDELT3"] = 1000.0;     h["CUNIT3"] = "m/s"
    fits.PrimaryHDU(data, header=h).writeto(path, overwrite=True)


def _blob_map(path: str, cube_path: str, glon: float, glat: float) -> tuple[float, float]:
    """A TAN-projected, finer-grid image of a Gaussian at (glon, glat); returns
    the blob's pixel in its own grid."""
    nx = ny = 200
    h = fits.Header()
    h["CTYPE1"] = "GLON-TAN"; h["CRPIX1"] = 100.5; h["CRVAL1"] = 30.0
    h["CDELT1"] = -5.0e-4;    h["CUNIT1"] = "deg"
    h["CTYPE2"] = "GLAT-TAN"; h["CRPIX2"] = 100.5; h["CRVAL2"] = 0.0
    h["CDELT2"] = 5.0e-4;     h["CUNIT2"] = "deg"
    h["BUNIT"] = "Jy/beam"
    wcs = WCS(h)
    bx, by = wcs.all_world2pix(glon, glat, 0)
    yy, xx = np.mgrid[0:ny, 0:nx]
    data = np.exp(-((xx - bx) ** 2 + (yy - by) ** 2) / (2 * 4.0 ** 2)).astype(np.float32)
    fits.PrimaryHDU(data, header=h).writeto(path, overwrite=True)
    return float(bx), float(by)


class TestReferenceGrid:
    def test_a_cube_gives_its_sky_plane_as_a_clean_2d_target(self, tmp_path):
        from app.compute import reference_celestial_grid
        cube = str(tmp_path / "cube.fits")
        _cube(cube, nx=40, ny=30)
        header, shape = reference_celestial_grid(cube)
        assert shape == [30, 40]                       # (ny, nx)
        assert header["CTYPE1"] == "GLON-CAR"
        assert "CTYPE3" not in header                  # no spectral axis claimed
        assert header["WCSAXES"] == 2

    def test_a_dataset_without_sky_is_refused(self, tmp_path):
        from app.compute import reference_celestial_grid
        path = str(tmp_path / "plain.fits")
        fits.PrimaryHDU(np.zeros((8, 8), np.float32)).writeto(path)
        with pytest.raises(ValueError):
            reference_celestial_grid(path)


class TestOntoTheCubeGrid:
    def test_a_source_lands_on_the_cube_pixel_its_sky_position_names(self, tmp_path):
        from app.compute import reference_celestial_grid, worker_reproject
        cube = str(tmp_path / "cube.fits")
        _cube(cube)
        # A position well inside the cube's field, off its centre.
        glon, glat = 30.012, 0.009
        mapfile = str(tmp_path / "continuum.fits")
        _blob_map(mapfile, cube, glon, glat)
        expected_x, expected_y = WCS(fits.getheader(cube)).celestial.all_world2pix(
            glon, glat, 0)

        header, shape = reference_celestial_grid(cube)
        out = str(tmp_path / "onto.fits")
        result = worker_reproject(mapfile, out, header, shape, 3)   # flux-conserving
        with fits.open(out) as hdul:
            img = hdul[0].data
        assert img.shape == (30, 40) == (result["height"], result["width"])
        py, px = np.unravel_index(np.nanargmax(img), img.shape)
        assert abs(px - expected_x) <= 1.0 and abs(py - expected_y) <= 1.0
        assert result["bunit"] == "Jy/beam"
        assert 0.0 < result["finite_fraction"] <= 1.0

    def test_a_map_of_other_sky_covers_nothing(self, tmp_path):
        from app.compute import reference_celestial_grid, worker_reproject
        cube = str(tmp_path / "cube.fits")
        _cube(cube)
        far = str(tmp_path / "far.fits")
        h = fits.Header()
        h["CTYPE1"] = "GLON-TAN"; h["CRPIX1"] = 10.5; h["CRVAL1"] = 200.0
        h["CDELT1"] = -1e-3;      h["CUNIT1"] = "deg"
        h["CTYPE2"] = "GLAT-TAN"; h["CRPIX2"] = 10.5; h["CRVAL2"] = 0.0
        h["CDELT2"] = 1e-3;       h["CUNIT2"] = "deg"
        fits.PrimaryHDU(np.ones((20, 20), np.float32), header=h).writeto(far)
        header, shape = reference_celestial_grid(cube)
        result = worker_reproject(far, str(tmp_path / "far_out.fits"), header, shape, 1)
        assert result["finite_fraction"] == 0.0


class TestRoute(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        os.environ.setdefault("VISIVO_TOKEN", _TEST_TOKEN)
        from fastapi.testclient import TestClient
        from app.main import app
        cls.client = TestClient(app, raise_server_exceptions=True)
        cls.auth = {"X-Visivo-Token": _TEST_TOKEN}

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.cube = os.path.join(self.tmp.name, "cube.fits")
        self.map = os.path.join(self.tmp.name, "map.fits")
        _cube(self.cube)
        _blob_map(self.map, self.cube, 30.0, 0.0)

    def _open(self, path: str, session: str = "") -> tuple[str, str]:
        headers = dict(self.auth)
        if session:
            headers["X-Visivo-Session"] = session
        r = self.client.post("/v1/datasets/open", json={"path": path}, headers=headers)
        self.assertEqual(r.status_code, 200, r.text)
        d = r.json()
        return d["dataset_id"], d.get("session_id", session)

    def test_reference_dataset_id_reprojects_onto_the_cube(self):
        cube_id, session = self._open(self.cube)
        map_id, _ = self._open(self.map, session)
        headers = {**self.auth, "X-Visivo-Session": session}
        r = self.client.post(f"/v1/astrometry/reproject/{map_id}",
                             json={"reference_dataset_id": cube_id, "order": 1},
                             headers=headers)
        self.assertEqual(r.status_code, 200, r.text)
        d = r.json()
        self.assertTrue(d["valid"])
        self.assertEqual((d["width"], d["height"]), (40, 30))
        self.assertGreater(d["finite_fraction"], 0.5)
        self.assertEqual(d["bunit"], "Jy/beam")
        self.assertTrue(d["new_dataset_id"])

    def test_without_a_target_the_route_says_so(self):
        _, session = self._open(self.cube)
        map_id, _ = self._open(self.map, session)
        r = self.client.post(f"/v1/astrometry/reproject/{map_id}", json={},
                             headers={**self.auth, "X-Visivo-Session": session})
        self.assertEqual(r.status_code, 422, r.text)


# ── Non-standard unit spellings (WALLABY: CUNIT1/2 = 'DEGREE') ────────────────
#
# WCSLIB refuses 'DEGREE' as written once the WCS is built with an explicit
# ``naxis`` (what the reference grid needs), so the route answered 422 although
# the file opens as a cube: the cube viewer builds its WCS from the dataset's
# repaired header. The grid and the reprojection must use that same header.

_SPELLINGS = ["DEGREE", "DEGREES", "deg ", "Deg", "DEG", "degrees"]


def _sin_cube(path: str, cunit: str) -> None:
    """A WALLABY-like RA/Dec SIN cube with a VOPT axis and the given CUNIT1/2."""
    h = fits.Header()
    h["CTYPE1"] = "RA---SIN"; h["CRPIX1"] = 20.5; h["CRVAL1"] = 150.0
    h["CDELT1"] = -1.0e-3;    h["CUNIT1"] = cunit
    h["CTYPE2"] = "DEC--SIN"; h["CRPIX2"] = 15.5; h["CRVAL2"] = 2.0
    h["CDELT2"] = 1.0e-3;     h["CUNIT2"] = cunit
    h["CTYPE3"] = "VOPT";     h["CRPIX3"] = 1.0;  h["CRVAL3"] = 1.0e6
    h["CDELT3"] = -5000.0;    h["CUNIT3"] = "m/s"
    h["BUNIT"] = "Jy/beam"
    fits.PrimaryHDU(np.zeros((4, 30, 40), np.float32), header=h).writeto(path, overwrite=True)


def _sin_map(path: str, cunit: str) -> None:
    h = fits.Header()
    h["CTYPE1"] = "RA---SIN"; h["CRPIX1"] = 50.5; h["CRVAL1"] = 150.0
    h["CDELT1"] = -5.0e-4;    h["CUNIT1"] = cunit
    h["CTYPE2"] = "DEC--SIN"; h["CRPIX2"] = 50.5; h["CRVAL2"] = 2.0
    h["CDELT2"] = 5.0e-4;     h["CUNIT2"] = cunit
    h["BUNIT"] = "Jy/beam"
    fits.PrimaryHDU(np.ones((100, 100), np.float32), header=h).writeto(path, overwrite=True)


class TestUnitSpellings:
    @pytest.mark.parametrize("cunit", _SPELLINGS)
    def test_reference_grid_of_a_cube_with_a_nonstandard_angular_unit(self, tmp_path, cunit):
        from app.compute import reference_celestial_grid
        cube = str(tmp_path / "cube.fits")
        _sin_cube(cube, cunit)
        header, shape = reference_celestial_grid(cube)
        assert shape == [30, 40]
        assert header["CTYPE1"] == "RA---SIN" and header["WCSAXES"] == 2
        assert abs(header["CDELT1"]) == pytest.approx(1.0e-3)

    @pytest.mark.parametrize("cunit", _SPELLINGS)
    def test_map_and_cube_both_spelled_oddly_reproject(self, tmp_path, cunit):
        from app.compute import reference_celestial_grid, worker_reproject
        cube, mapfile = str(tmp_path / "cube.fits"), str(tmp_path / "map.fits")
        _sin_cube(cube, cunit)
        _sin_map(mapfile, cunit)
        header, shape = reference_celestial_grid(cube)
        result = worker_reproject(mapfile, str(tmp_path / "out.fits"), header, shape, 1)
        assert (result["height"], result["width"]) == (30, 40)
        assert result["finite_fraction"] > 0.9          # same sky: fully covered
        assert result["bunit"] == "Jy/beam"

    def test_an_arcsecond_cube_is_read_in_arcseconds(self, tmp_path):
        # 'ARCSEC' is repaired together with the numbers it scales (issue #710):
        # the reference grid and geometry_metadata() agree on the pixel scale.
        from app.compute import reference_celestial_grid
        cube = str(tmp_path / "cube.fits")
        _sin_cube(cube, "ARCSEC")
        header, _ = reference_celestial_grid(cube)
        assert abs(header["CDELT1"]) == pytest.approx(1.0e-3 / 3600.0)
        assert header["CRVAL1"] == pytest.approx(150.0 / 3600.0)

    def test_the_cube_viewer_and_the_reference_grid_agree_on_the_wcs(self, tmp_path):
        from app.compute import reference_celestial_grid
        from app.fits_dataset import ScientificFitsDataset
        cube = str(tmp_path / "cube.fits")
        _sin_cube(cube, "DEGREE")
        ds = ScientificFitsDataset(cube)
        assert ds.wcs is not None and ds.wcs_status == "sanitized"
        header, _ = reference_celestial_grid(cube)
        assert header["CRVAL1"] == pytest.approx(float(ds.wcs.wcs.crval[0]))


class TestRouteWithNonstandardUnits(TestRoute):
    """The 422 of the real app: a 'DEGREE' cube as the reference of an added map."""

    def setUp(self):
        super().setUp()
        _sin_cube(self.cube, "DEGREE")
        _sin_map(self.map, "DEGREES")

    def test_reference_dataset_id_reprojects_onto_the_cube(self):
        cube_id, session = self._open(self.cube)
        map_id, _ = self._open(self.map, session)
        r = self.client.post(f"/v1/astrometry/reproject/{map_id}",
                             json={"reference_dataset_id": cube_id, "order": 3},
                             headers={**self.auth, "X-Visivo-Session": session})
        self.assertEqual(r.status_code, 200, r.text)
        d = r.json()
        self.assertEqual((d["width"], d["height"]), (40, 30))
        self.assertGreater(d["finite_fraction"], 0.9)


# ── Blank pixels do not spread, a cube is not a map (issue #743) ──────────────

def _masked_map(path: str, ragged: float = 0.15, seed: int = 3) -> np.ndarray:
    """A finer TAN map of ones, blank outside a disc and at random inside it (a
    masked moment map is ragged like this). Returns the validity of its pixels."""
    nx = ny = 200
    h = fits.Header()
    h["CTYPE1"] = "GLON-TAN"; h["CRPIX1"] = 100.5; h["CRVAL1"] = 30.0
    h["CDELT1"] = -5.0e-4;    h["CUNIT1"] = "deg"
    h["CTYPE2"] = "GLAT-TAN"; h["CRPIX2"] = 100.5; h["CRVAL2"] = 0.0
    h["CDELT2"] = 5.0e-4;     h["CUNIT2"] = "deg"
    h["BUNIT"] = "Jy/beam"
    yy, xx = np.mgrid[0:ny, 0:nx]
    disc = (xx - 99.5) ** 2 + (yy - 99.5) ** 2 < 70.0 ** 2
    data = np.ones((ny, nx), np.float32)
    data[~disc] = np.nan
    data[np.random.default_rng(seed).random((ny, nx)) < ragged] = np.nan
    fits.PrimaryHDU(data, header=h).writeto(path, overwrite=True)
    return np.isfinite(data)


class TestBlankPixelsDoNotSpread:
    @pytest.mark.parametrize("order", [1, 3])
    def test_a_ragged_mask_keeps_its_valid_pixels(self, tmp_path, order):
        from app.compute import reference_celestial_grid, worker_reproject
        cube = str(tmp_path / "cube.fits")
        _cube(cube, nx=80, ny=60)
        mapfile = str(tmp_path / "masked.fits")
        _masked_map(mapfile)
        header, shape = reference_celestial_grid(cube)

        # The unmasked twin of the map (no blank pixels to account for).
        full = str(tmp_path / "full.fits")
        _blob_map(full, cube, 30.0, 0.0)   # same grid as the masked map
        with fits.open(full, mode="update") as hdul:
            hdul[0].data[:] = 1.0
        ref = worker_reproject(full, str(tmp_path / "full_out.fits"), header, shape, order)
        out = str(tmp_path / "out.fits")
        result = worker_reproject(mapfile, out, header, shape, order)
        with fits.open(out) as hdul:
            img = hdul[0].data

        # Every valid pixel is the mean of valid ones: a map of ones stays ones.
        assert np.nanmin(img) == pytest.approx(1.0, abs=1e-4)
        assert np.nanmax(img) == pytest.approx(1.0, abs=1e-4)
        # It covers the disc (about pi 70^2 source pixels), not a sliver of it:
        # plain NaN propagation left well under half of those pixels.
        disc_pixels_in_out = np.isfinite(img).sum()
        expected = np.pi * (70.0 * 5.0e-4) ** 2 / (2.0e-3) ** 2   # disc area / cube pixel area
        assert disc_pixels_in_out > 0.85 * expected
        # and it does not grow past the disc.
        assert disc_pixels_in_out < 1.1 * expected
        assert result["blank_fraction"] > 0.4          # the disc's outside + the ragged holes
        assert "blank" in result["blank_note"]
        assert ref["blank_fraction"] == 0.0

    def test_plain_reprojection_would_have_eroded_it(self, tmp_path):
        # The behaviour this replaces, kept as the reason for the change.
        from reproject import reproject_interp
        mapfile = str(tmp_path / "masked.fits")
        valid = _masked_map(mapfile)
        with fits.open(mapfile) as hdul:
            data, wcs = hdul[0].data, WCS(hdul[0].header)
        target = WCS(fits.getheader(str(tmp_path / "masked.fits")))
        target.wcs.cdelt = [c * 4 for c in target.wcs.cdelt]
        target.wcs.crpix = [51.0, 51.0]
        out, _ = reproject_interp((data, wcs), target, shape_out=(50, 50), order=1)
        plain = np.isfinite(out).sum()
        from app.compute.astrometry import _reproject_blank_aware
        aware, frac, _ = _reproject_blank_aware(reproject_interp, data, wcs, target, (50, 50),
                                             order=1)
        assert np.isfinite(aware).sum() > 1.5 * plain
        assert frac == pytest.approx(1.0 - valid.mean())

    def test_a_map_with_no_blank_pixels_is_reprojected_as_before(self, tmp_path):
        from app.compute import reference_celestial_grid, worker_reproject
        cube = str(tmp_path / "cube.fits")
        _cube(cube)
        mapfile = str(tmp_path / "continuum.fits")
        _blob_map(mapfile, cube, 30.012, 0.009)
        header, shape = reference_celestial_grid(cube)
        result = worker_reproject(mapfile, str(tmp_path / "o.fits"), header, shape, 1)
        assert result["blank_fraction"] == 0.0
        assert result["blank_note"].startswith("The source has no blank pixels")

    def test_a_map_wholly_blank_over_the_field_covers_nothing(self, tmp_path):
        from app.compute import reference_celestial_grid, worker_reproject
        cube = str(tmp_path / "cube.fits")
        _cube(cube)
        mapfile = str(tmp_path / "blank.fits")
        _masked_map(mapfile, ragged=1.0)
        header, shape = reference_celestial_grid(cube)
        result = worker_reproject(mapfile, str(tmp_path / "o.fits"), header, shape, 1)
        assert result["finite_fraction"] == 0.0


class TestSourcePlanes:
    def test_an_image_has_one_plane_and_a_cube_says_how_many(self, tmp_path):
        from app.compute import reference_celestial_grid, worker_reproject
        cube = str(tmp_path / "cube.fits")
        _cube(cube)
        header, shape = reference_celestial_grid(cube)
        mapfile = str(tmp_path / "continuum.fits")
        _blob_map(mapfile, cube, 30.0, 0.0)
        assert worker_reproject(mapfile, str(tmp_path / "a.fits"), header, shape, 1
                                )["source_planes"] == 1
        # A cube as the source: the first plane is used and the answer says there are 4.
        assert worker_reproject(cube, str(tmp_path / "b.fits"), header, shape, 1
                                )["source_planes"] == 4


class TestBlankAwareKernelIsNonNegative:
    """A spline kernel has negative weights: the interpolated validity mask
    rings and the ratio is no mean of valid pixels (found in review)."""

    @staticmethod
    def _wcs(shift_x: float = 0.0) -> WCS:
        w = WCS(naxis=2)
        w.wcs.ctype = ["GLON-TAN", "GLAT-TAN"]
        w.wcs.crval = [30.0, 0.0]
        w.wcs.cdelt = [-1.0e-3, 1.0e-3]
        w.wcs.crpix = [4.5 + shift_x, 4.5]
        w.wcs.cunit = ["deg", "deg"]
        return w

    @pytest.mark.parametrize("order", [0, 1, 2, 3])
    def test_no_negative_output_from_non_negative_valid_inputs(self, order):
        from reproject import reproject_interp
        from app.compute.astrometry import _reproject_blank_aware
        data = np.zeros((8, 8), np.float32)
        data[:, 0] = np.nan
        data[:, 1] = 1.0
        out, frac, changed = _reproject_blank_aware(
            reproject_interp, data, self._wcs(), self._wcs(shift_x=0.5), (8, 8), order=order)
        assert np.nanmin(out) >= -1e-6
        assert np.nanmax(out) <= 1.0 + 1e-6
        assert frac == pytest.approx(8 / 64)
        assert changed == (order > 1)

    def test_the_half_weight_rule_holds_at_the_edge_of_the_valid_area(self):
        from reproject import reproject_interp
        from app.compute.astrometry import _reproject_blank_aware
        data = np.ones((8, 8), np.float32)
        data[:, :4] = np.nan
        out, _, _ = _reproject_blank_aware(
            reproject_interp, data, self._wcs(), self._wcs(), (8, 8), order=1)
        # Same grid: valid pixels stay, blank ones stay blank.
        assert np.isfinite(out[:, 4:]).all() and not np.isfinite(out[:, :3]).any()
        assert np.nanmax(np.abs(out[np.isfinite(out)] - 1.0)) < 1e-5

    def test_the_note_says_when_the_kernel_was_replaced(self):
        from app.compute.astrometry import blank_pixel_note
        assert "bilinear" in blank_pixel_note(0.2, True)
        assert "bilinear" not in blank_pixel_note(0.2, False)
