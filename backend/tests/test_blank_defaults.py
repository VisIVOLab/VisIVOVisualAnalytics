"""Blank voxels stay out of the default threshold, colour range and line mask of
a render session on every load path, so Remote opens with the numbers of the
local preview (issue #1043). Synthetic cubes only."""
import time

import numpy as np
import pytest
from astropy.io import fits

from app.compute import worker_cube_preview

vtk = pytest.importorskip("vtk")

SHAPE = (48, 96, 96)


def _blanked_cube() -> np.ndarray:
    """Noise above zero and a faint line, with blanked sky edges (an HI cube's
    mosaic border) and an infinite voxel."""
    rng = np.random.default_rng(1043)
    cube = rng.normal(5.0, 1.0, SHAPE).astype(np.float32)
    z, y, x = np.indices(SHAPE)
    cube += (3.0 * np.exp(-0.5 * (((z - 24) / 5) ** 2 + ((y - 48) / 9) ** 2
                                  + ((x - 48) / 9) ** 2))).astype(np.float32)
    edge = 14
    cube[:, :edge] = cube[:, -edge:] = np.nan
    cube[:, :, :edge] = cube[:, :, -edge:] = np.nan
    cube[0, 48, 48] = np.inf
    return cube


def _write(tmp_path, cube) -> str:
    header = fits.Header()
    for axis, ctype in enumerate(("RA---SIN", "DEC--SIN", "VRAD"), start=1):
        header[f"CTYPE{axis}"] = ctype
        header[f"CRPIX{axis}"], header[f"CRVAL{axis}"] = 1.0, 0.0
        header[f"CDELT{axis}"] = 1.0 if axis == 3 else 1e-3
    path = tmp_path / "blanked.fits"
    fits.writeto(path, cube, header)
    return str(path)


def _wait_for(condition):
    end = time.time() + 60
    while not condition() and time.time() < end:
        time.sleep(0.02)
    assert condition()


def _assert_opens_as_the_preview(sess, path, cube):
    preview = worker_cube_preview(path, 1, None)
    mask, local = sess.levels()["default_mask"], preview["default_mask"]
    assert local is not None and mask is not None
    levels = sess.levels()
    finite = cube[np.isfinite(cube)]
    assert levels["data_min"] == pytest.approx(float(finite.min()))
    assert levels["data_max"] == pytest.approx(float(finite.max()))
    assert levels["threshold"] == pytest.approx(preview["default_threshold"], rel=1e-6)
    assert levels["default_range"] == (None if preview["default_range"] is None else
                                       pytest.approx(preview["default_range"], rel=1e-6))
    assert mask["voxels"] == local["voxels"]
    for key in ("threshold", "range", "plain_threshold"):
        assert mask[key] == pytest.approx(local[key], rel=1e-6), key
    assert sess._slice_vmin == pytest.approx(float(np.percentile(finite, 1.0)), rel=1e-6)
    assert sess._slice_vmax == pytest.approx(float(np.percentile(finite, 99.0)), rel=1e-6)


class _Window:
    """The offscreen window, without a GPU: the load path up to the first frame."""

    def __getattr__(self, name):
        return lambda *a: ""


def test_an_in_core_session_leaves_the_blanks_out(tmp_path, monkeypatch):
    from app.render_session import RenderSession, _window
    monkeypatch.setattr(_window, "new_offscreen_window", lambda kind: _Window())
    cube = _blanked_cube()
    path = _write(tmp_path, cube)
    sess = RenderSession("feedc0de", path)
    try:
        sess._init_on_thread()
        _assert_opens_as_the_preview(sess, path, cube)
        # What is drawn still has no blanks: they take the cube's minimum.
        assert np.isfinite(sess._cube_np).all()
        assert (sess._cube_np[~np.isfinite(cube)] == sess._vmin).all()
    finally:
        sess._executor.shutdown(wait=False)


