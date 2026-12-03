"""The projected maps of one object in several quantities side by side (issue
#393): the request of each map, the FITS and the figure of a task on a Gadget
gas component, and the figure's pure parts."""
from __future__ import annotations

import asyncio
import io
import sys
from pathlib import Path

import numpy as np
import pytest

pytest.importorskip("numba")

from app import object_maps  # noqa: E402
from app.routers import particle_maps as router  # noqa: E402

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_gadget_snapshot import _snapshot  # noqa: E402

CAM = {"position": (500, 500, 2500), "focal_point": (500, 500, 500), "view_up": (0, 1, 0),
       "parallel": True, "parallel_scale": 400.0}


FRAMING = ("framed on a physical box, the catalogue has no radius for this object; the deepest "
           "gas potential within 2000 kpc of the catalogue's centre of mass (848 kpc from it)")


def _request(**kw):
    base = dict(dataset_id="g", label="Groupé 0", width=96, height=96, slab=800.0, cameras=[CAM],
                radius_field="hsml", intensity_field="mass",
                maps=[{"kind": "surface_density"},
                      {"kind": "weighted_mean", "field": "temperature"},
                      {"kind": "weighted_mean", "field": "entropy"}])
    base.update(kw)
    return router.ParticleMapsRequest(**base)


def test_a_surface_density_is_coloured_by_the_density_a_mean_by_its_column():
    req = _request()
    density = router.map_request(req, req.maps[0])
    temperature = router.map_request(req, req.maps[1])
    assert density.mode == temperature.mode == "projected"
    assert density.colour_by == "density"
    assert temperature.colour_by == "colour" and temperature.colour.field == "temperature"
    # The same particles, depth, size and view for every map.
    for single in (density, temperature):
        assert single.slab == 800.0 and single.radius_field == "hsml"
        assert single.intensity_field == "mass" and single.width == 96
        assert single.cameras[0].parallel_scale == 400.0


def test_the_weight_is_the_mass_as_it_is():
    req = _request(intensity_log10=True, intensity_power=2.0)
    for spec in req.maps:
        single = router.map_request(req, spec)
        assert single.intensity_log10 is False and single.intensity_power == 1.0


def test_a_weighted_mean_needs_its_column():
    req = _request(maps=[{"kind": "weighted_mean"}])
    with pytest.raises(ValueError):
        router.map_request(req, req.maps[0])


def test_a_scale_bar_is_a_round_length_under_its_target():
    assert object_maps.nice_length(37.0) == 20.0
    assert object_maps.nice_length(50.0) == 50.0
    assert object_maps.nice_length(0.23) == pytest.approx(0.2)
    assert object_maps.nice_length(0.0) == 0.0
    assert object_maps.nice_length(float("nan")) == 0.0


def test_the_colour_scale_is_the_lit_pixels_percentiles():
    data = np.full((10, 10), np.nan)
    data[:5] = np.logspace(0, 4, 50).reshape(5, 10)
    lo, hi = object_maps.colour_limits(data)
    assert 1.0 <= lo < hi <= 1e4
    assert object_maps.colour_limits(np.zeros((4, 4))) == (1.0, 10.0)


def test_the_colour_bar_names_the_unit_or_says_the_map_is_relative():
    assert "K" in object_maps.unit_label("T", "K")
    assert "keV" in object_maps.unit_label("K", "keV cm^2")
    assert "relative" in object_maps.unit_label("T", "relative")


