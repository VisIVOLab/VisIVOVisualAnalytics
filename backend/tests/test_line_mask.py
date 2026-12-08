"""The default mask of a spectral-line cube's 3-D view (issue #755):
smooth + clip + link, on synthetic cubes only."""
import base64
import struct
import zlib

import numpy as np
import pytest

from app.line_mask import MIN_CHANNELS, default_line_mask, link, pixel_noise
from tests.test_noise_structure import _cube, _write

NEAR_LINE = (slice(26, 55), slice(54, 107), slice(54, 107))      # around _cube's line blob


def _in_line(mask):
    box = np.zeros(mask.shape, bool)
    box[NEAR_LINE] = True
    return int((mask & box).sum()), int((mask & ~box).sum())


def test_a_faint_line_under_heavy_spikes_is_the_mask_and_the_spikes_are_not():
    # Isolated spikes of 5-60 sigma and a line whose peak is 2 sigma per channel.
    cube = _cube(spikes=9000, spike_lo=5.0, spike_hi=60.0, line=2.0, big=40)
    found = default_line_mask(cube)
    assert found is not None
    inside, outside = _in_line(found.mask)
    assert inside > 800 and outside == 0
    # The colour range is the line's (a few sigma), not the spikes'.
    assert found.low < 0.5 and 2.0 < found.high < 8.0 < 0.2 * float(cube.max())
    # A plain threshold has to be well above the line to keep the spikes out.
    assert found.threshold == pytest.approx(found.median)


def test_heavy_tailed_noise_alone_gives_no_mask():
    rng = np.random.default_rng(7)
    cube = rng.standard_t(3, (80, 160, 160)).astype(np.float32)
    assert default_line_mask(cube) is None


def test_gaussian_noise_gives_no_mask_and_no_crash():
    assert default_line_mask(_cube(seed=3)) is None
    assert default_line_mask(_cube(seed=4, spikes=5000, spike_lo=5.0, spike_hi=40.0)) is None


def test_a_compact_bright_source_is_kept():
    cube = _cube(source=200.0)
    found = default_line_mask(cube)
    assert found is not None
    z, y, x = np.nonzero(found.mask)
    assert found.voxels > 100
    assert (abs(z - 20) < 8).all() and (abs(y - 40) < 8).all() and (abs(x - 40) < 8).all()
    assert found.high > 50.0           # the source's own height is the range's top


def test_a_strong_line_is_all_in_the_mask_and_more():
    # Gaussian HI-like emission well above the noise: every voxel a plain
    # threshold keeps is in the mask, which reaches further out to the faint wings.
    from app.noise_threshold import default_threshold, stride_for
    cube = _cube(line=9.0)
    found = default_line_mask(cube)
    t = default_threshold(cube[::stride_for(cube.size), ::2, ::2], cube.size)
    plain = cube > t
    assert (plain & found.mask).sum() >= 0.97 * plain.sum()
    assert found.mask.sum() > 1.3 * plain.sum()


def test_a_noisy_stripe_of_the_map_does_not_light_up():
    # The noise of some columns is 4 times the field's: a global cut lights the
    # whole stripe, the per-pixel noise scaling does not.
    rng = np.random.default_rng(11)
    cube = _cube(seed=9, line=3.0)
    cube[:, :, :8] = rng.normal(0.0, 4.0, cube[:, :, :8].shape).astype(np.float32)
    found = default_line_mask(cube)
    assert found is not None
    inside, outside = _in_line(found.mask)
    assert inside > 500 and outside < 0.05 * inside
    assert not found.mask[:, :, :8].any()


def test_blank_voxels_are_never_in_the_mask():
    cube = _cube(line=4.0)
    cube[:, :, 100:] = np.nan
    cube[40, 80, 60] = np.nan
    found = default_line_mask(cube)
    assert found is not None
    assert not found.mask[~np.isfinite(cube)].any()


def test_a_voxel_whose_two_neighbours_are_blank_does_not_lose_the_mask():
    cube = _cube(line=4.0)
    cube[39, 80, 80] = cube[41, 80, 80] = np.nan      # the line's centre voxel, between two blanks
    assert default_line_mask(cube) is not None


def test_a_cube_with_too_few_channels_or_no_noise_has_no_mask():
    assert default_line_mask(np.random.default_rng(1).normal(size=(MIN_CHANNELS - 1, 90, 90))) is None
    assert default_line_mask(np.zeros((40, 60, 60), np.float32)) is None
    assert default_line_mask(np.full((40, 60, 60), np.nan, np.float32)) is None


