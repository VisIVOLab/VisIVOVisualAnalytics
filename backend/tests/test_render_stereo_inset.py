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
from app.render_session._clip_plane import parse_clip_plane  # noqa: E402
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


def test_the_inset_may_ask_for_its_encoding_and_an_unknown_one_is_refused_issue_938():
    assert S.parse_pose(pose(1, inset={"angle_deg": 20})).inset_format == "jpeg"
    assert S.parse_pose(pose(1, inset=True)).inset_format == "jpeg"
    for fmt in ("jpeg", "webp", "webp-lossless"):
        assert S.parse_pose(pose(1, inset={"format": fmt})).inset_format == fmt
    for bad in ("png", "WEBP", None, 3):
        with pytest.raises(ValueError, match="inset.format"):
            S.parse_pose(pose(1, inset={"format": bad}))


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


def _march(vol, tab, **kw):
    return vr.render_transfer(vol, tab, _fan(), grid_origin=(0, 0, 0), spacing=1.0,
                              box=(0, 7, 0, 7, 0, 15), step=kw.pop("step", 0.5), **kw)


def test_mip_and_minip_take_the_ray_s_extreme_through_the_tables_once_and_have_no_depth():
    # The opacity is the value; one colour. A plateau of 0.8 in a field of 0.2:
    # the maximum is the plateau's opacity whatever the step (no step
    # correction: the mapper draws these blends so), the minimum the field's.
    tab = _tables([(0.0, 0.0), (1.0, 1.0)])
    hill = np.full((16, 8, 8), 0.2, np.float32)
    hill[5:11] = 0.8
    pit = np.full((16, 8, 8), 0.9, np.float32)
    pit[5:11] = 0.3
    for step in (0.25, 0.5, 1.0):
        rgba, first = _march(hill, tab, mode="mip", step=step)
        mid = rgba[3:5, 3:5]
        np.testing.assert_allclose(mid[..., 3], 0.8, atol=1e-3)
        np.testing.assert_allclose(mid[..., 0], 0.8, atol=1e-3)           # premultiplied
        np.testing.assert_allclose(mid[..., 2], 0.2, atol=1e-3)
        assert np.isinf(first).all()
        rgba, first = _march(pit, tab, mode="minip", step=step)
        np.testing.assert_allclose(rgba[3:5, 3:5, 3], 0.3, atol=1e-3)
        assert np.isinf(first).all()
    # Every ray that crosses the box has its extreme, whatever its jittered start.
    rgba, _ = _march(hill, tab, mode="mip", step=4.0)
    assert (rgba[..., 3] >= 0.19).all()


def test_clipping_planes_start_and_end_the_rays_and_a_slab_is_two():
    # The slab of the opacity test (value 1, z 5 to 10, 0.2 a voxel): kept from
    # the plane z = 8 up, 2 voxels of it at full opacity and the top ramp's
    # half, 1 - 0.8^2.5; the first hit cannot be in front of the plane.
    vol = np.zeros((16, 8, 8), np.float32)
    vol[5:11] = 1.0
    tab = _tables([(0.0, 0.0), (0.4, 0.0), (0.5, 0.2), (1.0, 0.2)])
    up = np.array([0.0, 0.0, 1.0])
    rgba, first = _march(vol, tab, clip_planes=[(up, 8.0)])
    assert rgba[3:5, 3:5, 3].mean() == pytest.approx(1 - 0.8 ** 2.5, abs=0.05)
    assert np.all(first[3:5, 3:5] >= 18.0 - 1e-3)                    # depth = z + 10
    # The side the other normal keeps: the front half, z up to 8: 3 voxels and a ramp's half.
    rgba, first = _march(vol, tab, clip_planes=[(-up, -8.0)])
    assert rgba[3:5, 3:5, 3].mean() == pytest.approx(1 - 0.8 ** 3.5, abs=0.05)
    assert np.all(first[3:5, 3:5] < 17.9)
    # A slab, z 7 to 9: two voxels at full opacity.
    rgba, _ = _march(vol, tab, clip_planes=[(up, 7.0), (-up, -9.0)])
    assert rgba[3:5, 3:5, 3].mean() == pytest.approx(1 - 0.8 ** 2.0, abs=0.04)
    # A plane the ray runs along and that keeps nothing of the picture, and one that keeps all of it.
    none, first = _march(vol, tab, clip_planes=[(np.array([1.0, 0.0, 0.0]), 20.0)])
    assert none.max() == 0 and np.isinf(first).all()
    all_, _ = _march(vol, tab, clip_planes=[(up, -100.0)])
    np.testing.assert_allclose(all_, _march(vol, tab)[0])
    # In MIP the planes limit the ray as well: the plateau at z 5..10 is cut away above z = 12.
    hill = np.full((16, 8, 8), 0.2, np.float32)
    hill[5:11] = 0.8
    rgba, _ = _march(hill, _tables([(0.0, 0.0), (1.0, 1.0)]), mode="mip", clip_planes=[(up, 12.0)])
    assert rgba[3:5, 3:5, 3].mean() == pytest.approx(0.2, abs=1e-3)


