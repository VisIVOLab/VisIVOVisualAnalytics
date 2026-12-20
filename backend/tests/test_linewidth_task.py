"""The line-width map as a cancellable task (issue #1011).

POST /v1/tasks/linewidth computes what POST /v1/spectral/linewidth computes, but
with no time limit and a Cancel: DELETE /v1/tasks/{id} touches the stop file the
fit's chunks poll (app/compute/abort.py).
"""
from __future__ import annotations

import asyncio
import base64
import os

import numpy as np
import pytest
from httpx import AsyncClient

from app.compute.abort import ComputationAborted
from tests.test_linewidth_gate import _disc_cube, _maps

@pytest.fixture(autouse=True)
def _fresh_heavy_semaphore(monkeypatch):
    """The heavy-task semaphore binds to the loop that first used it; each test has its own."""
    from app import dependencies

    monkeypatch.setattr(dependencies, "_HEAVY_SEM", None)


@pytest.fixture()
def disc_cube(tmp_path):
    path = tmp_path / "disc_task.fits"
    mask = _disc_cube(path)
    return str(path), mask


async def _open(client: AsyncClient, auth_headers: dict, path: str) -> tuple[str, dict]:
    resp = await client.post("/v1/datasets/open", json={"path": path}, headers=auth_headers)
    data = resp.json()
    assert data["valid"], data.get("error")
    return data["dataset_id"], {**auth_headers, "X-Visivo-Session": data["session_id"]}


async def _wait_task(client, task_id, headers, wanted=("completed", "failed", "cancelled")):
    body = {}
    for _ in range(800):
        body = (await client.get(f"/v1/tasks/{task_id}", headers=headers)).json()
        if body["status"] in wanted:
            return body
        await asyncio.sleep(0.025)
    raise AssertionError(f"task {task_id} still {body.get('status')}")


def _no_product_cache(monkeypatch) -> None:
    """Both routes compute for real: a cached answer would make them agree trivially."""
    from app.product_cache import PRODUCT_CACHE

    monkeypatch.setattr(PRODUCT_CACHE, "get", lambda key: None)
    monkeypatch.setattr(PRODUCT_CACHE, "put", lambda **kwargs: None)


async def test_task_result_matches_the_synchronous_route(client, auth_headers, disc_cube,
                                                         monkeypatch):
    path, mask = disc_cube
    _no_product_cache(monkeypatch)
    dataset_id, headers = await _open(client, auth_headers, path)
    body = {"dataset_id": dataset_id, "channel_start": 0, "channel_end": 79,
            "mask_enabled": False, "threshold_value": 0.0}

    created = await client.post("/v1/tasks/linewidth", json=body, headers=headers)
    assert created.status_code == 200, created.text
    task = await _wait_task(client, created.json()["task_id"], headers)
    assert task["status"] == "completed", task.get("error")
    assert task["operation"] == "linewidth"
    result = task["result"]
    assert result["valid"] is True

    sync = await client.post("/v1/spectral/linewidth/binary", json=body, headers=headers)
    assert sync.status_code == 200
    # The two frames of the binary route are the task's two maps, value for value.
    task_fwhm, task_ew = _maps(result)
    h, w = result["height"], result["width"]
    frames = np.frombuffer(sync.content, dtype=np.uint8)
    body_bytes = sync.content
    sync_f = np.frombuffer(body_bytes[12:12 + 4 * h * w], dtype="<f4").reshape(h, w)
    sync_e = np.frombuffer(body_bytes[24 + 4 * h * w:24 + 8 * h * w], dtype="<f4").reshape(h, w)
    assert frames.size == 24 + 8 * h * w
    np.testing.assert_array_equal(task_fwhm, sync_f)
    np.testing.assert_array_equal(task_ew, sync_e)
    # The provenance the client reads: units and the blank-pixel notes, as on the headers.
    assert result["fwhm_unit"] == sync.headers["X-Fwhm-Unit"] == "km/s"
    assert " | ".join(result["warnings"]) == sync.headers["X-Linewidth-Notes"]
    assert result["blanked"]["fwhm"]["below_snr"] > 0
    # The disc has a width; the noise outside it does not (the #998 gate).
    assert np.isfinite(task_fwhm[mask]).mean() > 0.9
    assert np.isfinite(task_fwhm[~mask]).mean() < 0.05


async def test_task_refuses_an_unknown_dataset(client, auth_headers):
    resp = await client.post("/v1/tasks/linewidth",
                             json={"dataset_id": "nope", "channel_start": 0, "channel_end": 3},
                             headers=auth_headers)
    assert resp.status_code in (404, 422)


