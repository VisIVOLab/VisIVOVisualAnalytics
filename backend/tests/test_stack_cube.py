"""Stack Cubes: the spectrum carries the cubes' axis and unit, and Output: Cube combines the
cubes voxel by voxel into a cube in Workspace Exports (issue #1007). Synthetic cubes only."""

from __future__ import annotations

import asyncio
import base64
import warnings
from pathlib import Path

import numpy as np
import pytest
from astropy.io import fits

from app.compute import check_stack_cubes, worker_stack, worker_stack_cube
from app.compute.abort import ComputationAborted

NZ, NY, NX = 12, 5, 6


def _cube(path: Path, data: np.ndarray, **cards) -> str:
    hdu = fits.PrimaryHDU(data.astype(np.float32))
    h = hdu.header
    for key, value in {
        "CTYPE1": "RA---SIN", "CRVAL1": 150.0, "CRPIX1": 3.0, "CDELT1": -0.001, "CUNIT1": "deg",
        "CTYPE2": "DEC--SIN", "CRVAL2": 2.0, "CRPIX2": 2.0, "CDELT2": 0.001, "CUNIT2": "deg",
        "CTYPE3": "VRAD", "CRVAL3": 1000.0, "CRPIX3": 1.0, "CDELT3": 5.0, "CUNIT3": "km/s",
        "BUNIT": "Jy/beam", **cards,
    }.items():
        h[key] = value
    hdu.writeto(path, overwrite=True)
    return str(path)


@pytest.fixture()
def cubes(tmp_path):
    rng = np.random.default_rng(7)
    arrays = [rng.standard_normal((NZ, NY, NX)).astype(np.float32) + i * 3 for i in range(3)]
    paths = [_cube(tmp_path / f"c{i}.fits", a) for i, a in enumerate(arrays)]
    return paths, arrays


def _out(tmp_path) -> str:
    return str(tmp_path / "out.fits")


def test_mean_median_and_weighted_mean_match_numpy(cubes, tmp_path):
    paths, arrays = cubes
    stack = np.stack(arrays)
    for method, expected in (("mean", stack.mean(axis=0)), ("median", np.median(stack, axis=0))):
        out = _out(tmp_path)
        info = worker_stack_cube(paths, out, method, None)
        np.testing.assert_allclose(fits.getdata(out), expected, rtol=1e-5, atol=1e-6)
        assert (info["width"], info["height"], info["depth"]) == (NX, NY, NZ)
    w = np.array([1.0, 2.0, 5.0])
    out = _out(tmp_path)
    info = worker_stack_cube(paths, out, "weighted_mean", list(w))
    np.testing.assert_allclose(fits.getdata(out), np.tensordot(w / w.sum(), stack, axes=1),
                               rtol=1e-5, atol=1e-6)
    assert info["weights"] == pytest.approx(list(w))


def test_automatic_weights_follow_the_spectrum_stack(cubes, tmp_path):
    """weight_by rms|peak weights the cubes as the stacked spectrum does."""
    paths, arrays = cubes
    for scheme in ("rms", "peak"):
        out = _out(tmp_path)
        info = worker_stack_cube(paths, out, "weighted_mean", None, scheme)
        spectra = [np.nanmean(a.reshape(NZ, -1), axis=1) for a in arrays]
        if scheme == "rms":
            rms = np.array([np.sqrt(np.nanmean(s ** 2)) for s in spectra])
            expected = 1.0 / rms ** 2
        else:
            expected = np.array([np.nanmax(np.abs(s)) for s in spectra])
        np.testing.assert_allclose(info["weights"], expected, rtol=1e-5)
        w = expected / expected.sum()
        np.testing.assert_allclose(fits.getdata(out), np.tensordot(w, np.stack(arrays), axes=1),
                                   rtol=1e-4, atol=1e-5)


