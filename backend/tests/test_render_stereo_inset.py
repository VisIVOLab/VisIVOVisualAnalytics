"""The ray-traced inset of a still headset view, tier 2 (issue #896, epic #897).

Without a GPU: the inset's geometry (rectangle, narrowed projection, rays, the
box it reads), the marcher's transfer-function mode against cases with a known
answer, and the whole inset frame of a session-shaped object on a synthetic
sphere, in core and out of core from a synthetic pyramid (the region's level
and budget, its keeping and release), cancelled between bands of rows. With
one (a Mac with a logged-in user, or an EGL host): the inset against the
volume mapper's own frame of the same pose, within a stated bound.
"""
from __future__ import annotations

import io
import json
import types

import numpy as np
import pytest
from astropy.io import fits
from PIL import Image

from app import volume_raytrace as vr
from app.render_session import _stereo as S
from app.render_session import _stereo_inset as I
from tests.test_render_stereo import (DIST, IPD, N, RADIUS, SIDE, _can_render, _sphere,
                                      expected_distance, pose)

vtk = pytest.importorskip("vtk")

from app.render_session import _ooc  # noqa: E402
from app.render_session._common import SessionStats, _build_color_tf, _build_opacity_tf  # noqa: E402

VOXEL = SIDE / N                      # metres per voxel of the synthetic cube


# ── The pose, the rectangle, the narrowed projection ───────────────────────────


def test_a_pose_may_ask_for_an_inset_and_a_bad_one_is_refused():
    assert S.parse_pose(pose(1)).inset is None
    assert S.parse_pose(pose(1, inset=False)).inset is None
    assert S.parse_pose(pose(1, inset=True)).inset == I.DEFAULT_INSET_DEG
    assert S.parse_pose(pose(1, inset={"angle_deg": 20})).inset == 20.0
    assert S.parse_pose(pose(1, inset={})).inset == I.DEFAULT_INSET_DEG
    for bad in ("yes", {"angle_deg": 2}, {"angle_deg": 120}, {"angle_deg": "a"},
                {"angle_deg": float("nan")}, {"angle_deg": True}, [36]):
        with pytest.raises(ValueError, match="inset"):
            S.parse_pose(pose(1, inset=bad))


def test_the_rectangle_covers_the_angle_in_the_projections_own_perspective():
    p = S.parse_pose(pose(1, 400))
    # A 90 degree eye: clip x = tan(angle), so 36 degrees is tan(18 deg) = 0.325 of
    # the half width on each side of the middle.
    r36 = I.inset_rects(p.eyes, 400, 400, 36.0)
    for x, y, w, h in r36:
        assert w == h == round(np.tan(np.radians(18.0)) * 400)
        assert x == round(200 - w / 2) and y == round(200 - h / 2)
    r60 = I.inset_rects(p.eyes, 400, 400, 60.0)
    assert r60[0][2] > r36[0][2]
    # Wider than the eye: the whole buffer. A narrow eye: not above the buffer.
    assert I.inset_rects(p.eyes, 400, 400, 90.0)[0][2] == 400


def test_the_rectangle_is_the_same_size_in_both_eyes_and_stays_inside_the_buffer():
    # Asymmetric frusta (a headset's eyes are canted): the middles differ.
    c = pose(1, 300)
    for v, (l, r) in zip(c["views"], ((-0.9, 0.7), (-0.7, 0.9))):
        v["fov"] = {**v["fov"], "left": l, "right": r}
    p = S.parse_pose(c)
    left, right = I.inset_rects(p.eyes, 300, 300, 40.0)
    assert left[2:] == right[2:] and left[0] != right[0]
    for x, y, w, h in (left, right):
        assert 0 <= x and x + w <= 300 and 0 <= y and y + h <= 300