async def test_cancelling_the_task_stops_every_chunk(client, auth_headers, disc_cube,
                                                     monkeypatch):
    """The chunks get the task's stop file; DELETE ends them all, and the task is cancelled
    without a result."""
    from app import dependencies
    from app.tasks import TASKS

    path, _ = disc_cube
    _no_product_cache(monkeypatch)
    dataset_id, headers = await _open(client, auth_headers, path)
    started, ended = [], []
    first_in = asyncio.Event()

    async def held(fn, *args):
        stop_file = args[-1]                       # the stop file is the worker's last argument
        assert stop_file and not os.path.exists(stop_file)
        started.append(stop_file)
        first_in.set()
        try:
            while not os.path.exists(stop_file):   # a worker polling between its fits
                await asyncio.sleep(0.005)
            raise ComputationAborted("Aborted by the client.")
        finally:
            ended.append(stop_file)

    monkeypatch.setattr(dependencies, "_run", held)
    created = await client.post(
        "/v1/tasks/linewidth",
        json={"dataset_id": dataset_id, "channel_start": 0, "channel_end": 79},
        headers=headers)
    task_id = created.json()["task_id"]
    await asyncio.wait_for(first_in.wait(), 5)
    await asyncio.sleep(0.05)                      # the other chunks reach their slots
    assert (await client.delete(f"/v1/tasks/{task_id}", headers=headers)).status_code == 200
    task = await _wait_task(client, task_id, headers, wanted=("cancelled",))
    assert task["status"] == "cancelled" and not task.get("result")
    for _ in range(200):                           # every chunk that began has ended
        if len(ended) == len(started):
            break
        await asyncio.sleep(0.01)
    assert started and len(ended) == len(started)
    assert len(set(started)) == 1, "one stop file for the whole task"
    # The stop file goes once the last chunk has ended, not before.
    for _ in range(200):
        if not os.path.exists(started[0]):
            break
        await asyncio.sleep(0.01)
    assert not os.path.exists(started[0])
    assert TASKS.peek(task_id).busy() is False


async def test_a_failing_chunk_stops_its_siblings_and_is_the_error_reported(
        client, auth_headers, disc_cube, monkeypatch):
    """A real error in one chunk touches the stop file for the others, the task reports
    that error (not an abort), and the stop file is gone once everything has ended."""
    from app import dependencies
    from app.tasks import TASKS

    path, _ = disc_cube
    _no_product_cache(monkeypatch)
    dataset_id, headers = await _open(client, auth_headers, path)
    stop_files, calls = [], []

    async def flaky(fn, *args):
        stop_file = args[-1]
        stop_files.append(stop_file)
        calls.append(1)
        if len(calls) == 1:
            await asyncio.sleep(0.05)
            raise ValueError("the fit blew up")
        while not os.path.exists(stop_file):       # the siblings wait for the stop
            await asyncio.sleep(0.005)
        raise ComputationAborted("Aborted by the client.")

    monkeypatch.setattr(dependencies, "_run", flaky)
    created = await client.post(
        "/v1/tasks/linewidth",
        json={"dataset_id": dataset_id, "channel_start": 0, "channel_end": 79},
        headers=headers)
    task_id = created.json()["task_id"]
    task = await _wait_task(client, task_id, headers)
    assert task["status"] == "failed"
    assert "the fit blew up" in task["error"]
    for _ in range(200):
        if not os.path.exists(stop_files[0]):
            break
        await asyncio.sleep(0.01)
    assert not os.path.exists(stop_files[0])
    assert TASKS.peek(task_id).busy() is False


async def test_a_finished_task_leaves_no_stop_file_and_spells_units_like_the_headers(
        client, auth_headers, disc_cube, monkeypatch):
    from app import dependencies

    path, _ = disc_cube
    _no_product_cache(monkeypatch)
    dataset_id, headers = await _open(client, auth_headers, path)
    seen = []
    real_run = dependencies._run

    async def spy(fn, *args):
        seen.append(args[-1])
        return await real_run(fn, *args)

    monkeypatch.setattr(dependencies, "_run", spy)
    created = await client.post(
        "/v1/tasks/linewidth",
        json={"dataset_id": dataset_id, "channel_start": 0, "channel_end": 79},
        headers=headers)
    task = await _wait_task(client, created.json()["task_id"], headers)
    assert task["status"] == "completed", task.get("error")
    assert seen and not os.path.exists(seen[0])
    from app.routers.spectral import _header_safe_unit
    assert task["result"]["fwhm_unit"] == _header_safe_unit(task["result"]["fwhm_unit"])


def test_worker_refuses_a_task_cancelled_before_it_began(disc_cube, tmp_path):
    from app.compute import worker_linewidth

    path, _ = disc_cube
    stop = tmp_path / "stop"
    stop.touch()
    with pytest.raises(ComputationAborted):
        worker_linewidth(path, 0, 79, False, 0.0, 5.0, None, None, None, False, str(stop))


def test_worker_stops_between_fits(disc_cube, tmp_path, monkeypatch):
    """The Gaussian fits poll the stop file: an abort lands within a few pixels, not at the end."""
    import scipy.optimize

    from app.compute import spectral, worker_linewidth

    path, _ = disc_cube
    stop = tmp_path / "stop"
    real = scipy.optimize.curve_fit
    calls = []
    armed = [True]

    def counting(*args, **kwargs):
        calls.append(1)
        if armed[0] and len(calls) == 3:
            stop.touch()               # the client cancels while the third pixel is fitted
        return real(*args, **kwargs)

    monkeypatch.setattr(scipy.optimize, "curve_fit", counting)
    monkeypatch.setattr(spectral, "_LINEWIDTH_ABORT_EVERY", 2)
    with pytest.raises(ComputationAborted):
        worker_linewidth(path, 0, 79, False, 0.0, 5.0, None, None, None, False, str(stop))
    assert 3 <= len(calls) <= 5, "stopped within one look of the abort, not after every pixel"
    # Without a stop file the same run completes.
    stop.unlink()
    calls.clear()
    armed[0] = False
    out = worker_linewidth(path, 0, 79, False, 0.0, 5.0, None, None, None, False, str(stop))
    assert len(calls) > 50 and out["width"] == 40