def test_blanks_are_ignored_per_voxel_and_an_empty_voxel_stays_blank(tmp_path):
    a = np.ones((4, 2, 2), np.float32)
    b = np.full((4, 2, 2), 3.0, np.float32)
    a[0, 0, 0] = np.nan
    a[1] = np.nan
    b[1] = np.nan
    paths = [_cube(tmp_path / "a.fits", a), _cube(tmp_path / "b.fits", b)]
    out = _out(tmp_path)
    worker_stack_cube(paths, out, "mean", None)
    data = fits.getdata(out)
    assert data[0, 0, 0] == pytest.approx(3.0)         # only b covers it
    assert data[0, 1, 1] == pytest.approx(2.0)
    assert np.isnan(data[1]).all()                      # no cube covers channel 1
    worker_stack_cube(paths, out, "weighted_mean", [1.0, 3.0])
    assert fits.getdata(out)[0, 1, 1] == pytest.approx(2.5)


def test_a_slab_at_a_time_gives_the_same_cube(cubes, tmp_path, monkeypatch):
    """Out of core: forcing one channel per slab changes nothing."""
    import app.compute.spectral as spectral

    paths, _ = cubes
    whole = _out(tmp_path)
    worker_stack_cube(paths, whole, "median", None)
    monkeypatch.setattr(spectral, "_STACK_SLAB_BYTES", 1)
    assert spectral._stack_channels_per_slab(3, NY, NX) == 1
    slabbed = str(tmp_path / "slabbed.fits")
    worker_stack_cube(paths, slabbed, "median", None)
    np.testing.assert_array_equal(fits.getdata(whole), fits.getdata(slabbed))
    # The weights of the automatic schemes come out of slabs the same.
    one = worker_stack_cube(paths, whole, "weighted_mean", None, "rms")
    monkeypatch.setattr(spectral, "_STACK_SLAB_BYTES", 192 * 1024 * 1024)
    two = worker_stack_cube(paths, slabbed, "weighted_mean", None, "rms")
    np.testing.assert_allclose(one["weights"], two["weights"], rtol=1e-12)


def test_the_output_keeps_the_grid_and_says_what_it_is(cubes, tmp_path):
    paths, _ = cubes
    out = _out(tmp_path)
    worker_stack_cube(paths, out, "mean", None, run_key="abc123")
    h = fits.getheader(out)
    assert (h["NAXIS1"], h["NAXIS2"], h["NAXIS3"]) == (NX, NY, NZ)
    assert h["CTYPE3"] == "VRAD" and h["CRVAL3"] == 1000.0 and h["CDELT3"] == 5.0
    assert h["BUNIT"] == "Jy/beam" and h["BITPIX"] == -32
    assert h["VSSTKKEY"] == "abc123"
    assert "stack" in str(h["HISTORY"])


def test_a_run_that_is_stopped_writes_nothing_more(cubes, tmp_path):
    paths, _ = cubes
    stop = tmp_path / "stop"
    stop.touch()
    with pytest.raises(ComputationAborted):
        worker_stack_cube(paths, _out(tmp_path), "mean", None, stop_file=str(stop))


def test_weights_of_the_wrong_length_are_refused(cubes, tmp_path):
    paths, _ = cubes
    with pytest.raises(ValueError, match="one per cube"):
        worker_stack_cube(paths, _out(tmp_path), "weighted_mean", [1.0, 2.0])
    with pytest.raises(ValueError, match="Unknown stacking method"):
        worker_stack_cube(paths, _out(tmp_path), "mode", None)


@pytest.mark.parametrize("cards,fragment", [
    ({"CRVAL3": 1010.0}, "reference value of the spectral axis"),
    ({"CDELT3": 6.0}, "increment of the spectral axis"),
    ({"CRPIX1": 4.0}, "reference pixel of the first spatial axis"),
    ({"CRVAL2": 2.5}, "reference value of the second spatial axis"),
    ({"CDELT1": -0.002}, "increment of the first spatial axis"),
    ({"CTYPE3": "FREQ"}, "spectral axis is FREQ"),
    ({"CUNIT3": "Hz"}, "in 'Hz'"),
    ({"CUNIT3": "m/s"}, "reference value of the spectral axis"),   # 1000 m/s is not 1000 km/s
])
def test_a_grid_that_differs_is_refused_with_the_reason(tmp_path, cards, fragment):
    data = np.ones((NZ, NY, NX), np.float32)
    paths = [_cube(tmp_path / "a.fits", data), _cube(tmp_path / "b.fits", data, **cards)]
    with pytest.raises(ValueError, match=fragment):
        check_stack_cubes(paths)
    with pytest.raises(ValueError):
        worker_stack_cube(paths, _out(tmp_path), "mean", None)
    assert not Path(_out(tmp_path)).exists()          # refused before anything was written