def test_the_narrowed_projection_puts_the_rectangle_over_the_whole_image():
    p = S.parse_pose(pose(1, 200))
    proj = p.eyes[0].projection
    rect = (30, 50, 80, 60)
    sub = I.sub_projection(proj, rect, 200, 200)
    rng = np.random.default_rng(3)
    for _ in range(20):
        point = np.array([*rng.uniform(-0.3, 0.3, 2), -rng.uniform(0.5, 2.0), 1.0])
        full = proj @ point
        ndc = full[:2] / full[3]
        px, py = (ndc[0] + 1) / 2 * 200, (1 - ndc[1]) / 2 * 200
        narrow = sub @ point
        u, v = (narrow[0] / narrow[3] + 1) / 2 * rect[2], (1 - narrow[1] / narrow[3]) / 2 * rect[3]
        # The same point is at (px - x, py - y) of an image that is the rectangle.
        assert (u, v) == pytest.approx((px - rect[0], py - rect[1]), abs=1e-6)
    # Depth rows are the projection's own.
    np.testing.assert_allclose(sub[2:], proj[2:])
    # The whole buffer as the rectangle: the projection itself.
    np.testing.assert_allclose(I.sub_projection(proj, (0, 0, 200, 200), 200, 200), proj)


def _insets(size=200, angle=36.0, **extra):
    p = S.parse_pose(pose(1, size, **extra))
    shape = (N, N, N)
    cams = [S.stereo_eye(e.view, e.projection, p.model, shape, p.z_stretch, p.aspect)
            for e in p.eyes]
    rects = I.inset_rects(p.eyes, size, size, angle)
    return p, cams, rects, [I.inset_eye(g, r, size, size) for g, r in zip(cams, rects)]


def test_a_ray_through_a_pixel_of_the_inset_lands_on_that_pixel_of_the_eye_buffer():
    p, cams, rects, insets = _insets()
    for ie, g, r in zip(insets, cams, rects):
        f = ie.fan
        for u, v in ((0.5, 0.5), (31.5, 12.5), (f.width - 0.5, f.height - 0.5)):
            point = f.eye + 20.0 * (f.d00 + u * f.ddx + v * f.ddy)
            e = g["view"] @ g["stretch"] @ np.append(point, 1.0)
            assert -e[2] == pytest.approx(20.0)                # t is the depth along the axis
            clip = g["depth_projection"] @ np.append(e[:3] * g["scale"], 1.0)
            ndc = clip[:2] / clip[3]
            assert ((ndc[0] + 1) / 2 * 200, (1 - ndc[1]) / 2 * 200) == pytest.approx(
                (r[0] + u, r[1] + v), abs=1e-6)


def _ray_span(eye, d, lo, hi, t_near, t_far):
    """The t range of ``eye + t d`` inside the box ``lo..hi`` and the planes."""
    t0, t1 = t_near, t_far
    for k in range(3):
        ta, tb = (lo[k] - eye[k]) / d[k], (hi[k] - eye[k]) / d[k]
        t0, t1 = max(t0, min(ta, tb)), min(t1, max(ta, tb))
    return t0, t1


def test_the_box_the_insets_see_holds_what_they_see_and_no_more():
    _, _, _, insets = _insets(angle=20.0)
    lo, hi = np.zeros(3), np.full(3, N - 1.0)
    a, b = I.view_box(insets, lo, hi)
    # The cube is 0.5 m across, 1 m ahead: a 20 degree cone is 0.35 m wide there,
    # most of the cube, and every sample the rays touch lies in the box.
    assert np.all(a >= lo) and np.all(b <= hi) and np.all(a % I.REGION_QUANTUM == 0)
    for ie in insets:
        f = ie.fan
        for u, v in ((0, 0), (f.width, f.height), (f.width / 2, f.height / 2)):
            d = f.d00 + u * f.ddx + v * f.ddy
            t0, t1 = _ray_span(f.eye, d, lo, hi, f.t_near, f.t_far)
            for t in np.linspace(t0, t1, 9):
                q = f.eye + t * d
                assert np.all(q >= a - 1e-6) and np.all(q <= b + 1e-6)
    # A narrower inset sees a smaller box, and a cube behind the eyes is not seen.
    small = I.view_box(_insets(angle=5.0)[3], lo, hi)
    assert np.all(small[1] - small[0] <= b - a)
    behind = I.view_box(_insets(angle=20.0, dist=-3.0)[3], lo, hi)
    assert behind is None


