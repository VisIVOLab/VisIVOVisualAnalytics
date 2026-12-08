"""The default line mask of a cube drawn from its brick pyramid (issue #790).

Synthetic cubes only, forced out of core by small numbers: the search runs on
a strided read of level 0, the bricks and the coarse proxy are drawn through
the mask as they are uploaded (never as a cube-sized copy), the cache stays
unmasked, and the memory goes when the mask is off. No GPU: real VTK objects,
nothing drawn."""
from __future__ import annotations

import functools
import time

import numpy as np
import pytest
from astropy.io import fits

vtk = pytest.importorskip("vtk")

from vtkmodules.util.numpy_support import numpy_to_vtk, vtk_to_numpy  # noqa: E402

import app.line_mask as lm  # noqa: E402
from app.line_mask import StridedMask, default_line_mask, mask_slabs  # noqa: E402
from app.render_session import _ooc  # noqa: E402
from tests.test_noise_structure import _cube  # noqa: E402

SHAPE = (64, 160, 160)
STRIDE = 3          # preview_stride of SHAPE with a 200 000-voxel target


@pytest.fixture
def cube_file(tmp_path, monkeypatch):
    monkeypatch.setenv("VISIVO_PYRAMID_DIR", str(tmp_path / "pyr"))
    monkeypatch.setattr(_ooc, "OOC_NODE", 32)
    monkeypatch.setattr(_ooc, "OOC_BUDGET_BYTES", 4 * 400_000)
    monkeypatch.setattr(_ooc, "OOC_MAX_BLOCKS", 64)
    monkeypatch.setattr(_ooc, "_PROXY_VOXELS", 40 ** 3)
    monkeypatch.setattr(lm, "preview_stride", functools.partial(lm.preview_stride, target=200_000))
    cube = _cube(shape=SHAPE, spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    cube[:6, :6, :6] = np.nan                      # a blank corner, as in a real cube
    path = tmp_path / "cube.fits"
    fits.PrimaryHDU(cube).writeto(path)
    return path, cube


def _ooc_session(path, monkeypatch=None):
    """A session drawing ``path`` from its pyramid as ``_init_on_thread`` leaves
    it (the proxy is the session's cube), the steps that need a window left out."""
    from app.brick_pyramid import build_pyramid, default_pyramid_path
    from app.render_session import RenderSession

    build_pyramid(path, default_pyramid_path(path), brick=16)
    sess = RenderSession("feedc0de", str(path))
    sess._spectral_axis = True
    ooc = sess._ooc = _ooc.OutOfCoreCube(str(path), 0, "test")
    proxy, origin, spacing = ooc.proxy()
    sess._cube_np = proxy
    sess._vmin, sess._vmax = ooc.vmin, ooc.vmax
    flat = proxy.ravel(order="C")
    sess._vtk_intensity_array = numpy_to_vtk(flat, deep=True, array_type=vtk.VTK_FLOAT)
    sess._cube_flat_view = flat
    img = sess._image_data = vtk.vtkImageData()
    img.SetDimensions(proxy.shape[2], proxy.shape[1], proxy.shape[0])
    img.GetPointData().SetScalars(sess._vtk_intensity_array)
    sess._default_threshold, sess._default_range = 6.0, None
    sess._volume_mapper = _ooc.BlockVolumes(vtk.vtkVolumeProperty())
    ooc.blocks = sess._volume_mapper
    renderer = vtk.vtkRenderer()
    ooc.blocks.attach(renderer)
    cam = renderer.GetActiveCamera()
    nz, ny, nx = ooc.shape
    cam.SetFocalPoint(nx / 2, ny / 2, nz / 2)
    cam.SetPosition(nx / 2, ny / 2, nz / 2 - 300)
    sess._test_renderer = renderer
    for name in ("_rebuild_volume_tfs_on_thread", "_rebuild_isosurface_value_on_thread", "request_idr"):
        setattr(sess, name, lambda *a: None)
    return sess


def _wait_for_mask(sess):
    end = time.time() + 60
    while sess._line_mask_pending and time.time() < end:
        time.sleep(0.02)
    assert not sess._line_mask_pending


def _settle(sess):
    ooc = sess._ooc
    for _ in range(200):
        if not ooc.update(sess._test_renderer, (400, 300), None, interactive=False):
            return
    raise AssertionError("the block set never finished loading")


def _expected_block(sess, key, cube, fill):
    """What the block of ``key`` must hold when drawn through the mask: its
    cached values, the voxels whose nearest cube voxel is outside the mask set
    to ``fill``. Computed voxel by voxel, apart from the code under test."""
    array, origin, spacing, _ = sess._ooc._cache[key]
    mask = sess._line_mask
    want = array.copy()
    nz, ny, nx = array.shape
    n0 = cube.shape
    for z in range(nz):
        for y in range(ny):
            for x in range(nx):
                j = tuple(min(int(np.floor(np.clip(o + k * spacing, 0, n - 1) / STRIDE + 0.5)), m - 1)
                          for o, k, n, m in zip((origin[2], origin[1], origin[0]), (z, y, x), n0,
                                                mask.mask.shape))
                if not mask.mask[j]:
                    want[z, y, x] = fill
    return want


# -- the decimated read ------------------------------------------------------------

@pytest.mark.parametrize("stride", [1, 3, 4, 5])
def test_the_strided_read_is_the_previews_grid(cube_file, stride):
    from app.brick_pyramid import build_pyramid, default_pyramid_path
    path, cube = cube_file
    build_pyramid(path, default_pyramid_path(path), brick=16)
    ooc = _ooc.OutOfCoreCube(str(path), 0, "test")
    got = ooc.strided_read(stride)
    want = cube[::stride, ::stride, ::stride]
    assert got.shape == want.shape and got.dtype == np.float32
    assert np.array_equal(got, want, equal_nan=True)         # blanks stay NaN
    ooc._closed = True                                       # a closing session stops it
    assert ooc.strided_read(stride) is None
    ooc.close()


# -- the mask on a block's grid -----------------------------------------------------

def test_a_strided_mask_on_a_coarse_grid_reads_the_nearest_cube_voxel():
    shape = (30, 41, 52)
    coarse = np.random.default_rng(3).random((10, 14, 18)) > 0.5
    strided = StridedMask(coarse, 3, shape)
    # A level-2 block with one ghost sample: voxel k centred at origin + 4 k.
    origin = (-2.5, 1.5, 9.5)        # (z, y, x) in level-0 voxels
    got = np.concatenate([k for _, _, k in mask_slabs(strided, (5, 6, 7), 2 * 6 * 7, origin, 4.0)])
    assert got.shape == (5, 6, 7)
    for z in range(5):
        for y in range(6):
            for x in range(7):
                j = tuple(min(int(np.floor(np.clip(o + k * 4.0, 0, n - 1) / 3 + 0.5)), m - 1)
                          for o, k, n, m in zip(origin, (z, y, x), shape, coarse.shape))
                assert got[z, y, x] == coarse[j]
    # A full-size boolean mask is read on the same grid, and the cube's own
    # grid (no origin) is what it was.
    full = np.random.default_rng(4).random(shape) > 0.5
    ident = np.concatenate([k for _, _, k in mask_slabs(full, shape, 41 * 52 * 4)])
    assert np.array_equal(ident, full)
    onto = np.concatenate([k for _, _, k in mask_slabs(full, shape, 41 * 52 * 4, (0, 0, 0), 1.0)])
    assert np.array_equal(onto, full)


def test_a_block_centre_between_two_voxels_takes_the_nearest_sample_itself():
    # Stride 2: samples at 0, 2, 4; a level-1 block's centres at 0.5 and 2.5 are
    # nearest the samples 0 and 2 (indices 0 and 1), not those of the voxels
    # they round to.
    mask = StridedMask(np.array([[[False, True, False]]]), 2, (1, 1, 5))
    assert mask.at(np.array([0]), np.array([0]), np.array([0.5, 2.5])).ravel().tolist() == [False, True]
    assert mask.at(np.array([0]), np.array([0]), np.array([1.0, 3.0])).ravel().tolist() == [True, False]


def test_the_mask_of_a_block_allocates_the_block_not_a_plane():
    import tracemalloc
    shape = (64, 4096, 4096)
    mask = StridedMask(np.zeros((11, 683, 683), bool), 6, shape)
    tracemalloc.start()
    keep = mask.at(np.arange(8), np.arange(64) + 100.0, np.arange(64) + 200.0)
    _, peak = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    assert keep.shape == (8, 64, 64) and peak < 4 * keep.size + 200_000


# -- the session ------------------------------------------------------------------

def test_a_pyramid_cube_gets_the_previews_mask_and_levels(cube_file, monkeypatch):
    path, cube = cube_file
    sess = _ooc_session(path)
    try:
        assert sess.levels()["default_mask"] is None and sess.levels()["pending"] is False
        sess._start_line_mask_in_background()
        assert sess.levels()["pending"] is True          # until the search is done
        _wait_for_mask(sess)
        local = default_line_mask(cube[::STRIDE, ::STRIDE, ::STRIDE])     # the local preview's
        assert local is not None and isinstance(sess._line_mask, StridedMask)
        assert np.array_equal(sess._line_mask.mask, local.mask)
        info = sess.levels()["default_mask"]
        assert info["enabled"] is False and info["voxels"] == local.voxels * STRIDE ** 3
        assert info["threshold"] == pytest.approx(local.threshold)
        mask = sess._line_mask
        sess._start_line_mask_in_background()            # once per cube
        assert sess._line_mask is mask
    finally:
        sess._ooc.close()
        sess._executor.shutdown(wait=False)


def test_noise_alone_gives_a_pyramid_cube_no_mask(tmp_path, monkeypatch):
    monkeypatch.setenv("VISIVO_PYRAMID_DIR", str(tmp_path / "pyr"))
    monkeypatch.setattr(_ooc, "_PROXY_VOXELS", 40 ** 3)
    monkeypatch.setattr(lm, "preview_stride", functools.partial(lm.preview_stride, target=200_000))
    path = tmp_path / "noise.fits"
    fits.PrimaryHDU(_cube(shape=SHAPE, seed=8)).writeto(path)
    sess = _ooc_session(path)
    try:
        sess._start_line_mask_in_background()
        _wait_for_mask(sess)
        assert sess._line_mask is None and sess.levels()["default_mask"] is None
        sess._set_default_mask_on_thread(True)
        assert not sess._line_mask_on
    finally:
        sess._ooc.close()
        sess._executor.shutdown(wait=False)


def test_a_search_that_fails_leaves_the_levels_final(cube_file, monkeypatch):
    path, _ = cube_file
    sess = _ooc_session(path)
    try:
        monkeypatch.setattr(sess._ooc, "strided_read", lambda stride: 1 / 0)
        sess._start_line_mask_in_background()
        _wait_for_mask(sess)
        assert sess._line_mask is None and sess.levels()["pending"] is False
    finally:
        sess._ooc.close()
        sess._executor.shutdown(wait=False)


def test_the_bricks_are_drawn_through_the_mask_and_the_cache_stays_plain(cube_file):
    path, cube = cube_file
    sess = _ooc_session(path)
    try:
        sess._start_line_mask_in_background()
        _wait_for_mask(sess)
        ooc, blocks = sess._ooc, sess._volume_mapper
        _settle(sess)
        plain_nodes = blocks.nodes
        cached = {k: ooc._cache[k][0].copy() for k in plain_nodes}
        before = {k: blocks._arrays[k] for k in plain_nodes}
        # Plain: the blocks share the cache's arrays (no copy of anything).
        assert all(np.shares_memory(before[k], ooc._cache[k][0]) for k in plain_nodes)
        sess._set_default_mask_on_thread(True)
        _settle(sess)
        fill = sess._line_mask_fill_value()
        assert fill == pytest.approx(sess._vmin)
        assert blocks.nodes == plain_nodes
        kept_any = dropped_any = False
        for k in blocks.nodes:
            drawn = blocks._arrays[k]
            assert not np.shares_memory(drawn, ooc._cache[k][0])              # a copy of the block
            want = _expected_block(sess, k, cube, np.float32(fill))
            assert np.array_equal(drawn.reshape(want.shape), want)
            assert np.array_equal(ooc._cache[k][0], cached[k])               # the cache is unmasked
            kept_any |= bool((want != ooc._cache[k][0]).any())
            dropped_any |= bool((want == ooc._cache[k][0]).any())
        assert kept_any and dropped_any
        # The proxy (a level) is drawn through the mask too, on its own grid.
        proxy = vtk_to_numpy(sess._vtk_intensity_array).reshape(sess._cube_np.shape)
        grid = ooc.proxy_grid
        keep = np.concatenate([k for _, _, k in sess._mask_slabs()])
        assert np.array_equal(proxy[keep], sess._cube_np[keep]) and (proxy[~keep] == sess._vmin).all()
        assert grid is not None and 0 < keep.sum() < keep.size
        # Off: the arrays are the cache's again, the masked copies freed.
        sess._set_default_mask_on_thread(False)
        _settle(sess)
        assert all(np.shares_memory(blocks._arrays[k], ooc._cache[k][0]) for k in blocks.nodes)
        assert blocks.mask is None and set(blocks._mask_of.values()) == {None}
        assert np.array_equal(vtk_to_numpy(sess._vtk_intensity_array).reshape(proxy.shape),
                              sess._cube_np)
    finally:
        sess._ooc.close()
        sess._executor.shutdown(wait=False)


def test_a_whole_level_in_mip_and_minip_goes_through_the_mask(cube_file):
    path, cube = cube_file
    sess = _ooc_session(path)

    class _Mapper:
        def __getattr__(self, name):
            return lambda *a: None

    try:
        sess._start_line_mask_in_background()
        _wait_for_mask(sess)
        ooc, blocks = sess._ooc, sess._volume_mapper
        sess._set_default_mask_on_thread(True)
        for blend in ("max", "min"):
            blocks._s["blend"] = blend
            sess.view.blend_mode = {"max": 1, "min": 2}[blend]
            sess._refresh_line_mask_fill_on_thread()
            _settle(sess)
            (key,) = blocks.nodes
            assert isinstance(key, _ooc.WholeLevel)
            fill = sess._line_mask_fill_value()
            if blend == "min":
                assert fill > sess._vmax            # just above the data, the opacity closed there
            else:
                assert fill == pytest.approx(sess._vmin)
            want = _expected_block(sess, key, cube, np.float32(fill))
            assert np.array_equal(blocks._arrays[key].reshape(want.shape), want)
        # MinIP -> Composite: the blocks are made again with the new fill.
        blocks._s["blend"] = "composite"
        sess.view.blend_mode = 0
        sess._refresh_line_mask_fill_on_thread()
        _settle(sess)
        assert all(sig == (id(sess._line_mask), float(np.float32(sess._vmin)))
                   for sig in blocks._mask_of.values())
    finally:
        sess._ooc.close()
        sess._executor.shutdown(wait=False)


def test_the_log_scale_and_the_mask_round_trip(cube_file):
    path, cube = cube_file
    sess = _ooc_session(path)
    try:
        sess._start_line_mask_in_background()
        _wait_for_mask(sess)
        ooc, blocks = sess._ooc, sess._volume_mapper
        _settle(sess)
        sess._set_default_mask_on_thread(True)
        sess._set_log_scalars_on_thread(True)
        _settle(sess)
        assert blocks.log_floor is not None and sess._line_mask_log()
        fill = sess._line_mask_fill_value()
        assert fill == pytest.approx(sess._log_floor)
        for k in blocks.nodes:
            # Drawn in log10 with the floor outside the mask: the kept voxels
            # are log10 of the values, the others the floor (below any value's).
            array, origin, spacing, _ = ooc._cache[k]
            drawn = blocks._arrays[k].reshape(array.shape)
            want = _expected_block(sess, k, cube, np.float32(fill))
            outside = want == np.float32(fill)
            assert (drawn[outside] == np.float32(fill)).all()
            with np.errstate(divide="ignore", invalid="ignore"):
                logs = np.log10(array)
            ok = ~outside & np.isfinite(logs) & (array > 0)
            assert np.allclose(drawn[ok], logs[ok])
        # Back to values with the mask still on: masked values, with the fill of values.
        sess._set_log_scalars_on_thread(False)
        _settle(sess)
        fill = sess._line_mask_fill_value()
        assert fill == pytest.approx(sess._vmin)
        for k in blocks.nodes:
            want = _expected_block(sess, k, cube, np.float32(fill))
            assert np.array_equal(blocks._arrays[k].reshape(want.shape), want)
        assert {s for s in blocks._mask_of.values()} == {(id(sess._line_mask), float(np.float32(fill)))}
        # Mask off in the log scale, then values: plain, shared with the cache.
        sess._set_log_scalars_on_thread(True)
        sess._set_default_mask_on_thread(False)
        sess._set_log_scalars_on_thread(False)
        _settle(sess)
        assert all(np.shares_memory(blocks._arrays[k], ooc._cache[k][0]) for k in blocks.nodes)
    finally:
        sess._ooc.close()
        sess._executor.shutdown(wait=False)


def test_a_masked_block_is_a_copy_of_the_block_only(cube_file, monkeypatch):
    """The masked arrays the session holds add up to the blocks shown (the budget),
    never to a cube: a block is masked through boolean slabs of ``_MASK_SLAB``."""
    import tracemalloc
    path, cube = cube_file
    sess = _ooc_session(path)
    try:
        sess._start_line_mask_in_background()
        _wait_for_mask(sess)
        _settle(sess)
        blocks = sess._volume_mapper
        monkeypatch.setattr(_ooc, "_MASK_SLAB", 4096)       # many slabs per block
        shown = sum(blocks._arrays[k].nbytes for k in blocks.nodes)
        tracemalloc.start()
        sess._set_default_mask_on_thread(True)
        _settle(sess)
        current, peak = tracemalloc.get_traced_memory()
        # Off: the masked copies are freed (what is traced falls back to ~nothing).
        sess._set_default_mask_on_thread(False)
        _settle(sess)
        after_off, _ = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        assert current > 0.8 * shown and after_off < 0.1 * shown
        sess._set_default_mask_on_thread(True)
        _settle(sess)
        masked = sum(blocks._arrays[k].nbytes for k in blocks.nodes)
        assert masked == shown <= _ooc.OOC_BUDGET_BYTES
        # What was added: the copies of the shown blocks, and the transient slab
        # of one block (not a cube's worth on top).
        assert peak < 2.5 * shown + 4096 * 8
    finally:
        sess._ooc.close()
        sess._executor.shutdown(wait=False)