def test_a_shape_that_differs_is_refused_with_the_reason(tmp_path):
    paths = [_cube(tmp_path / "a.fits", np.ones((NZ, NY, NX), np.float32)),
             _cube(tmp_path / "b.fits", np.ones((NZ + 1, NY, NX), np.float32))]
    with pytest.raises(ValueError, match="not 6 x 5 x 12"):
        check_stack_cubes(paths)


def test_a_sub_pixel_difference_is_the_same_grid(tmp_path):
    data = np.ones((NZ, NY, NX), np.float32)
    paths = [_cube(tmp_path / "a.fits", data),
             _cube(tmp_path / "b.fits", data, CRVAL3=1000.0 + 1e-6, CRPIX1=3.0 + 1e-6)]
    check_stack_cubes(paths)


# ── The spectrum stack knows the axis and the unit ───────────────────────────

def test_the_stacked_spectrum_reports_the_reference_axis_and_unit(cubes):
    paths, arrays = cubes
    result = worker_stack(paths, "mean", None)
    assert result["spectral_type"] == "VRAD" and result["spectral_unit"] == "km/s"
    assert result["bunit"] == "Jy/beam"
    assert result["spectral_axis"] == pytest.approx([1000.0 + 5.0 * i for i in range(NZ)])
    spec = np.frombuffer(base64.b64decode(result["data_base64"]), np.float32)
    np.testing.assert_allclose(
        spec, np.mean([a.reshape(NZ, -1).mean(axis=1) for a in arrays], axis=0), rtol=1e-5)


def test_a_cube_with_no_spectral_wcs_reports_the_channel_index(tmp_path):
    path = str(tmp_path / "bare.fits")
    fits.PrimaryHDU(np.ones((4, 2, 2), np.float32)).writeto(path)
    result = worker_stack([path, path], "mean", None)
    assert result["spectral_type"] == "CHANNEL" and result["spectral_axis"] == [0.0, 1.0, 2.0, 3.0]


# ── The task route ───────────────────────────────────────────────────────────

async def _wait(client, task_id, headers):
    for _ in range(400):
        body = (await client.get(f"/v1/tasks/{task_id}", headers=headers)).json()
        if body["status"] in ("completed", "failed", "cancelled"):
            return body
        await asyncio.sleep(0.025)
    raise AssertionError(f"task {task_id} still {body['status']}")


async def _open(client, headers, path) -> str:
    resp = (await client.post("/v1/datasets/open", json={"path": path}, headers=headers)).json()
    assert resp["valid"], resp["error"]
    return resp["dataset_id"]


async def _session(client, auth_headers, path):
    first = (await client.post("/v1/datasets/open", json={"path": path}, headers=auth_headers)).json()
    headers = {**auth_headers, "X-Visivo-Session": first["session_id"]}
    return first["dataset_id"], headers


