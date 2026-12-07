"""Per-particle widths for the interactive splats (issue #603): the route that
sizes them as the ray-traced view does, and the weight rule that keeps their
brightness."""
from __future__ import annotations

import asyncio

import numpy as np
import pytest

pytest.importorskip("numba")

FRONT_JSON = {"position": (0, 0, 10), "focal_point": (0, 0, 0), "view_up": (0, 1, 0)}


def _gas(tmp_path, n=2000):
    rng = np.random.default_rng(9)
    cols = np.vstack([rng.uniform(0, 10, (3, n)), rng.uniform(0.1, 0.4, (1, n)),
                      (np.arange(n) % 2)[None, :]])
    cols.astype("<f4").tofile(tmp_path / "g.bin")
    (tmp_path / "g.bin.head").write_text(f"float\n5\n{n}\nlittle\nX\nY\nZ\nHSML\nTYPE\n")
    return str(tmp_path / "g.bin.head")


class _Session:
    def __init__(self, head):
        self.datasets = {"cat_1": {"kind": "catalogue", "format": "vbt", "path": head}}


def _ask(router, loop, session, **fields):
    return loop.run_until_complete(router.particle_render_lengths(
        router.ParticleLengthsRequest(dataset_id="cat_1", **fields), token="tok",
        session=session))


def test_splat_widths_are_the_ray_traced_views_at_the_same_particles(tmp_path, monkeypatch):
    from app.routers import particle_render as router
    monkeypatch.setattr(router, "_PREPARED", router.OrderedDict())
    monkeypatch.setattr(router, "_LENGTHS", router.OrderedDict())
    session = _Session(_gas(tmp_path))
    loop = asyncio.new_event_loop()
    try:
        for mode, field in (("smoothing_length", "HSML"), ("neighbours", None)):
            reply = _ask(router, loop, session, size_mode=mode, neighbours=16)
            lengths = np.frombuffer(reply.body, dtype="<f4")
            assert len(lengths) == 2000 and reply.headers["X-Visivo-Particle-Count"] == "2000"
            same = router.ParticleRenderRequest(dataset_id="cat_1", radius_field=field,
                                                neighbours=16, cameras=[FRONT_JSON])
            drawn = router._prepare(session.datasets["cat_1"], same)
            assert np.allclose(lengths, drawn["radius"], rtol=1e-6)
        # A filter leaves the rows it removes without a width, and the others
        # keep the neighbours of the population it selects (gas only here).
        reply = _ask(router, loop, session, size_mode="neighbours", neighbours=16,
                     filters=[{"field": "TYPE", "op": "=", "value": 0}])
        gas = np.frombuffer(reply.body, dtype="<f4")
        assert reply.headers["X-Visivo-Particle-Count"] == "1000"
        assert np.isfinite(gas[0::2]).all() and np.isnan(gas[1::2]).all()
        # Gas alone is sparser than the whole table: wider.
        whole = np.frombuffer(_ask(router, loop, session, size_mode="neighbours",
                                   neighbours=16).body, dtype="<f4")
        assert gas[0::2].mean() > whole[0::2].mean()
    finally:
        loop.close()


def test_a_table_over_the_row_limit_is_refused_before_it_is_prepared(tmp_path, monkeypatch):
    from fastapi import HTTPException
    from app.routers import particle_render as router
    monkeypatch.setattr(router, "_LENGTHS", router.OrderedDict())
    monkeypatch.setattr(router, "_LENGTHS_MAX_ROWS", 1000)

    def prepared(*args, **kwargs):
        raise AssertionError("the whole table was prepared before the row limit was checked")

    monkeypatch.setattr(router, "_prepare", prepared)
    session = _Session(_gas(tmp_path))
    loop = asyncio.new_event_loop()
    try:
        with pytest.raises(HTTPException) as err:
            _ask(router, loop, session, size_mode="neighbours")
        assert err.value.status_code == 422 and "too large" in err.value.detail
    finally:
        loop.close()


def test_a_table_without_smoothing_lengths_has_no_such_widths(tmp_path):
    from fastapi import HTTPException
    from app.routers import particle_render as router
    rng = np.random.default_rng(1)
    rng.uniform(0, 1, (3, 100)).astype("<f4").tofile(tmp_path / "p.bin")
    (tmp_path / "p.bin.head").write_text("float\n3\n100\nlittle\nX\nY\nZ\n")
    session = _Session(str(tmp_path / "p.bin.head"))
    loop = asyncio.new_event_loop()
    try:
        with pytest.raises(HTTPException) as err:
            _ask(router, loop, session, size_mode="smoothing_length")
        assert err.value.status_code == 422
    finally:
        loop.close()


def test_the_smoothing_length_column_is_found_in_any_case():
    from app.routers.particle_render import sph_length_column
    assert sph_length_column(["X", "Hsml", "Mass"]) == "Hsml"
    assert sph_length_column(["X", "SmoothingLength"]) == "SmoothingLength"
    assert sph_length_column(["X", "Mass"]) is None


