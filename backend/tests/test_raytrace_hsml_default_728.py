"""Ray-traced particles use the snapshot's smoothing lengths by default, the
Gaussian of a 3-D render has the kernel's matched width, and the neighbour sizes
are kept in the workspace (issue #728)."""
from __future__ import annotations

import importlib.util
import os
import sys
import time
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


def _snapshot(tmp_path, monkeypatch, parameters: str | None = None):
    """A Gadget snapshot whose gas (type 0) carries HSML, and its DM (type 1)
    which has none; the gas entry, the DM entry, the particles. ``parameters``:
    the text of the run's parameter file, written beside the snapshot."""
    monkeypatch.delenv(gs.UNITS_ENV, raising=False)
    gen = _generator()
    parts = gen.gadget_halo_particles(np.random.default_rng(5))
    files = gen.write_gadget(tmp_path / "snapdir_002" / "snap_002", parts, num_files=1,
                             mass_table=[0.0, gen.GADGET_DM_MASS, 0.0, 0.0, 0.0, 0.0])
    sys.modules.pop("generate_demo_data_728", None)
    if parameters is not None:
        (files[0].parent / "parameters-usedvalues").write_text(parameters)

    def entry(ptype):
        return {"kind": "catalogue", "format": "gadget", "path": f"{files[0]}{gs.REF_SEP}{ptype}"}
    return entry(0), entry(1), parts


@pytest.fixture
def gadget(tmp_path, monkeypatch):
    return _snapshot(tmp_path, monkeypatch)


def _req(**kw):
    return router.ParticleRenderRequest(dataset_id="g", **{"cameras": [CAM], **kw})


# ── The default size ─────────────────────────────────────────────────────────

def test_a_gadget_gas_is_sized_by_its_smoothing_lengths_unless_told_otherwise(gadget, monkeypatch):
    gas, dm, parts = gadget
    searched = []
    real = raytrace.smoothing_lengths

    def spy(*a, **k):
        searched.append(real(*a, **k))
        return searched[-1]
    monkeypatch.setattr(raytrace, "smoothing_lengths", spy)
    by_default = router._prepare(gas, _req())
    named = router._prepare(gas, _req(radius_field="hsml"))
    assert not searched, "the neighbour search ran although the snapshot has HSML"
    assert np.array_equal(by_default["radius"], named["radius"])
    # Asking for the neighbours still searches them: a visual smoothing, whose sizes are the
    # search's own (the 3-D light is a Gaussian, so they are drawn as found).
    near = router._prepare(gas, _req(size_from="neighbours"))
    assert len(searched) == 1
    assert np.allclose(near["radius"], searched[0], rtol=1e-6)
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
    # Sized from the neighbours, the splats are the ray-traced view's neighbour widths
    # (a Gaussian already: no kernel matching), whatever the smoothing lengths say.
    near, _ = router.splat_lengths(
        point_table_spec(gas), router.ParticleLengthsRequest(dataset_id="g",
                                                             size_mode="neighbours"))
    ray_near = router._prepare(gas, _req(mode="light", size_from="neighbours"))["radius"]
    assert np.allclose(near[np.isfinite(near)], ray_near, rtol=1e-6)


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


def _set_age(path: Path, seconds_ago: float) -> None:
    stamp = time.time() - seconds_ago
    os.utime(path, (stamp, stamp))


def test_the_disk_cache_evicts_the_least_recently_used_file(gadget, slow_searches, monkeypatch):
    """Room for two files: when a third is written the one used longest ago goes,
    and a file read in between counts as used (not as the oldest written)."""
    _, dm, _ = gadget
    one = len(router._prepare(dm, _req(neighbours=8))["radius"]) * 4
    for stale in _kept():
        stale.unlink()
    router._NEIGHBOUR_SIZES.clear()
    monkeypatch.setenv("VISIVO_NEIGHBOUR_CACHE_GB", str(2.5 * (one + 256) / 2 ** 30))
    router._prepare(dm, _req(neighbours=9))
    (first,) = _kept()
    _set_age(first, 200)
    router._prepare(dm, _req(neighbours=10))
    (second,) = set(_kept()) - {first}
    _set_age(second, 100)
    router._NEIGHBOUR_SIZES.clear()
    router._prepare(dm, _req(neighbours=9))          # read back: the first is used again
    assert first.stat().st_mtime > second.stat().st_mtime
    router._NEIGHBOUR_SIZES.clear()
    router._prepare(dm, _req(neighbours=11))         # a third: the second goes
    kept = set(_kept())
    assert first in kept and second not in kept and len(kept) == 2