@pytest.mark.asyncio
async def test_the_stack_task_writes_to_workspace_exports_and_a_repeat_makes_no_twin(
        client, auth_headers, cubes, tmp_path, _isolated_exports):
    paths, arrays = cubes
    ids = []
    first_id, headers = await _session(client, auth_headers, paths[0])
    ids.append(first_id)
    for p in paths[1:]:
        ids.append(await _open(client, headers, p))
    body = {"dataset_ids": ids, "method": "median"}
    created = await client.post("/v1/tasks/stack_cube", json=body, headers=headers)
    assert created.status_code == 200, created.text
    task = await _wait(client, created.json()["task_id"], headers)
    assert task["status"] == "completed", task.get("error")
    result = task["result"]
    out = Path(result["output_path"])
    assert out.parent == _isolated_exports and out.name == "c0_stack_median3_1.fits"
    assert (result["width"], result["height"], result["depth"]) == (NX, NY, NZ)
    np.testing.assert_allclose(fits.getdata(out), np.median(np.stack(arrays), axis=0),
                               rtol=1e-5, atol=1e-6)
    # The result is a dataset of the session, ready to open.
    listed = (await client.get(f"/v1/sessions/{headers['X-Visivo-Session']}/datasets",
                               headers=headers)).json()["datasets"]
    assert any(d["dataset_id"] == result["new_dataset_id"] for d in listed)
    stamp = fits.getheader(out)["VSSTKKEY"]

    # The identical run again (the cubes in another order) is the same file.
    again = await client.post("/v1/tasks/stack_cube", json={**body, "dataset_ids": ids[::-1]},
                              headers=headers)
    redone = await _wait(client, again.json()["task_id"], headers)
    assert redone["status"] == "completed", redone.get("error")
    assert Path(redone["result"]["output_path"]) == out
    assert fits.getheader(out)["VSSTKKEY"] == stamp
    assert sorted(p.name for p in _isolated_exports.iterdir() if p.is_file()) == [out.name]
    assert not list((_isolated_exports / ".partial").iterdir())

    # Another method, or other weights, is another file with the next number.
    other = await client.post("/v1/tasks/stack_cube", json={**body, "method": "mean"},
                              headers=headers)
    other_done = await _wait(client, other.json()["task_id"], headers)
    assert Path(other_done["result"]["output_path"]).name == "c0_stack_mean3_2.fits"
    weighted = await client.post(
        "/v1/tasks/stack_cube",
        json={"dataset_ids": ids, "method": "weighted_mean", "weights": [1, 1, 2]}, headers=headers)
    weighted_done = await _wait(client, weighted.json()["task_id"], headers)
    assert Path(weighted_done["result"]["output_path"]).name == "c0_stack_weightedmean3_3.fits"
    assert weighted_done["result"]["weights"] == [1.0, 1.0, 2.0]


@pytest.mark.asyncio
async def test_the_stack_task_refuses_a_grid_mismatch_with_the_reason(
        client, auth_headers, tmp_path, _isolated_exports):
    data = np.ones((NZ, NY, NX), np.float32)
    a = _cube(tmp_path / "a.fits", data)
    b = _cube(tmp_path / "b.fits", data, CRVAL3=1010.0)
    first_id, headers = await _session(client, auth_headers, a)
    second_id = await _open(client, headers, b)
    resp = await client.post("/v1/tasks/stack_cube",
                             json={"dataset_ids": [first_id, second_id], "method": "mean"},
                             headers=headers)
    assert resp.status_code == 422
    assert "reference value of the spectral axis" in resp.json()["detail"]
    assert not [p for p in _isolated_exports.iterdir() if p.is_file()]


@pytest.mark.asyncio
async def test_the_stack_task_refuses_what_is_not_two_cubes(client, auth_headers, tmp_path):
    a = _cube(tmp_path / "a.fits", np.ones((NZ, NY, NX), np.float32))
    first_id, headers = await _session(client, auth_headers, a)
    one = await client.post("/v1/tasks/stack_cube",
                            json={"dataset_ids": [first_id], "method": "mean"}, headers=headers)
    assert one.status_code == 422
    unknown = await client.post("/v1/tasks/stack_cube",
                                json={"dataset_ids": [first_id, "ds_nope"], "method": "mean"},
                                headers=headers)
    assert unknown.status_code == 422
    method = await client.post("/v1/tasks/stack_cube",
                               json={"dataset_ids": [first_id, first_id], "method": "mode"},
                               headers=headers)
    assert method.status_code == 422


@pytest.mark.asyncio
async def test_a_failed_stack_leaves_no_file(client, auth_headers, cubes, _isolated_exports):
    """Weights the worker refuses (the count is checked there) fail the task, and neither the
    claimed name nor the half-written file stays."""
    paths, _ = cubes
    first_id, headers = await _session(client, auth_headers, paths[0])
    second_id = await _open(client, headers, paths[1])
    created = await client.post(
        "/v1/tasks/stack_cube",
        json={"dataset_ids": [first_id, second_id], "method": "weighted_mean",
              "weights": [1.0, 2.0, 3.0]}, headers=headers)
    task = await _wait(client, created.json()["task_id"], headers)
    assert task["status"] == "failed" and "one per cube" in task["error"]
    assert not [p for p in _isolated_exports.iterdir() if p.is_file()]
    assert not list((_isolated_exports / ".partial").iterdir())