def test_link_keeps_the_components_of_enough_voxels():
    above = np.zeros((20, 20, 20), bool)
    above[2:5, 2:5, 2:5] = True          # 27
    above[10, 10, 10:13] = True          # 3
    above[15, 15, 15] = True
    kept = link(above, 24)
    assert kept.sum() == 27 and kept[3, 3, 3] and not kept[10, 10, 10]
    assert not link(np.zeros((5, 5, 5), bool)).any()


def test_pixel_noise_reads_each_pixels_own_sigma():
    rng = np.random.default_rng(2)
    cube = rng.normal(0.0, 1.0, (96, 30, 30)).astype(np.float32)
    cube[:, :, :5] *= 3.0
    cube[:, 0, 0] = np.nan
    median, sigma = pixel_noise(cube)
    assert sigma[15, 2] == pytest.approx(3.0, rel=0.35) and sigma[15, 20] == pytest.approx(1.0, rel=0.3)
    assert abs(float(median[15, 20])) < 0.3
    assert pixel_noise(cube[:10]) is None


# -- the preview carries it ----------------------------------------------------

def _decode(block, shape):
    assert block["compression"] == "qt-zlib"
    raw = base64.b64decode(block["data_base64"])
    assert struct.unpack(">I", raw[:4])[0] == int(np.prod(shape))
    return np.frombuffer(zlib.decompress(raw[4:]), np.uint8).reshape(shape).astype(bool)


def test_the_preview_of_a_spectral_cube_carries_the_mask_on_its_grid(tmp_path):
    from app.compute import worker_cube_preview
    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    path = _write(tmp_path, cube)
    answer = worker_cube_preview(str(path), 1, None)
    block = answer["default_mask"]
    shape = (answer["depth"], answer["height"], answer["width"])
    mask = _decode(block, shape)
    assert block["voxels"] == int(mask.sum()) > 300
    # The view through it, and the plain view to switch back to.
    assert block["threshold"] < block["plain_threshold"]
    assert block["range"][0] < 0.5 < block["range"][1] < 10.0
    assert block["plain_threshold"] == pytest.approx(answer["default_threshold"])
    # The top-level defaults stay the plain view's (a client that does not know the mask).
    z, y, x = np.nonzero(mask)
    assert (abs(z - 32) < 20).mean() > 0.95
    # A decimated preview has its own, smaller grid.
    half = worker_cube_preview(str(path), 2, None)
    assert half["default_mask"] is not None
    assert _decode(half["default_mask"], (half["depth"], half["height"], half["width"])).any()


def test_the_preview_mask_can_be_left_out_and_follows_the_unit(tmp_path):
    from app.compute import worker_cube_preview
    path = _write(tmp_path, _cube(shape=(64, 160, 160), line=3.0))
    assert worker_cube_preview(str(path), 1, None, 1.0, False)["default_mask"] is None
    a = worker_cube_preview(str(path), 1, None)["default_mask"]
    b = worker_cube_preview(str(path), 1, None, 1000.0)["default_mask"]
    assert b["threshold"] == pytest.approx(1000.0 * a["threshold"], rel=1e-5, abs=1e-3)
    assert b["range"][1] == pytest.approx(1000.0 * a["range"][1], rel=1e-5)


def test_other_volumes_and_noise_have_no_mask(tmp_path):
    from app.compute import worker_cube_preview
    # The third axis is not spectral (a simulation's volume, a velocity field...).
    path = _write(tmp_path, _cube(shape=(64, 160, 160), line=3.0), spectral=False)
    assert worker_cube_preview(str(path), 1, None)["default_mask"] is None
    # A spectral cube of noise.
    sub = tmp_path / "noise"
    sub.mkdir()
    path = _write(sub, _cube(shape=(64, 160, 160), seed=5))
    answer = worker_cube_preview(str(path), 1, None)
    assert answer["default_mask"] is None and answer["default_threshold"] is not None


def test_the_response_model_accepts_the_mask(tmp_path):
    from app.compute import worker_cube_preview
    from app.schemas import CubePreviewResponse
    path = _write(tmp_path, _cube(shape=(64, 160, 160), line=3.0))
    response = CubePreviewResponse(valid=True, error="", **worker_cube_preview(str(path), 1, None))
    assert response.default_mask is not None and response.default_mask.voxels > 0