def test_a_thin_slab_across_the_view_is_seen_though_no_corner_ray_or_corner_of_it_is():
    """The frustum's corner rays all pass above and below a two-voxel slab, and
    no corner of the slab is inside the frustum; the central rays cross it."""
    _, _, _, insets = _insets(angle=5.0)
    lo, hi = np.array([0.0, 30.0, 0.0]), np.array([N - 1.0, 32.0, N - 1.0])
    for ie in insets:
        f = ie.fan
        for u, v in ((0, 0), (f.width, 0), (0, f.height), (f.width, f.height)):
            d = f.d00 + u * f.ddx + v * f.ddy
            t0, t1 = _ray_span(f.eye, d, lo, hi, f.t_near, f.t_far)
            assert t1 <= t0, "a corner ray hits the slab: the case is not the one meant"
    box = I.view_box(insets, lo, hi)
    assert box is not None
    a, b = box
    f = insets[0].fan
    d = f.d00 + 0.5 * f.width * f.ddx + 0.5 * f.height * f.ddy
    t0, t1 = _ray_span(f.eye, d, lo, hi, f.t_near, f.t_far)
    assert t1 > t0
    for t in (t0, t1):
        q = f.eye + t * d
        assert np.all(q >= a - 1e-6) and np.all(q <= b + 1e-6)


# ── The marcher in transfer-function mode ──────────────────────────────────────


def _tables(a_of_value, lo=0.0, hi=1.0, colour=(1.0, 0.5, 0.25)):
    """Tables for a constant colour and an opacity from the values ``lo..hi``."""
    c = vtk.vtkColorTransferFunction()
    c.AddRGBPoint(lo, *colour)
    c.AddRGBPoint(hi, *colour)
    o = vtk.vtkPiecewiseFunction()
    for x, a in a_of_value:
        o.AddPoint(x, a)
    return vr.transfer_tables(c, o)


def _fan(n=8, eye_z=-10.0, t_far=100.0):
    """Looking down +z from (c, c, eye_z) at an n x n image, 40 voxels wide at depth 40."""
    s = 1.0
    return vr.RayFan(eye=np.array([n / 2.0, n / 2.0, eye_z]),
                     d00=np.array([-n / 2.0 * s / 40.0 * 2, n / 2.0 * s / 40.0 * 2, 1.0]),
                     ddx=np.array([2 * s / 40.0, 0.0, 0.0]), ddy=np.array([0.0, -2 * s / 40.0, 0.0]),
                     t_near=0.0, t_far=t_far, width=n, height=n)


def test_a_uniform_slab_has_the_opacity_of_its_thickness():
    # A slab of value 1, five voxels thick, its edges ramps of one voxel (the
    # samples interpolate), the opacity 0.2 a voxel from 0.5 up (a ramp from
    # 0.4): the light is absorbed over 6.1 voxels (4.5 to 10.5 at full opacity
    # and the two ramps' halves), 1 - 0.8^6.1 whatever the step; the colour is
    # premultiplied.
    vol = np.zeros((16, 8, 8), np.float32)
    vol[5:11] = 1.0
    tab = _tables([(0.0, 0.0), (0.4, 0.0), (0.5, 0.2), (1.0, 0.2)])
    for step in (0.25, 0.5):
        out = vr.render_transfer(vol, tab, _fan(), grid_origin=(0, 0, 0), spacing=1.0,
                                 box=(0, 7, 0, 7, 0, 15), step=step)
        rgba, first = out
        mid = rgba[3:5, 3:5]
        assert mid[..., 3].mean() == pytest.approx(1 - 0.8 ** 6.1, abs=0.04)
        np.testing.assert_allclose(mid[..., 0] / mid[..., 3], 1.0, rtol=1e-4)
        np.testing.assert_allclose(mid[..., 2] / mid[..., 3], 0.25, rtol=1e-4)
        assert np.isfinite(first[3:5, 3:5]).all()
    # Empty volume: nothing, no depth.
    rgba, first = vr.render_transfer(np.zeros_like(vol), tab, _fan(), grid_origin=(0, 0, 0),
                                     spacing=1.0, box=(0, 7, 0, 7, 0, 15), step=0.5)
    assert rgba.max() == 0 and np.isinf(first).all()