def test_the_disk_cache_can_be_turned_off(gadget, slow_searches, monkeypatch):
    _, dm, _ = gadget
    monkeypatch.setenv("VISIVO_NEIGHBOUR_CACHE_GB", "0")
    before = _kept()
    router._prepare(dm, _req(neighbours=12))
    assert _kept() == before


def test_a_dead_writers_temporary_file_is_swept_and_a_live_ones_counts(gadget, slow_searches,
                                                                       monkeypatch):
    """A ``.tmp`` older than the stale age is a writer that died: removed. A fresh
    one is a writer in progress: it occupies the space it will fill, so it counts
    in the limit (and is never evicted from under its writer)."""
    _, dm, _ = gadget
    one = len(router._prepare(dm, _req(neighbours=8))["radius"]) * 4
    folder = _kept()[0].parent
    for stale in _kept():
        stale.unlink()
    router._NEIGHBOUR_SIZES.clear()
    dead, live = folder / ".dead.1.2.tmp", folder / ".live.3.4.tmp"
    dead.write_bytes(b"x" * 100)
    _set_age(dead, router.NEIGHBOUR_TMP_STALE_SECONDS + 60)
    live.write_bytes(b"x" * (one + 128))
    # Room for the file in progress and one more, not for two more.
    monkeypatch.setenv("VISIVO_NEIGHBOUR_CACHE_GB", str(2.5 * (one + 128) / 2 ** 30))
    router._prepare(dm, _req(neighbours=9))
    assert not dead.exists() and live.exists()
    (first,) = _kept()
    _set_age(first, 100)
    router._NEIGHBOUR_SIZES.clear()
    router._prepare(dm, _req(neighbours=10))         # tmp + two files: over the limit
    assert live.exists() and first not in _kept() and len(_kept()) == 1


def test_concurrent_requests_for_the_same_sizes_search_once(gadget, monkeypatch):
    """A preview and a still, or two views, of the same rows: the second waits for
    the first's search and reads its sizes (single flight), not a second search."""
    import threading
    _, dm, _ = gadget
    started, release = threading.Event(), threading.Event()
    calls = []
    real = raytrace.smoothing_lengths

    def slow(*a, **k):
        calls.append(1)
        started.set()
        release.wait(5.0)
        return real(*a, **k)
    monkeypatch.setattr(raytrace, "smoothing_lengths", slow)
    monkeypatch.setattr(router, "NEIGHBOUR_DISK_MIN_SECONDS", 1.0e9)   # memory only
    router._NEIGHBOUR_SIZES.clear()
    results, errors = [], []

    def work():
        try:
            results.append(router._prepare(dm, _req(neighbours=24))["radius"])
        except Exception as exc:   # noqa: BLE001 - reported below
            errors.append(exc)
    threads = [threading.Thread(target=work) for _ in range(3)]
    threads[0].start()
    assert started.wait(5.0)
    for t in threads[1:]:
        t.start()
    time.sleep(0.3)                    # the others have reached the wait
    release.set()
    for t in threads:
        t.join(10.0)
    assert not errors
    assert len(calls) == 1 and len(results) == 3
    assert all(np.array_equal(results[0], r) for r in results)
    assert not router._NEIGHBOUR_FLIGHT        # nothing left in flight


def test_the_splat_widths_and_the_point_session_cache_their_sizes_too(gadget, slow_searches):
    """They hold a table spec, not a dataset entry: the identity comes from the
    files the spec names, so their neighbour sizes are kept as the views' are."""
    _, dm, _ = gadget
    from app.routers.render import point_table_spec
    spec = point_table_spec(dm)
    request = router.ParticleLengthsRequest(dataset_id="", size_mode="neighbours")
    first, _ = router.splat_lengths(spec, request)
    assert len(slow_searches) == 1 and len(_kept()) == 1
    router._NEIGHBOUR_SIZES.clear()
    again, _ = router.splat_lengths(spec, request)
    assert len(slow_searches) == 1                          # read from the workspace
    assert np.array_equal(first, again, equal_nan=True)
    # And the render of the same rows, by dataset entry, shares that very entry.
    router._NEIGHBOUR_SIZES.clear()
    router._prepare(dm, _req(size_from="neighbours"))
    assert len(slow_searches) == 1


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


# ── Which columns are sized by default ───────────────────────────────────────