def test_three_maps_of_a_gas_halo_in_fits_and_a_figure(tmp_path):
    from astropy.io import fits

    from app.routers import particle_render as render
    from app.tasks import TASKS
    files, _ = _snapshot(tmp_path)
    entry = {"kind": "catalogue", "format": "gadget", "path": f"{files[0]}::0"}
    from app import gadget_snapshot as gs
    entry["path"] = f"{files[0]}{gs.REF_SEP}0"

    class _Session:
        datasets = {"g": entry}

    loop = asyncio.new_event_loop()
    try:
        async def run():
            created = await router.create_particle_maps_task(_request(), token="tok",
                                                             session=_Session())
            for _ in range(1200):
                task = TASKS.get(created.task_id)
                if task.status not in ("pending", "running"):
                    return task
                await asyncio.sleep(0.05)
            raise AssertionError("maps task did not end")

        task = loop.run_until_complete(run())
        assert task.status == "completed", task.error
        maps = task.result["maps"]
        assert [m["kind"] for m in maps] == ["surface_density", "weighted_mean", "weighted_mean"]
        assert [m["unit"] for m in maps] == ["solMass kpc-2", "K", "keV cm2"]
        directory = render._render_dir(task.task_id)
        assert (directory / "figure.png").read_bytes()[:8] == b"\x89PNG\r\n\x1a\n"
        sizes = set()
        for m in maps:
            with fits.open(directory / m["file"]) as hdul:
                head = hdul[0].header
                assert head["CUNIT1"] == "kpc" and head["OBJECT"] == "Groupe 0"
                assert head["WEIGHT"] == "mass" and head["DEPTH"] > 0
                sizes.add((head["CDELT1"], head["CRPIX1"], hdul[0].data.shape))
                if m["kind"] == "surface_density":
                    assert len(hdul) == 1 and head["BUNIT"] == "solMass kpc-2"
                else:
                    # The file opens on the map's own quantity; the weight follows.
                    assert head["BUNIT"] == m["unit"] and "MEAN" not in hdul
                    assert hdul["SIGMA"].header["BUNIT"] == "solMass kpc-2"
                    assert head["QUANTITY"] == m["field"]
        # One pixel size, one centre and one image size for the three.
        assert len(sizes) == 1
        served = loop.run_until_complete(router.particle_maps_file(
            task.task_id, "figure.png", token="tok"))
        assert served.media_type == "image/png"
        with pytest.raises(Exception):
            loop.run_until_complete(router.particle_maps_file(task.task_id, "../x", token="tok"))
        loop.run_until_complete(render.delete_particle_render(task.task_id, token="tok"))
    finally:
        loop.close()


def test_a_table_with_smoothing_lengths_is_mapped_as_an_sph_reconstruction():
    # The request of a view whose size was left on "from neighbours" still gets the
    # table's HSML: the maps are the SPH estimate, not a Gaussian sized from the neighbours.
    req = _request(radius_field=None)
    assert router.with_smoothing_lengths(req, ["x", "y", "z", "mass", "hsml"]).radius_field == "hsml"
    # A size the request names wins; a table without lengths keeps the estimate.
    assert router.with_smoothing_lengths(_request(radius_field="rho"), ["hsml"]).radius_field == "rho"
    assert router.with_smoothing_lengths(req, ["x", "y", "z"]).radius_field is None


def test_a_smoothing_length_is_never_drawn_with_the_gaussian_kernel():
    # HSML is the SPH support radius; as a Gaussian's width it would blur the map.
    for named in (None, "hsml"):
        out = router.with_smoothing_lengths(_request(radius_field=named, kernel="gauss"),
                                            ["hsml"])
        assert out.radius_field == "hsml" and out.kernel == "m4"
    # A Wendland kernel asked for stays; another size column keeps the kernel it has.
    assert router.with_smoothing_lengths(
        _request(radius_field=None, kernel="wendland_c4"), ["hsml"]).kernel == "wendland_c4"
    assert router.with_smoothing_lengths(
        _request(radius_field=None, kernel="wendland_c6"), ["hsml"]).kernel == "wendland_c6"
    assert router.with_smoothing_lengths(
        _request(radius_field="rho", kernel="gauss"), ["hsml"]).kernel == "gauss"


def test_the_maps_use_every_particle_of_the_component_and_say_so(tmp_path):
    from astropy.io import fits

    from app import gadget_snapshot as gs
    from app.routers import particle_render as render
    from app.tasks import TASKS
    files, parts = _snapshot(tmp_path)
    entry = {"kind": "catalogue", "format": "gadget", "path": f"{files[0]}{gs.REF_SEP}0"}

    class _Session:
        datasets = {"g": entry}

    loop = asyncio.new_event_loop()
    try:
        async def run():
            created = await router.create_particle_maps_task(
                _request(radius_field=None, framing=FRAMING),
                token="tok", session=_Session())
            for _ in range(1200):
                task = TASKS.get(created.task_id)
                if task.status not in ("pending", "running"):
                    return task
                await asyncio.sleep(0.05)
            raise AssertionError("maps task did not end")

        task = loop.run_until_complete(run())
        assert task.status == "completed", task.error
        rows = len(parts[0]["POS"])
        # Every row of the gas component, read from its files: no sample.
        assert task.result["particles"] == task.result["component_rows"] == rows
        # The box the camera shows (parallel scale 400 data units, whole height), in kpc.
        assert task.result["box_kpc"] > 0
        directory = render._render_dir(task.task_id)
        with fits.open(directory / task.result["maps"][0]["file"]) as hdul:
            head = hdul[0].header
            assert head["NPART"] == head["NTABLE"] == rows
            assert head["BOXKPC"] == pytest.approx(task.result["box_kpc"], rel=1e-3)
            # The whole sentence, the centre's method too, not cut at one card's width.
            assert head["FRAMING"] == FRAMING
        loop.run_until_complete(render.delete_particle_render(task.task_id, token="tok"))
    finally:
        loop.close()