def test_the_first_hit_is_where_the_opacity_starts_and_the_box_limits_the_picture():
    vol = np.zeros((16, 8, 8), np.float32)
    vol[8:] = 1.0
    tab = _tables([(0.0, 0.0), (0.4, 0.0), (0.5, 0.5), (1.0, 0.5)])
    fan = _fan()
    rgba, first = vr.render_transfer(vol, tab, fan, grid_origin=(0, 0, 0), spacing=1.0,
                                     box=(0, 7, 0, 7, 0, 15), step=0.5)
    # The eye is at z = -10 looking +z: depth t = z + 10; the surface lies a
    # sample or so before z = 8 (the samples interpolate across the step).
    hit = first[3:5, 3:5]
    assert np.all((hit > 17.0) & (hit < 18.5)), hit
    # A box that ends before the volume starts: nothing; one that starts after
    # its front: the picture begins there.
    cut, _ = vr.render_transfer(vol, tab, fan, grid_origin=(0, 0, 0), spacing=1.0,
                                box=(0, 7, 0, 7, 0, 6), step=0.5)
    assert cut.max() == 0
    _, cut_first = vr.render_transfer(vol, tab, fan, grid_origin=(0, 0, 0), spacing=1.0,
                                      box=(0, 7, 0, 7, 11, 15), step=0.5)
    assert np.all(cut_first[3:5, 3:5] > 20.5)
    # A window of a larger array (not contiguous) is drawn as the array is.
    big = np.zeros((20, 12, 12), np.float32)
    big[10:] = 1.0
    window = big[2:18, 2:10, 2:10]
    a, _ = vr.render_transfer(window, tab, fan, grid_origin=(2, 2, 2), spacing=1.0,
                              box=(2, 9, 2, 9, 2, 17), step=0.5)
    b, _ = vr.render_transfer(np.ascontiguousarray(window), tab, fan, grid_origin=(2, 2, 2),
                              spacing=1.0, box=(2, 9, 2, 9, 2, 17), step=0.5)
    np.testing.assert_array_equal(a, b)


def test_the_transfer_tables_are_the_functions_themselves_and_the_ends_are_held():
    c = vtk.vtkColorTransferFunction()
    c.AddRGBPoint(0.0, 0, 0, 0)
    c.AddRGBPoint(2.0, 1, 0.5, 0)
    o = vtk.vtkPiecewiseFunction()
    for x, a in ((0.0, 0.0), (0.9, 0.0), (1.0, 0.3), (2.0, 1.0)):
        o.AddPoint(x, a)
    tab = vr.transfer_tables(c, o)
    assert (tab.lo, tab.hi) == (0.0, 2.0)
    for x in (0.0, 0.5, 1.0, 1.7, 2.0):
        i = int(round(x * tab.scale))
        assert tab.alpha[i] == pytest.approx(o.GetValue(x), abs=2e-3)
        rgb = [0.0] * 3
        c.GetColor(x, rgb)
        assert tab.rgb[i] == pytest.approx(rgb, abs=2e-3)
    # Below the first drawn value the opacity is zero.
    assert tab.thr == pytest.approx(0.9, abs=1e-3)
    assert vr.transfer_tables(c, vtk.vtkPiecewiseFunction()).alpha.max() == 0


def test_the_marcher_stops_between_bands_when_told_to():
    vol = np.ones((16, 8, 8), np.float32)
    tab = _tables([(0.0, 0.1), (1.0, 0.1)])
    seen = []

    def abort():
        seen.append(1)
        return len(seen) > 2

    assert vr.render_transfer(vol, tab, _fan(32), grid_origin=(0, 0, 0), spacing=1.0,
                              box=(0, 7, 0, 7, 0, 15), step=0.5, band_rows=4, abort=abort) is None
    assert len(seen) == 3                       # asked before each band, stopped at the third
    assert vr.render_transfer(vol, tab, _fan(32), grid_origin=(0, 0, 0), spacing=1.0,
                              box=(0, 7, 0, 7, 0, 15), step=0.5, band_rows=4,
                              abort=lambda: False) is not None


def test_every_band_runs_under_the_one_parallel_lock(monkeypatch):
    held = []

    class Lock:
        def __enter__(self):
            held.append(1)

        def __exit__(self, *a):
            held.append(0)

    monkeypatch.setattr(vr, "PARALLEL", Lock())
    vol = np.ones((8, 8, 8), np.float32)
    tab = _tables([(0.0, 0.1), (1.0, 0.1)])
    vr.render_transfer(vol, tab, _fan(16), grid_origin=(0, 0, 0), spacing=1.0,
                       box=(0, 7, 0, 7, 0, 7), step=0.5, band_rows=4)
    assert held == [1, 0] * 4


# ── The whole inset frame, without a GPU ───────────────────────────────────────


def _sphere_values() -> np.ndarray:
    z, y, x = np.mgrid[0:N, 0:N, 0:N].astype(np.float32)
    c = (N - 1) / 2.0
    r = np.sqrt((x - c) ** 2 + (y - c) ** 2 + (z - c) ** 2)
    return np.where(r < RADIUS, 1.0, 0.0).astype(np.float32)