def test_the_isosurface_is_the_first_crossing_lit_by_the_headlight_from_either_side():
    # A field R - r: the sphere of radius 3 about (3.5, 3.5, 8). Looking down
    # +z from z = -10 the rays through the middle meet it at z = 5 (depth 15),
    # head on: the full diffuse term; towards the silhouette it falls to zero.
    z, y, x = np.mgrid[0:16, 0:8, 0:8].astype(np.float32)
    r = np.sqrt((x - 3.5) ** 2 + (y - 3.5) ** 2 + (z - 8.0) ** 2)
    tab = _tables([(-5.0, 1.0), (5.0, 1.0)], lo=-5.0, hi=5.0)
    fan = _fan()
    u, v = np.meshgrid(np.arange(8) + 0.5, np.arange(8) + 0.5)
    d = fan.d00 + u[..., None] * fan.ddx + v[..., None] * fan.ddy
    o = fan.eye - np.array([3.5, 3.5, 8.0])
    b, c = (d * o).sum(-1), (d * d).sum(-1)
    disc = b * b - c * (o @ o - 9.0)
    exact = np.where(disc >= 0, (-b - np.sqrt(np.abs(disc))) / c, np.inf)[::-1]   # rows bottom first
    for field, sign in ((3.0 - r, 1.0), (r - 3.0, -1.0)):
        rgba, first = _march(field.astype(np.float32), tab, mode="iso", iso=0.0,
                             iso_rgb=(1.0, 0.5, 0.25))
        mid = rgba[3:5, 3:5]
        np.testing.assert_allclose(first[3:5, 3:5], exact[3:5, 3:5], atol=0.12)   # trilinear, not the sphere
        assert np.all(mid[..., 3] == 1.0) and mid[..., 0].min() > 0.85
        np.testing.assert_allclose(mid[..., 1] / mid[..., 0], 0.5, rtol=1e-3)
        # Every pixel the sphere covers is opaque; the rim is darker than the middle.
        drawn = rgba[..., 3] == 1.0
        assert drawn.sum() >= 12 and np.array_equal(drawn, np.isfinite(exact))
        assert rgba[..., 0][drawn].max() > 2 * rgba[..., 0][drawn].min()
    # The normals go through ``normal_matrix``: a light along the axis seen
    # through a matrix that turns z into x sees the sphere's side, not its front.
    turned = np.array([[0.0, 0.0, 1.0], [0.0, 1.0, 0.0], [1.0, 0.0, 0.0]])
    rgba, _ = _march((3.0 - r).astype(np.float32), tab, mode="iso", iso=0.0, normal_matrix=turned)
    assert rgba[3:5, 3:5, 0].max() < 0.3
    # The surface is open where the volume ends: a volume that is above the
    # iso value everywhere has no crossing, whatever the rays' rounding at its faces.
    rgba, first = _march(np.ones((16, 8, 8), np.float32), tab, mode="iso", iso=0.5)
    assert np.isinf(first).all() and rgba.max() == 0
    rng = np.random.default_rng(1)
    for _ in range(10):
        wobble = _fan()
        wobble = vr.RayFan(wobble.eye + rng.normal(0, 0.3, 3), wobble.d00 + rng.normal(0, 0.02, 3),
                           wobble.ddx, wobble.ddy, wobble.t_near, wobble.t_far, 8, 8)
        _, first = vr.render_transfer(np.ones((16, 8, 8), np.float32), tab, wobble, grid_origin=(0, 0, 0),
                                      spacing=1.0, box=(0, 7, 0, 7, 0, 15), step=0.5, mode="iso", iso=0.5)
        assert np.isinf(first).all()
    with pytest.raises(ValueError, match="value"):
        _march(vol := np.zeros((16, 8, 8), np.float32), tab, mode="iso")
    with pytest.raises(ValueError, match="mode"):
        _march(vol, tab, mode="sum")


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


