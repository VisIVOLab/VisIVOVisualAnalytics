"""A simulation's field takes the structure rule as its default 3-D threshold,
never the noise rule, in the desktop's preview and in a render session, and a
radio cube is left to the noise rule (the cube window's default view)."""
from __future__ import annotations

import numpy as np
import pytest
from astropy.io import fits

from app.compute import worker_cube_preview
from app.noise_threshold import noise_threshold, structure_threshold
from app.physical_units import is_simulation_path
from app.volume_source import vbt_field_ref
from tests.test_vr_simulation import _write_vbt


def _jet_velocity(shape=(24, 40, 40), seed=31) -> np.ndarray:
    """A signed velocity component, symmetric and centred: the noise rule reads
    it as noise (see test_noise_threshold)."""
    rng = np.random.default_rng(seed)
    v = 1e-4 * rng.standard_normal(shape)
    jet = rng.random(shape) < 0.03
    v[jet] = rng.normal(0.0, 0.03, int(jet.sum()))
    return v.astype(np.float32)


@pytest.fixture
def velocity_vbt(tmp_path):
    v = _jet_velocity()
    return _write_vbt(tmp_path, [v], names=("vx",)), v


def test_the_preview_of_a_simulation_field_takes_the_structure_rule(velocity_vbt):
    data, v = velocity_vbt
    assert noise_threshold(v, v.size) is not None            # it passes for noise
    answer = worker_cube_preview(vbt_field_ref(data, 0), 1)
    assert answer["default_threshold"] == pytest.approx(structure_threshold(v), rel=1e-6)
    assert answer["default_threshold"] != pytest.approx(noise_threshold(v, v.size), rel=1e-2)


def test_the_preview_of_a_cube_that_is_not_a_simulation_keeps_the_noise_rule(tmp_path):
    rng = np.random.default_rng(32)
    cube = rng.standard_normal((16, 48, 48)).astype(np.float32)
    path = tmp_path / "sky.fits"
    hdu = fits.PrimaryHDU(cube)
    for i, (ctype, unit) in enumerate([("RA---SIN", "deg"), ("DEC--SIN", "deg"), ("VRAD", "m/s")], 1):
        hdu.header[f"CTYPE{i}"] = ctype
        hdu.header[f"CDELT{i}"] = 1.0 / 3600 if i < 3 else 1000.0
        hdu.header[f"CRPIX{i}"] = 1.0
        hdu.header[f"CRVAL{i}"] = 0.0
    hdu.writeto(path)
    answer = worker_cube_preview(str(path), 1)
    assert answer["default_threshold"] == pytest.approx(noise_threshold(cube, cube.size), rel=0.05)


def test_the_simulation_question_is_one_for_every_reader(tmp_path, velocity_vbt):
    data, _ = velocity_vbt
    assert is_simulation_path(vbt_field_ref(data, 0))         # a field reference
    xyz = tmp_path / "xyz.fits"
    hdu = fits.PrimaryHDU(np.zeros((4, 4, 4), np.float32))
    for i, name in enumerate(("X", "Y", "Z"), 1):
        hdu.header[f"CTYPE{i}"] = name
    hdu.writeto(xyz)
    assert is_simulation_path(str(xyz))                         # a FITS cube of X, Y, Z
    sky = tmp_path / "sky.fits"
    hdu = fits.PrimaryHDU(np.zeros((4, 4, 4), np.float32))
    for i, name in enumerate(("RA---SIN", "DEC--SIN", "VRAD"), 1):
        hdu.header[f"CTYPE{i}"] = name
    hdu.writeto(sky)
    assert not is_simulation_path(str(sky))
    assert not is_simulation_path(str(tmp_path / "missing.fits"))


def test_a_render_session_knows_a_simulation_and_keeps_it(velocity_vbt):
    from app.render_session import RenderSession
    data, _ = velocity_vbt
    sess = RenderSession.__new__(RenderSession)
    sess.dataset_path = vbt_field_ref(data, 0)
    sess._simulation = None
    assert sess._is_simulation() is True
    sess.dataset_path = "/nowhere.fits"                         # read once, as the spectral axis is
    assert sess._is_simulation() is True


def test_a_render_session_of_a_simulation_starts_from_the_structure_rule():
    from tests.test_render_levels import _streaming_session
    v = _jet_velocity(shape=(32, 64, 64))
    sess = _streaming_session(v)
    sess._simulation = True
    try:
        sess._cube_reader.events = [{"event": "complete", "vmin": float(v.min()),
                                     "vmax": float(v.max())}]
        sess._poll_cube_chunks()
        threshold = sess.levels()["threshold"]
    finally:
        sess._cube_reader = None
        sess._executor.shutdown(wait=False)
    assert threshold == pytest.approx(structure_threshold(v), rel=0.02)
    assert threshold != pytest.approx(noise_threshold(v, v.size), rel=1e-2)


def test_a_singleton_axis_ahead_of_x_y_z_does_not_hide_a_simulation(tmp_path):
    # The cube is read along its active axes: the singleton STOKES axis is not one.
    path = tmp_path / "stokes_xyz.fits"
    hdu = fits.PrimaryHDU(np.ones((6, 6, 6, 1), np.float32))
    for i, name in enumerate(("STOKES", "X", "Y", "Z"), 1):
        hdu.header[f"CTYPE{i}"] = name
    hdu.writeto(path)
    assert is_simulation_path(str(path))