class _Session(I.InsetMixin):
    """What the inset needs of a render session: a volume, its transfer
    functions, and the stereo mode's attributes."""

    def __init__(self, data=None, ooc=None, threshold=0.5):
        data = _sphere_values() if data is None else data
        self._nz, self._ny, self._nx = data.shape
        self._image_data = None
        self._ooc = ooc
        if ooc is None:
            from vtk.util.numpy_support import numpy_to_vtk
            img = vtk.vtkImageData()
            img.SetDimensions(self._nx, self._ny, self._nz)
            self._flat = np.ascontiguousarray(data).ravel()
            arr = numpy_to_vtk(self._flat, deep=False, array_type=vtk.VTK_FLOAT)
            img.GetPointData().SetScalars(arr)
            self._arr = arr
            self._image_data = img
        self._volume = types.SimpleNamespace(GetVisibility=lambda: 1)
        self._iso_actor = None
        self._clip_plane = None
        self._crop_voxel = None
        self.view = types.SimpleNamespace(blend_mode=0, jpeg_quality=92)
        self.stats = SessionStats()
        self.session_id = "inset-test"
        vmin, vmax = float(data.min()), float(data.max())
        self._color_tf = _build_color_tf("Inferno", vmin, vmax)
        self._opacity_tf = _build_opacity_tf(vmin, vmax, threshold)


def _frame(session, p=None, **extra):
    p = p or S.parse_pose(pose(5, 192, depth={"scale": 1}, inset={"angle_deg": 60}, **extra))
    return session._render_inset_frame_on_thread(p), p


def _decode(frame):
    header, jpeg, depth = S.parse_frame(frame.to_bytes(ready=1.0, sent=1.0))
    d = header["depth"]
    dist = S.decode_depth(depth, d["width"], d["height"], d["z_near"], d["z_far"]) if d else None
    return header, np.asarray(Image.open(io.BytesIO(jpeg)).convert("RGB"), dtype=np.float32), dist


def test_the_inset_frame_is_a_stereo_frame_of_the_rectangles_with_its_tier_and_places():
    frame, p = _frame(_Session())
    header, img, dist = _decode(frame)
    rects = header["inset"]["eyes"]
    w, h = rects[0]["w"], rects[0]["h"]
    assert header["tier"] == 2 and header["pose_id"] == 5 and header["color"]["format"] == "jpeg"
    assert header["inset"]["of"] == {"width": 192, "height": 192}
    assert header["inset"]["angle_deg"] == 60.0 and 0 < header["inset"]["feather"] < 0.5
    assert [r["eye"] for r in rects] == ["left", "right"]
    assert header["eyes"] == [{"eye": "left", "x": 0, "y": 0, "width": w, "height": h},
                              {"eye": "right", "x": w, "y": 0, "width": w, "height": h}]
    assert img.shape == (h, 2 * w, 3) and (header["color"]["width"], header["color"]["height"]) == (2 * w, h)
    assert header["depth"]["source"] == "raytrace-first-hit" and dist.shape == (h, 2 * w)
    assert header["reprojection"] == "depth"
    assert header["volume"]["renderer"] == "raytrace" and header["volume"]["level"] == 0
    assert set(header["timing_ms"]) >= {"render", "depth", "encode"}
    # The same JSON survives the wire as the GPU frames' does.
    assert json.loads(json.dumps(header)) == header


def test_the_inset_is_the_sphere_where_the_geometry_says():
    session = _Session()
    frame, p = _frame(session)
    header, img, dist = _decode(frame)
    for i, ex in enumerate((-IPD / 2, IPD / 2)):
        r = header["inset"]["eyes"][i]
        want = expected_distance(192, ex)[r["y"]:r["y"] + r["h"], r["x"]:r["x"] + r["w"]]
        got = dist[:, i * r["w"]:(i + 1) * r["w"]]
        both = np.isfinite(got) & np.isfinite(want)
        assert both.sum() > 0.9 * np.isfinite(want).sum()
        err = np.abs(got[both] - want[both]) / VOXEL
        assert np.median(err) < 0.5 and np.percentile(err, 95) < 1.0
        lit = img[:, i * r["w"]:(i + 1) * r["w"]].max(axis=2) > 20
        assert abs(lit.mean() - np.isfinite(want).mean()) < 0.03