def test_the_webp_encoders_give_the_eyes_back_rows_top_first_and_lossless_exactly_issue_938():
    rng = np.random.default_rng(3)
    h, w2 = 24, 40
    rgb = rng.integers(0, 256, (h, w2, 3), dtype=np.uint8)
    rgba = np.ascontiguousarray(np.dstack([rgb, np.full((h, w2), 255, np.uint8)])[::-1])   # bottom row first
    back = np.asarray(Image.open(io.BytesIO(S.eyes_webp(rgba, 95, lossless=True))).convert("RGB"))
    assert np.array_equal(back, rgb)
    ramp = np.dstack([np.tile(np.linspace(0, 255, w2, dtype=np.uint8), (h, 1))] * 3)
    smooth = np.ascontiguousarray(np.dstack([ramp, np.full((h, w2), 255, np.uint8)])[::-1])
    lossy = np.asarray(Image.open(io.BytesIO(S.eyes_webp(smooth, 95))).convert("RGB"), dtype=np.float32)
    assert np.abs(lossy - ramp).mean() < 3.0


@pytest.mark.parametrize("fmt, lossless", [("webp", False), ("webp-lossless", True)])
def test_an_inset_asked_as_webp_comes_as_webp_with_the_same_picture_issue_938(fmt, lossless):
    session = _Session()
    frame, _ = _frame(session, S.parse_pose(pose(5, 192, depth={"scale": 1}, inset={"angle_deg": 60, "format": fmt})))
    header, img, dist = _decode(frame)
    assert header["tier"] == 2 and header["color"]["format"] == "webp" and header["color"]["lossless"] is lossless
    assert frame.color[:4] == b"RIFF" and frame.color[8:12] == b"WEBP"
    assert dist is not None and header["depth"]["source"] == "raytrace-first-hit"
    assert img.shape == (header["color"]["height"], header["color"]["width"], 3)
    # The picture is the JPEG's (a lossy one at quality 92, the session's), within the codecs' error.
    jpeg_img = _decode(_frame(session)[0])[1]
    assert np.abs(img - jpeg_img).mean() < 4.0


def test_a_session_without_a_volume_or_a_transfer_function_is_refused_with_its_reason():
    for change, why in ((lambda s: setattr(s, "_volume", types.SimpleNamespace(GetVisibility=lambda: 0)), "no volume"),
                        (lambda s: setattr(s, "_opacity_tf", None), "transfer function")):
        session = _Session()
        change(session)
        with pytest.raises(I.InsetUnavailable, match=why):
            session._render_inset_frame_on_thread(S.parse_pose(pose(1, 64, inset=True)))


def _surface(session, value=0.5, spacing=2.0):
    """The session in isosurface mode: the volume hidden, the surface on show,
    made by tier 1 from samples ``spacing`` apart (a coarser surface than the
    inset's level 0, so that there is something to refine)."""
    session._surface_spacing = lambda: spacing
    session._volume = types.SimpleNamespace(GetVisibility=lambda: 0)
    session._iso_actor = types.SimpleNamespace(GetVisibility=lambda: 1)
    session.view.threshold = value
    return session


def test_mip_and_minip_are_drawn_and_have_no_depth_as_the_mappers_frames_have_none():
    for blend, name in ((1, "MIP"), (2, "MinIP")):
        session = _Session(1.0 - 0.5 * _sphere_values(), threshold=0.1)
        session.view.blend_mode = blend
        frame, _ = _frame(session)
        header, img, dist = _decode(frame)
        assert header["tier"] == 2 and header["volume"]["renderer"] == "raytrace"
        assert header["depth"] is None and dist is None and header["reprojection"] == "pose"
        assert header["depth_unavailable"] == f"no first-hit depth in {name}"
        assert (img.max(axis=2) > 20).mean() > 0.2          # the cube's footprint, lit