def test_only_a_component_that_declares_its_smoothing_lengths_gets_them_by_default():
    """A gas HSML (a known convention: the kernel's support) is the default; a
    column of another format or of a table that is no snapshot is available by name
    but not assumed (support radius or h: a factor of the kernel's support)."""
    from types import SimpleNamespace
    gadget_gas = SimpleNamespace(smoothing_column="hsml")
    other = SimpleNamespace()                                   # hdf5 / yt / tipsy: none declared
    cells = SimpleNamespace(smoothing_column="hsml", size_column="dx")
    for component, columns, expected in (
            (gadget_gas, ["x", "hsml", "hsml_stars"], "hsml"),
            (other, ["x", "smoothing_length"], None),
            (other, ["x", "hsml"], None),
            (cells, ["x", "hsml", "dx"], None),             # a cell size wins
            (None, ["x", "hsml"], None),                    # a catalogue or a VBT
            (gadget_gas, ["x", "y"], None)):                 # declared but not a column
        assert router.with_default_size(_req(), columns, component).radius_field == expected
    named = router.with_default_size(_req(radius_field="hsml_stars"), ["hsml", "hsml_stars"],
                                     gadget_gas)
    assert named.radius_field == "hsml_stars"
    assert router.with_default_size(_req(size_from="neighbours"), ["hsml"],
                                    gadget_gas).radius_field is None


def test_a_star_types_hdf5_smoothing_length_is_not_a_default(tmp_path):
    """The HDF5 ``SmoothingLength`` of any type is read as ``hsml``, but only the
    gas's has a known convention: a star type declares none."""
    h5py = pytest.importorskip("h5py")
    path = tmp_path / "stars.hdf5"
    with h5py.File(path, "w") as f:
        header = f.create_group("Header")
        counts = np.array([2, 0, 0, 0, 2, 0], dtype=np.uint32)
        header.attrs["NumPart_ThisFile"] = counts
        header.attrs["NumPart_Total"] = counts
        header.attrs["MassTable"] = np.zeros(6)
        for group in ("PartType0", "PartType4"):
            g = f.create_group(group)
            g["Coordinates"] = np.zeros((2, 3))
            g["SmoothingLength"] = np.ones(2)
    snapshot = gs.open_snapshot(path)
    assert snapshot.component(0).smoothing_column == "hsml"
    stars = snapshot.component(4)
    assert "hsml" in stars.names and stars.smoothing_column is None
    assert "smoothing_column" not in stars.describe()


def test_the_gadget_gas_declares_its_smoothing_lengths_and_the_dm_none(gadget):
    gas, dm, _ = gadget
    from app.point_table import resolve_component
    assert resolve_component(gas["path"]).smoothing_column == "hsml"
    assert resolve_component(gas["path"]).describe()["smoothing_column"] == "hsml"
    assert resolve_component(dm["path"]).smoothing_column is None
    assert "smoothing_column" not in resolve_component(dm["path"]).describe()


# ── The kernel the run states ────────────────────────────────────────────────

@pytest.mark.parametrize("options,expected", [
    ([("Config/WENDLAND_C6", "1")], ("wendland_c6", "Config/WENDLAND_C6")),
    ([("WendlandC4", "1")], ("wendland_c4", "WendlandC4")),
    ([("Config/WENDLAND_C6_KERNEL", "")], ("wendland_c6", "Config/WENDLAND_C6_KERNEL")),
    ([("Parameters/Kernel", "Wendland C6")], ("wendland_c6", "Parameters/Kernel")),
    ([("WENDLAND_C6", "0")], None),                              # a switched-off flag
    ([("WENDLAND_C6", "0.0")], None),                            # in any notation of zero
    ([("WENDLAND_C6", "0e0")], None),
    ([("WENDLAND_C6", "false")], None),
    ([("OutputDir", "/scratch/wendland_c6/run")], None),         # a path is no statement
    ([("Parameters/Kernel", "/data/wendland_c6")], None),
    ([("Parameters/Label", "Wendland C6")], None),               # not a kernel option
    ([("WENDLAND_C4", "1"), ("WENDLAND_C6", "1")], None),        # two kernels: no statement
    ([("TIMESTEP", "1"), ("DesNumNgb", "64")], None),            # nothing about a kernel
    ([], None)])
def test_a_run_states_its_kernel_by_a_flag_or_a_value(options, expected):
    assert gs.sph_kernel_stated(options) == expected


def test_an_hdf5_snapshots_config_and_parameters_state_the_kernel(tmp_path):
    h5py = pytest.importorskip("h5py")
    path = tmp_path / "snap.hdf5"
    with h5py.File(path, "w") as f:
        f.create_group("Config").attrs["WENDLAND_C6"] = 1
        f.create_group("Parameters").attrs["DesNumNgb"] = 295
    units = gs._hdf5_units(str(path))
    assert units["sph_kernel"] == "wendland_c6"
    assert units["sph_kernel_source"] == "Config/WENDLAND_C6"
    plain = tmp_path / "plain.hdf5"
    with h5py.File(plain, "w") as f:
        f.create_group("Config").attrs["PERIODIC"] = 1
    assert "sph_kernel" not in gs._hdf5_units(str(plain))


