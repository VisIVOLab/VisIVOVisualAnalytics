"""The shrinking-sphere centre on a large table reads it twice, not once a step
(issue #641): same centre as the exact steps (``sample_rows=0``, the algorithm
as it was), a bounded number of passes, a progress note, and the real Trieste
snapshot when it is on the machine."""
from __future__ import annotations

import asyncio
import threading
import time
from pathlib import Path

import numpy as np
import pytest

from app import particle_profiles as pp
from app.particle_profiles import ProfileCancelled, shrinking_sphere_centre
from tests.test_particle_profiles import POS, _chunks, _nfw


def _counted(table, size):
    """A chunk factory that counts its calls (passes) and chunks read."""
    inner = _chunks(table, size)
    counts = {"passes": 0, "chunks": 0}

    def factory():
        counts["passes"] += 1
        for item in inner():
            counts["chunks"] += 1
            yield item
    return factory, counts


def _table(pos, rng=None):
    n = len(pos)
    mass = np.ones(n) if rng is None else rng.uniform(1.0, 2.0, n)
    return {"x": pos[:, 0], "y": pos[:, 1], "z": pos[:, 2], "mass": mass}


def _miss(found, true, box=None):
    delta = np.asarray(found) - np.asarray(true)
    if box:
        delta -= box * np.round(delta / box)
    return float(np.linalg.norm(delta))


def _haloes(kind, seed):
    """(table, periods, true centre) of the synthetic cases."""
    rng = np.random.default_rng(seed)
    if kind == "single":
        true = np.array([3.0, -2.0, 1.0])
        halo = _nfw(rng, 150_000) + true
        background = rng.uniform(-10, 10, (150_000, 3))
        return _table(np.vstack([halo, background]), rng), [None] * 3, true
    if kind == "two":
        big, small = np.array([2.0, 1.0, -1.0]), np.array([-4.0, 3.0, 2.0])
        pos = np.vstack([_nfw(rng, 150_000) + big, 0.3 * _nfw(rng, 40_000) + small,
                         rng.uniform(-10, 10, (80_000, 3))])
        return _table(pos, rng), [None] * 3, big
    box = 10.0                               # a halo on the face of a periodic box
    true = np.array([0.0, 5.0, 5.0])
    halo = _nfw(rng, 150_000) + true
    pos = np.mod(np.vstack([halo, rng.uniform(0, box, (150_000, 3))]), box)
    return _table(pos, rng), [box] * 3, true


@pytest.mark.parametrize("kind", ["single", "two", "periodic"])
def test_sampled_centre_equals_the_exact_steps(kind):
    table, periods, true = _haloes(kind, seed=7)
    box = periods[0]
    exact = shrinking_sphere_centre(_chunks(table, 50_000), POS, "mass", periods, sample_rows=0)
    sampled = shrinking_sphere_centre(_chunks(table, 50_000), POS, "mass", periods,
                                      sample_rows=20_000, memory_rows=60_000)
    assert sampled["sample_stride"] > 1
    # Both find the halo, and each other's centre to well inside the last sphere
    # (the sphere of 1000 particles: the answer's own noise).
    assert _miss(exact["centre"], true, box) <= 0.02
    assert _miss(sampled["centre"], true, box) <= 0.02
    assert _miss(sampled["centre"], exact["centre"], box) <= 0.5 * exact["radius"]
    assert sampled["n_min"] == exact["n_min"] and sampled["particles_inside"] >= 1000
    assert sampled["selected_particles"] == exact["selected_particles"] == len(table["x"])


def test_a_selection_that_fits_in_the_sample_is_exact():
    rng = np.random.default_rng(6)
    table = _table(_nfw(rng, 60_000) + 2.0, rng)
    exact = shrinking_sphere_centre(_chunks(table, 7_777), POS, "mass", [None] * 3, sample_rows=0)
    kept = shrinking_sphere_centre(_chunks(table, 7_777), POS, "mass", [None] * 3)
    assert "sample_stride" not in kept and kept["out_of_core_passes"] == 1
    assert kept["steps"] == exact["steps"]
    assert kept["particles_inside"] == exact["particles_inside"]
    np.testing.assert_allclose(kept["centre"], exact["centre"], atol=1e-9)