def test_the_mask_costs_little_on_a_large_preview():
    import time
    rng = np.random.default_rng(3)
    cube = rng.normal(0.0, 1.0, (200, 400, 400)).astype(np.float32)        # 32 M voxels
    cube[80:120, 150:250, 150:250] += 0.8
    t = time.perf_counter()
    found = default_line_mask(cube)
    elapsed = time.perf_counter() - t
    assert found is not None and found.voxels > 10_000
    assert elapsed < 3.0          # ~0.3 s on a laptop; the bound is for a loaded CI runner


# -- the render session ----------------------------------------------------------

def _session_with_cube(cube):
    """A render session holding ``cube`` as an in-core one does, the VTK steps
    that need a window left out."""
    from vtkmodules.util.numpy_support import numpy_to_vtk
    import vtk
    from app.render_session import RenderSession
    sess = RenderSession("feedc0de", "/data/cube.fits")
    sess._cube_np = cube
    sess._vmin, sess._vmax = float(cube.min()), float(cube.max())
    arr = numpy_to_vtk(cube.ravel(), deep=True, array_type=vtk.VTK_FLOAT)
    sess._vtk_intensity_array = arr
    sess._cube_flat_view = cube.ravel()
    sess._image_data = vtk.vtkImageData()
    sess._default_threshold = 6.0
    sess._default_range = None
    for name in ("_rebuild_volume_tfs_on_thread", "_rebuild_isosurface_value_on_thread", "request_idr"):
        setattr(sess, name, lambda *a: None)
    return sess


def test_the_session_draws_through_the_mask_and_switches_back():
    from vtkmodules.util.numpy_support import vtk_to_numpy
    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    sess = _session_with_cube(cube)
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        # Found, but the view starts plain: a client that does not know the mask
        # is not changed under it.
        assert sess._line_mask is not None and not sess._line_mask_on
        assert sess._default_threshold == 6.0
        assert sess.levels()["default_mask"]["enabled"] is False
        sess._set_default_mask_on_thread(True)
        assert sess._line_mask_on and sess._default_threshold < 6.0
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        keep = sess._line_mask
        assert np.array_equal(drawn[keep], cube[keep])
        assert (drawn[~keep] == sess._vmin).all()
        assert np.array_equal(sess._cube_np, cube)            # the slices read the cube itself
        levels = sess.levels()["default_mask"]
        assert levels["enabled"] and levels["voxels"] == int(keep.sum())
        assert sess.view.threshold == pytest.approx(levels["threshold"])
        # Switch back: the volume is the cube again, the plain defaults return.
        sess._set_default_mask_on_thread(False)
        assert np.array_equal(vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape), cube)
        assert not sess._line_mask_on and sess._default_threshold == 6.0
        assert sess.levels()["default_mask"]["enabled"] is False
        assert sess.view.threshold == 6.0
        sess._set_default_mask_on_thread(True)
        assert sess._line_mask_on and sess.view.threshold == pytest.approx(levels["threshold"])
    finally:
        sess._executor.shutdown(wait=False)


def test_a_threshold_the_client_sent_wins_over_the_switch():
    cube = _cube(shape=(64, 160, 160), line=3.0)
    sess = _session_with_cube(cube)
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        sess._threshold_from_client = True
        sess.view.threshold = 3.3
        sess._set_default_mask_on_thread(True)
        assert sess._line_mask_on and sess.view.threshold == 3.3
        sess._set_default_mask_on_thread(False)
        assert sess.view.threshold == 3.3
    finally:
        sess._executor.shutdown(wait=False)


def test_reset_gives_the_switch_the_default_again():
    cube = _cube(shape=(64, 160, 160), line=3.0)
    sess = _session_with_cube(cube)
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        sess._apply_command_on_thread({"type": "set_threshold", "value": 3.3})
        sess._apply_command_on_thread({"type": "reset"})
        sess._set_default_mask_on_thread(True)
        assert sess.view.threshold == pytest.approx(sess._line_mask_info["threshold"])
    finally:
        sess._executor.shutdown(wait=False)


def test_a_session_without_a_mask_reports_none_and_ignores_the_switch():
    sess = _session_with_cube(_cube(shape=(64, 160, 160), seed=8))
    try:
        sess._start_line_mask(sess._cube_np, sess._vmin, sess._vmax)
        assert sess._line_mask is None and not sess._line_mask_on
        sess._vmin, sess._vmax = -4.0, 9.0
        assert sess.levels()["default_mask"] is None
        sess._set_default_mask_on_thread(True)
        assert not sess._line_mask_on
    finally:
        sess._executor.shutdown(wait=False)


