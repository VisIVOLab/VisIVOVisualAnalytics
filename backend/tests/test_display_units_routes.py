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


# ── A 2-D image exported to the workspace in the unit it is shown in (issue #582) ──

def _image(path, bunit="Jy/beam", scaled=False):
    data = (np.arange(64, dtype=np.float32).reshape(8, 8) - 10.0) / 100.0
    data[2, 3] = np.nan
    hdu = fits.PrimaryHDU(data)
    if scaled:
        # int16 on disk, BSCALE/BZERO to the physical value: astropy hands over the scaled data.
        hdu = fits.PrimaryHDU(np.arange(64, dtype=np.int16).reshape(8, 8))
        hdu.header["BSCALE"] = 0.5
        hdu.header["BZERO"] = 3.0
    hdu.header["BUNIT"] = bunit
    hdu.writeto(path)
    return data


def test_a_copy_is_written_in_the_displayed_unit(tmp_path):
    from app.fits_dataset import write_display_unit
    path = tmp_path / "image.fits"
    data = _image(path)
    copy = tmp_path / "copy.fits"
    copy.write_bytes(path.read_bytes())
    assert write_display_unit(copy, "mJy/beam") is True
    with fits.open(copy) as hdul, fits.open(path) as src:
        assert hdul[0].header["BUNIT"] == "mJy/beam"
        assert any("mJy/beam" in str(h) for h in hdul[0].header["HISTORY"])
        np.testing.assert_allclose(hdul[0].data, data * 1000.0, rtol=1e-6, equal_nan=True)
        assert bool(np.isnan(hdul[0].data[2, 3]))
        # The original is not touched.
        assert src[0].header["BUNIT"] == "Jy/beam"
        np.testing.assert_allclose(src[0].data, data, equal_nan=True)


def test_a_copy_with_scaling_cards_is_scaled_once(tmp_path):
    from app.fits_dataset import write_display_unit
    path = tmp_path / "scaled.fits"
    _image(path, scaled=True)
    copy = tmp_path / "copy.fits"
    copy.write_bytes(path.read_bytes())
    with fits.open(path) as src:
        physical = np.asarray(src[0].data, dtype=np.float64)
    assert write_display_unit(copy, "uJy/beam") is True
    with fits.open(copy) as hdul:
        assert "BSCALE" not in hdul[0].header and "BZERO" not in hdul[0].header
        np.testing.assert_allclose(hdul[0].data, physical * 1e6, rtol=1e-6)


def test_a_copy_in_the_files_own_unit_or_an_unoffered_one(tmp_path):
    from app.fits_dataset import write_display_unit
    path = tmp_path / "image.fits"
    _image(path)
    before = path.read_bytes()
    assert write_display_unit(path, "") is False
    assert write_display_unit(path, "Jy/beam") is False
    assert path.read_bytes() == before
    with pytest.raises(ValueError, match="not a display unit"):
        write_display_unit(path, "K")
    assert path.read_bytes() == before


def test_an_integer_blank_is_blank_not_a_brightness(tmp_path):
    from app.fits_dataset import write_display_unit
    path = tmp_path / "int.fits"
    data = np.arange(16, dtype=np.int16).reshape(4, 4)
    data[1, 1] = -32768
    hdu = fits.PrimaryHDU(data)
    hdu.header["BLANK"] = -32768
    hdu.header["BUNIT"] = "Jy/beam"
    hdu.writeto(path)
    assert write_display_unit(path, "mJy/beam") is True
    with fits.open(path) as hdul:
        out = np.asarray(hdul[0].data)
    assert bool(np.isnan(out[1, 1]))
    assert out[0, 1] == pytest.approx(1000.0)


def test_a_compressed_copy_says_it_cannot_be_written_in_another_unit(tmp_path):
    from app.fits_dataset import write_display_unit
    path = tmp_path / "image.fits.gz"
    path.write_bytes(b"")
    with pytest.raises(ValueError, match="compressed"):
        write_display_unit(path, "mJy/beam")