def test_every_splat_carries_the_light_of_a_uniform_one():
    from app.point_splat import (WEIGHT_POWER, adaptive_splat_radii, adaptive_splat_weights,
                                 vtk_splat_shader)
    lengths = np.array([0.1, 0.2, 0.4, np.nan, -1.0, 3.0], dtype=np.float32)
    radius = adaptive_splat_radii(lengths, uniform_radius=0.05, multiplier=1.0, widening=1.0)
    # A particle without a length takes the uniform width.
    assert np.allclose(radius, [0.1, 0.2, 0.4, 0.05, 0.05, 3.0])
    alpha, scale = adaptive_splat_weights(radius, 0.05)
    # What the shader draws, peak = gain * scale * alpha^WEIGHT_POWER, is the
    # uniform peak times (uniform / radius)^2, to the 8-bit step, so that
    # peak * radius^2 (the splat's light) is the same for all.
    peak = scale * np.asarray(alpha, dtype=np.float64).clip(max=1.0) ** WEIGHT_POWER
    light = peak * radius.astype(np.float64) ** 2
    assert np.allclose(light, 0.05 ** 2, rtol=0.35)
    assert np.allclose(light[:3], 0.05 ** 2, rtol=0.1)
    assert alpha.dtype == np.float32 and (alpha > 0).all()
    # A widening (a sample of the table) makes the splats wider and fainter in
    # step: the light stays.
    wide = adaptive_splat_radii(lengths, 0.05, 2.0, 1.5)
    assert np.allclose(wide[:3], radius[:3] * 3.0)


def test_light_is_conserved_over_a_radius_range_wider_than_the_8_bit_weight():
    from app.point_splat import (ADAPTIVE_RADIUS_RANGE, WEIGHT_POWER, adaptive_splat_radii,
                                 adaptive_splat_weights)
    lengths = np.array([1.0e-6, 1.0e-4, 1.0e-3, 0.05, 1.0], dtype=np.float32)
    radius = adaptive_splat_radii(lengths, uniform_radius=0.05, multiplier=1.0, widening=1.0)
    # The narrowest is drawn at the widest over the range the weight spans;
    # the others are as the lengths say.
    assert np.isclose(radius[0], 1.0 / ADAPTIVE_RADIUS_RANGE, rtol=1e-6)
    assert np.allclose(radius[1:], lengths[1:])
    alpha, scale = adaptive_splat_weights(radius, 0.05)
    # VTK keeps the alpha's 8-bit step: the nudge above it is dropped.
    decoded = np.floor(np.asarray(alpha, dtype=np.float64) * 255.0) / 255.0
    light = scale * decoded ** WEIGHT_POWER * radius.astype(np.float64) ** 2
    # The weight is the alpha's 8-bit step to the 4th power: half a step
    # off is 2 / steps of the light, the quantisation the rule lives with.
    steps = decoded * 255.0
    assert (np.abs(light / 0.05 ** 2 - 1.0) <= 2.2 / steps).all()
    # Without the clamp the widest would have the light of a splat 236 times
    # heavier than the narrowest's (the alpha cannot go below one 8-bit step).
    assert light.max() / light.min() < 2.0


def test_the_weighted_shader_raises_the_alpha_again():
    from app.point_splat import vtk_splat_shader
    plain = vtk_splat_shader(1.5 / 35 / 1000)
    assert "float splatLight = opacity * exp(-0.5 * dist2) * 4.285714286e-05;" in plain
    weighted = vtk_splat_shader(1.5 / 35 / 1000, weight_power=4)
    assert "float splatLight = pow(opacity, 4.0) * exp(-0.5 * dist2) * 4.285714286e-05;" in weighted
    # The light is in the colour and the alpha a small constant: the tone
    # pass's A * clamp(rgb) + (1 - A) * rgb must not see an alpha above 1.
    for code in (plain, weighted):
        assert "  opacity = 1.0e-4;\n" in code
        assert "  ambientColor *= splatLight / 1.0e-4;\n" in code
        assert "  diffuseColor *= splatLight / 1.0e-4;\n" in code