@pytest.mark.asyncio
async def test_the_stack_route_answers_with_the_axis_and_unit(client, auth_headers, cubes):
    paths, _ = cubes
    first_id, headers = await _session(client, auth_headers, paths[0])
    second_id = await _open(client, headers, paths[1])
    body = (await client.post("/v1/spectral/stack",
                              json={"dataset_ids": [first_id, second_id], "method": "mean"},
                              headers=headers)).json()
    assert body["valid"], body["error"]
    assert body["spectral_unit"] == "km/s" and body["spectral_type"] == "VRAD"
    assert body["bunit"] == "Jy/beam" and len(body["spectral_axis"]) == body["cols"] == NZ


# ── Units, beams and spectral axes that differ ───────────────────────────────

def test_cubes_in_different_brightness_units_are_refused_for_both_outputs(tmp_path):
    from app.compute import StackRefused
    data = np.ones((NZ, NY, NX), np.float32)
    a = _cube(tmp_path / "a.fits", data)
    b = _cube(tmp_path / "b.fits", data, BUNIT="K")
    with pytest.raises(StackRefused, match=r"'K'.*'Jy/beam'|'Jy/beam'.*'K'"):
        worker_stack([a, b], "mean", None)
    with pytest.raises(StackRefused, match="different brightness units"):
        check_stack_cubes([a, b])


def test_another_spelling_of_the_same_unit_or_no_unit_is_not_a_mismatch(tmp_path):
    data = np.ones((NZ, NY, NX), np.float32)
    a = _cube(tmp_path / "a.fits", data)
    b = _cube(tmp_path / "b.fits", data, BUNIT="Jy / beam")
    c = _cube(tmp_path / "c.fits", data, BUNIT="")
    assert worker_stack([a, b, c], "mean", None)["note"] == ""
    assert check_stack_cubes([a, b, c]) == []


def test_a_beam_that_differs_is_a_note_in_the_provenance_not_a_refusal(tmp_path):
    data = np.ones((NZ, NY, NX), np.float32)
    a = _cube(tmp_path / "a.fits", data, BMAJ=0.001, BMIN=0.0008, BPA=10.0)
    b = _cube(tmp_path / "b.fits", data, BMAJ=0.002, BMIN=0.0008, BPA=10.0)
    assert "another beam" in worker_stack([a, b], "mean", None)["note"]
    out = str(tmp_path / "out.fits")
    info = worker_stack_cube([a, b], out, "mean", None)
    assert "another beam" in info["note"]
    history = " ".join(str(h) for h in fits.getheader(out)["HISTORY"])
    assert "another beam" in history


@pytest.mark.parametrize("cards", [{"CRVAL3": 1010.0}, {"CDELT3": 10.0}, {"CTYPE3": "FREQ"},
                                   {"CUNIT3": "m/s"}, {"RESTFRQ": 1.4e9}])
def test_a_spectrum_of_cubes_on_other_spectral_axes_falls_back_to_channels(tmp_path, cards):
    data = np.ones((NZ, NY, NX), np.float32)
    a = _cube(tmp_path / "a.fits", data, RESTFRQ=1.42e9)
    b = _cube(tmp_path / "b.fits", data, **{"RESTFRQ": 1.42e9, **cards})
    result = worker_stack([a, b], "mean", None)
    assert result["spectral_type"] == "CHANNEL" and result["spectral_unit"] == ""
    assert result["spectral_axis"] == [float(i) for i in range(NZ)]
    assert result["bunit"] == "Jy/beam"
    assert "stacked channel by channel" in result["note"]
    assert "spectral axis" in result["note"]
    # Nothing is refused: the numbers are the stack of the channels.
    assert result["cols"] == NZ