def test_without_depth_the_frame_says_so_and_a_video_request_still_gives_a_jpeg():
    p = S.parse_pose(pose(6, 128, depth=False, inset=True, frame_color="h264"))
    frame = _Session()._render_inset_frame_on_thread(p)
    header, jpeg, depth = S.parse_frame(frame.to_bytes())
    assert header["depth"] is None and depth is None and header["reprojection"] == "pose"
    assert header["color"]["format"] == "jpeg" and jpeg[:2] == b"\xff\xd8" and header["tier"] == 2


def test_a_look_the_marcher_does_not_draw_is_refused_with_its_reason():
    for change, why in ((lambda s: setattr(s.view, "blend_mode", 1), "MIP"),
                        (lambda s: setattr(s, "_iso_actor", types.SimpleNamespace(GetVisibility=lambda: 1)), "isosurface"),
                        (lambda s: setattr(s, "_volume", types.SimpleNamespace(GetVisibility=lambda: 0)), "no volume"),
                        (lambda s: setattr(s, "_clip_plane", object()), "clipping plane")):
        session = _Session()
        change(session)
        with pytest.raises(I.InsetUnavailable, match=why):
            session._render_inset_frame_on_thread(S.parse_pose(pose(1, 64, inset=True)))


def test_a_crop_limits_the_inset_to_the_box_and_the_region_follows_it():
    session = _Session()
    full, _ = _frame(session)
    session._crop_voxel = (0.0, 31.0, 0.0, N - 1.0, 0.0, N - 1.0)      # the left half of x
    half, _ = _frame(session)
    a, b = _decode(full)[1], _decode(half)[1]
    assert a.mean() > b.mean() * 1.3 and b.mean() > 0          # about half the sphere is left
    # Nothing of the cube left: an empty picture, no depth, no error.
    session._crop_voxel = (0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
    header, img, dist = _decode(_frame(session)[0])
    assert img.max() == 0 and not np.isfinite(dist).any()


def test_a_newer_request_in_the_pipe_drops_the_inset_between_two_bands():
    session = _Session()
    session.abort_probe = lambda: True
    # Not while the frame is waited for: only the push stream's may be dropped.
    assert session.abortable is False
    assert _frame(session)[0] is not None
    session.abortable = True
    assert _frame(session)[0] is None
    session.abort_probe = lambda: False
    assert _frame(session)[0] is not None


def test_an_inset_dropped_for_a_read_is_asked_again_by_the_next_poll():
    """A request in the pipe that is not a new pose (the levels, say) drops the
    inset; it must not be lost: the pose keeps it and the next poll draws it."""
    import asyncio
    from concurrent.futures import ThreadPoolExecutor

    from app.render_session import RenderSession

    class Session(S.StereoMixin):
        render_frame_if_changed = RenderSession.render_frame_if_changed
        _render_streamed_frame_on_thread = RenderSession._render_streamed_frame_on_thread
        abortable = False
        drawn = 0

        def _render_frame_on_thread(self):
            return self._render_xr_frame_on_thread()

        def _render_inset_frame_on_thread(self, p):
            if self.abortable and self.abort_probe():
                return None
            self.drawn += 1
            return types.SimpleNamespace(tier=2)

    async def run():
        s = Session()
        s._closed, s._cube_reader, s._render_lock, s._scene_version = False, None, asyncio.Lock(), 7
        s._xr_error, s._xr_pose = None, S.parse_pose(pose(9, 64, inset=True))
        with ThreadPoolExecutor(1) as executor:
            s._executor = executor
            s.abort_probe = lambda: True
            out, version = await s.render_frame_if_changed(6)
            assert out is None and version == 6, "an abandoned frame is not a version served"
            assert s._xr_pose.inset is not None, "the pose still holds its inset"
            s.abort_probe = lambda: False
            out, version = await s.render_frame_if_changed(version)
            assert out is not None and out.tier == 2 and s.drawn == 1
            assert s._xr_pose.inset is None
            assert (await s.render_frame_if_changed(version))[0] is None   # served once

    asyncio.run(run())


def test_a_served_pose_goes_on_without_its_inset():
    p = S.parse_pose(pose(9, 64, inset=True))
    served = I.inset_pose_served(p)
    assert served.inset is None and served.pose_id == 9 and p.inset == I.DEFAULT_INSET_DEG


# ── Out of core: the region ────────────────────────────────────────────────────


@pytest.fixture
def pyramid(tmp_path, monkeypatch):
    from app.brick_pyramid import build_pyramid, default_pyramid_path
    monkeypatch.setenv("VISIVO_PYRAMID_DIR", str(tmp_path / "pyr"))
    path = tmp_path / "sphere.fits"
    fits.PrimaryHDU(_sphere_values()).writeto(path)
    build_pyramid(path, default_pyramid_path(path), brick=8)
    ooc = _ooc.OutOfCoreCube(str(path), 0, "inset")
    ooc.blocks = _ooc.BlockVolumes(vtk.vtkVolumeProperty())
    yield ooc
    ooc.close()


def test_out_of_core_the_inset_reads_level_0_and_is_the_in_core_inset(pyramid):
    core, _ = _frame(_Session())
    session = _Session(ooc=pyramid)
    out, p = _frame(session)
    header, img, dist = _decode(out)
    v = header["volume"]
    assert v["out_of_core"] and v["level"] == 0 and v["levels"] == len(pyramid.layout.shapes)
    assert not v["cached"] and v["bytes"] <= I.raytrace_bytes() and v["read_ms"] >= 0
    # The region is a part of the cube, not the cube: ghosts and rounding only.
    assert 0 < np.prod(v["region_voxels"]) <= (N + 2) ** 3
    # The same picture as the in-core marcher's, sample for sample.
    _, ref, ref_dist = _decode(core)
    assert np.abs(img - ref).max() <= 2.0
    both = np.isfinite(dist) & np.isfinite(ref_dist)
    assert both.sum() > 0 and np.abs(dist[both] - ref_dist[both]).max() < 1e-3
    assert (np.isfinite(dist) == np.isfinite(ref_dist)).all()


def test_the_region_is_kept_for_the_next_inset_and_one_at_a_time(pyramid):
    session = _Session(ooc=pyramid)
    first, p = _frame(session)
    kept = pyramid._rt_region
    assert kept is not None and not first.header["volume"]["cached"]
    # The head's jitter: the same region, not read again.
    moved = pose(6, 192, depth={"scale": 1}, inset={"angle_deg": 60})
    moved["model"][12] += 0.0005                       # 0.5 mm
    again, _ = _frame(session, S.parse_pose(moved))
    assert again.header["volume"]["cached"] and again.header["volume"]["read_ms"] == 0.0
    assert pyramid._rt_region.array is kept.array
    # A look the region was not made for (the log scale): made again, the old let go.
    session2 = _Session(ooc=pyramid)
    pyramid.blocks.log_floor = -1.0
    import weakref
    old = weakref.ref(kept.array)
    del kept                                           # the test's own hold
    alive_during_read = []
    read = pyramid.pyramid.read_region
    pyramid.pyramid.read_region = lambda *a, **k: (alive_during_read.append(old() is not None), read(*a, **k))[1]
    third, _ = _frame(session2)
    assert alive_during_read == [False], "the old region was still held while the new one was read"
    assert not third.header["volume"]["cached"] and pyramid._rt_region.array is not old()
    # Stereo stops (xr_stop) or the cube closes: nothing is kept.
    session2._release_inset_on_thread()
    assert pyramid._rt_region is None
    _frame(session2)
    assert pyramid._rt_region is not None
    pyramid.release_files()
    assert pyramid._rt_region is None


def test_a_region_over_the_budget_is_read_at_a_coarser_level_and_says_so(pyramid, monkeypatch):
    session = _Session(ooc=pyramid)
    whole = (N + 2) ** 3 * 4
    monkeypatch.setenv("VISIVO_VR_RAYTRACE_BYTES", str(whole // 4))
    out, _ = _frame(session)
    v = out.header["volume"]
    assert v["level"] >= 1 and v["bytes"] <= whole // 4
    # The inset is still drawn from it (a coarser sphere, the same place).
    img = _decode(out)[1]
    assert img.max() > 20
    # Under the coarsest level's region: unavailable, with the variable named.
    monkeypatch.setenv("VISIVO_VR_RAYTRACE_BYTES", "64")
    with pytest.raises(I.InsetUnavailable, match="VISIVO_VR_RAYTRACE_BYTES"):
        _frame(session)
    monkeypatch.setenv("VISIVO_VR_RAYTRACE_BYTES", "garbage")
    assert I.raytrace_bytes() == I.DEFAULT_RAYTRACE_BYTES


def test_the_region_is_drawn_through_the_blocks_log_and_mask(pyramid):
    blocks = pyramid.blocks
    blocks.log_floor = -3.0
    region = pyramid.raytrace_region((0, N - 1, 0, N - 1, 0, N - 1), 10 ** 9)
    from app.render_session._common import to_log10
    inside = region.array[N // 2 + 1, N // 2 + 1, N // 2 + 1]       # one ghost sample on each side
    assert inside == pytest.approx(0.0)                              # log10(1)
    assert region.array.min() == pytest.approx(-3.0)                 # log10 of the zeros: the floor
    assert to_log10(np.array([0.0], np.float32), -3.0)[0] == -3.0


# ── Against the volume mapper's own frame (a GPU) ──────────────────────────────


@pytest.mark.skipif(not _can_render(), reason="needs macOS with a logged-in user, or "
                    "VISIVO_TEST_EGL_RENDER=1 on a host with a real EGL GPU")
async def test_the_inset_looks_like_the_volume_mappers_frame_of_the_same_pose(tmp_path):
    """The marcher and the mapper draw the same colours from the same transfer
    functions: on a sphere whose edge is soft (a ramp over ten voxels, so the
    opacity ramp and the colour map both show) the lit pixels of the inset
    differ from the mapper's by less than 3 grey levels on average and 8 at the
    95th percentile, and the first hits agree within half a voxel (median)."""
    from app.render_session._process import RenderSessionProcess

    z, y, x = np.mgrid[0:N, 0:N, 0:N].astype(np.float32)
    c = (N - 1) / 2.0
    r = np.sqrt((x - c) ** 2 + (y - c) ** 2 + (z - c) ** 2)
    data = (np.clip((24 - r) / 10.0, 0, 1) ** 1.5 * (0.6 + 0.4 * np.sin(x / 5.0) * np.cos(y / 7.0))
            ).astype(np.float32)
    data /= data.max()
    path = tmp_path / "soft.fits"
    fits.PrimaryHDU(data).writeto(path)
    size = 256
    session = RenderSessionProcess("inset896", str(path))
    await session.initialize()
    try:
        await session.apply_command({"type": "set_threshold", "value": 0.1})
        await session.apply_command(pose(1, size, dist=0.65, depth={"scale": 1}))
        gpu = await session.render_frame()
        await session.apply_command(pose(2, size, dist=0.65, depth={"scale": 1},
                                         inset={"angle_deg": 70}))
        inset = await session.render_frame()
        # The inset was answered once: the next frame is the GPU's again.
        await session.apply_command(pose(3, size, dist=0.65, depth={"scale": 1}))
        after = await session.render_frame()
        # MIP is not drawn by the marcher: the answer is the GPU's frame, with the reason.
        await session.apply_command({"type": "set_blend_mode", "mode": 1})
        await session.apply_command(pose(4, size, dist=0.65, inset=True))
        mip = await session.render_frame()
    finally:
        await session.close()
    h1, a, d1 = _decode(gpu)
    h2, b, d2 = _decode(inset)
    assert h1["tier"] == 1 and h2["tier"] == 2 and "inset" not in h1
    assert _decode(after)[0]["tier"] == 1 and _decode(after)[0]["pose_id"] == 3
    assert mip.header["tier"] == 1 and "MIP" in mip.header["inset_unavailable"]
    for i in range(2):
        r = h2["inset"]["eyes"][i]
        ref = a[r["y"]:r["y"] + r["h"], i * size + r["x"]:i * size + r["x"] + r["w"]]
        got = b[:, i * r["w"]:(i + 1) * r["w"]]
        lit = ref.max(axis=2) > 20
        assert lit.sum() > 500
        diff = np.abs(ref - got).mean(axis=2)
        assert diff[lit].mean() < 3.0 and np.percentile(diff[lit], 95) < 8.0
        gd = d1[r["y"]:r["y"] + r["h"], i * size + r["x"]:i * size + r["x"] + r["w"]]
        md = d2[:, i * r["w"]:(i + 1) * r["w"]]
        both = np.isfinite(gd) & np.isfinite(md)
        assert both.sum() > 0.9 * np.isfinite(gd).sum()
        assert np.median(np.abs(gd[both] - md[both])) / VOXEL < 0.5
