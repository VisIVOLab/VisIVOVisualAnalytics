"""Progress and cancellation of a synchronous route (issue #723)."""
from __future__ import annotations

import numpy as np
import pytest

from app import work_scope
from app.compute.abort import ComputationAborted
from app.tasks import TASKS

ID = "task_0123456789abcdef"


@pytest.fixture(autouse=True)
def _unthrottled(monkeypatch):
    monkeypatch.setattr(work_scope, "_MIN_INTERVAL_S", 0.0)


def _forget(task_id=ID):
    TASKS.forget(task_id)


def test_a_client_chosen_id_is_followed_through_the_task_registry():
    _forget()
    seen = {}
    with work_scope.tracked("particle_light", "tok", ID):
        record = TASKS.peek(ID)
        assert record.status == "running" and record.owner_token == "tok"
        with work_scope.stage("Reading positions", 0.0, 0.5):
            work_scope.part(50, 100, "rows")
            seen["mid"] = (TASKS.peek(ID).progress, TASKS.peek(ID).message)
    assert seen["mid"][0] == pytest.approx(0.25)
    assert seen["mid"][1] == "Reading positions: 50 of 100 rows"
    assert TASKS.peek(ID).status == "completed"
    _forget()


def test_nested_stages_fill_their_part_of_the_enclosing_one():
    _forget()
    with work_scope.tracked("particle_light", None, ID):
        with work_scope.stage("Outer", 0.5, 1.0):
            with work_scope.stage(None, 0.0, 0.5):
                work_scope.part(1, 1, "rows")
                # The whole of the first half of the second half: 0.75.
                assert TASKS.peek(ID).progress == pytest.approx(0.75)
    _forget()


def test_a_bad_or_taken_id_runs_untracked():
    for value in (None, "", "task_xyz", "../etc", "TASK_0123456789ABCDEF"):
        with work_scope.tracked("op", None, value):
            work_scope.part(1, 2)          # no scope: nothing happens, nothing raises
    TASKS.adopt(ID, "other", "someone")
    with work_scope.tracked("op", "tok", ID):
        work_scope.part(1, 2)
    assert TASKS.peek(ID).operation == "other"
    assert TASKS.peek(ID).status == "running"   # not written into
    _forget()


def test_a_cancellation_stops_the_work_at_its_next_step():
    _forget()
    with pytest.raises(ComputationAborted):
        with work_scope.tracked("particle_light", "tok", ID):
            work_scope.part(1, 10, "rows")
            assert TASKS.cancel(ID)
            work_scope.part(2, 10, "rows")
    assert TASKS.peek(ID).status == "cancelled"
    _forget()


def test_a_failure_is_recorded():
    _forget()
    with pytest.raises(ValueError):
        with work_scope.tracked("particle_light", None, ID):
            raise ValueError("no particle")
    assert TASKS.peek(ID).status == "failed" and TASKS.peek(ID).error == "no particle"
    _forget()


def test_a_cancellation_after_the_last_checkpoint_is_still_a_cancellation():
    _forget()
    with pytest.raises(ComputationAborted):
        with work_scope.tracked("particle_light", "tok", ID):
            work_scope.part(9, 10, "rows")
            assert TASKS.cancel(ID)       # no checkpoint follows: the work is done
    assert TASKS.peek(ID).status == "cancelled"   # not overwritten with "completed"
    _forget()


def test_a_cancelled_request_marks_the_task_cancelled_and_the_thread_stops(monkeypatch):
    import asyncio
    import threading
    _forget()
    started, release = threading.Event(), threading.Event()
    seen = []

    def work():
        started.set()
        release.wait(5)
        try:
            work_scope.part(1, 2)
            seen.append("continued")
        except ComputationAborted:
            seen.append("stopped")

    async def go():
        async def route():
            with work_scope.tracked("particle_light", "tok", ID):
                await asyncio.to_thread(work)
        task = asyncio.ensure_future(route())
        while not started.is_set():
            await asyncio.sleep(0.001)
        task.cancel()                 # the request is cancelled; the thread runs on
        with pytest.raises(asyncio.CancelledError):
            await task
        assert TASKS.peek(ID).status == "cancelled"
        release.set()
        for _ in range(500):
            if seen:
                break
            await asyncio.sleep(0.005)

    loop = asyncio.new_event_loop()
    try:
        loop.run_until_complete(go())
    finally:
        loop.close()
    assert seen == ["stopped"]
    _forget()


def test_a_request_that_waited_for_its_turn_checks_for_a_cancellation():
    _forget()
    with pytest.raises(ComputationAborted):
        with work_scope.tracked("particle_light", "tok", ID):
            TASKS.cancel(ID)              # while it was queued behind another
            work_scope.check()
    work_scope.check()                    # no scope: nothing
    _forget()


def test_the_neighbour_search_in_blocks_is_the_one_in_a_piece(monkeypatch):
    pytest.importorskip("scipy")
    pytest.importorskip("numba")
    from app import particle_raytrace as pr
    pts = np.random.default_rng(3).uniform(0, 10, (5000, 3))
    whole = pr.smoothing_lengths(pts, 16)
    monkeypatch.setattr(pr, "_QUERY_BLOCK", 700)
    _forget()
    with work_scope.tracked("particle_light", None, ID):
        blocks = pr.smoothing_lengths(pts, 16)
        assert TASKS.peek(ID).message.startswith("Finding neighbours")
    np.testing.assert_array_equal(whole, blocks)
    _forget()


def test_reading_positions_reports_the_rows_read(monkeypatch):
    from app import point_sample
    monkeypatch.setattr(point_sample, "_POS_CHUNK", 1000)
    n = 5000
    cols = {a: np.arange(n, dtype=float) for a in "XYZ"}
    _forget()
    with work_scope.tracked("particle_light", None, ID):
        with work_scope.stage("Reading positions", 0.0, 1.0):
            placed = point_sample.place_rows(cols, ("X", "Y", "Z"), np.arange(n))
            assert TASKS.peek(ID).message.startswith("Reading positions")
    assert len(placed.rows) == n
    _forget()
