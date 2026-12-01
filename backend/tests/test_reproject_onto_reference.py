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