async def test_the_export_route_writes_the_unit_asked_for(client, auth_headers, tmp_path,
                                                          monkeypatch):
    from app import dependencies
    workspace = tmp_path / "exports"
    workspace.mkdir()
    monkeypatch.setattr(dependencies, "_EXPORTS_DIR", workspace)
    monkeypatch.setattr(dependencies, "get_exports_dir", lambda: workspace)
    path = tmp_path / "image.fits"
    data = _image(path)
    opened = (await client.post("/v1/datasets/open", json={"path": str(path)},
                                headers=auth_headers)).json()
    headers = {**auth_headers, "X-Visivo-Session": opened["session_id"]}
    shown = await client.post("/v1/exports/copy_dataset", headers=headers, json={
        "dataset_id": opened["dataset_id"], "output_basename": "mjy.fits",
        "display_unit": "mJy/beam"})
    assert shown.status_code == 200 and shown.json()["valid"], shown.text
    own = await client.post("/v1/exports/copy_dataset", headers=headers, json={
        "dataset_id": opened["dataset_id"], "output_basename": "own.fits"})
    assert own.json()["valid"]
    wrong = await client.post("/v1/exports/copy_dataset", headers=headers, json={
        "dataset_id": opened["dataset_id"], "output_basename": "bad.fits", "display_unit": "K"})
    assert wrong.json()["valid"] is False
    assert not (workspace / "bad.fits").exists()
    # A layer of a window whose unit was chosen for another image: converted when the
    # file offers the unit, else kept as read and said so.
    lenient = await client.post("/v1/exports/copy_dataset", headers=headers, json={
        "dataset_id": opened["dataset_id"], "output_basename": "lenient.fits",
        "display_unit": "K", "display_unit_if_offered": True})
    assert lenient.json()["valid"] and lenient.json()["written_unit"] == "Jy/beam"
    offered = await client.post("/v1/exports/copy_dataset", headers=headers, json={
        "dataset_id": opened["dataset_id"], "output_basename": "offered.fits",
        "display_unit": "mJy/beam", "display_unit_if_offered": True})
    assert offered.json()["written_unit"] == "mJy/beam"
    with fits.open(workspace / "mjy.fits") as a, fits.open(workspace / "own.fits") as b:
        assert a[0].header["BUNIT"] == "mJy/beam"
        np.testing.assert_allclose(a[0].data, data * 1000.0, rtol=1e-6, equal_nan=True)
        assert b[0].header["BUNIT"] == "Jy/beam"
        np.testing.assert_allclose(b[0].data, data, equal_nan=True)


# ── Review findings on the exported copy ─────────────────────────────────────

def test_a_big_endian_float64_copy_keeps_its_precision(tmp_path):
    from app.fits_dataset import write_display_unit
    path = tmp_path / "f64.fits"
    data = np.array([[1e40, 2.0], [np.nan, -3.0]], dtype=">f8")
    hdu = fits.PrimaryHDU(data)
    hdu.header["BUNIT"] = "Jy/beam"
    hdu.writeto(path)
    with fits.open(path) as hdul:
        assert hdul[0].data.dtype == np.dtype(">f8")   # FITS float64 is big-endian
    assert write_display_unit(path, "mJy/beam") is True
    with fits.open(path) as hdul:
        out = np.asarray(hdul[0].data)
        assert out.dtype.itemsize == 8
    # 1e43 mJy would be inf as float32.
    assert np.isfinite(out[0, 0]) and out[0, 0] == pytest.approx(1e43)
    assert out[1, 1] == pytest.approx(-3000.0)
    assert bool(np.isnan(out[1, 0]))


def test_a_copy_with_no_bunit_is_scaled_from_the_unit_the_viewer_infers(tmp_path):
    from app.fits_dataset import write_display_unit
    path = tmp_path / "chimps.fits"
    data = np.linspace(0.0, 2.0, 16, dtype=np.float32).reshape(4, 4)
    hdu = fits.PrimaryHDU(data)
    hdu.header["TEMPSCAL"] = "TA*"          # no BUNIT: the viewer reads K from this
    hdu.writeto(path)
    assert write_display_unit(path, "mK") is True
    with fits.open(path) as hdul:
        assert hdul[0].header["BUNIT"] == "mK"
        assert "from TEMPSCAL/BTYPE" in "".join(str(h) for h in hdul[0].header["HISTORY"])
        np.testing.assert_allclose(hdul[0].data, data * 1000.0, rtol=1e-6)


async def test_the_export_of_a_typed_unit_is_scaled_from_it(client, auth_headers, tmp_path,
                                                            monkeypatch):
    from app import beam_override_store, dependencies
    beam_override_store.clear()
    workspace = tmp_path / "exports"
    workspace.mkdir()
    monkeypatch.setattr(dependencies, "_EXPORTS_DIR", workspace)
    monkeypatch.setattr(dependencies, "get_exports_dir", lambda: workspace)
    path = tmp_path / "bare.fits"
    data = np.linspace(0.0, 1.0, 16, dtype=np.float32).reshape(4, 4)
    fits.PrimaryHDU(data).writeto(path)       # no BUNIT, no TEMPSCAL
    try:
        beam_override_store.set_intensity_unit(str(path), "Jy/beam")
        opened = (await client.post("/v1/datasets/open", json={"path": str(path)},
                                    headers=auth_headers)).json()
        headers = {**auth_headers, "X-Visivo-Session": opened["session_id"]}
        done = await client.post("/v1/exports/copy_dataset", headers=headers, json={
            "dataset_id": opened["dataset_id"], "output_basename": "typed.fits",
            "display_unit": "mJy/beam"})
        assert done.status_code == 200 and done.json()["valid"], done.text
    finally:
        beam_override_store.clear()
    with fits.open(workspace / "typed.fits") as hdul:
        assert hdul[0].header["BUNIT"] == "mJy/beam"
        np.testing.assert_allclose(hdul[0].data, data * 1000.0, rtol=1e-6)
