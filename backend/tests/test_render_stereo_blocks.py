"""The headset's stereo frames from view-dependent pyramid blocks (issue #895).

For a cube drawn out of core, the eyes are drawn from the blocks the headset's
pose chooses: the crop and the view centre get the budget, the whole level is
shown while a finer set loads, and each eye composites its blocks' colour and
takes the nearest depth. Without a GPU: the pose's camera, the composite, the
block choice and its hysteresis on a synthetic pyramid. With one (a Mac with a
logged-in user, or an EGL host): the composite of two blocks against one block
of the same samples, and a whole session.
"""
from __future__ import annotations

import numpy as np
import pytest
from astropy.io import fits

from app.brick_lod import Camera, Focus, Node, _node_voxels
from app.render_session import _stereo as S
from tests.test_render_stereo import DIST, IPD, N, SIDE, _can_render, pose

vtk = pytest.importorskip("vtk")

from app.render_session import _ooc  # noqa: E402


# -- the pose's camera -----------------------------------------------------------

def _eyes(size=64, **extra):
    p = S.parse_pose(pose(1, size, **extra))
    shape = (N, N, N)
    cameras = [S.stereo_eye(e.view, e.projection, p.model, shape, p.z_stretch, p.aspect)
               for e in p.eyes]
    return p, cameras, shape


def _inside(planes, point):
    return all(a * point[0] + b * point[1] + c * point[2] + d >= 0 for a, b, c, d in planes)


def test_the_block_camera_sits_between_the_eyes_and_looks_at_the_cube():
    p, cameras, shape = _eyes()
    camera, focus = S.block_camera(p, cameras, shape)
    c = (N - 1) / 2
    # The cube is SIDE metres across, DIST metres ahead, level-0 voxels N across.
    assert camera.position == pytest.approx((c, c, c + DIST / SIDE * N), abs=1e-6)
    assert camera.direction == pytest.approx((0.0, 0.0, -1.0), abs=1e-6)
    assert focus.axis == pytest.approx(camera.direction)
    assert camera.viewport_height_px == 64 and camera.view_angle == pytest.approx(90.0)
    # The cube's centre is in both eyes' frusta; a point a cube's width to the
    # side of the line of sight, at the cube's depth, is in neither.
    both = [camera.planes, *camera.more_planes]
    assert len(both) == 2 and all(_inside(f, (c, c, c)) for f in both)
    far_side = (c + 20 * N, c, c)
    assert not any(_inside(f, far_side) for f in both)


def test_the_two_frusta_differ_by_the_eyes_apart_and_are_padded(monkeypatch):
    p, cameras, shape = _eyes()
    camera, _ = S.block_camera(p, cameras, shape)
    assert camera.planes != camera.more_planes[0]              # not the same frustum twice
    monkeypatch.setattr(S, "BLOCK_VIEW_PAD", 0.0)
    exact, _ = S.block_camera(p, cameras, shape)
    # Every plane is moved out by the pad (a quarter of the cube's side, in voxels).
    for padded, tight in zip(camera.planes, exact.planes):
        assert padded[:3] == pytest.approx(tight[:3])
        assert padded[3] - tight[3] == pytest.approx(0.25 * N)
    # A point just outside the exact frustum is inside the padded one.
    c = (N - 1) / 2
    near_edge = (c + 1.1 * (DIST / SIDE * N), c, c)           # beyond the 45 degree edge
    assert not _inside(exact.planes, near_edge) and _inside(camera.planes, near_edge)


def test_a_spectral_stretch_is_undone_for_the_voxel_positions():
    p, _, shape = _eyes(z_stretch=3.0)
    cameras = [S.stereo_eye(e.view, e.projection, p.model, shape, p.z_stretch, p.aspect)
               for e in p.eyes]
    camera, _ = S.block_camera(p, cameras, shape)
    plain, _ = S.block_camera(*_eyes()[:2], shape)
    # The camera stays on the same side and in the cube's x, y middle.
    assert camera.position[0] == pytest.approx((N - 1) / 2, abs=1e-6)
    assert camera.direction == pytest.approx((0.0, 0.0, -1.0), abs=1e-6)
    assert np.isfinite(camera.position).all() and plain.position[2] > (N - 1) / 2


# -- the composite -----------------------------------------------------------------

def _layer(rgba):
    return np.array(rgba, dtype=np.uint8).reshape(1, 1, 4)


