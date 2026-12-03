"""Ray-traced particles use the snapshot's smoothing lengths by default, the
Gaussian of a 3-D render has the kernel's matched width, and the neighbour sizes
are kept in the workspace (issue #728)."""
from __future__ import annotations

import importlib.util
import os
import sys
from pathlib import Path

import numpy as np
import pytest

pytest.importorskip("numba")
pytest.importorskip("scipy")

import app.particle_raytrace as raytrace  # noqa: E402
from app import gadget_snapshot as gs  # noqa: E402
from app.particle_raytrace import Camera, gaussian_width, project, render, sph_kernel  # noqa: E402
from app.routers import particle_render as router  # noqa: E402

CAM = {"position": (500, 500, 2500), "focal_point": (500, 500, 500), "view_up": (0, 1, 0)}


def _generator():
    spec = importlib.util.spec_from_file_location(
        "generate_demo_data_728", Path(__file__).resolve().parents[1] / "scripts"
        / "generate_demo_data.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


@pytest.fixture
def gadget(tmp_path, monkeypatch):
    """A Gadget snapshot whose gas (type 0) carries HSML, and its DM (type 1)
    which has none; the gas entry, the DM entry."""
    monkeypatch.delenv(gs.UNITS_ENV, raising=False)
    gen = _generator()
    parts = gen.gadget_halo_particles(np.random.default_rng(5))
    files = gen.write_gadget(tmp_path / "snapdir_002" / "snap_002", parts, num_files=1,
                             mass_table=[0.0, gen.GADGET_DM_MASS, 0.0, 0.0, 0.0, 0.0])
    sys.modules.pop("generate_demo_data_728", None)

    def entry(ptype):
        return {"kind": "catalogue", "format": "gadget", "path": f"{files[0]}{gs.REF_SEP}{ptype}"}
    return entry(0), entry(1), parts


def _req(**kw):
    return router.ParticleRenderRequest(dataset_id="g", **{"cameras": [CAM], **kw})


# ── The default size ─────────────────────────────────────────────────────────

def test_a_gadget_gas_is_sized_by_its_smoothing_lengths_unless_told_otherwise(gadget, monkeypatch):
    gas, dm, parts = gadget
    searched = []
    real = raytrace.smoothing_lengths
    monkeypatch.setattr(raytrace, "smoothing_lengths",
                        lambda *a, **k: searched.append(1) or real(*a, **k))
    by_default = router._prepare(gas, _req())
    named = router._prepare(gas, _req(radius_field="hsml"))
    assert not searched, "the neighbour search ran although the snapshot has HSML"
    assert np.array_equal(by_default["radius"], named["radius"])
    # Asking for the neighbours still searches them: a visual smoothing.
    near = router._prepare(gas, _req(size_from="neighbours"))
    assert len(searched) == 1
    assert not np.allclose(near["radius"], by_default["radius"])
    # The type that has no smoothing lengths keeps the neighbours.
    router._prepare(dm, _req())
    assert len(searched) == 2


def test_the_projected_map_of_a_default_gas_is_the_sph_map_of_hsml(gadget):
    gas, _, _ = gadget
    by_default = router._prepare(gas, _req(mode="projected"))
    named = router._prepare(gas, _req(mode="projected", radius_field="hsml"))
    assert by_default["kernel"] == named["kernel"] == "m4"
    assert np.array_equal(by_default["radius"], named["radius"])
    assert np.array_equal(by_default["intensity"], named["intensity"])
    assert by_default["map_units"]["smoothing"] == named["map_units"]["smoothing"] == "column hsml"
    # Unchanged by the Gaussian's width: the SPH kernel takes the support itself.
    stored = np.asarray(gs.open_snapshot(gas["path"].split(gs.REF_SEP)[0]).component(0)
                        .columns()["hsml"], dtype=np.float64)
    assert np.allclose(named["radius"].astype(np.float64), stored.astype(np.float32), rtol=1e-6)


def test_a_table_that_is_not_a_snapshot_keeps_the_neighbours(tmp_path, monkeypatch):
    """A catalogue that happens to have a column called HSML is not assumed to
    mean it: it is sized as it always was unless the request names the column."""
    columns = np.random.default_rng(1).uniform(0.0, 10.0, (4, 300)).astype("<f4")
    columns.tofile(tmp_path / "p.bin")
    (tmp_path / "p.bin.head").write_text(
        f"float\n4\n300\nlittle\nX\nY\nZ\nhsml\n")
    entry = {"kind": "catalogue", "format": "vbt", "path": str(tmp_path / "p.bin.head")}
    searched = []
    real = raytrace.smoothing_lengths
    monkeypatch.setattr(raytrace, "smoothing_lengths",
                        lambda *a, **k: searched.append(1) or real(*a, **k))
    router._prepare(entry, _req())
    assert searched == [1]


def test_the_prepared_particles_are_shared_by_the_default_and_the_named_column(gadget):
    gas, _, _ = gadget
    router._PREPARED.clear()
    one = router._prepared(gas, _req(), "tok")
    two = router._prepared(gas, _req(radius_field="hsml"), "tok")
    assert one is two


# ── The Gaussian's width ─────────────────────────────────────────────────────

def _second_moment_of_a_rendered_particle(radius: float) -> float:
    """The variance per axis, in world units, of the image of one particle of
    ``radius``, summed by the renderer from straight on."""
    cam = Camera((0.0, 0.0, 40.0), (0.0, 0.0, 0.0), (0.0, 1.0, 0.0), 30.0)
    size = 256
    pos = np.zeros((1, 3), np.float32)
    image = render(pos, np.array([radius]), np.ones((1, 3), np.float32),
                   np.ones(1, np.float32), cam, size, size)[..., 0].astype(np.float64)
    _, _, pixels, _ = project(pos, np.array([radius]), cam, size, size)
    per_pixel = radius / float(pixels[0])          # world units of a pixel at the particle
    y, x = np.mgrid[0:size, 0:size]
    x = (x - image.sum(axis=0).dot(np.arange(size)) / image.sum()) * per_pixel
    y = (y - image.sum(axis=1).dot(np.arange(size)) / image.sum()) * per_pixel
    return float((image * (x * x + y * y)).sum() / image.sum() / 2.0)


def _kernel_variance(kernel: str) -> float:
    """The variance per axis of the 3-D kernel of support 1, by quadrature of
    its own definition, not through gaussian_width: <x^2> = <r^2> / 3."""
    q = np.linspace(0.0, 1.0, 200_001)
    w = sph_kernel(kernel, q)
    return float(np.trapezoid(w * q ** 4, q) / np.trapezoid(w * q ** 2, q) / 3.0)


@pytest.mark.parametrize("kernel,expected", [("m4", 0.387), ("wendland_c4", 0.320),
                                             ("wendland_c6", 0.289)])
def test_the_gaussian_of_a_particle_has_the_second_moment_of_its_kernel(kernel, expected):
    """A 3-D render draws exp(-d^2/h^2): h = H would be 2.6-3.5 times too wide."""
    assert gaussian_width(kernel) == pytest.approx(expected, abs=1e-3)
    h = gaussian_width(kernel)
    # exp(-d^2/h^2) has the variance h^2 / 2 per axis; the kernel's, in units of H.
    assert _second_moment_of_a_rendered_particle(h) == pytest.approx(
        _kernel_variance(kernel), rel=0.03)
    assert _second_moment_of_a_rendered_particle(1.0) > 6.0 * _kernel_variance(kernel)


@pytest.mark.parametrize("kernel", ["auto", "m4", "wendland_c4", "wendland_c6"])
def test_a_light_render_sized_by_hsml_draws_the_matched_gaussian(gadget, kernel):
    gas, _, _ = gadget
    stored = router._prepare(gas, _req(mode="projected"))["radius"]
    drawn = router._prepare(gas, _req(mode="light", kernel=kernel))["radius"]
    width = gaussian_width("m4" if kernel == "auto" else kernel)
    assert np.allclose(drawn, stored * np.float32(width), rtol=1e-6)
    # Other sizes are already Gaussians: the neighbours' and a radius scale's.
    near = router._prepare(gas, _req(mode="light", size_from="neighbours"))["radius"]
    assert np.allclose(router._prepare(gas, _req(mode="light", kernel="wendland_c6",
                                                 size_from="neighbours"))["radius"], near)
    scaled = router._prepare(gas, _req(mode="light", radius_scale=2.0, kernel=kernel))["radius"]
    assert np.allclose(scaled, 2.0 * drawn, rtol=1e-6)


def test_the_interactive_splat_widths_are_the_ray_traced_ones(gadget):
    gas, _, _ = gadget
    from app.routers.render import point_table_spec
    lengths, count = router.splat_lengths(
        point_table_spec(gas), router.ParticleLengthsRequest(dataset_id="g",
                                                             size_mode="smoothing_length"))
    drawn = router._prepare(gas, _req(mode="light"))["radius"]
    assert count == len(drawn)
    assert np.allclose(lengths[np.isfinite(lengths)], drawn, rtol=1e-6)
    near, _ = router.splat_lengths(
        point_table_spec(gas), router.ParticleLengthsRequest(dataset_id="g",
                                                             size_mode="neighbours"))
    assert not np.allclose(near[np.isfinite(near)], drawn)


def test_the_kernel_choice_prepares_a_light_render_again(gadget):
    gas, _, _ = gadget
    router._PREPARED.clear()
    m4 = router._prepared(gas, _req(kernel="m4"), "tok")
    c6 = router._prepared(gas, _req(kernel="wendland_c6"), "tok")
    assert m4 is not c6
    assert float(c6["radius"].mean()) < float(m4["radius"].mean())


# ── The neighbour sizes kept in the workspace ────────────────────────────────

@pytest.fixture
def slow_searches(monkeypatch):
    """Every search counts as long, so its sizes are kept; the searches counted."""
    searched = []
    real = raytrace.smoothing_lengths
    monkeypatch.setattr(raytrace, "smoothing_lengths",
                        lambda *a, **k: searched.append(1) or real(*a, **k))
    monkeypatch.setattr(router, "NEIGHBOUR_DISK_MIN_SECONDS", 0.0)
    router._NEIGHBOUR_SIZES.clear()
    return searched


def _kept():
    from app import dependencies
    return sorted((dependencies.get_exports_dir() / ".neighbour_sizes").glob("*.npy"))


def test_neighbour_sizes_survive_the_memory_cache_in_the_workspace(gadget, slow_searches):
    _, dm, _ = gadget
    first = router._prepare(dm, _req(neighbours=16))["radius"]
    assert len(slow_searches) == 1 and len(_kept()) == 1
    router._NEIGHBOUR_SIZES.clear()      # another process, a restart, an evicted view
    again = router._prepare(dm, _req(neighbours=16))["radius"]
    assert len(slow_searches) == 1
    assert np.array_equal(first, again)
    # Other parameters, rows or neighbours search again and keep their own file.
    router._prepare(dm, _req(neighbours=32))
    router._prepare(dm, _req(neighbours=16,
                             filters=[{"field": "z", "op": ">", "value": 500.0}]))
    assert len(slow_searches) == 3 and len(_kept()) == 3


def test_a_rewritten_snapshot_does_not_read_the_old_sizes(gadget, slow_searches):
    _, dm, _ = gadget
    router._prepare(dm, _req())
    path = Path(dm["path"].split(gs.REF_SEP)[0])
    stat = path.stat()
    os.utime(path, (stat.st_atime, stat.st_mtime + 100.0))
    router._NEIGHBOUR_SIZES.clear()
    router._prepare(dm, _req())
    assert len(slow_searches) == 2


def test_a_short_search_is_not_written_and_a_bad_file_is_a_miss(gadget, slow_searches,
                                                                monkeypatch):
    _, dm, _ = gadget
    monkeypatch.setattr(router, "NEIGHBOUR_DISK_MIN_SECONDS", 1.0e9)
    router._prepare(dm, _req())
    assert not _kept()
    monkeypatch.setattr(router, "NEIGHBOUR_DISK_MIN_SECONDS", 0.0)
    router._NEIGHBOUR_SIZES.clear()
    router._prepare(dm, _req())
    (path,) = _kept()
    path.write_bytes(b"not an array")
    router._NEIGHBOUR_SIZES.clear()
    router._prepare(dm, _req())              # unreadable: searched, and rewritten
    assert len(slow_searches) == 3 and len(_kept()) == 1
    assert np.load(_kept()[0]).dtype == np.float32


def test_the_disk_cache_is_bounded_and_can_be_turned_off(gadget, slow_searches, monkeypatch):
    _, dm, _ = gadget
    n = len(router._prepare(dm, _req(neighbours=8))["radius"])
    one = n * 4
    # Room for two files: the least recently used is evicted.
    monkeypatch.setenv("VISIVO_NEIGHBOUR_CACHE_GB", str(2.5 * one / 2 ** 30))
    for k in (9, 10, 11):
        router._prepare(dm, _req(neighbours=k))
        router._NEIGHBOUR_SIZES.clear()
    assert 1 <= len(_kept()) <= 2
    monkeypatch.setenv("VISIVO_NEIGHBOUR_CACHE_GB", "0")
    before = _kept()
    router._prepare(dm, _req(neighbours=12))
    assert _kept() == before


def test_a_gaussian_asked_for_keeps_the_column_as_its_own_width(gadget):
    gas, _, _ = gadget
    stored = router._prepare(gas, _req(mode="projected"))["radius"]
    assert np.array_equal(router._prepare(gas, _req(mode="light", kernel="gauss"))["radius"],
                          stored)


def test_the_splat_widths_route_keeps_a_kernel_apart(gadget):
    import asyncio
    from types import SimpleNamespace
    gas, _, _ = gadget
    session = SimpleNamespace(datasets={"g": gas})
    router._LENGTHS.clear()

    def widths(kernel):
        reply = asyncio.new_event_loop().run_until_complete(router.particle_render_lengths(
            router.ParticleLengthsRequest(dataset_id="g", size_mode="smoothing_length",
                                          kernel=kernel), token="t", session=session))
        return np.frombuffer(reply.body, dtype="<f4")
    m4, c6 = widths("m4"), widths("wendland_c6")
    assert np.allclose(c6 / m4, gaussian_width("wendland_c6") / gaussian_width("m4"), rtol=1e-5)