def test_the_passes_over_the_table_are_bounded():
    table, periods, _ = _haloes("single", seed=8)
    factory, counts = _counted(table, 25_000)
    found = shrinking_sphere_centre(factory, POS, "mass", periods, sample_rows=20_000,
                                    memory_rows=60_000)
    n_chunks = -(-len(table["x"]) // 25_000)
    assert counts["passes"] == 2 and counts["chunks"] == 2 * n_chunks
    assert found["out_of_core_passes"] == 2
    # The steps it replaces read the table once each.
    factory, counts_exact = _counted(table, 25_000)
    exact = shrinking_sphere_centre(factory, POS, "mass", periods, sample_rows=0,
                                    memory_rows=60_000)
    assert counts_exact["passes"] >= 10 > counts["passes"]
    assert exact["steps"] >= 10


def test_a_sphere_too_big_for_memory_still_ends_with_the_exact_answer():
    table, periods, _ = _haloes("single", seed=9)
    reference = shrinking_sphere_centre(_chunks(table, 50_000), POS, "mass", periods,
                                        sample_rows=20_000, memory_rows=60_000)
    factory, counts = _counted(table, 50_000)
    small_memory = shrinking_sphere_centre(factory, POS, "mass", periods, sample_rows=20_000,
                                           memory_rows=1_000)
    assert counts["passes"] > 2                      # the exact steps read the table
    assert _miss(small_memory["centre"], reference["centre"]) <= 0.5 * reference["radius"]


def test_a_nearly_empty_start_sphere_is_left_to_the_exact_steps():
    table, periods, true = _haloes("single", seed=10)
    with pytest.raises(ValueError, match="start sphere"):
        shrinking_sphere_centre(_chunks(table, 50_000), POS, "mass", periods,
                                start=(9.0, 9.0, 9.0), initial_radius=0.0001, sample_rows=20_000)
    found = shrinking_sphere_centre(_chunks(table, 50_000), POS, "mass", periods,
                                    start=tuple(true + 0.3), initial_radius=1.5,
                                    sample_rows=20_000, memory_rows=60_000)
    assert _miss(found["centre"], true) <= 0.03


def test_the_sample_is_random_bounded_and_repeatable():
    rows = np.arange(37_000, dtype=np.float64)

    def sampled(cap):
        sample = pp._Sample(cap=cap)
        for start in range(0, len(rows), 3_001):
            part = rows[start:start + 3_001]
            sample.add(np.column_stack([part, part, part]), part)
        return sample

    sample = sampled(1_000)
    _, weight = sample.arrays()
    assert len(weight) <= 1_000 and sample.seen == 37_000 and sample.stride >= 32
    assert sample.stride & (sample.stride - 1) == 0           # a power of 2
    np.testing.assert_array_equal(weight, sampled(1_000).arrays()[1])   # repeatable
    # Uniform over the rows, whatever their parity or order.
    assert abs(weight.mean() - 18_500) < 5 * 37_000 / np.sqrt(12 * len(weight))
    assert abs(np.mean(weight % 2) - 0.5) < 5 * 0.5 / np.sqrt(len(weight))
    assert abs(len(weight) * sample.stride / 37_000 - 1.0) < 0.2
    whole = sampled(40_000)
    assert whole.stride == 1 and len(whole.arrays()[1]) == 37_000


def _two_clusters(n=8_000, seed=3):
    """Codex's case: two clusters on alternating rows, the heavy one at x = +10
    (mass 10 against 1), the light one at x = -10."""
    rng = np.random.default_rng(seed)
    pos = rng.normal(0.0, 1.0, (n, 3))
    pos[::2, 0] -= 10.0
    pos[1::2, 0] += 10.0
    mass = np.where(np.arange(n) % 2 == 0, 1.0, 10.0)
    return {"x": pos[:, 0], "y": pos[:, 1], "z": pos[:, 2], "mass": mass}


SMALL = dict(memory_rows=2_000, sample_rows=1_000, min_particles=100)


def test_alternating_rows_do_not_hide_the_dominant_halo():
    table = _two_clusters()
    exact = shrinking_sphere_centre(_chunks(table, 1_000), POS, "mass", [None] * 3,
                                    memory_rows=2_000, sample_rows=0, min_particles=100)
    sampled = shrinking_sphere_centre(_chunks(table, 1_000), POS, "mass", [None] * 3, **SMALL)
    assert exact["centre"][0] == pytest.approx(10.0, abs=0.3)
    assert sampled["centre"][0] == pytest.approx(10.0, abs=0.3)
    assert sampled["sample_stride"] > 1 and "sample_rejected" not in sampled
    assert _miss(sampled["centre"], exact["centre"]) <= 0.5 * exact["radius"] + 0.05


@pytest.mark.parametrize("period", [3, 16, 64])
def test_a_halo_on_every_period_th_row_is_found(period):
    rng = np.random.default_rng(period)
    n = 12_000
    pos = rng.uniform(-10.0, 10.0, (n, 3))
    row = np.arange(n)
    pos[row % period == 1] = rng.normal(0.0, 0.3, ((row % period == 1).sum(), 3)) + 4.0
    table = {"x": pos[:, 0], "y": pos[:, 1], "z": pos[:, 2], "mass": np.ones(n)}
    found = shrinking_sphere_centre(_chunks(table, 1_500), POS, "mass", [None] * 3,
                                    memory_rows=2_400, sample_rows=1_000, min_particles=100)
    assert np.linalg.norm(np.asarray(found["centre"]) - 4.0) <= 0.2


def test_a_halo_in_one_block_of_the_file_is_found():
    rng = np.random.default_rng(12)
    n = 12_000
    pos = rng.uniform(-10.0, 10.0, (n, 3))
    pos[3_000:3_600] = rng.normal(0.0, 0.3, (600, 3)) - 5.0       # written as one block
    table = {"x": pos[:, 0], "y": pos[:, 1], "z": pos[:, 2], "mass": np.ones(n)}
    found = shrinking_sphere_centre(_chunks(table, 1_500), POS, "mass", [None] * 3,
                                    memory_rows=2_400, sample_rows=1_000, min_particles=100)
    assert np.linalg.norm(np.asarray(found["centre"]) + 5.0) <= 0.2


class _StrideSample(pp._Sample):
    """The first sample of this change: every stride-th row, in row order."""

    def add(self, pos, weight):
        n = len(weight)
        pick = np.arange((-self.seen) % self.stride, n, self.stride)
        self.seen += n
        if pick.size:
            self._pos.append(pos[pick])
            self._weight.append(weight[pick])
            self.count += pick.size
        while self.count > self.cap:
            pos_all, weight_all = self.arrays()
            self._pos, self._weight = [pos_all[::2].copy()], [weight_all[::2].copy()]
            self.count, self.stride = len(self._weight[0]), self.stride * 2


def test_a_sample_that_misses_the_heavy_rows_is_caught_and_the_steps_run_exact(monkeypatch):
    monkeypatch.setattr(pp, "_Sample", _StrideSample)
    table = _two_clusters()
    notes = []
    factory, counts = _counted(table, 1_000)
    found = shrinking_sphere_centre(factory, POS, "mass", [None] * 3, note=notes.append, **SMALL)
    assert found["sample_rejected"] and found["centre"][0] == pytest.approx(10.0, abs=0.3)
    assert counts["passes"] > 2 and any("once per step" in text for text in notes)


def test_a_first_sphere_that_contradicts_the_sample_is_caught(monkeypatch):
    # A sample whose weights are right in total but whose rows sit in the
    # wrong halo: the exact first sphere around its estimate holds far more
    # (or fewer) particles than predicted.
    table = _two_clusters()
    monkeypatch.setattr(pp, "_sample_inside", lambda *a, **k: 1)
    found = shrinking_sphere_centre(_chunks(table, 1_000), POS, "mass", [None] * 3, **SMALL)
    assert "differ" in found.get("sample_rejected", "")
    assert found["centre"][0] == pytest.approx(10.0, abs=0.3)


def test_the_search_can_be_cancelled_and_says_what_it_does():
    table, periods, _ = _haloes("single", seed=11)
    notes = []
    shrinking_sphere_centre(_chunks(table, 50_000), POS, "mass", periods, sample_rows=20_000,
                            memory_rows=60_000, note=notes.append)
    assert notes[0].startswith("Centre search by shrinking spheres")
    assert any("pass 2 of 2" in text for text in notes)
    stop = threading.Event()
    stop.set()
    with pytest.raises(ProfileCancelled):
        shrinking_sphere_centre(_chunks(table, 50_000), POS, "mass", periods, sample_rows=20_000,
                                stop=stop)


def test_the_time_left_is_told_from_the_fraction_read():
    clock = iter([100.0, 110.0])
    notes = []
    eta = pp._Eta(notes.append, every=0.0, clock=lambda: next(clock))   # started at 100
    eta.update(0, 0.25)                             # 10 s for a quarter: 30 s + a pass of 40 s
    assert notes == ["Centre search, pass 1 of 2: 25 % read, about 70 s left"]
    assert pp._duration(400) == "7 min" and pp._duration(45) == "45 s"


# ── The real run ─────────────────────────────────────────────────────────────

REAL = Path("/Users/fvitello/Downloads/DemoData/Gadget/snap_148_adamiano")
GROUP_0 = np.array([2752.19, -6803.44, 2868.28])      # FoF group 0, comoving kpc/h
#: The exact steps (sample_rows=0, the algorithm as it was) on all 44.8 M gas
#: particles: 184 passes, 848 s with the files cached; the sampled search's 2
#: passes land within 0.03 kpc/h. It is the gas density peak of the halo, 179
#: kpc/h from the FoF centre, not the FoF centre.
EXACT_GAS_PEAK = np.array([2621.916, -6841.634, 2751.592])


@pytest.mark.skipif(not (REAL / "snap_148.0").is_file(),
                    reason="the Trieste snap_148 run is not on this machine")
@pytest.mark.asyncio
async def test_shrinking_sphere_on_the_44_million_gas_particles_of_the_trieste_run(
        client, auth_headers):
    from app import gadget_snapshot as gs
    opened = (await client.post("/v1/catalogue/open", json={
        "path": f"{REAL / 'snap_148.0'}{gs.REF_SEP}0", "format": "csv"},
        headers=auth_headers)).json()
    assert opened["valid"], opened
    request = {"dataset_id": opened["dataset_id"], "columns": [], "bins": 16,
               "centre": {"mode": "shrinking_sphere"}}
    started = time.monotonic()
    created = (await client.post("/v1/tasks/catalogue_profile", json=request,
                                 headers=auth_headers)).json()
    messages = set()
    while True:
        status = (await client.get(f"/v1/tasks/{created['task_id']}",
                                   headers=auth_headers)).json()
        messages.add(status["message"])
        if status["status"] not in ("pending", "running"):
            break
        await asyncio.sleep(1.0)
    elapsed = time.monotonic() - started
    out = status["result"]
    assert out["valid"], out["error"]
    found = out["centre"]
    print(f"real run: {elapsed:.0f} s, {found['out_of_core_passes']} passes, "
          f"{found['selected_particles']} particles, centre {found['centre']}, "
          f"sample 1 in {found.get('sample_stride')}")
    assert found["selected_particles"] > 40_000_000
    assert found["out_of_core_passes"] <= 3
    assert any(m.startswith("Centre search") for m in messages)
    # The exact steps' answer (the gas peak, in group 0's halo), to a few kpc/h.
    assert _miss(found["centre"], EXACT_GAS_PEAK, box=1e6) <= 1.0
    assert _miss(found["centre"], GROUP_0, box=1e6) <= 300.0
    assert elapsed < 300.0
