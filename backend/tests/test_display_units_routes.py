"""The display units on the routes and in the exported files (issue #582)."""

from __future__ import annotations

import numpy as np
import pytest
from astropy.io import fits

from tests.test_display_units import NX, NY, NZ, _velocity_cube


def test_exported_channel_and_subcube_carry_the_unit_they_are_shown_in(tmp_path):
    from app.compute.cube import worker_cube_save_channel_2d, worker_cube_save_subregion
    path = _velocity_cube(tmp_path, unit="km/s")
    channel = tmp_path / "ch.fits"
    worker_cube_save_channel_2d(str(path), str(channel), 36, "z", False, "uJy/beam")
    sub = tmp_path / "sub.fits"
    worker_cube_save_subregion(str(path), str(sub), 0, NX - 1, 0, NY - 1, 0, NZ - 1, "mJy/beam")
    own = tmp_path / "own.fits"
    worker_cube_save_subregion(str(path), str(own), 0, NX - 1, 0, NY - 1, 0, NZ - 1)
    with fits.open(path) as src, fits.open(channel) as ch, fits.open(sub) as cube, \
            fits.open(own) as plain:
        peak = float(np.nanmax(src[0].data))
        assert ch[0].header["BUNIT"] == "uJy/beam"
        np.testing.assert_allclose(ch[0].data, src[0].data[36] * 1e6, rtol=1e-5, atol=1e-3)
        assert cube[0].header["BUNIT"] == "mJy/beam"
        assert np.nanmax(cube[0].data) == pytest.approx(peak * 1000.0, rel=1e-5)
        # The data on disk is not touched, and the file's own unit writes the file's own.
        assert src[0].header["BUNIT"] == "Jy/beam"
        assert np.nanmax(src[0].data) == pytest.approx(peak)
        assert plain[0].header["BUNIT"] == "Jy/beam"
        assert np.nanmax(plain[0].data) == pytest.approx(peak)
    with pytest.raises(ValueError, match="not a display unit"):
        worker_cube_save_subregion(str(path), str(tmp_path / "bad.fits"), 0, 1, 0, 1, 0, 1, "K")


async def test_the_routes(client, auth_headers, tmp_path):
    ok = await client.post("/v1/units/brightness", json={"bunit": "Jy/beam"},
                           headers=auth_headers)
    assert ok.status_code == 200
    assert [o["unit"] for o in ok.json()["options"]] == ["Jy/beam", "mJy/beam", "µJy/beam"]
    none = await client.post("/v1/units/brightness", json={"bunit": "adu"},
                             headers=auth_headers)
    assert none.json()["options"] == []

    path = _velocity_cube(tmp_path, unit="m/s")
    opened = (await client.post("/v1/datasets/open", json={"path": str(path)},
                                headers=auth_headers)).json()
    headers = {**auth_headers, "X-Visivo-Session": opened["session_id"]}
    axis = await client.post("/v1/spectral/axis", headers=headers, json={
        "dataset_id": opened["dataset_id"], "quantity": "native", "unit": "km/s"})
    assert axis.status_code == 200, axis.text
    assert axis.json()["unit"] == "km/s" and axis.json()["unit_options"] == ["m/s", "km/s"]
    assert axis.json()["values"][1] == pytest.approx(-28.0)
    wrong = await client.post("/v1/spectral/axis", headers=headers, json={
        "dataset_id": opened["dataset_id"], "quantity": "native", "unit": "GHz"})
    assert wrong.status_code == 422

    moment = await client.post("/v1/products/moment", headers=headers, json={
        "dataset_id": opened["dataset_id"], "moment_order": 0, "channel_start": 0,
        "channel_end": NZ - 1, "spectral_unit": "km/s", "display_unit": "mJy/beam"})
    assert moment.status_code == 200, moment.text
    assert moment.json()["moment_unit"] == "mJy/beam km/s"
    assert moment.json()["bunit"] == "mJy/beam"
    # A unit the file does not offer is refused rather than guessed.
    bad = await client.post("/v1/products/moment", headers=headers, json={
        "dataset_id": opened["dataset_id"], "moment_order": 0, "channel_start": 0,
        "channel_end": NZ - 1, "display_unit": "K"})
    assert bad.status_code >= 400 or not bad.json().get("valid", True)


@pytest.mark.parametrize("cunit", ["m/s", "m s-1", "km/s", "km s-1"])
def test_every_route_spells_the_spectral_unit_the_same_way(tmp_path, cunit):
    """The same axis was reported as 'm / s', 'm s-1' and 'm/s' depending on the
    route (issue #742): all of them give the display name now."""
    from app.compute.moment import worker_moment
    from app.compute.spectral import worker_spectral_aperture, worker_spectral_probe
    from app.fits_dataset import ScientificFitsDataset
    from app.spectral_axis import spectral_axis
    path = _velocity_cube(tmp_path, unit="m/s" if cunit.lower().startswith("m") and "k" not in cunit.lower()
                          else "km/s", name="c.fits")
    with fits.open(path, mode="update") as hdul:
        hdul[0].header["CUNIT3"] = cunit
    want = "m/s" if "k" not in cunit.lower() else "km/s"
    dataset = ScientificFitsDataset(str(path))
    assert dataset.spectral_axis_metadata(0, NZ - 1)["axis_unit"] == want
    assert dataset.geometry_metadata()["spectral_axis_unit"] == want
    # The native axis of the WCS is in SI (WCSLIB), whatever the CUNIT: the
    # spelling is the display name, the values are in that unit.
    assert spectral_axis(str(path))["unit"] in ("m/s", "km/s")
    # The probes read the WCS, in SI: the same spelling, the unit of their values.
    assert worker_spectral_probe(str(path), 2, 1)["spectral_unit"] == "m/s"
    assert worker_spectral_aperture(str(path), 2, 1, 1.0)["spectral_unit"] == "m/s"
    assert worker_moment(str(path), 1, 0, NZ - 1, False, 0.0)["spectral_axis_unit"] == want