def test_auto_takes_the_kernel_the_runs_parameter_file_states(tmp_path, monkeypatch):
    gas, _, _ = _snapshot(tmp_path, monkeypatch, parameters="WendlandC6 1\nDesNumNgb 295\n")
    projected = router._prepare(gas, _req(mode="projected"))
    assert projected["kernel"] == "wendland_c6"
    assert projected["map_units"]["kernel"] == "wendland_c6"
    assert projected["map_units"]["kernel_source"].startswith("stated by the run (WendlandC6")
    # The 3-D light draws the Gaussian of that kernel's width, not the cubic spline's.
    drawn = router._prepare(gas, _req(mode="light"))["radius"]
    assert np.allclose(drawn, projected["radius"] * np.float32(gaussian_width("wendland_c6")),
                       rtol=1e-6)
    # What the request names wins over what the run states.
    chosen = router._prepare(gas, _req(mode="projected", kernel="m4"))
    assert chosen["kernel"] == "m4" and chosen["map_units"]["kernel_source"] == "chosen"
    # The splats of the same choice draw the same widths.
    from app.routers.render import point_table_spec
    lengths, _ = router.splat_lengths(point_table_spec(gas), router.ParticleLengthsRequest(
        dataset_id="g", size_mode="smoothing_length"))
    assert np.allclose(lengths[np.isfinite(lengths)], drawn, rtol=1e-6)


def test_auto_assumes_the_cubic_spline_and_says_so_when_the_run_states_nothing(gadget):
    gas, _, _ = gadget
    projected = router._prepare(gas, _req(mode="projected"))
    assert projected["kernel"] == "m4"
    assert projected["map_units"]["kernel_source"] == "assumed cubic spline (the run does not state it)"
    # A table sized by neighbours (a Gaussian) has no kernel to state.
    near = router._prepare(gas, _req(mode="projected", size_from="neighbours"))
    assert near["map_units"]["kernel_source"] == ""


def test_the_legend_header_says_which_kernel_a_view_is_drawn_with_and_where_it_comes_from(
        tmp_path, monkeypatch):
    """The 3-D light has no map units, yet its legend states the kernel as the map's does."""
    stated, _, _ = _snapshot(tmp_path, monkeypatch, parameters="WendlandC6 1\nDesNumNgb 295\n")
    for mode in ("light", "projected"):
        head = router._light_headers(router._prepare(stated, _req(mode=mode)))
        assert head[router.X_SPH_KERNEL] == "wendland_c6;run"
    named = router._light_headers(router._prepare(stated, _req(mode="light", kernel="m4")))
    assert named[router.X_SPH_KERNEL] == "m4;chosen"


def test_the_legend_header_says_the_cubic_spline_is_assumed_and_is_silent_for_neighbours(gadget):
    gas, _, _ = gadget
    assumed = router._light_headers(router._prepare(gas, _req(mode="light")))
    assert assumed[router.X_SPH_KERNEL] == "m4;assumed"
    # Neighbour sizes are no SPH lengths: nothing to say.
    near = router._light_headers(router._prepare(gas, _req(mode="light", size_from="neighbours")))
    assert router.X_SPH_KERNEL not in near


def test_the_legend_header_is_each_requests_own_through_the_cache_and_the_sampling(
        tmp_path, monkeypatch):
    """Particles are shared by the kernel as it resolves, not its provenance: `auto` of a run
    that states C6 and a request that names C6 share them, and each says its own source; a
    sample keeps the text whole (a stride must not cut it)."""
    stated, _, _ = _snapshot(tmp_path, monkeypatch, parameters="WendlandC6 1\nDesNumNgb 295\n")
    router._PREPARED.clear()
    auto = router._prepared(stated, _req(mode="light"), "tok")
    named = router._prepared(stated, _req(mode="light", kernel="wendland_c6"), "tok")
    assert auto["sph_kernel"] == "wendland_c6;run" and named["sph_kernel"] == "wendland_c6;chosen"
    assert named["positions"] is auto["positions"]            # the same particles, shared
    again = router._prepared(stated, _req(mode="light"), "tok")
    assert again["sph_kernel"] == "wendland_c6;run"
    sampled = router._sampled(auto, 1000)
    assert len(sampled["positions"]) < len(auto["positions"])
    assert router._light_headers(sampled)[router.X_SPH_KERNEL] == "wendland_c6;run"