def test_a_long_history_goes_over_several_cards(tmp_path):
    data = np.ones((NZ, NY, NX), np.float32)
    paths = [_cube(tmp_path / f"{'long' * 8}_{i}.fits", data) for i in range(3)]
    out = str(tmp_path / "out.fits")
    worker_stack_cube(paths, out, "mean", None)
    history = [str(h) for h in fits.getheader(out)["HISTORY"]]
    assert all(len(h) <= 72 for h in history)
    assert len(history) >= 2
    # Nothing is cut: the last cube's name is still in the cards.
    assert f"{'long' * 8}_2.fits" in "".join(h.replace(" ", "") for h in history) or \
        f"{'long' * 8}_2.fits" in " ".join(history)


@pytest.mark.asyncio
async def test_the_stack_routes_answer_422_for_cubes_in_different_units(
        client, auth_headers, tmp_path, _isolated_exports):
    data = np.ones((NZ, NY, NX), np.float32)
    a = _cube(tmp_path / "a.fits", data)
    b = _cube(tmp_path / "b.fits", data, BUNIT="K")
    first_id, headers = await _session(client, auth_headers, a)
    second_id = await _open(client, headers, b)
    body = {"dataset_ids": [first_id, second_id], "method": "mean"}
    spectrum = await client.post("/v1/spectral/stack", json=body, headers=headers)
    cube = await client.post("/v1/tasks/stack_cube", json=body, headers=headers)
    for resp in (spectrum, cube):
        assert resp.status_code == 422
        assert "different brightness units" in resp.json()["detail"]
    assert not [p for p in _isolated_exports.iterdir() if p.is_file()]


# ── The same grid under another spelling of its units ────────────────────────

@pytest.mark.parametrize("spatial,spectral", [("DEGREE", "M/S"), ("degree", "m/s"),
                                              ("DEG", "km/s"), ("arcsec", "m s-1")])
def test_a_baseline_output_is_on_the_grid_of_its_source(tmp_path, spatial, spectral):
    """A cube and the baseline-subtracted cube made from it are one grid, whatever spelling
    the source gave its units: the writer repairs or rewrites some of them."""
    from app.compute import worker_baseline
    spatial_scale = 3600.0 if spatial == "arcsec" else 1.0
    spec_scale = 1000.0 if spectral in ("M/S", "m/s", "m s-1") else 1.0
    rng = np.random.default_rng(3)
    source = _cube(
        tmp_path / "src.fits", rng.standard_normal((NZ, NY, NX)),
        CUNIT1=spatial, CUNIT2=spatial, CUNIT3=spectral,
        CRVAL1=150.0 * spatial_scale, CDELT1=-0.001 * spatial_scale,
        CRVAL2=2.0 * spatial_scale, CDELT2=0.001 * spatial_scale,
        CRVAL3=1000.0 * spec_scale, CDELT3=5.0 * spec_scale)
    out = str(tmp_path / "base.fits")
    worker_baseline(source, out, 0, NZ - 1, 1, [[0, 2], [NZ - 3, NZ - 1]])
    check_stack_cubes([source, out])
    check_stack_cubes([out, source])
    worker_stack([source, out], "mean", None)   # the spectrum too, on its axis


def test_one_grid_in_two_unit_systems_is_one_grid_but_another_step_is_not(tmp_path):
    data = np.ones((NZ, NY, NX), np.float32)
    km = _cube(tmp_path / "km.fits", data)                      # 1000 km/s, 5 km/s
    ms = _cube(tmp_path / "ms.fits", data, CUNIT3="m/s", CRVAL3=1.0e6, CDELT3=5.0e3)
    check_stack_cubes([km, ms])
    wrong = _cube(tmp_path / "wrong.fits", data, CUNIT3="m/s", CRVAL3=1.0e6, CDELT3=5.0)
    with pytest.raises(ValueError, match="increment of the spectral axis"):
        check_stack_cubes([km, wrong])
    degrees = _cube(tmp_path / "deg.fits", data, CUNIT1="degree", CUNIT2="DEG")
    check_stack_cubes([km, degrees])