def test_the_isosurface_inset_is_drawn_only_where_it_refines_the_surface_of_tier_1(pyramid, monkeypatch):
    p = S.parse_pose(pose(2, 96, inset=True))
    # In core the surface is made from the cube itself, and out of core from a
    # proxy of the cube's size when it fits 256^3: level 0, nothing to refine,
    # and the tier-1 frame answers (before any region is read).
    for session in (_surface(_Session(), spacing=1.0), _surface(_Session(ooc=pyramid), spacing=1.0)):
        with pytest.raises(I.InsetUnavailable, match=I.ISO_FULL_RESOLUTION):
            session._render_inset_frame_on_thread(p)
    assert pyramid._rt_region is None
    # The real thing: an in-core session's surface comes from its own image.
    plain = _Session()
    plain._volume = types.SimpleNamespace(GetVisibility=lambda: 0)
    plain._iso_actor = types.SimpleNamespace(GetVisibility=lambda: 1)
    plain.view.threshold = 0.5
    assert plain._surface_spacing() == 1.0
    with pytest.raises(I.InsetUnavailable, match="full resolution"):
        plain._render_inset_frame_on_thread(p)
    # A proxy of every other voxel (a cube over 256^3): the inset's level 0 refines it.
    pyramid.proxy_grid = ((0.5, 0.5, 0.5), 2.0)
    assert _Session(ooc=pyramid)._surface_spacing() == 2.0       # out of core: the proxy's
    out = _surface(_Session(ooc=pyramid), spacing=2.0)._render_inset_frame_on_thread(p)
    assert out.header["tier"] == 2 and out.header["volume"]["level"] == 0
    # ... but not when the budget only gives it the proxy's own level: the region is let go.
    monkeypatch.setenv("VISIVO_VR_RAYTRACE_BYTES", str((N + 2) ** 3 * 4 // 4))
    with pytest.raises(I.InsetUnavailable, match="full resolution"):
        _surface(_Session(ooc=pyramid), spacing=2.0)._render_inset_frame_on_thread(p)
    assert pyramid._rt_region is None


def test_the_isosurface_is_drawn_with_its_surface_depth_and_ignores_the_crop():
    session = _surface(_Session())
    frame, _ = _frame(session)
    header, img, dist = _decode(frame)
    assert header["tier"] == 2 and header["depth"]["source"] == "raytrace-surface"
    for i, ex in enumerate((-IPD / 2, IPD / 2)):
        r = header["inset"]["eyes"][i]
        want = expected_distance(192, ex)[r["y"]:r["y"] + r["h"], r["x"]:r["x"] + r["w"]]
        got = dist[:, i * r["w"]:(i + 1) * r["w"]]
        both = np.isfinite(got) & np.isfinite(want)
        assert both.sum() > 0.9 * np.isfinite(want).sum()
        # The 0.5 level of a voxelised sphere lies within half a voxel of its radius.
        assert np.median(np.abs(got[both] - want[both])) / VOXEL < 0.75
        lit = img[:, i * r["w"]:(i + 1) * r["w"]].max(axis=2)
        # Head-on in the middle, grazing towards the silhouette.
        assert lit[lit.shape[0] // 2 - 2:lit.shape[0] // 2 + 3, lit.shape[1] // 2 - 2:lit.shape[1] // 2 + 3].mean() \
            > 1.5 * lit[np.isfinite(got) & (lit > 0)].min()
    # The surface actor is not cropped by the volume mapper's box: nor is the inset.
    cropped = _surface(_Session())
    cropped._crop_voxel = (-0.5, N / 2.0, -0.5, N / 2.0, -0.5, N / 2.0)
    again, _ = _frame(cropped)
    np.testing.assert_array_equal(_decode(again)[1], img)


def test_a_clipping_plane_starts_the_rays_at_it_and_its_section_is_in_front():
    plain, _ = _frame(_Session())
    h0, img0, d0 = _decode(plain)
    centre = float(N - 1) / 2.0
    # Keep the far half (the eye is at +z): the first hit of the middle rays is the
    # plane, the sphere's radius further than its front surface.
    far = _Session()
    far._clip_plane = parse_clip_plane({"origin": [centre] * 3, "normal": [0, 0, -1]})
    h1, img1, d1 = _decode(_frame(far)[0])
    mid = np.s_[d0.shape[0] // 2 - 2:d0.shape[0] // 2 + 3, d0.shape[1] // 4 - 2:d0.shape[1] // 4 + 3]
    assert h1["tier"] == 2 and h1["depth"]["source"] == "raytrace-first-hit"
    assert np.median(d1[mid] - d0[mid]) / VOXEL == pytest.approx(RADIUS, abs=2.0)
    # The near half is kept: the front is untouched.
    near = _Session()
    near._clip_plane = parse_clip_plane({"origin": [centre] * 3, "normal": [0, 0, 1]})
    _, _, d2 = _decode(_frame(near)[0])
    np.testing.assert_allclose(d2[mid], d0[mid], atol=VOXEL)
    # With the page's own functions the section is composited in front: red at
    # the section's opacity over the volume, at the plane's depth.
    section = _Session()
    section._clip_plane = parse_clip_plane({"origin": [centre] * 3, "normal": [0, 0, -1],
                                            "section_opacity": 0.85})
    section.view.explicit_tf = ([[0.0, 1.0, 0.0, 0.0], [1.0, 1.0, 0.0, 0.0]],
                                [[0.0, 0.0], [0.4, 0.0], [0.5, 1.0], [1.0, 1.0]])
    h3, img3, d3 = _decode(_frame(section)[0])
    centre_px = (img3.shape[0] // 2, img3.shape[1] // 4)
    assert img1[centre_px][1] > 150 and img3[centre_px][1] < 0.3 * img1[centre_px][1] + 5
    np.testing.assert_allclose(d3[mid], d1[mid], atol=VOXEL)
    # The planes the marcher takes are the ones the page keeps (ClipPlane.keeps).
    rng = np.random.default_rng(3)
    pts = rng.uniform(0, N, size=(200, 3))
    for spec in ({"origin": [10, 20, 30], "normal": [1, 2, -1]},
                 {"origin": [30, 30, 30], "normal": [0, 1, 1], "thickness": 12.0}):
        clip = parse_clip_plane(spec)
        kept = np.ones(len(pts), bool)
        for n, c in I.clip_planes(clip):
            kept &= pts @ n >= c
        np.testing.assert_array_equal(kept, clip.keeps(pts))
    assert I.clip_planes(None) == []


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

    class Session(S.StereoMixin, I.InsetMixin):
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


def test_the_region_is_read_in_slabs_that_can_be_given_up_and_leave_nothing_kept(pyramid, monkeypatch):
    whole = pyramid.raytrace_region((0, N - 1, 0, N - 1, 0, N - 1), 10 ** 9)
    ref = whole.array.copy()
    pyramid.release_raytrace()
    # Slabs of 5 planes: the region is the one read whole, ghosts and borders included.
    monkeypatch.setattr(_ooc, "RAYTRACE_SLAB_BYTES", 4 * (N + 2) * (N + 2) * 5)
    reads = []
    real = pyramid.pyramid.read_region
    pyramid.pyramid.read_region = lambda *a, **k: (reads.append(a[1][0]), real(*a, **k))[1]
    slabbed = pyramid.raytrace_region((0, N - 1, 0, N - 1, 0, N - 1), 10 ** 9)
    assert len(reads) > 5
    np.testing.assert_array_equal(slabbed.array, ref)
    assert slabbed.origin == whole.origin and slabbed.level == whole.level
    # Given up after two slabs: None, nothing kept, and the next call is a whole new read.
    pyramid.release_raytrace()
    reads.clear()
    answers = iter([False, False, True])
    assert pyramid.raytrace_region((0, N - 1, 0, N - 1, 0, N - 1), 10 ** 9,
                                   abort=lambda: next(answers)) is None
    assert len(reads) == 2 and pyramid._rt_region is None
    again = pyramid.raytrace_region((0, N - 1, 0, N - 1, 0, N - 1), 10 ** 9)
    assert not again.cached
    np.testing.assert_array_equal(again.array, ref)


def test_the_levels_choice_leaves_room_for_the_two_slabs_of_the_read(pyramid):
    """Region plus the slab read and its log copy is within the budget, also for a
    region that is wide and shallow (one plane of it is most of the budget)."""
    box = (0, N - 1, 0, N - 1, 0, N - 1)
    whole = pyramid.raytrace_region(box, 10 ** 9)
    region_bytes = whole.array.nbytes
    pyramid.release_raytrace()
    # A budget that holds the region at level 0 but not the region and two slabs:
    # the level is coarser than 0, where it fits.
    tight = pyramid.raytrace_region(box, region_bytes + 4 * (N + 2) * (N + 2))
    assert tight.level > 0
    assert tight.array.nbytes + 2 * 12 * (N // 2 + 3) ** 2 <= region_bytes + 4 * (N + 2) * (N + 2) + 1
    pyramid.release_raytrace()
    # Plenty: level 0 as before.
    assert pyramid.raytrace_region(box, 8 * region_bytes).level == 0


def test_a_flat_region_judges_each_level_on_its_own_slab_reserve(pyramid):
    """The slab reserve of a finer level is not carried to a coarser one: a one-plane region
    is as wide as its slab, level 0 does not fit with that reserve, and level 1, whose planes
    are a quarter of the size, does."""
    flat = (0, N - 1, 0, N - 1, 5, 5)
    budget = 70000    # level 0: a slab (54 kB) leaves no room for the region; level 1: 15 kB
    region = pyramid.raytrace_region(flat, budget)
    assert region.level == 1
    assert region.array.nbytes <= budget
    pyramid.release_raytrace()
    # Under the coarsest level's region it still says so.
    with pytest.raises(ValueError, match="VISIVO_VR_RAYTRACE_BYTES"):
        pyramid.raytrace_region(flat, 64)


def test_a_region_read_given_up_drops_the_inset_and_a_failed_one_is_a_reason_not_an_error(pyramid):
    session = _Session(ooc=pyramid)
    session.abortable = True
    session.abort_probe = lambda: True
    assert _frame(session)[0] is None                      # dropped in the region read
    assert pyramid._rt_region is None
    session.abort_probe = lambda: False
    p = S.parse_pose(pose(5, 64, inset=True))
    frame, why = session._try_inset_frame_on_thread(p)
    assert frame is not None and why is None
    assert pyramid._rt_region is not None
    for error in (OSError("disk"), MemoryError(), RuntimeError("numba")):
        def boom(_p, error=error):
            raise error
        session._render_inset_frame_on_thread = boom
        assert session._try_inset_frame_on_thread(p) == (None, f"the inset failed: {type(error).__name__}")
        assert pyramid._rt_region is None, "what the failure left is let go"
    session._render_inset_frame_on_thread = lambda _p: (_ for _ in ()).throw(I.InsetUnavailable("no volume is on show"))
    assert session._try_inset_frame_on_thread(p) == (None, "no volume is on show")
    session._render_inset_frame_on_thread = lambda _p: None
    assert session._try_inset_frame_on_thread(p) == (None, None)       # dropped: no reason


def test_a_region_never_takes_more_than_its_share_of_the_memory_left(monkeypatch):
    from app import node_status
    monkeypatch.setenv("VISIVO_VR_RAYTRACE_BYTES", str(4 << 30))
    monkeypatch.setattr(node_status, "available_memory_bytes", lambda: 1 << 30)
    assert I.raytrace_budget() == int(I.MEMORY_SHARE * (1 << 30))
    assert I.raytrace_budget(kept_bytes=1 << 30) == int(I.MEMORY_SHARE * (2 << 30))   # the kept region is let go first
    monkeypatch.setattr(node_status, "available_memory_bytes", lambda: 0)
    assert I.raytrace_budget() == 1                         # a full node: nothing fits
    monkeypatch.setattr(node_status, "available_memory_bytes", lambda: 64 << 30)
    assert I.raytrace_budget() == 4 << 30                   # the setting, when there is room
    monkeypatch.setattr(node_status, "available_memory_bytes", lambda: None)
    assert I.raytrace_budget() == 4 << 30                   # unknown: the setting


def test_a_command_that_changes_the_look_takes_the_inset_off_the_waiting_pose():
    from app.render_session._pipeline import PipelineMixin

    class Stub:
        session_id = "stub"
        _xr_pose = S.parse_pose(pose(3, 64, inset=True))

    stub = Stub()
    PipelineMixin._apply_command_on_thread(stub, {"type": "an_unknown_command"})
    assert stub._xr_pose.inset is None and stub._xr_pose.pose_id == 3


class ServeProbe:
    """A session for ``_process._serve``: a frame that takes up to 4 s, looking
    at ``abort_probe`` as the inset's marcher does, and says what it applied."""

    def __init__(self, session_id, dataset_path, **_):
        self.session_id = session_id
        self.stats = SessionStats()
        self.view = types.SimpleNamespace(width=0, height=0)
        self.abort_probe = None
        self.applied = []

    def levels(self):
        return {"applied": list(self.applied)}

    async def initialize(self):
        pass

    async def apply_command(self, command):
        self.applied.append(command.get("pose_id", command.get("type")))

    async def render_frame_if_changed(self, since):
        import time as _t
        deadline = _t.time() + 4.0
        while _t.time() < deadline:
            if self.abort_probe():
                return None, since
            _t.sleep(0.005)
        return "frame", since + 1

    async def close(self):
        pass


def test_the_render_process_gives_its_pipe_to_the_probe_a_pose_and_a_run_of_them_drop_the_frame():
    """The wiring of ``session.abort_probe`` in ``_process._serve``: a frame in
    progress is dropped when a pose arrives (alone or as a run, which is merged),
    and runs to its end when nothing is waiting."""
    import multiprocessing
    import time

    from app.render_session._process import _COMMAND, _serve

    ctx = multiprocessing.get_context("spawn")
    parent, child = ctx.Pipe(duplex=True)
    proc = ctx.Process(target=_serve, args=(child, "serve-probe", "none",
                                            "tests.test_render_stereo_inset:ServeProbe"), daemon=True)
    proc.start()
    child.close()
    try:
        parent.send(("init",))
        assert parent.poll(60), "the child did not start"
        parent.recv()

        def ask(*after):
            parent.send(("frame_if_changed", 0))
            time.sleep(0.3)                        # the frame is being made
            t0 = time.time()
            for m in after:
                parent.send(m)
            assert parent.poll(10)
            reply = parent.recv()
            return reply, time.time() - t0

        # One pose arrives while the frame is made: dropped within a poll, not 4 s.
        reply, took = ask((_COMMAND, {"type": "xr_pose", "pose_id": 1}))
        assert reply[0] == "ok" and reply[1] == (None, 0) and took < 1.5
        # A run of poses: the frame is dropped too, and the newest of the run is the one applied.
        reply, took = ask((_COMMAND, {"type": "xr_pose", "pose_id": 2}),
                          (_COMMAND, {"type": "xr_pose", "pose_id": 3}),
                          (_COMMAND, {"type": "xr_pose", "pose_id": 4}))
        assert reply[1] == (None, 0) and took < 1.5
        parent.send(("levels",))
        applied = parent.recv()[4]["applied"]
        assert applied[0] == 1 and applied[-1] == 4
        # Nothing waiting: the frame is made to its end.
        parent.send(("frame_if_changed", 0))
        assert parent.poll(10)
        assert parent.recv()[1] == ("frame", 1)
        parent.send(("close",))
    finally:
        proc.join(10)
        if proc.is_alive():
            proc.kill()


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
    finally:
        await session.close()
    h1, a, d1 = _decode(gpu)
    h2, b, d2 = _decode(inset)
    assert h1["tier"] == 1 and h2["tier"] == 2 and "inset" not in h1
    assert _decode(after)[0]["tier"] == 1 and _decode(after)[0]["pose_id"] == 3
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


_MODE_COMMANDS = {
    "mip": [{"type": "set_blend_mode", "mode": 1}],
    # MinIP's own ramp (issue #1002): opaque below the threshold, fading to nothing at it.
    "minip": [{"type": "set_blend_mode", "mode": 2}, {"type": "set_threshold", "value": 0.9}],
    # The same blend through a flat opacity of the page's own.
    "minip_flat": [{"type": "set_blend_mode", "mode": 2},
                   {"type": "set_transfer_functions",
                    "color": [[0.0, 0, 0, 0], [0.1, 0.25, 0.05, 0.0], [0.4, 0.9, 0.4, 0.05], [1.0, 1.0, 1.0, 0.8]],
                    "opacity": [[0.0, 0.8], [1.0, 0.8]]}],
    "iso": [{"type": "set_threshold", "value": 0.35}, {"type": "set_cube_render_mode", "mode": "isosurface"}],
    # The page's own functions (so the section is drawn), a slanted plane through the middle.
    "clip": [{"type": "set_transfer_functions",
              "color": [[0.0, 0, 0, 0], [0.1, 0.25, 0.05, 0.0], [0.4, 0.9, 0.4, 0.05], [1.0, 1.0, 1.0, 0.8]],
              "opacity": [[0.0, 0.0], [0.1, 0.0], [0.1001, 0.08], [1.0, 0.8]]},
             {"type": "set_clip_plane", "plane": {"origin": [31.5, 31.5, 31.5], "normal": [0.6, 0.0, -0.8]}}],
}


@pytest.mark.skipif(not _can_render(), reason="needs macOS with a logged-in user, or "
                    "VISIVO_TEST_EGL_RENDER=1 on a host with a real EGL GPU")
@pytest.mark.parametrize("mode", sorted(_MODE_COMMANDS))
async def test_the_inset_of_every_look_matches_the_volume_mappers_frame_of_the_same_pose(tmp_path, mode):
    """MIP, MinIP, isosurface and clipping plane (issue #939): the inset is no
    longer refused, and the lit pixels of its rectangle differ from the GPU
    frame's by less than 3 grey levels on average and 8 at the 95th
    percentile; the depth (clipping plane: the mapper writes none in MIP and
    MinIP, and the header says so) agrees within half a voxel. An isosurface of
    a cube in core is refused: tier 1 draws it from level 0 already."""
    from app.render_session._process import RenderSessionProcess

    z, y, x = np.mgrid[0:N, 0:N, 0:N].astype(np.float32)
    c = (N - 1) / 2.0
    r = np.sqrt((x - c) ** 2 + (y - c) ** 2 + (z - c) ** 2)
    data = (np.clip((24 - r) / 10.0, 0, 1) ** 1.5 * (0.6 + 0.4 * np.sin(x / 5.0) * np.cos(y / 7.0))
            ).astype(np.float32)
    data /= data.max()
    if mode.startswith("minip"):              # a dim body in a bright field: its minimum is the body's
        data = (1.0 - 0.8 * data).astype(np.float32)
    path = tmp_path / "soft.fits"
    fits.PrimaryHDU(data).writeto(path)
    size = 256
    session = RenderSessionProcess("inset939", str(path))
    await session.initialize()
    try:
        await session.apply_command({"type": "set_threshold", "value": 0.1})
        for command in _MODE_COMMANDS[mode]:
            await session.apply_command(command)
        await session.apply_command(pose(1, size, dist=0.65, depth={"scale": 1}))
        gpu = await session.render_frame()
        await session.apply_command(pose(2, size, dist=0.65, depth={"scale": 1}, inset={"angle_deg": 70}))
        inset = await session.render_frame()
    finally:
        await session.close()
    h1, a, d1 = _decode(gpu)
    h2, b, d2 = _decode(inset)
    if mode == "iso":
        # The cube is in core: tier 1's surface is made from level 0 already, and
        # the answer is that frame, with the reason (the inset refines only a
        # coarser surface; the shading and the depth are checked in the
        # marcher's unit tests and by validation/vr_refinement_tiers.py --modes).
        assert h2["tier"] == 1 and h2["inset_unavailable"] == I.ISO_FULL_RESOLUTION
        return
    assert h1["tier"] == 1 and h2["tier"] == 2 and "inset_unavailable" not in h2, h2.get("inset_unavailable")
    if mode in ("mip", "minip", "minip_flat"):
        assert h2["depth"] is None and "no first-hit depth" in h2["depth_unavailable"]
    for i in range(2):
        rr = h2["inset"]["eyes"][i]
        ref = a[rr["y"]:rr["y"] + rr["h"], i * size + rr["x"]:i * size + rr["x"] + rr["w"]]
        got = b[:, i * rr["w"]:(i + 1) * rr["w"]]
        lit = np.maximum(ref.max(axis=2), got.max(axis=2)) > 20
        assert lit.sum() > 500
        diff = np.abs(ref - got).mean(axis=2)
        assert diff[lit].mean() < 3.0 and np.percentile(diff[lit], 95) < 8.0
        if h2["depth"] is None:
            continue
        gd = d1[rr["y"]:rr["y"] + rr["h"], i * size + rr["x"]:i * size + rr["x"] + rr["w"]]
        md = d2[:, i * rr["w"]:(i + 1) * rr["w"]]
        both = np.isfinite(gd) & np.isfinite(md)
        assert both.sum() > 0.9 * np.isfinite(gd).sum()
        assert np.median(np.abs(gd[both] - md[both])) / VOXEL < 0.5