def test_a_minimum_intensity_projection_through_the_mask_skips_the_excluded_voxels():
    """In MinIP the excluded voxels hold a value above the data, where the opacity
    is closed: a ray crossing one does not pick a transparent minimum over the
    emission the mask keeps. The other blend modes keep the cube's minimum."""
    import vtk
    from vtkmodules.util.numpy_support import vtk_to_numpy

    class _Mapper:
        def SetBlendModeToMaximumIntensity(self): pass
        def SetBlendModeToMinimumIntensity(self): pass
        def SetBlendModeToComposite(self): pass

    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    sess = _session_with_cube(cube)
    sess._volume_mapper = _Mapper()
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        sess._set_default_mask_on_thread(True)
        keep = sess._line_mask
        sess.view.blend_mode = 2
        sess._apply_blend_mode_on_thread(2)
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        excluded = sess._line_mask_excluded_value()
        assert excluded is not None and excluded > float(np.nanmax(cube))
        assert np.array_equal(drawn[keep], cube[keep])
        assert (drawn[~keep] == np.float32(excluded)).all()
        # The opacity of the data is kept up to its maximum and is 0 at the excluded value.
        tf = vtk.vtkPiecewiseFunction()
        tf.AddPoint(sess._vmin, 0.0)
        tf.AddPoint(sess._vmax, 1.0)
        sess._close_opacity_above_data(tf)
        assert tf.GetValue(float(np.nanmax(cube))) == pytest.approx(1.0)
        assert tf.GetValue(excluded) == 0.0
        # Back to composite: the minimum again, and the opacity is left alone.
        sess.view.blend_mode = 0
        sess._apply_blend_mode_on_thread(0)
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert (drawn[~keep] == np.float32(sess._vmin)).all()
        assert sess._line_mask_excluded_value() is None
    finally:
        sess._executor.shutdown(wait=False)


def test_the_excluded_value_stays_above_a_large_narrow_cube():
    """A cube far from zero with a narrow range: the value above the data must
    not round onto the data maximum in float32."""
    cube = np.full((8, 8, 8), 1.0e8, dtype=np.float32)
    cube[0, 0, 0] = np.float32(100000008.0)
    sess = _session_with_cube(cube)
    try:
        sess._line_mask = np.zeros(cube.shape, dtype=bool)
        sess._line_mask_on = True
        sess.view.blend_mode = 2
        assert np.float32(sess._line_mask_excluded_value()) > np.float32(cube.max())
    finally:
        sess._executor.shutdown(wait=False)


def test_the_isosurface_keeps_the_minimum_outside_the_mask_in_minip():
    """The isosurface reads the volume's array: switching to it from a MinIP
    volume gives the excluded voxels the minimum again, and back to volume the
    value above the data."""
    from vtkmodules.util.numpy_support import vtk_to_numpy
    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    sess = _session_with_cube(cube)
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        sess._set_default_mask_on_thread(True)
        keep = sess._line_mask
        sess.view.blend_mode = 2
        sess._refresh_line_mask_fill_on_thread()
        sess.view.cube_render_mode = "isosurface"
        sess._apply_cube_render_mode_on_thread("isosurface")
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert (drawn[~keep] == np.float32(sess._vmin)).all()
        sess.view.cube_render_mode = "volume"
        sess._apply_cube_render_mode_on_thread("volume")
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert (drawn[~keep] > np.float32(np.nanmax(cube))).all()
    finally:
        sess._executor.shutdown(wait=False)


def test_no_excluded_value_above_a_maximum_at_the_float32_limit():
    cube = np.zeros((8, 8, 8), dtype=np.float32)
    cube[0, 0, 0] = np.finfo(np.float32).max
    sess = _session_with_cube(cube)
    try:
        sess._line_mask = np.zeros(cube.shape, dtype=bool)
        sess._line_mask_on = True
        sess.view.blend_mode = 2
        assert sess._line_mask_excluded_value() is None
    finally:
        sess._executor.shutdown(wait=False)


def _log_session(blend=0):
    """A session with the mask on and the log scale on (issue #768)."""
    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    cube = np.abs(cube) + np.float32(0.01)      # positive: a log10 value everywhere
    cube[3, 4, 5] = 0.0                         # one voxel with none (the floor)
    sess = _session_with_cube(cube)
    sess._start_line_mask(cube, sess._vmin, sess._vmax)
    assert sess._line_mask is not None
    sess.view.blend_mode = blend
    return cube, sess