def test_the_point_session_draws_each_splat_at_its_own_width(tmp_path):
    """Remote splats: a scale array of the ray-traced widths, a weight array,
    and the shader that raises the weight again; uniform again afterwards."""
    pytest.importorskip("vtk")
    from vtk.util.numpy_support import vtk_to_numpy
    from app.point_splat import WEIGHT_POWER, vtk_splat_shader
    from app.render_session.points import gaussian_splat
    from tests.test_point_render import _session
    s, run, loop = _session(_gas(tmp_path))
    try:
        run(s.apply_command({"type": "set_point_style", "mode": "gaussian", "size": 3,
                             "intensity": 35, "size_mode": "smoothing_length"}))
        mapper = s._mappers[("gaussian", False)]
        assert mapper.GetScaleArray() == "SplatSize" and mapper.GetOpacityArray() == "SplatWeight"
        sizes = vtk_to_numpy(s._polydata.GetPointData().GetArray("SplatSize")).copy()
        hsml = np.asarray(s._columns["HSML"][s._rows], dtype=np.float32)
        # Size step 3 is the ray-traced widths x 1 (all rows drawn: no widening): of a
        # Gaussian, the width that matches the kernel of the support HSML (#728). The
        # constants are the kernels' second moments worked out by hand, not read back
        # from the code: sqrt(0.15) H for the cubic spline, sqrt(1/12) H for Wendland C6.
        m4_width, c6_width = 0.38730, 0.28868
        assert np.allclose(sizes * s._local_to_table[0, 0], hsml * m4_width, rtol=2e-4)
        # The kernel the panel chose is the splats' too: the same widths as its ray-traced view.
        run(s.apply_command({"type": "set_point_style", "mode": "gaussian", "size": 3,
                             "intensity": 35, "size_mode": "smoothing_length",
                             "kernel": "wendland_c6"}))
        c6 = vtk_to_numpy(s._polydata.GetPointData().GetArray("SplatSize")).copy()
        assert np.allclose(c6 * s._local_to_table[0, 0], hsml * c6_width, rtol=2e-4)
        run(s.apply_command({"type": "set_point_style", "mode": "gaussian", "size": 3,
                             "intensity": 35, "size_mode": "smoothing_length", "kernel": "bogus"}))
        assert s.view.kernel == "wendland_c6"      # refused whole
        run(s.apply_command({"type": "set_point_style", "mode": "gaussian", "size": 3,
                             "intensity": 35, "size_mode": "smoothing_length"}))
        assert s.view.kernel == "wendland_c6"      # kept when omitted
        assert f"pow(opacity, {float(WEIGHT_POWER):.1f})" in mapper.GetSplatShaderCode()
        run(s.apply_command({"type": "set_point_style", "mode": "gaussian", "size": 3,
                             "intensity": 35, "size_mode": "neighbours", "neighbours": 8}))
        wide = vtk_to_numpy(s._polydata.GetPointData().GetArray("SplatSize")).copy()
        assert not np.allclose(wide, sizes)
        run(s.apply_command({"type": "set_point_style", "mode": "gaussian", "size": 3,
                             "intensity": 35, "size_mode": "uniform"}))
        assert not mapper.GetScaleArray() and mapper.GetOpacityArray() == "VbtScalar"
        _, gain = gaussian_splat(*s._splat_basis[:2], 3, 35, s._splat_basis[2])
        assert mapper.GetSplatShaderCode() == vtk_splat_shader(gain)
        # A mode that does not exist is refused whole (apply_command logs it).
        run(s.apply_command({"type": "set_point_style", "mode": "gaussian", "size": 3,
                             "intensity": 35, "size_mode": "uniform"}))
        run(s.apply_command({"type": "set_point_style", "size_mode": "bogus", "size": 9}))
        assert s.view.size_mode == "uniform" and s.view.size == 3
    finally:
        run(s.close())
        loop.close()


from tests.test_point_render import _session, can_render   # noqa: E402,F401  (can_render: fixture)


def _cube_with_lengths(tmp_path, n, h, name):
    """``n`` rows uniform in a cube of side 20 (corners pinned), every one
    with the smoothing length ``h``."""
    rng = np.random.default_rng(603)
    xyz = rng.uniform(-10, 10, (n, 3)).astype("<f4")
    xyz[:8] = [[sx, sy, sz] for sx in (-10, 10) for sy in (-10, 10) for sz in (-10, 10)]
    cols = np.vstack([xyz.T, np.full((1, n), h, dtype="<f4")])
    np.ascontiguousarray(cols).tofile(tmp_path / f"{name}.bin")
    (tmp_path / f"{name}.bin.head").write_text(f"float\n4\n{n}\nlittle\nX\nY\nZ\nHSML\n")
    return str(tmp_path / f"{name}.bin.head")


def test_splats_of_different_widths_carry_the_same_light(tmp_path, can_render):
    """Issue #603: each splat carries the light of a uniform one, so the same
    particles drawn twice as wide are not brighter: a pixel shows the number
    density, not the widths."""
    light = []
    for h, name in ((0.5, "narrow"), (1.0, "wide")):
        s, run, loop = _session(_cube_with_lengths(tmp_path, 20_000, h, name))
        try:
            for cmd in ({"type": "set_show_outline", "visible": False},
                        {"type": "set_show_axes", "visible": False},
                        {"type": "set_camera", "position": [0, 0, 100], "focal_point": [0, 0, 0],
                         "view_up": [0, 1, 0], "parallel": True, "parallel_scale": 5},
                        {"type": "set_point_style", "mode": "gaussian", "size": 3,
                         "intensity": 2, "size_mode": "smoothing_length"}):
                run(s.apply_command(cmd))
            rgba, _ = run(s.render_rgb_frame())
            light.append(rgba[..., 0].astype(float).mean() - round(0.06 * 255))
        finally:
            run(s.close())
            loop.close()
    assert light[0] > 5
    assert light[1] == pytest.approx(light[0], rel=0.1)
