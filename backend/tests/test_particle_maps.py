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
                    assert hdul["MEAN"].header["BUNIT"] == m["unit"]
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