def test_the_log_copy_is_drawn_through_the_mask():
    from app.render_session._common import log_floor, to_log10
    cube, sess = _log_session()
    try:
        sess._set_default_mask_on_thread(True)
        sess._set_log_scalars_on_thread(True)
        keep = sess._line_mask
        floor = log_floor(cube)
        drawn = sess._log_flat.reshape(cube.shape)
        plain = to_log10(cube, floor).reshape(cube.shape)
        assert np.array_equal(drawn[keep], plain[keep])         # kept voxels in log10
        assert (drawn[~keep] == np.float32(floor)).all()        # the others below any threshold
        # The array the image holds is the masked log copy.
        assert sess._image_data.GetPointData().GetScalars() is sess._log_array
        # Switching the mask off and on again, on the log scale.
        sess._set_default_mask_on_thread(False)
        assert np.array_equal(sess._log_flat.reshape(cube.shape), plain)
        sess._set_default_mask_on_thread(True)
        assert (sess._log_flat.reshape(cube.shape)[~keep] == np.float32(floor)).all()
    finally:
        sess._executor.shutdown(wait=False)


def test_the_mask_follows_the_scale_both_ways():
    from vtkmodules.util.numpy_support import vtk_to_numpy
    cube, sess = _log_session()
    try:
        sess._set_log_scalars_on_thread(True)
        sess._set_default_mask_on_thread(True)                  # masked while log is drawn
        keep = sess._line_mask
        sess._set_log_scalars_on_thread(False)                  # back to values: masked too
        lin = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert np.array_equal(lin[keep], cube[keep]) and (lin[~keep] == sess._vmin).all()
        sess._set_default_mask_on_thread(False)
        sess._set_log_scalars_on_thread(True)
        sess._set_default_mask_on_thread(False)
        sess._set_log_scalars_on_thread(False)
        assert np.array_equal(vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape), cube)
        # Mask off in log, then on in values: the log copy is plain when drawn again.
        sess._set_log_scalars_on_thread(True)
        assert sess._line_mask_log_fill is None
    finally:
        sess._executor.shutdown(wait=False)


def test_minip_on_the_log_scale_closes_the_opacity_above_the_data_in_log10():
    import vtk
    cube, sess = _log_session(blend=2)
    sess.view.explicit_tf = ([(0.0, 1, 1, 1)], [(0.0, 0.0), (1.0, 1.0)])

    class _Mapper:
        def SetBlendModeToMaximumIntensity(self): pass
        def SetBlendModeToMinimumIntensity(self): pass
        def SetBlendModeToComposite(self): pass

    sess._volume_mapper = _Mapper()
    try:
        sess._set_default_mask_on_thread(True)
        sess._set_log_scalars_on_thread(True)
        keep = sess._line_mask
        top = float(np.log10(cube.max()))
        excluded = sess._line_mask_excluded_value()
        assert excluded is not None and excluded > top
        assert sess._line_mask_top() == pytest.approx(top)
        drawn = sess._log_flat.reshape(cube.shape)
        assert (drawn[~keep] == np.float32(excluded)).all()
        tf = vtk.vtkPiecewiseFunction()
        tf.AddPoint(0.0, 0.0)
        tf.AddPoint(top, 1.0)
        sess._close_opacity_above_data(tf)
        assert tf.GetValue(top) == pytest.approx(1.0) and tf.GetValue(excluded) == 0.0
        # Composite again: the floor, with no log10 redone (the kept voxels stay).
        before = drawn[keep].copy()
        sess.view.blend_mode = 0
        sess._apply_blend_mode_on_thread(0)
        assert (sess._log_flat.reshape(cube.shape)[~keep] < drawn[keep].min()).all()
        assert np.array_equal(sess._log_flat.reshape(cube.shape)[keep], before)
        # The values array is written again when the scale returns to values.
        sess.view.blend_mode = 2
        sess._apply_blend_mode_on_thread(2)
        sess._set_log_scalars_on_thread(False)
        from vtkmodules.util.numpy_support import vtk_to_numpy
        lin = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert (lin[~keep] == np.float32(sess._line_mask_excluded_value())).all()
    finally:
        sess._executor.shutdown(wait=False)