class _Table:
    """The part of a point table the centre search reads."""
    axes = ("x", "y", "z")

    def __init__(self, **columns):
        self.columns = columns
        self.num_rows = len(columns["x"])


def test_the_centre_is_the_deepest_potential_near_the_centre_of_mass():
    rng = np.random.default_rng(3)
    n = 4000
    cols = {a: rng.uniform(-50, 50, n) for a in "xyz"}
    # The core is 10 units from the centre of mass; the deepest particle there, a deeper one
    # lies beyond the search radius and must not be taken.
    core = np.array([10.0, 0.0, 0.0])
    cols["potential"] = np.full(n, -1.0)
    cols["x"][0], cols["y"][0], cols["z"][0] = core
    cols["potential"][0] = -5.0
    cols["x"][1], cols["y"][1], cols["z"][1] = 200.0, 0.0, 0.0
    cols["potential"][1] = -50.0
    centre, count, why = router.potential_minimum_near(_Table(**cols), [0.0, 0.0, 0.0], 60.0)
    assert why == "" and centre == pytest.approx(list(core))
    assert 0 < count < n
    # Read in chunks (the deepest particle is in the first, a shallower one in each later
    # chunk) the answer and the count are the same.
    router_chunk = router._CENTRE_CHUNK
    router._CENTRE_CHUNK = 300
    try:
        again, count_again, _ = router.potential_minimum_near(
            _Table(**cols), [0.0, 0.0, 0.0], 60.0)
    finally:
        router._CENTRE_CHUNK = router_chunk
    assert again == pytest.approx(list(core)) and count_again == count


def test_a_table_without_potential_or_with_nothing_near_has_no_centre():
    cols = {a: np.linspace(0, 1, 10) for a in "xyz"}
    centre, _, why = router.potential_minimum_near(_Table(**cols), [0, 0, 0], 1.0)
    assert centre is None and "potential" in why
    cols["potential"] = np.full(10, np.nan)
    centre, _, why = router.potential_minimum_near(_Table(**cols), [0, 0, 0], 1.0)
    assert centre is None and why
    cols["potential"] = np.full(10, -1.0)
    centre, _, why = router.potential_minimum_near(_Table(**cols), [100, 0, 0], 1.0)
    assert centre is None and "No particle" in why
    # A potential that is the same everywhere (all zero) has no minimum: not the first row.
    cols["potential"] = np.zeros(10)
    centre, _, why = router.potential_minimum_near(_Table(**cols), [0, 0, 0], 10.0)
    assert centre is None and "same" in why


def test_a_temperature_map_states_what_its_electron_abundance_is(tmp_path, monkeypatch):
    # A gas whose NE block is 1.0 everywhere (not evolved): the temperature and entropy
    # maps carry the note and the warning, the density map does not.
    from astropy.io import fits

    from app import gadget_snapshot as gs
    from app.routers import particle_render as render
    from app.tasks import TASKS
    from test_gadget_snapshot import _parts
    parts = _parts()
    parts[0]["NE"] = np.ones_like(parts[0]["NE"])
    files, _ = _snapshot(tmp_path, parts=parts)
    monkeypatch.delenv(gs.UNITS_ENV, raising=False)
    gs._cached_snapshot.cache_clear()
    entry = {"kind": "catalogue", "format": "gadget", "path": f"{files[0]}{gs.REF_SEP}0"}

    class _Session:
        datasets = {"g": entry}

    loop = asyncio.new_event_loop()
    try:
        async def run():
            created = await router.create_particle_maps_task(_request(), token="tok",
                                                             session=_Session())
            for _ in range(1200):
                task = TASKS.get(created.task_id)
                if task.status not in ("pending", "running"):
                    return task
                await asyncio.sleep(0.05)
            raise AssertionError("maps task did not end")

        task = loop.run_until_complete(run())
        assert task.status == "completed", task.error
        assert len(task.result["notes"]) == 1 and "NE block is 1.0" in task.result["notes"][0]
        directory = render._render_dir(task.task_id)
        for m in task.result["maps"]:
            with fits.open(directory / m["file"]) as hdul:
                head = hdul[0].header
                if m["kind"] == "surface_density":
                    assert "DERIVED" not in head and "NEHINT" not in head
                else:
                    assert head["DERIVED"] == "from U and NE"
                    assert head["NEHINT"].startswith("The NE block is 1.0 in every sampled")
                    assert "ionisation=full" in head["NEHINT"]
        loop.run_until_complete(render.delete_particle_render(task.task_id, token="tok"))
    finally:
        loop.close()