def test_blocks_composite_near_over_far_and_a_single_block_is_untouched():
    far = _layer((100, 40, 0, 200))
    near = _layer((10, 30, 20, 128))
    only = S.composite_blocks([far])
    assert only is far
    out = S.composite_blocks([far, near])[0, 0].astype(int)
    keep = 255 - 128
    # P = P_near + (1 - A_near) P_far, likewise the opacity.
    want = [10 + (100 * keep + 127) // 255, 30 + (40 * keep + 127) // 255,
            20 + 0, 128 + (200 * keep + 127) // 255]
    assert out.tolist() == want
    # The other order gives another picture (order matters), and a block that
    # drew nothing at a pixel changes nothing there.
    assert S.composite_blocks([near, far])[0, 0].tolist() != out.tolist()
    clear = _layer((255, 255, 255, 0))                       # the mapper's clear value
    assert S.composite_blocks([far, clear])[0, 0].tolist() == [100, 40, 0, 200]
    # The mapper's colour never exceeds its opacity: a clamp, as over_background has it.
    bright = _layer((250, 250, 250, 100))
    assert S.composite_blocks([bright, clear])[0, 0].tolist() == [100, 100, 100, 100]


def test_the_depth_of_blocks_is_the_nearest_first_hit():
    a = np.array([[1.0, 0.8], [0.4, 1.0]], np.float32)
    b = np.array([[0.6, 1.0], [0.5, 1.0]], np.float32)
    out = S.nearest_depth([a, b])
    np.testing.assert_allclose(out, [[0.6, 0.8], [0.4, 1.0]])       # 1 = no sample
    assert S.nearest_depth([a]) is a


# -- the block choice on a synthetic pyramid -----------------------------------------

@pytest.fixture
def cube(tmp_path, monkeypatch):
    monkeypatch.setenv("VISIVO_PYRAMID_DIR", str(tmp_path / "pyr"))
    monkeypatch.setattr(_ooc, "OOC_NODE", 16)
    monkeypatch.setattr(_ooc, "OOC_BUDGET_BYTES", 4 * 40_000)       # 40k voxels
    monkeypatch.setattr(_ooc, "OOC_MAX_BLOCKS", 64)
    monkeypatch.setattr(_ooc, "STEREO_MAX_BLOCKS", 12)
    monkeypatch.setattr(_ooc, "_PROXY_VOXELS", 20 ** 3)
    data = np.random.default_rng(1).normal(size=(48, 48, 64)).astype(np.float32)
    path = tmp_path / "cube.fits"
    fits.PrimaryHDU(data).writeto(path)
    return path, data


def _view(position=(32.0, 24.0, -120.0), direction=(0.0, 0.0, 1.0), clip_box=None,
          composite=True, floor=None, whole_only=False, height=800):
    camera = Camera(position=position, viewport_height_px=height, view_angle=30.0, direction=direction)
    return _ooc.StereoView(camera, Focus(axis=direction, sigma_deg=15.0), clip_box, floor,
                           composite, whole_only)


def test_the_stereo_blocks_are_chosen_by_their_content_above_the_ramp(cube, monkeypatch):
    """Issue #926: the headset's Composite blocks weigh a node by what it holds
    above the opacity ramp (floor to top); MIP and MinIP draw no set."""
    path, _ = cube
    ooc, _, renderer = _stereo(path)
    seen = []
    real = _ooc.choose_nodes
    monkeypatch.setattr(_ooc, "choose_nodes", lambda *a, **k: seen.append(k.get("content")) or real(*a, **k))
    view = _view(floor=0.5)
    assert view.content == _ooc.Content(0.5, 0.5)
    view = _ooc.StereoView(view.camera, view.focus, None, 0.5, True, False, 3.0)
    assert view.content == _ooc.Content(0.5, 3.0)
    assert _view(floor=None).content is None
    logged = _ooc.StereoView(view.camera, view.focus, None, 1e-6, True, False, 1.0, True)
    assert logged.content == _ooc.Content(1e-6, 1.0, log=True)
    assert _ooc.StereoView(view.camera, view.focus, None, 0.0, True, False, 1.0, True).content.log is False
    ooc.show_stereo(renderer, (400, 300), view, 2048)
    assert seen[-1] == _ooc.Content(0.5, 3.0)
    ooc.close()


def _stereo(path):
    from tests.test_render_ooc import _session_objects
    return _session_objects(path)


def _settle_stereo(ooc, renderer, view):
    """Frames of one still pose until the set is loaded; the infos."""
    infos = []
    for _ in range(100):
        infos.append(ooc.show_stereo(renderer, (400, 300), view, 2048))
        if not infos[-1].refining:
            return infos
    raise AssertionError("the stereo set never finished loading")


def test_the_whole_level_comes_first_then_a_crop_gets_level_zero(cube):
    path, _ = cube
    ooc, blocks, renderer = _stereo(path)
    # The whole level 0 (50 x 50 x 66 with ghosts) is above the 40k-voxel budget.
    assert ooc._whole_level(40_000, 2048).level == 1
    crop = (0.0, 15.0, 0.0, 15.0, 0.0, 15.0)
    first = ooc.show_stereo(renderer, (400, 300), _view(clip_box=crop), 2048)
    # The first pose: the whole level is on show and a finer set is loading or just came.
    assert first.bytes_read >= 4 * 26 * 26 * 34 - 1                 # level 1 whole, read
    infos = [first] + _settle_stereo(ooc, renderer, _view(clip_box=crop))
    last = infos[-1]
    assert (last.level_min, last.level_max, last.blocks, last.refining) == (0, 0, 1, False)
    assert set(blocks.nodes) == {Node(0, 0, 0, 0)}
    # What it read is the block, ghosts included: 18 samples on every side.
    assert sum(i.bytes_read for i in infos) == 4 * (26 * 26 * 34) + 4 * 18 ** 3
    # The budget holds for what is uploaded.
    assert sum(ooc._cache[n][0].size for n in blocks.nodes) <= 40_000
    # The same pose again reads nothing and chooses nothing.
    again = ooc.show_stereo(renderer, (400, 300), _view(clip_box=crop), 2048)
    assert again.bytes_read == 0 and not again.refining and again.level_min == 0
    ooc.close()


def test_without_a_crop_the_view_centre_gets_the_budget(cube):
    path, _ = cube
    ooc, blocks, renderer = _stereo(path)
    # Seen from the front at a distance where every voxel is far above a pixel.
    infos = _settle_stereo(ooc, renderer, _view(position=(32.0, 24.0, -100.0)))
    last = infos[-1]
    assert last.level_min == 0 and last.blocks > 1 and last.level_max >= last.level_min
    assert sum(_node_voxels(ooc.layout, 16, n, 1) for n in blocks.nodes) <= 40_000
    assert last.blocks <= 12
    # Every block of the set is a node (a mix of levels), not the whole level.
    assert all(isinstance(k, Node) for k in blocks.nodes)
    ooc.close()


def test_a_finer_set_is_chosen_only_when_the_view_is_still_and_has_moved(cube, monkeypatch):
    path, _ = cube
    ooc, blocks, renderer = _stereo(path)
    calls = []
    real = _ooc.choose_nodes
    monkeypatch.setattr(_ooc, "choose_nodes", lambda *a, **k: calls.append(1) or real(*a, **k))
    here = _view(position=(32.0, 24.0, -100.0))
    _settle_stereo(ooc, renderer, here)
    assert len(calls) == 1
    # Head jitter (0.5 degree, 0.1 voxel): nothing is chosen, nothing read.
    jitter = _view(position=(32.1, 24.0, -100.0), direction=(0.0087, 0.0, 1.0))
    info = ooc.show_stereo(renderer, (400, 300), jitter, 2048)
    assert len(calls) == 1 and info.bytes_read == 0 and not info.refining
    # A real move, but the head is still moving (more than 1 degree from the
    # previous pose): kept.
    away = _view(position=(32.0, 24.0, -100.0), direction=(0.25, 0.0, 1.0))
    waiting = ooc.show_stereo(renderer, (400, 300), away, 2048)
    assert len(calls) == 1
    # ...and the frame says to ask again: a page that is still sends no pose by itself.
    assert waiting.refining and waiting.bytes_read == 0
    # The same pose again: still, and 14 degrees from where the set was chosen.
    ooc.show_stereo(renderer, (400, 300), away, 2048)
    assert len(calls) == 2
    # A new crop is not a head move: chosen at once.
    ooc.show_stereo(renderer, (400, 300),
                    _view(position=(32.0, 24.0, -100.0), direction=(0.25, 0.0, 1.0),
                          clip_box=(0.0, 15.0, 0.0, 15.0, 0.0, 15.0)), 2048)
    assert len(calls) == 3
    ooc.close()


def test_the_blocks_are_chosen_again_for_another_eye_resolution_and_within_the_texture_side(cube, monkeypatch):
    path, _ = cube
    ooc, blocks, renderer = _stereo(path)
    calls = []
    real = _ooc.choose_nodes
    monkeypatch.setattr(_ooc, "choose_nodes", lambda *a, **k: calls.append(k) or real(*a, **k))
    _settle_stereo(ooc, renderer, _view(position=(32.0, 24.0, -100.0)))
    assert len(calls) == 1 and calls[0]["max_side"] == 2048
    # The same pose through another number of pixels per eye: a voxel covers other pixels, so
    # the blocks are chosen against them again.
    ooc.show_stereo(renderer, (400, 300), _view(position=(32.0, 24.0, -100.0), height=1600), 2048)
    assert len(calls) == 2
    ooc.close()


def test_a_page_that_does_not_ask_again_gets_its_set_once_the_head_has_been_still(cube, monkeypatch):
    """A page from before #895 sends a pose only when the head changes. A pose
    that comes 0.4 s or more after the previous one is still, so the choice a
    move deferred is made by that next pose, not by a repeat of the same one."""
    path, _ = cube
    ooc, blocks, renderer = _stereo(path)
    clock = [100.0]
    monkeypatch.setattr(_ooc.time, "monotonic", lambda: clock[0])
    calls = []
    real = _ooc.choose_nodes
    monkeypatch.setattr(_ooc, "choose_nodes", lambda *a, **k: calls.append(1) or real(*a, **k))
    _settle_stereo(ooc, renderer, _view(position=(32.0, 24.0, -100.0)))
    assert len(calls) == 1
    away = _view(position=(32.0, 24.0, -100.0), direction=(0.25, 0.0, 1.0))
    clock[0] += 0.05                                       # the next pose of a moving head
    assert ooc.show_stereo(renderer, (400, 300), away, 2048).refining
    assert len(calls) == 1
    clock[0] += 0.5                                        # the head settled: the next pose, later
    ooc.show_stereo(renderer, (400, 300), _view(position=(32.0, 24.0, -100.0), direction=(0.30, 0.0, 1.0)), 2048)
    assert len(calls) == 2
    ooc.close()


def test_a_roll_of_the_head_chooses_again_though_the_axis_and_eye_stay(cube, monkeypatch):
    path, _ = cube
    ooc, blocks, renderer = _stereo(path)
    calls = []
    real = _ooc.choose_nodes
    monkeypatch.setattr(_ooc, "choose_nodes", lambda *a, **k: calls.append(1) or real(*a, **k))

    def rolled(deg):
        t = np.radians(deg)
        c, s = np.cos(t), np.sin(t)
        planes = [(1.0, 0.0, 0.0, 100.0), (-1.0, 0.0, 0.0, 100.0), (0.0, c, s, 100.0),
                  (0.0, -c, -s, 100.0), (0.0, 0.0, 1.0, 300.0), (0.0, 0.0, -1.0, 300.0)]
        camera = Camera(position=(32.0, 24.0, -100.0), viewport_height_px=800, view_angle=30.0,
                        direction=(0.0, 0.0, 1.0), planes=planes)
        return _ooc.StereoView(camera, Focus(axis=(0.0, 0.0, 1.0)), None, None, True)

    _settle_stereo(ooc, renderer, rolled(0.0))
    assert len(calls) == 1
    ooc.show_stereo(renderer, (400, 300), rolled(30.0), 2048)      # moving: waits
    assert len(calls) == 1
    ooc.show_stereo(renderer, (400, 300), rolled(30.0), 2048)      # still: chosen again
    assert len(calls) == 2
    ooc.close()


def test_a_set_that_would_leave_the_new_view_empty_gives_way_to_the_whole_level(cube, monkeypatch):
    path, _ = cube
    ooc, blocks, renderer = _stereo(path)
    here = (0.0, 15.0, 0.0, 15.0, 0.0, 15.0)
    there = (32.0, 47.0, 32.0, 47.0, 32.0, 47.0)
    _settle_stereo(ooc, renderer, _view(clip_box=here))
    assert set(blocks.nodes) == {Node(0, 0, 0, 0)}
    # The crop moves and no block can be read yet (no time budget): the block
    # of the old crop would show nothing there, so the whole level is on show.
    monkeypatch.setattr(_ooc, "_LOAD_SECONDS_PER_FRAME", -1.0)
    # The whole level is not in the cache (evicted meanwhile), and the cache is
    # over its limit: reading it must not evict it before it is shown.
    ooc._cache_bytes -= ooc._cache.pop(_ooc.WholeLevel(1))[0].nbytes if _ooc.WholeLevel(1) in ooc._cache else 0
    ooc._cache_bytes += 10 ** 9
    info = ooc.show_stereo(renderer, (400, 300), _view(clip_box=there), 2048)
    assert info.refining and ooc.whole_level == 1
    ooc._cache_bytes -= 10 ** 9
    monkeypatch.setattr(_ooc, "_LOAD_SECONDS_PER_FRAME", 0.15)
    infos = _settle_stereo(ooc, renderer, _view(clip_box=there))
    assert infos[-1].level_min == 0 and Node(0, 2, 2, 2) in blocks.nodes
    ooc.close()


def test_mip_shows_the_crop_as_one_block_at_the_finest_level_that_fits(cube):
    path, _ = cube
    ooc, blocks, renderer = _stereo(path)
    crop = (3.0, 28.0, 3.0, 28.0, 3.0, 28.0)           # 26 voxels a side at level 0
    infos = _settle_stereo(ooc, renderer, _view(clip_box=crop, composite=False))
    (key,) = blocks.nodes
    assert isinstance(key, _ooc.RegionBlock) and key.level == 0
    assert key.box == (3, 28, 3, 28, 3, 28)
    # The block is the crop region plus a ghost sample on every side, in level-0 voxels.
    array, origin, spacing, crop_box = ooc._cache[key]
    assert array.shape == (28, 28, 28) and spacing == 1.0 and origin == (2.0, 2.0, 2.0)
    assert crop_box == (2.5, 28.5, 2.5, 28.5, 2.5, 28.5)
    assert (infos[-1].level_min, infos[-1].blocks) == (0, 1)
    # No crop: the whole level, as before.
    ooc2, blocks2, renderer2 = _stereo(path)
    _settle_stereo(ooc2, renderer2, _view(composite=False))
    assert ooc2.whole_level == 1
    ooc.close()
    ooc2.close()


def test_a_clipping_plane_keeps_the_whole_level_for_its_section(cube):
    path, _ = cube
    ooc, blocks, renderer = _stereo(path)
    crop = (0.0, 15.0, 0.0, 15.0, 0.0, 15.0)
    infos = _settle_stereo(ooc, renderer, _view(clip_box=crop, whole_only=True))
    assert ooc.whole_level == 1 and infos[-1].blocks == 1
    ooc.close()


def test_the_mono_view_chooses_its_blocks_again_after_the_headset_blocks(cube):
    from tests.test_render_ooc import _settle
    path, _ = cube
    ooc, blocks, renderer = _stereo(path)
    _settle(ooc, renderer)
    mono = set(blocks.nodes)
    _settle_stereo(ooc, renderer, _view(clip_box=(0.0, 15.0, 0.0, 15.0, 0.0, 15.0)))
    assert set(blocks.nodes) != mono
    _settle(ooc, renderer)
    assert set(blocks.nodes) == mono
    # And the headset again afterwards: its set is chosen again from the whole level.
    infos = _settle_stereo(ooc, renderer, _view(clip_box=(0.0, 15.0, 0.0, 15.0, 0.0, 15.0)))
    assert infos[-1].level_min == 0
    ooc.close()


def test_the_blocks_can_be_turned_off(cube, monkeypatch):
    monkeypatch.setattr(_ooc, "STEREO_BLOCKS", False)
    path, _ = cube
    ooc, blocks, renderer = _stereo(path)
    info = ooc.show_stereo(renderer, (400, 300), _view(clip_box=(0.0, 15.0, 0.0, 15.0, 0.0, 15.0)), 2048)
    assert (info.level_min, info.level_max, info.blocks, info.refining) == (1, 1, 1, False)
    ooc.close()


def test_the_frame_header_says_which_levels_and_blocks_it_is_drawn_from():
    info = _ooc.StereoInfo(0, 2, 5, 1234, True)
    assert info.header(4) == {"out_of_core": True, "level": 0, "levels": 4, "level_range": [0, 2],
                              "blocks": 5, "bytes_read": 1234, "refining": True}


def test_the_view_has_moved_by_angle_or_by_distance():
    a = Camera(position=(0.0, 0.0, 0.0), viewport_height_px=100, direction=(0.0, 0.0, 1.0))
    turned = Camera(position=(0.0, 0.0, 0.0), viewport_height_px=100, direction=(0.1, 0.0, 1.0))
    shifted = Camera(position=(5.0, 0.0, 0.0), viewport_height_px=100, direction=(0.0, 0.0, 1.0))
    assert _ooc.view_moved(a, turned, 4.0, 0.03, 100.0)          # 5.7 degrees
    assert not _ooc.view_moved(a, turned, 6.0, 0.03, 100.0)
    assert _ooc.view_moved(a, shifted, 4.0, 0.03, 100.0)         # 5 voxels of 3
    assert not _ooc.view_moved(a, shifted, 4.0, 0.06, 100.0)


# -- with a GPU ------------------------------------------------------------------------

def _window(size):
    win = vtk.vtkRenderWindow()
    win.SetOffScreenRendering(1)
    win.SetSize(size, size)
    return win


@pytest.mark.skipif(not _can_render(), reason="needs macOS with a logged-in user, or "
                    "VISIVO_TEST_EGL_RENDER=1 on a host with a real EGL GPU")
def test_blocks_of_one_level_draw_the_colour_and_depth_of_the_whole_level():
    """Two blocks side by side of the same samples against one block: where the
    levels agree, the nearest first hit and the composited colour are those of
    the whole level (measured: identical in every pixel)."""
    n, size = 32, 96
    z, y, x = np.mgrid[0:n, 0:n, 0:n].astype(np.float32)
    c = (n - 1) / 2
    r = np.sqrt((x - c) ** 2 + (y - c) ** 2 + (z - c) ** 2)
    data = np.where(r < 10, 1.0 + 0.2 * np.sin(x / 3), 0.0).astype(np.float32)
    padded = np.pad(data, 1, mode="edge")

    prop = vtk.vtkVolumeProperty()
    colour = vtk.vtkColorTransferFunction()
    colour.AddRGBPoint(0, 0, 0, 0)
    colour.AddRGBPoint(1.2, 1, 0.5, 0.2)
    opacity = vtk.vtkPiecewiseFunction()
    for point in ((0, 0), (0.3, 0), (0.31, 0.3), (1.2, 0.6)):
        opacity.AddPoint(*point)
    prop.SetColor(colour)
    prop.SetScalarOpacity(opacity)
    prop.SetInterpolationTypeToLinear()

    win = _window(size)
    renderer = vtk.vtkRenderer()
    win.AddRenderer(renderer)
    blocks = _ooc.BlockVolumes(prop)
    blocks.attach(renderer)
    cam = renderer.GetActiveCamera()
    cam.SetPosition(c, c, c - 80)
    cam.SetFocalPoint(c, c, c)
    cam.SetViewUp(0, 1, 0)
    renderer.ResetCameraClippingRange()

    def block(x0, x1):
        crop = (max(x0 - 0.5, 0.0), min(x1 - 0.5, n - 1.0), 0.0, n - 1.0, 0.0, n - 1.0)
        return (padded, (-1.0, -1.0, -1.0), 1.0, crop)

    def shoot(blockset, order):
        blocks.replace(blockset)
        blocks.draw_in_order(order)
        blocks.SetRenderToImage(1)
        blocks.SetAutoAdjustSampleDistances(0)
        blocks.set_block_sample_distance(0.5)
        win.Render()
        mappers = blocks.drawn_mappers()
        colours = [S._image_pixels(m.GetColorImage, (size, size, 4)) for m in mappers]
        depths = [S._image_pixels(m.GetDepthImage, (size, size)) for m in mappers]
        return S.composite_blocks(colours), S.nearest_depth(depths), len(mappers)

    one_colour, one_depth, one = shoot({"whole": block(0, n)}, [])
    two_colour, two_depth, two = shoot({"a": block(0, n // 2), "b": block(n // 2, n)}, ["a", "b"])
    assert (one, two) == (1, 2)
    assert (one_depth < 1).mean() > 0.1
    np.testing.assert_allclose(two_depth, one_depth, atol=1e-4)
    np.testing.assert_array_equal(S.over_background(two_colour, (0, 0, 0)),
                                  S.over_background(one_colour, (0, 0, 0)))
    # A partial split (#926): a refined child and the parts of its siblings are
    # blocks of different sizes that tile the box; they too draw the whole level's pixels.
    three_colour, three_depth, three = shoot(
        {"a": block(0, n // 4), "b": block(n // 4, 3 * n // 4), "c": block(3 * n // 4, n)}, ["a", "b", "c"])
    assert three == 3
    np.testing.assert_allclose(three_depth, one_depth, atol=1e-4)
    # The seams are not on a pixel boundary as the centre one is: the pixel
    # columns that straddle a seam (measured: 1.35 % of the pixels) differ, the
    # rest are the whole level's exactly.
    differs = (S.over_background(three_colour, (0, 0, 0))
               != S.over_background(one_colour, (0, 0, 0))).any(axis=-1)
    assert differs.mean() < 0.03
    # A block hidden by the page's box draws nothing: it is not read back.
    blocks.set_user_crop((-0.5, n // 2 - 0.5, -0.5, n - 0.5, -0.5, n - 0.5))
    assert len(blocks.drawn_mappers()) == 1
    blocks.close() if hasattr(blocks, "close") else blocks.clear()


@pytest.mark.skipif(not _can_render(), reason="needs macOS with a logged-in user, or "
                    "VISIVO_TEST_EGL_RENDER=1 on a host with a real EGL GPU")
def test_real_parts_of_a_pyramid_node_draw_like_the_node_and_next_to_a_refined_child(tmp_path, monkeypatch):
    """Issue #926 with the real thing: the blocks are ``Node`` and ``Node.part``
    keys read from a pyramid by the session's ``_load`` (region, ghost samples,
    origin, spacing and crop box of each), drawn in the order ``_sort`` gives.

    * Data: each part's array (ghosts included) is the node's level array at
      its region, the neighbours' samples in the ghosts.
    * Eight parts of a level-1 node draw the pixels of that node as one block
      (the pixels where a ray crosses a seam differ by a few levels of 255), and
      the nearest first hit.
    * A refined child (level 0, spacing 1) next to seven parts (level 1,
      spacing 2) draws the node's picture to the level-0 tolerance on a smooth
      blob, and its depth to within a voxel."""
    from app.brick_lod import Node as N_
    from app.brick_pyramid import BrickPyramid, build_pyramid, default_pyramid_path
    monkeypatch.setenv("VISIVO_PYRAMID_DIR", str(tmp_path / "pyr"))
    monkeypatch.setattr(_ooc, "OOC_NODE", 16)
    monkeypatch.setattr(_ooc, "_PROXY_VOXELS", 20 ** 3)
    n, size = 64, 128
    z, y, x = np.mgrid[0:n, 0:n, 0:n].astype(np.float32)
    data = np.exp(-((x - 16) ** 2 + (y - 15) ** 2 + (z - 17) ** 2) / (2 * 8.0 ** 2)).astype(np.float32)
    path = tmp_path / "blob.fits"
    fits.PrimaryHDU(data).writeto(path)
    build_pyramid(path, default_pyramid_path(path), brick=8)
    ooc = _ooc.OutOfCoreCube(str(path), 0, "parts")

    node = N_(1, 0, 0, 0)                       # level 1, x/y/z 0..32 in level-0 voxels
    parts = [N_(1, 0, 0, 0, k) for k in range(8)]
    child = N_(0, 0, 0, 0)                      # the child of part 0: level 0, x/y/z 0..16

    # -- the data of a part: the node's level at its region, neighbours in the ghosts
    with BrickPyramid(default_pyramid_path(path)) as pyramid:
        full = pyramid.read_region(1, tuple(slice(0, m) for m in pyramid.shape(1)), ghost=1, edge="repeat")
    for part in parts:
        array, origin, spacing, crop = ooc._load(part)
        zs, ys, xs = _ooc.node_region(ooc.layout, 16, part)
        assert array.shape == (10, 10, 10) and spacing == 2.0
        np.testing.assert_array_equal(array, full[zs.start:zs.stop + 2, ys.start:ys.stop + 2, xs.start:xs.stop + 2])
        lo, hi = _ooc.node_box(ooc.layout, 16, part)
        assert tuple(origin) == tuple((r.start - 1) * 2.0 + 0.5 for r in (xs, ys, zs))
        assert crop == (max(lo[0] - 0.5, 0.0), min(hi[0] - 0.5, n - 1.0), max(lo[1] - 0.5, 0.0),
                        min(hi[1] - 0.5, n - 1.0), max(lo[2] - 0.5, 0.0), min(hi[2] - 0.5, n - 1.0))
        assert hi[0] - lo[0] == 16                          # one child's box, at the node's level

    prop = vtk.vtkVolumeProperty()
    colour = vtk.vtkColorTransferFunction()
    colour.AddRGBPoint(0, 0, 0, 0)
    colour.AddRGBPoint(1.0, 1, 0.5, 0.2)
    opacity = vtk.vtkPiecewiseFunction()
    for point in ((0, 0), (0.05, 0), (0.06, 0.2), (1.0, 0.7)):
        opacity.AddPoint(*point)
    prop.SetColor(colour)
    prop.SetScalarOpacity(opacity)
    prop.SetInterpolationTypeToLinear()
    win = _window(size)
    renderer = vtk.vtkRenderer()
    win.AddRenderer(renderer)
    blocks = _ooc.BlockVolumes(prop)
    blocks.attach(renderer)
    ooc.blocks = blocks
    eye = (16.0, 16.0, -70.0)
    cam = renderer.GetActiveCamera()
    cam.SetPosition(*eye)
    cam.SetFocalPoint(16, 16, 16)
    cam.SetViewUp(0, 1, 0)
    renderer.ResetCameraClippingRange()

    def shoot(keys):
        blocks.replace({k: ooc._cache.get(k) or ooc._load(k) for k in keys})
        ooc._sort(eye)
        blocks.SetRenderToImage(1)
        blocks.SetAutoAdjustSampleDistances(0)
        blocks.set_block_sample_distance(0.5)
        win.Render()
        mappers = blocks.drawn_mappers()
        colours = [S._image_pixels(m.GetColorImage, (size, size, 4)) for m in mappers]
        depths = [S._image_pixels(m.GetDepthImage, (size, size)) for m in mappers]
        return (S.over_background(S.composite_blocks(colours), (0, 0, 0)), S.nearest_depth(depths), len(mappers))

    whole_colour, whole_depth, one = shoot([node])
    parts_colour, parts_depth, eight = shoot(parts)
    mixed_colour, mixed_depth, seven_one = shoot([child] + parts[1:])
    assert (one, eight, seven_one) == (1, 8, 8)
    lit = (whole_depth < 1)
    assert lit.mean() > 0.05

    d = np.abs(parts_colour.astype(float) - whole_colour.astype(float))
    # Each part samples its own rays from its own entry: differences of a few levels
    # of 255 where a ray crosses a seam (measured: mean 0.2, 99th percentile 1,
    # 0.1 % of the pixels over 8; a part's region one voxel off gives a mean of 1.5).
    assert d.mean() < 0.6 and np.percentile(d, 99) < 4 and (d.max(axis=-1) > 8).mean() < 0.01
    assert (np.abs(parts_depth - whole_depth)[lit] > 1e-3).mean() < 0.01       # measured: none

    # The refined child is level 0 where the parts are level 1: the picture is
    # the node's to the level-0 tolerance, never a hole or a shifted block.
    err = np.abs(mixed_colour.astype(float) - whole_colour.astype(float))
    assert err.mean() < 1.5 and np.percentile(err, 99.9) < 40        # measured: 0.3 and 20
    both = lit & (mixed_depth < 1)
    assert (lit != (mixed_depth < 1)).mean() < 0.01
    # (window depth in units of the clipping range: a voxel is much smaller)
    near, far = renderer.GetActiveCamera().GetClippingRange()
    voxel = 1.0 / (far - near)
    assert np.median(np.abs(mixed_depth - whole_depth)[both]) < 1.5 * voxel
    blocks.close() if hasattr(blocks, "close") else blocks.clear()
    ooc.close()


def test_the_parts_of_a_split_node_are_drawn_back_to_front_with_its_refined_children(monkeypatch):
    """A refined child (level 0) and the parts of its siblings (level 1, one
    child's box each) order as the children of an octree do, for an eye on
    either side."""
    from types import SimpleNamespace
    from app.brick_lod import PyramidLayout
    monkeypatch.setattr(_ooc, "OOC_NODE", 16)
    from app.brick_pyramid import level_shapes
    shapes = level_shapes((64, 64, 256), 16)
    layout = PyramidLayout(16, shapes)
    # Node 16 (the test's OOC_NODE): level 1 covers 32 voxels, its children 16.
    keys = [Node(0, 0, 0, 0), _ooc.Node(1, 0, 0, 0, 1), Node(1, 1, 0, 0), Node(1, 2, 0, 0)]
    for eye_x, expected in ((-100.0, [3, 2, 1, 0]), (300.0, [0, 1, 2, 3])):
        drawn = []
        stub = SimpleNamespace(layout=layout, blocks=SimpleNamespace(
            nodes=set(keys), draw_in_order=lambda ordered: drawn.extend(ordered)))
        _ooc.OutOfCoreCube._sort(stub, (eye_x, 16.0, 16.0))
        assert drawn == [keys[i] for i in expected]


async def _session_frames(path, session_id: str, poses: int, crop=None):
    """The frames of ``poses`` successive identical poses (the page asks again
    while a frame says ``refining``): ``[(header, distance image)]``."""
    from app.render_session._process import RenderSessionProcess
    from tests.test_render_stereo_ooc import _depth
    session = RenderSessionProcess(session_id, str(path))
    await session.initialize()
    out = []
    try:
        await session.apply_command({"type": "set_threshold", "value": 0.5})
        if crop is not None:
            await session.apply_command({"type": "set_crop", "box": crop})
        for i in range(poses):
            await session.apply_command(pose(20 + i, 192, depth={"scale": 1}))
            out.append(_depth(await session.render_frame()))
    finally:
        await session.close()
    return out


@pytest.mark.skipif(not _can_render(), reason="needs macOS with a logged-in user, or "
                    "VISIVO_TEST_EGL_RENDER=1 on a host with a real EGL GPU")
async def test_a_session_draws_the_view_centre_from_finer_blocks(tmp_path, monkeypatch):
    from app.brick_pyramid import build_pyramid, default_pyramid_path
    from tests.test_render_stereo import _sphere, expected_distance
    path = tmp_path / "sphere.fits"
    _sphere(path)
    monkeypatch.setenv("VISIVO_PYRAMID_DIR", str(tmp_path / "pyr"))
    monkeypatch.setenv("VISIVO_RENDER_OUT_OF_CORE_BYTES", "1")
    monkeypatch.setenv("VISIVO_RENDER_OOC_NODE", "16")
    # 120k voxels: only level 1 of the cube (34^3 with ghosts) fits as one
    # block, and the blocks (18^3 each) can refine one node of level 1 to level 0.
    monkeypatch.setenv("VISIVO_RENDER_OOC_BUDGET_BYTES", str(4 * 120_000))
    monkeypatch.setenv("VISIVO_XR_MAX_BLOCKS", "16")
    build_pyramid(path, default_pyramid_path(path), brick=16)

    monkeypatch.setenv("VISIVO_XR_BLOCKS", "0")
    whole = await _session_frames(path, "blocks-off", 1)
    monkeypatch.setenv("VISIVO_XR_BLOCKS", "1")
    frames = await _session_frames(path, "blocks-on", 8)

    (h_whole, d_whole), = whole
    assert h_whole["volume"]["level_range"] == [1, 1] and h_whole["volume"]["blocks"] == 1
    assert [f[0]["volume"]["refining"] for f in frames][-1] is False
    h, d = frames[-1]
    volume = h["volume"]
    # The blocks reach level 0 (the whole level 1 was the best before), within the budget.
    assert volume["level_range"][0] == 0 and volume["blocks"] > 1
    assert sum(f[0]["volume"]["bytes_read"] for f in frames) > 0
    assert frames[-1][0]["volume"]["bytes_read"] == 0 and h["depth"]["source"] == "volume-first-hit"
    # The depth in the middle of the picture, where the blocks are finest, is
    # the sphere's front surface to the level-0 tolerance (measured: median 0.41
    # voxel, 95th percentile 1.03; the whole level 1: 0.96 and 1.54); the whole level 1
    # frame has the coarser one.
    size, voxel = 192, SIDE / N
    middle = (slice(size // 2 - 40, size // 2 + 40), slice(size // 2 - 40, size // 2 + 40))
    errors = []
    for depth in (d_whole, d):
        want = expected_distance(size, -IPD / 2)[middle]
        got = depth[:, :size][middle]
        both = np.isfinite(got) & np.isfinite(want)
        assert both.sum() > 0.8 * np.isfinite(want).sum()
        errors.append(np.abs(got[both] - want[both]) / voxel)
    assert np.median(errors[1]) < 0.5 and np.percentile(errors[1], 95) < 1.1
    assert np.median(errors[1]) <= np.median(errors[0]) + 1e-9


@pytest.mark.skipif(not _can_render(), reason="needs macOS with a logged-in user, or "
                    "VISIVO_TEST_EGL_RENDER=1 on a host with a real EGL GPU")
def test_a_block_out_of_one_eyes_view_does_not_appear_in_that_eye():
    """The blocks are chosen for both eyes' frusta, so one eye may have a block
    out of its view. VTK's culler then skips that block's render, and its
    render-to-image buffers keep the previous eye's picture and depth (measured
    here: the same mean opacity as before). Without the cullers
    (``_stereo.no_culling``) every block is rendered for every eye."""
    n, size = 32, 96
    z, y, x = np.mgrid[0:n, 0:n, 0:n].astype(np.float32)
    data = np.where((x - 16) ** 2 + (y - 16) ** 2 + (z - 16) ** 2 < 100, 1.0, 0.0).astype(np.float32)
    padded = np.pad(data, 1, mode="edge")
    prop = vtk.vtkVolumeProperty()
    colour = vtk.vtkColorTransferFunction()
    colour.AddRGBPoint(0, 0, 0, 0)
    colour.AddRGBPoint(1, 1, 0.5, 0.2)
    opacity = vtk.vtkPiecewiseFunction()
    for point in ((0, 0), (0.5, 0), (0.51, 0.5), (1, 0.6)):
        opacity.AddPoint(*point)
    prop.SetColor(colour)
    prop.SetScalarOpacity(opacity)
    win = _window(size)
    renderer = vtk.vtkRenderer()
    win.AddRenderer(renderer)
    blocks = _ooc.BlockVolumes(prop)
    blocks.attach(renderer)

    def block(x0, x1):
        crop = (max(x0 - 0.5, 0.0), min(x1 - 0.5, n - 1.0), 0.0, n - 1.0, 0.0, n - 1.0)
        return (padded, (-1.0, -1.0, -1.0), 1.0, crop)

    blocks.replace({"a": block(0, 16), "b": block(16, 32)})
    blocks.draw_in_order(["a", "b"])
    blocks.SetRenderToImage(1)
    blocks.SetAutoAdjustSampleDistances(0)
    blocks.set_block_sample_distance(0.5)
    cam = renderer.GetActiveCamera()

    def shoot(position, focal):
        cam.SetPosition(*position)
        cam.SetFocalPoint(*focal)
        cam.SetViewUp(0, 1, 0)
        cam.SetViewAngle(20)
        renderer.ResetCameraClippingRange()
        win.Render()
        mappers = blocks.drawn_mappers()
        opacity = [float(S._image_pixels(m.GetColorImage, (size, size, 4))[..., 3].sum()) for m in mappers]
        depth = [float((S._image_pixels(m.GetDepthImage, (size, size)) < 1).sum()) for m in mappers]
        return opacity, depth

    with S.no_culling(renderer):
        both_o, both_d = shoot((16, 16, -80), (16, 16, 16))          # both blocks in view
        assert min(both_o) > 0 and min(both_d) > 0
        # The other eye looks at block a alone: block b is outside its frustum.
        a_o, a_d = shoot((-6, 16, -80), (-6, 16, 16))
        assert a_o[0] > 0 and a_d[0] > 0
        assert a_o[1] == 0 and a_d[1] == 0
        # ...and nothing at all when it looks away from both.
        none_o, none_d = shoot((-60, 16, 16), (-60, 16, 100))
        assert none_o == [0.0, 0.0] and none_d == [0.0, 0.0]
    assert renderer.GetCullers().GetNumberOfItems() == 1             # put back
