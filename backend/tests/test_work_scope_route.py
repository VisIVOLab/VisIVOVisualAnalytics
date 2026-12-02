"""The ray-traced particles route, followed and cancelled while it works (issue #723).

A headless stand-in for a 224 M row snapshot on a cluster: the same route and the
same stages on a table small enough to run here, with the neighbour search cut into
small blocks so there is time to watch it and to stop it."""
from __future__ import annotations

import asyncio

import numpy as np
import pytest

pytest.importorskip("scipy")
pytest.importorskip("numba")

from fastapi import HTTPException  # noqa: E402

from app import particle_raytrace as pr  # noqa: E402
from app import point_sample, work_scope  # noqa: E402
from app.routers import particle_render as router  # noqa: E402
from app.tasks import TASKS  # noqa: E402

ID = "task_fedcba9876543210"


@pytest.fixture(autouse=True)
def _fresh(monkeypatch):
    monkeypatch.setattr(work_scope, "_MIN_INTERVAL_S", 0.0)
    monkeypatch.setattr(router, "_PREPARED", router.OrderedDict())
    TASKS.forget(ID)
    yield
    TASKS.forget(ID)


def _session(tmp_path, n=30_000):
    rng = np.random.default_rng(5)
    names = ["X", "Y", "Z"]
    np.stack([rng.uniform(0, 10, n) for _ in names]).astype("<f8").tofile(tmp_path / "p.bin")
    (tmp_path / "p.bin.head").write_text(
        f"double\n{len(names)}\n{n}\nlittle\n" + "\n".join(names) + "\n")

    class _S:
        datasets = {"d": {"kind": "catalogue", "format": "vbt",
                          "path": str(tmp_path / "p.bin.head")}}
    return _S()


async def _poll(stages, trigger=None, act=None):
    """What a client's once-a-second poll reads from the task record."""
    for _ in range(5000):
        record = TASKS.peek(ID)
        if record is not None:
            stage = record.message.split(":")[0]
            if stage and (not stages or stages[-1] != stage):
                stages.append(stage)
            if act is not None and trigger and record.message.startswith(trigger):
                act()
                return
            if record.status in ("completed", "failed", "cancelled"):
                return
        await asyncio.sleep(0.001)


def test_a_slow_preparation_can_be_followed_through_the_task_route(tmp_path, monkeypatch):
    monkeypatch.setattr(pr, "_QUERY_BLOCK", 2000)
    monkeypatch.setattr(point_sample, "_POS_CHUNK", 5000)
    stages: list[str] = []
    # The stages are recorded where the work reports them, not sampled from the
    # record: a poll can miss a stage that is over in a millisecond.
    pushed = work_scope._Scope.push

    def recording(self, progress, message, force=False):
        stage = (message or "").split(":")[0]
        if stage and (not stages or stages[-1] != stage):
            stages.append(stage)
        return pushed(self, progress, message, force)
    monkeypatch.setattr(work_scope._Scope, "push", recording)

    async def go():
        return await router.particle_render_particles(
            router.ParticleDataRequest(dataset_id="d"), token="tok",
            session=_session(tmp_path), task_id=ID)

    loop = asyncio.new_event_loop()
    try:
        reply = loop.run_until_complete(go())
    finally:
        loop.close()
    assert reply.status_code == 200
    # The stages a user reads on the wait, in order.
    assert "Reading positions" in stages and "Finding neighbours" in stages
    assert stages.index("Reading positions") < stages.index("Finding neighbours")
    assert TASKS.peek(ID).status == "completed"


def test_cancelling_stops_the_preparation_and_answers_nobody(tmp_path, monkeypatch):
    monkeypatch.setattr(pr, "_QUERY_BLOCK", 500)
    queries = {"n": 0}
    original = work_scope.part

    def counting(done, total, what=""):
        if what == "particles":      # one per block of the neighbour search
            queries["n"] += 1
        return original(done, total, what)
    monkeypatch.setattr(work_scope, "part", counting)

    async def go():
        poll = asyncio.ensure_future(
            _poll([], "Finding neighbours", lambda: TASKS.cancel(ID)))
        try:
            await router.particle_render_particles(
                router.ParticleDataRequest(dataset_id="d"), token="tok",
                session=_session(tmp_path), task_id=ID)
        finally:
            await poll

    loop = asyncio.new_event_loop()
    try:
        with pytest.raises(HTTPException) as caught:
            loop.run_until_complete(go())
    finally:
        loop.close()
    assert caught.value.status_code == 409
    assert TASKS.peek(ID).status == "cancelled"
    # 30,000 particles in blocks of 500 is 60 queries: it stopped long before the end.
    assert queries["n"] < 30


def test_without_an_id_the_route_runs_as_before(tmp_path):
    async def go():
        return await router.particle_render_particles(
            router.ParticleDataRequest(dataset_id="d"), token="tok",
            session=_session(tmp_path), task_id=None)

    loop = asyncio.new_event_loop()
    try:
        reply = loop.run_until_complete(go())
    finally:
        loop.close()
    assert reply.status_code == 200
    assert TASKS.peek(ID) is None