def test_a_streamed_session_leaves_the_blanks_out(tmp_path):
    from app.cube_reader import CubeReader
    from tests.test_render_levels import _streaming_session
    cube = _blanked_cube()
    path = _write(tmp_path, cube)
    reader = CubeReader(path, shape=SHAPE, chunk_size_z=12)
    sess = _streaming_session(reader.cube)
    sess.dataset_path = path
    sess._cube_reader = reader
    try:
        reader.start()

        def loaded():
            sess._poll_cube_chunks()
            return sess._cube_complete

        _wait_for(loaded)
        _wait_for(lambda: not sess._line_mask_pending)
        _assert_opens_as_the_preview(sess, path, cube)
        # The shared cube the renderer draws holds 0 where the file is blank.
        assert (reader.cube[~np.isfinite(cube)] == 0.0).all()
    finally:
        sess._cube_reader = None
        sess._executor.shutdown(wait=False)
        sess._cube_np = None
        reader.cube = None
        reader.close()


def test_infinite_blanks_count_as_nan_ones():
    from app.line_mask import default_line_mask
    from app.noise_threshold import array_pieces, structured_defaults
    cube = _blanked_cube()
    holes = np.random.default_rng(7).choice(cube.size, 1500, replace=False)
    cube.ravel()[holes] = np.inf
    blank = np.where(np.isfinite(cube), cube, np.nan).astype(np.float32)
    sample = cube[np.isfinite(cube)]
    assert (structured_defaults(sample, array_pieces(cube), cube.size)
            == structured_defaults(sample, array_pieces(blank), cube.size))
    a, b = default_line_mask(cube), default_line_mask(blank)
    assert (a.voxels, a.low, a.high) == (b.voxels, b.low, b.high)


def test_an_all_blank_cube_still_opens(tmp_path, monkeypatch):
    from app.render_session import RenderSession, _window
    monkeypatch.setattr(_window, "new_offscreen_window", lambda kind: _Window())
    path = _write(tmp_path, np.full((8, 16, 16), np.nan, dtype=np.float32))
    sess = RenderSession("feedc0de", path)
    try:
        sess._init_on_thread()
        assert (sess._vmin, sess._vmax, sess._slice_vmin, sess._slice_vmax) == (0.0, 0.0, 0.0, 0.0)
        assert sess.levels()["default_mask"] is None
    finally:
        sess._executor.shutdown(wait=False)


def test_blank_first_chunks_do_not_reveal_a_placeholder_range(tmp_path):
    from app.cube_reader import CubeReader
    from tests.test_render_levels import _streaming_session
    cube = np.full((8, 8, 8), np.nan, dtype=np.float32)
    cube[6:] = 5.0
    cube[7] = 9.0
    path = tmp_path / "late.fits"
    fits.writeto(path, cube)
    reader = CubeReader(str(path), shape=cube.shape, chunk_size_z=2)
    try:
        reader.start()
        events: list = []

        def done():
            events.extend(reader.poll_progress())
            return any(e["event"] == "complete" for e in events)

        _wait_for(done)
    finally:
        reader.cube = None
        reader.close()
    chunks = [e for e in events if e["event"] == "chunk"]
    assert [(e["vmin"], e["vmax"]) for e in chunks] == [(0.0, 0.0)] * 3 + [(5.0, 9.0)]
    sess = _streaming_session(np.zeros(cube.shape, dtype=np.float32))
    sess._vmin, sess._vmax = 0.0, 1.0          # the placeholder of the load path
    try:
        sess._cube_reader.events = chunks[:1]  # a quarter, all blank
        sess._poll_cube_chunks()
        assert not sess._volume_revealed
        sess._cube_reader.events = chunks[1:]
        sess._poll_cube_chunks()
        assert (sess._vmin, sess._vmax) == (5.0, 9.0)
    finally:
        sess._cube_reader = None
        sess._executor.shutdown(wait=False)


def test_the_reader_keeps_a_measured_negative_zero_apart_from_a_blank(tmp_path):
    from app.cube_reader import CubeReader, restore_blanks
    cube = np.full((4, 4, 4), np.nan, dtype=np.float32)
    cube[1, 1] = (-0.0, 0.0, 2.0, 3.0)
    path = tmp_path / "zeros.fits"
    fits.writeto(path, cube)
    reader = CubeReader(str(path), shape=cube.shape)
    try:
        reader.start()
        events: list = []

        def done():
            events.extend(reader.poll_progress())
            return any(e["event"] == "complete" for e in events)

        _wait_for(done)
        last = [e for e in events if e["event"] == "complete"][0]
        assert (last["vmin"], last["vmax"]) == (0.0, 3.0)
        got = restore_blanks(reader.cube.copy())
        assert np.array_equal(got, cube, equal_nan=True)
    finally:
        reader.cube = None
        reader.close()
