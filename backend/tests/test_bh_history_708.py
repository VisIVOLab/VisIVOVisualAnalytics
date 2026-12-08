"""Black-hole histories from the ``blackhole_details`` logs (issue #708).

The logs are made here: task files with the layout of a Gadget-3 run's
BHGROWTH, DYNFRIC, BHSEED and SWALLOW lines and values of our own (a few black
holes over 40 steps, one of them swallowed by another, one that changes task).
Nothing of a real run is kept in the repository.

``VISIVO_BH_DETAILS_SAMPLE`` points at the first lines of one task file of a
real run; the last test reads every black hole of it with the reader and with
a numpy reading of the reference code's columns written here, and compares
them. It is skipped when the variable is not set."""
from __future__ import annotations

import asyncio
import json
import os
import re
import time
from pathlib import Path

import numpy as np
import pytest

from app import bh_details as bd

SAMPLE_ENV = "VISIVO_BH_DETAILS_SAMPLE"
STEPS = 40
T0, DT_A = 0.100, 0.001          # time (scale factor) of step k: T0 + k DT_A
DT = 1.0e-4                      # the step the line prints, code time


@pytest.fixture(autouse=True)
def _cache(monkeypatch, tmp_path):
    monkeypatch.setenv("VISIVO_BH_CACHE_DIR", str(tmp_path / "cache"))


def growth(bh, k, x, mbh, mdot, edd, *, mnow=None, t=None, dt=DT, y=0.0, z=0.0, eps=0.1,
           cold=None, hot=None) -> str:
    """One BHGROWTH line in the layout of the logs."""
    t = T0 + DT_A * k if t is None else t
    mnow = mbh + mdot * dt if mnow is None else mnow
    cold = cold or (mdot, 0.5, 150.0, 40.0)
    hot = hot or (0.0, 0.0, 0.0, 200.0)
    return (f"BHGROWTH: idBH={bh} ({x:.7f} {y:.7f} {z:.7f}) time={t:g} mbh={mbh:g} "
            f"( rho=0.0004 (cold:  mdot={cold[0]:g} rho={cold[1]:g} csnd={cold[2]:g} "
            f"bhvel={cold[3]:g}  hot:  mdot={hot[0]:g} rho={hot[1]:g} csnd={hot[2]:g} "
            f"bhvel={hot[3]:g} ) MdotEdd={edd:g} EpsTotFeed=0.01 EpsTot={eps:g} dt={dt:g} "
            f"mdot={mdot:g} Mnow={mnow:g}\n")


def noise(k, bh) -> str:
    """The other tagged lines of the files."""
    t = T0 + DT_A * k
    return (f"DYNFRIC:At time : {t:g}  on ID: {bh} Particles found: 41 Smoothing Length : 4.05 "
            f"Dynamical friction : (5.8 -8.1 -6.3) GravAccel (8.1 6.8 5.4)  \n"
            f"VERBOSE_DYNFRIC: At time : {t:g}  on ID: {bh} Star particles found: 40 DM "
            f"particles found: 1 , DF from stars: (3.3 1.7 5.9), DF from DM: (1.8 -10.2 -12.4) \n")


def evolve(m0, mdot, edd, k_end, x0, extra=None):
    """Rows [step, x, mbh, mdot, MdotEdd, Mnow] of a black hole that accretes at a
    constant rate: each step starts at the last one's Mnow, plus what it swallowed."""
    rows, m = [], m0
    for k in range(k_end):
        m += (extra or {}).get(k, 0.0)
        mnow = m + mdot * DT
        rows.append([k, x0 + 0.1 * k, m, mdot, edd, mnow])
        m = mnow
    return rows


def histories(fraction=1.0):
    """id -> rows. 102 is swallowed by 101 at step 26 and 107 by 103 at step 35; 103 also
    swallows gas at step 10; 104 stops at step 30 and nothing takes its mass."""
    h102 = evolve(2.0e-4, 1e-5, 2e-4, 25, 500000.5)
    h107 = evolve(1.5e-4, 8e-6, 1.5e-4, 35, 520000.4)
    return {101: evolve(1.0e-3, 2e-5, 1e-3, STEPS, 500000.0, {26: fraction * h102[-1][5]}),
            102: h102,
            103: evolve(5.0e-4, 3e-5, 5e-4, STEPS, 520000.0, {10: 2e-6, 35: fraction * h107[-1][5]}),
            107: h107,
            104: evolve(3.0e-4, 1e-5, 3e-4, 31, 480000.0)}


def write_run(folder: Path, refused: bool = True, swallow_line: str | None = None,
              fraction: float = 1.0) -> Path:
    """Three task files: 101 is on task 0 until step 25 and on task 1 from 26 on, 102 and 104
    on task 0, 103 and 107 on task 2."""
    folder.mkdir(parents=True, exist_ok=True)
    h = histories(fraction)
    where = {102: 0, 104: 0, 103: 2, 107: 2}
    texts = {0: [], 1: [], 2: []}
    for bh, rows in h.items():
        for k, x, mbh, mdot, edd, mnow in rows:
            task = (0 if k <= 25 else 1) if bh == 101 else where[bh]
            texts[task].append((k, bh, growth(bh, k, x, mbh, mdot, edd, mnow=mnow) + noise(k, bh)))
    for task, items in texts.items():
        items.sort(key=lambda it: (it[0], it[1]))
        body = "".join(text for _, _, text in items)
        if task == 0:
            body += ("BHSEED: At time: 0.1 Seeding BH in group at (5.000e+05,0.000e+00,"
                     "0.000e+00) DONE, f_star=1.9e-01 (need 5.0e-02) and f_gas=2.8e+00\n")
            if refused:
                body += ("SWALLOW: ThisTask=0, time=0.1245: id=101 would like to swallow 104, "
                         "but vrel=146.2 csnd=183.5 rrel=6.68 soft=0.25 brel=356396\n")
            if swallow_line:
                body += swallow_line + "\n"
        (folder / f"blackhole_details_{task}.txt").write_text(body)
    return folder


def listing_of(index, **kw):
    units = bd.resolve_units(None, hubble=0.7, omega0=0.3, omega_lambda=0.7, t_max=0.2)
    return bd.listing(index, units, **kw), units


# ── Grouping and units ───────────────────────────────────────────────────────

def test_black_holes_are_grouped_across_the_task_files(tmp_path):
    folder = write_run(tmp_path / "blackhole_details")
    index = bd.build_index(folder, workers=1)
    out, _ = listing_of(index)
    rows = {r["id"]: r for r in out["rows"]}
    assert set(rows) == {101, 102, 103, 104, 107}
    assert rows[101]["entries"] == STEPS and rows[103]["entries"] == STEPS
    assert rows[102]["entries"] == 25 and rows[104]["entries"] == 31 and rows[107]["entries"] == 35
    assert index.totals()["files"] == 3 and index.totals()["growth_rows"] == 40 + 25 + 40 + 35 + 31
    # 101 lives on two tasks: two segments, one history in time order.
    assert index.bh_table()["segments"][index.bh_table()["id"] == 101][0] == 2
    rows101, repeated = index.rows(101)
    assert repeated == 0 and len(rows101) == STEPS and np.all(np.diff(rows101["time"]) > 0)
    # Sorted by final mass, the largest first.
    assert [r["id"] for r in out["rows"]][0] == 101
    assert out["time_range"] == pytest.approx([T0, T0 + DT_A * (STEPS - 1)])


def test_units_redshift_cosmic_time_masses_and_rates(tmp_path):
    from astropy.cosmology import FlatLambdaCDM
    index = bd.build_index(write_run(tmp_path / "bh"), workers=1)
    units = bd.resolve_units(None, hubble=0.7, omega0=0.3, omega_lambda=0.7, t_max=0.2)
    s = bd.series(index, units, [103], columns=("time", "redshift", "time_gyr", "mass", "mdot",
                                                "mdot_edd", "eddington", "mbh", "x"))
    one = s["series"][0]
    c = one["columns"]
    t = np.array(c["time"])
    assert np.allclose(c["redshift"], 1 / t - 1)
    ref = FlatLambdaCDM(H0=70, Om0=0.3).age(1 / t - 1).value
    assert np.allclose(c["time_gyr"], ref, rtol=2e-4)
    # Code mass is 1e10 Msun/h; rates are Msun/yr: 1e10 Msun / (kpc/h over km/s) in years.
    assert c["mass"][0] == pytest.approx(5.0e-4 * 1e10 / 0.7)
    assert c["mdot"][0] == pytest.approx(3e-5 * 1e10 / (3.085678e21 / 1e5 / 3.15576e7))
    assert units.mass_unit == "Msun" and units.describe()["rate_unit"] == "Msun/yr"
    # The Eddington ratio is the logs' own two rates.
    assert np.allclose(c["eddington"], 3e-5 / 5e-4)
    assert np.allclose(c["mdot"], np.array(c["mdot_edd"]) * c["eddington"][0])
    # The raw columns are those of the reference code, in length units.
    assert c["x"][0] == pytest.approx(520000.0 / 0.7)


def test_without_the_hubble_parameter_masses_stay_per_h(tmp_path):
    index = bd.build_index(write_run(tmp_path / "bh"), workers=1)
    units = bd.resolve_units(None, t_max=0.2)
    s = bd.series(index, units, [103], columns=("time", "redshift", "time_gyr", "mass"))
    assert units.mass_unit == "Msun/h" and s["units"]["mass_unit"] == "Msun/h"
    assert s["series"][0]["columns"]["mass"][0] == pytest.approx(5.0e-4 * 1e10)
    assert s["series"][0]["columns"]["time_gyr"] is None
    assert any("Hubble" in n for n in s["units"]["notes"])
    assert s["series"][0]["columns"]["redshift"][0] == pytest.approx(1 / T0 - 1)


def test_a_snapshot_of_the_run_gives_h_and_the_cosmology(tmp_path, monkeypatch):
    class Header:
        omega0, omega_lambda, hubble = 0.3, 0.7, 0.7

    class Opened:
        header = Header()
        units = __import__("app.gadget_snapshot", fromlist=["x"]).UnitSystem(comoving=True)

    monkeypatch.setattr("app.gadget_snapshot.open_snapshot", lambda path: Opened())
    units = bd.resolve_units("whatever", t_max=0.2)
    assert units.hubble == 0.7 and units.omega0 == 0.3 and units.comoving
    assert units.mass_unit == "Msun" and units.clock is not None


# ── Mergers ──────────────────────────────────────────────────────────────────

def test_a_stopped_id_is_matched_to_the_black_hole_that_jumped_by_its_mass(tmp_path):
    index = bd.build_index(write_run(tmp_path / "bh"), workers=1)
    found = {m["absorbed"]: m for m in index.mergers()}
    # 102 -> 101 across two task files; 107 -> 103 inside one; 104 left alone.
    assert set(found) == {102, 107}
    assert found[102]["absorber"] == 101 and found[107]["absorber"] == 103
    assert found[102]["source"].startswith("inferred")
    assert found[102]["mass_jump"] == pytest.approx(found[102]["absorbed_mass"], rel=1e-3)
    assert found[102]["separation"] < 5.0
    out, units = listing_of(index)
    rows = {r["id"]: r for r in out["rows"]}
    assert rows[102]["absorbed_by"]["id"] == 101 and rows[101]["absorbed_count"] == 1
    assert rows[104]["absorbed_by"] is None
    assert [m["absorbed_id"] for m in out["mergers"]] == [102, 107]
    assert out["mergers"][0]["absorbed_mass"] == pytest.approx(
        found[102]["absorbed_mass"] * units.mass_factor)
    # The gas swallowed by 103 at step 10 is no merger.
    assert all(m["absorber"] != 103 or m["absorbed"] == 107 for m in index.mergers())


def test_a_candidate_too_far_away_or_too_light_is_not_matched(tmp_path):
    index = bd.build_index(write_run(tmp_path / "bh"), workers=1)
    assert [m["absorbed"] for m in index.mergers(max_separation=0.01)] == []
    # Black holes that jump by half of what stopped are not what swallowed them.
    half = bd.build_index(write_run(tmp_path / "half", fraction=0.5), workers=1)
    assert half.mergers(mass_tolerance=0.2) == []
    assert {m["absorbed"] for m in half.mergers(mass_tolerance=0.6)} == {102, 107}
    # Nothing takes the mass of 104 whatever the tolerance says.
    assert 104 not in {m["absorbed"] for m in index.mergers(mass_tolerance=1.0)}


def test_refused_swallow_lines_are_counted_not_merged(tmp_path):
    index = bd.build_index(write_run(tmp_path / "bh", refused=True), workers=1)
    assert index.totals()["swallow_refused"] == 1 and index.totals()["swallow_completed"] == 0
    assert 104 not in {m["absorbed"] for m in index.mergers()}


def test_a_completed_swallow_line_is_a_recorded_merger(tmp_path):
    line = "SWALLOW: ThisTask=0, time=0.1305: id=103 swallows 104 with mass 3e-4"
    index = bd.build_index(write_run(tmp_path / "bh", swallow_line=line), workers=1)
    records = [m for m in index.mergers() if m["source"] == "swallow line"]
    assert [(m["absorber"], m["absorbed"]) for m in records] == [(103, 104)]
    assert index.totals()["swallow_completed"] == 1


def test_seeds_are_joined_to_a_black_hole_by_time_and_position(tmp_path):
    index = bd.build_index(write_run(tmp_path / "bh"), workers=1)
    assert index.totals()["seeds"] == 1
    # The seed is at (5e5, 0, 0) at time 0.1: 101 begins at (500000, 0, 0) at 0.1.
    match = index.seed_matches()
    assert 101 in match and match[101]["distance"] < 1.0 and match[101]["time"] == 0.1
    assert index.seed_matches(max_distance=-1.0) == {}


# ── Robustness: a run in progress, bad lines, parts ──────────────────────────

def test_a_last_line_without_its_newline_waits_for_the_next_look(tmp_path):
    folder = tmp_path / "bh"
    folder.mkdir()
    path = folder / "blackhole_details_0.txt"
    lines = [growth(1, k, 500000.0, 1e-3, 1e-5, 1e-3) for k in range(10)]
    cut = growth(1, 10, 500000.0, 1e-3, 1e-5, 1e-3)
    path.write_text("".join(lines) + cut[:60])            # the simulation is writing this one
    first = bd.build_index(folder, workers=1)
    assert first.totals()["growth_rows"] == 10 and first.totals()["growth_lines_unparsed"] == 0
    shards = list(first.manifest["shards"])
    # The line is finished and five more come: only the new bytes are read.
    with open(path, "a") as fh:
        fh.write(cut[60:])
        fh.writelines(growth(1, k, 500000.0, 1e-3, 1e-5, 1e-3) for k in range(11, 16))
    second = bd.build_index(folder, workers=1)
    assert second.totals()["growth_rows"] == 16
    assert second.manifest["shards"][:len(shards)] == shards and len(second.manifest["shards"]) == 2
    rows, _ = second.rows(1)
    assert len(rows) == 16 and np.all(np.diff(rows["time"]) > 0)
    assert second.stale() is False
    with open(path, "a") as fh:
        fh.write(growth(1, 16, 500000.0, 1e-3, 1e-5, 1e-3))
    assert second.stale() is True


def test_a_line_with_the_tag_and_the_wrong_layout_is_counted_not_guessed(tmp_path):
    folder = tmp_path / "bh"
    folder.mkdir()
    good = growth(1, 0, 500000.0, 1e-3, 1e-5, 1e-3)
    (folder / "blackhole_details_0.txt").write_text(
        good + "BHGROWTH: idBH=1 (1 2 3) time=0.1 mbh=oops\n"
        + good.replace("Mnow=", "Mnew=") + growth(1, 1, 500000.0, 1e-3, 1e-5, 1e-3)
        + "BHGROWTH: idBH=1 (1 2 3\n")
    index = bd.build_index(folder, workers=1)
    assert index.totals()["growth_rows"] == 2 and index.totals()["growth_lines_unparsed"] == 3


def test_nan_and_a_windows_line_ending_are_read(tmp_path):
    folder = tmp_path / "bh"
    folder.mkdir()
    a = growth(1, 0, 500000.0, 1e-3, 1e-5, 0.0)
    b = growth(1, 1, 500000.0, 1e-3, 1e-5, 1e-3).replace("csnd=150", "csnd=-nan")
    (folder / "bh.txt").write_bytes((a + b).replace("\n", "\r\n").encode())
    index = bd.build_index(folder / "bh.txt", workers=1)
    rows, _ = index.rows(1)
    assert len(rows) == 2 and np.isnan(rows["cold_csnd"][1])
    units = bd.resolve_units(None, t_max=0.2)
    ratio = bd.series(index, units, [1], columns=("eddington",))["series"][0]["columns"]["eddington"]
    assert ratio[0] is None and ratio[1] == pytest.approx(1e-5 / 1e-3)


def test_parts_of_a_file_read_alike_and_a_repeated_step_is_dropped(tmp_path, monkeypatch):
    folder = write_run(tmp_path / "bh")
    whole = bd.build_index(folder, workers=1)
    reference = {int(b): whole.rows(int(b))[0].copy() for b in whole.bh_table()["id"]}
    monkeypatch.setattr(bd, "RANGE_BYTES", 3000)
    monkeypatch.setattr(bd, "SHARD_ROWS", 17)
    bd.discard_index(folder)
    parts = bd.build_index(folder, workers=1)
    assert len(parts.manifest["shards"]) > len(whole.manifest["shards"])
    assert parts.totals()["growth_rows"] == whole.totals()["growth_rows"]
    for bh, rows in reference.items():
        assert np.array_equal(parts.rows(bh)[0], rows)
    # A run restarted from an earlier state logs a step twice.
    path = folder / "blackhole_details_2.txt"
    text = path.read_text()
    path.write_text(text + text.splitlines(keepends=True)[0] + "")
    again = bd.build_index(folder, workers=1)
    rows, repeated = again.rows(103)
    assert repeated == 1 and len(rows) == STEPS


def test_a_second_request_reads_nothing_and_a_rewritten_file_is_read_again(tmp_path):
    folder = write_run(tmp_path / "bh")
    first = bd.build_index(folder, workers=1)
    second = bd.build_index(folder, workers=1)
    assert second.manifest["shards"] == first.manifest["shards"]
    assert bd.load_index(folder) is not None
    # One task file replaced by another content: that file only is read again.
    (folder / "blackhole_details_2.txt").write_text(growth(103, 0, 520000.0, 5e-4, 3e-5, 5e-4))
    third = bd.build_index(folder, workers=1)
    assert third.totals()["growth_rows"] == 40 + 25 + 31 + 1
    assert len(third.rows(107)[0]) == 0 and len(third.rows(103)[0]) == 1
    # The shards of the file read again are gone, and no table of an earlier pass is left.
    assert (sorted(f.name for f in (third.root / "shards").iterdir())
            == sorted(n for n in third.manifest["shards"] if n))
    assert len(list(third.root.glob("segments.*.npy"))) == 1
    # Removing the index frees it.
    assert bd.discard_index(folder) and bd.load_index(folder) is None


def test_read_only_logs_open_and_the_cache_never_lands_beside_them(tmp_path):
    """The logs of a cluster run lie in another group's area, mounted read-only: the index is
    the backend's own (VISIVO_BH_CACHE_DIR / the Workspace Exports), never next to the data."""
    folder = write_run(tmp_path / "ro" / "blackhole_details")
    before = sorted(p.name for p in folder.iterdir())
    files = list(folder.iterdir())
    for f in files:
        f.chmod(0o444)
    folder.chmod(0o555)
    try:
        index = bd.build_index(folder, workers=1)
        again = bd.build_index(folder, workers=1)       # the second look writes nothing either
        assert len(index.bh_table()) == 5 and again.totals()["growth_rows"] == 171
        assert sorted(p.name for p in folder.iterdir()) == before
        assert not any(p.name.startswith(".") for p in folder.iterdir())
        assert folder.resolve() not in index.root.resolve().parents
        assert index.root.resolve().is_relative_to((tmp_path / "cache").resolve())
        assert bd.listing(index, bd.resolve_units(None, t_max=0.2))["black_holes"] == 5
    finally:
        folder.chmod(0o755)
        for f in files:
            f.chmod(0o644)


def test_the_cache_default_is_the_backends_workspace(monkeypatch, tmp_path):
    monkeypatch.delenv("VISIVO_BH_CACHE_DIR")
    monkeypatch.setenv("VISIVO_EXPORTS_DIR", str(tmp_path / "exports"))
    assert bd.cache_root() == tmp_path / "exports" / ".bh_histories"


def test_a_range_inside_the_unfinished_last_line_does_not_swallow_it(tmp_path, monkeypatch):
    folder = tmp_path / "bh"
    folder.mkdir()
    path = folder / "blackhole_details_0.txt"
    first = growth(1, 0, 500000.0, 1e-3, 1e-5, 1e-3)
    second = growth(2, 1, 500000.0, 1e-3, 1e-5, 1e-3)
    monkeypatch.setattr(bd, "RANGE_BYTES", len(first) + len(second) // 3)   # a part starts in line 2
    path.write_text(first + second[:-8])
    index = bd.build_index(folder, workers=1)
    assert index.totals()["growth_rows"] == 1
    with open(path, "a") as fh:
        fh.write(second[-8:])
    assert len(bd.build_index(folder, workers=1).rows(2)[0]) == 1


def test_a_failed_rebuild_leaves_the_earlier_index_readable(tmp_path, monkeypatch):
    folder = tmp_path / "bh"
    folder.mkdir()
    path = folder / "blackhole_details_0.txt"
    path.write_text(growth(1, 0, 500000.0, 1e-3, 1e-5, 1e-3))
    old = bd.build_index(folder, workers=1)
    path.write_text(growth(2, 0, 500000.0, 1e-3, 1e-5, 1e-3))      # rewritten: read again
    with monkeypatch.context() as broken:
        broken.setattr(bd, "_atomic_json", lambda *a, **k: (_ for _ in ()).throw(OSError("full")))
        with pytest.raises(OSError):
            bd.build_index(folder, workers=1)
    assert len(old.rows(1)[0]) == 1 and bd.load_index(folder).rows(1)[0].size == 1


def test_a_recorded_merger_uses_up_its_mass_jump(tmp_path):
    line = "SWALLOW: ThisTask=0, time=0.125: id=101 swallows 102 with mass 2e-4"
    folder = write_run(tmp_path / "bh", swallow_line=line)
    with open(folder / "blackhole_details_0.txt", "a") as fh:      # a lookalike of 102, near it
        for k, x, mbh, mdot, edd, mnow in histories()[102]:
            fh.write(growth(999, k, x, mbh, mdot, edd, mnow=mnow))
    found = bd.build_index(folder, workers=1).mergers()
    assert [(m["absorber"], m["absorbed"], m["source"]) for m in found if m["absorber"] == 101] == [
        (101, 102, "swallow line")]


def test_workers_read_the_same_as_one_process(tmp_path, monkeypatch):
    folder = write_run(tmp_path / "bh")
    monkeypatch.setattr(bd, "RANGE_BYTES", 5000)
    serial = bd.build_index(folder, workers=1)
    reference = {int(b): serial.rows(int(b))[0].copy() for b in serial.bh_table()["id"]}
    bd.discard_index(folder)
    seen = []
    parallel = bd.build_index(folder, workers=2, progress=lambda f, note: seen.append(f))
    assert seen and seen == sorted(seen) and seen[-1] < 1.0
    for bh, rows in reference.items():
        assert np.array_equal(parallel.rows(bh)[0], rows)
    assert parallel.totals()["growth_rows"] == serial.totals()["growth_rows"]


def test_a_stop_ends_the_pass_and_keeps_the_earlier_index(tmp_path):
    import threading
    folder = write_run(tmp_path / "bh")
    first = bd.build_index(folder, workers=1)
    gen = first.manifest["generation"]
    with open(folder / "blackhole_details_0.txt", "a") as fh:
        fh.write(growth(102, 25, 500003.0, 1e-3, 1e-5, 1e-3, t=0.2))
    stop = threading.Event()
    stop.set()
    with pytest.raises(bd.Cancelled):
        bd.build_index(folder, workers=1, stop=stop)
    assert bd.load_index(folder).manifest["generation"] == gen


def test_a_binned_history_keeps_the_mass_and_averages_the_rate(tmp_path):
    index = bd.build_index(write_run(tmp_path / "bh"), workers=1)
    units = bd.resolve_units(None, hubble=1.0, omega0=0.3, omega_lambda=0.7, t_max=0.2)
    full = bd.series(index, units, [103], columns=("time", "mass", "mdot"))["series"][0]
    binned = bd.series(index, units, [103], columns=("time", "mass", "mdot"),
                       max_points=10)["series"][0]
    assert full["points"] == STEPS and binned["points"] == 10 and binned["rows_per_point"] == 4
    assert binned["columns"]["time"][-1] == full["columns"]["time"][-1]
    assert binned["columns"]["mass"][-1] == full["columns"]["mass"][-1]
    assert np.mean(binned["columns"]["mdot"]) == pytest.approx(np.mean(full["columns"]["mdot"]),
                                                               rel=0.05)


def test_unknown_columns_and_sources_are_refused(tmp_path):
    index = bd.build_index(write_run(tmp_path / "bh"), workers=1)
    units = bd.resolve_units(None, t_max=0.2)
    with pytest.raises(ValueError, match="Unknown column"):
        bd.series(index, units, [101], columns=("mass", "nope"))
    with pytest.raises(ValueError, match="Unknown sort"):
        bd.listing(index, units, sort="nope")
    with pytest.raises(ValueError, match="holds no black-hole details"):
        (tmp_path / "empty").mkdir()
        bd.build_index(tmp_path / "empty", workers=1)
    assert bd.series(index, units, [999], columns=("mass",))["missing"] == [999]


def test_the_classifier_names_the_logs_and_the_folder_they_open_from(tmp_path):
    from app.classify import classify_path
    folder = write_run(tmp_path / "run" / "blackhole_details")
    one = classify_path(folder / "blackhole_details_0.txt")
    assert one["kind"] == "bh_details" and one["opener"] == "bh_history" and one["confident"]
    assert one["open_path"] == str(folder)           # the task files together
    assert classify_path(folder)["open_path"] == str(folder)
    lone = tmp_path / "lone.txt"
    lone.write_text(growth(1, 0, 500000.0, 1e-3, 1e-5, 1e-3))
    assert classify_path(lone)["opener"] == "bh_history" and classify_path(lone)["open_path"] == ""
    table = tmp_path / "table.csv"
    table.write_text("a,b\n1,2\n3,4\n")
    assert classify_path(table)["kind"] != "bh_details"
    assert classify_path(tmp_path / "run")["kind"] == "directory"


def test_the_logs_are_found_beside_a_snapshot(tmp_path):
    folder = write_run(tmp_path / "run" / "blackhole_details")
    snap = tmp_path / "run" / "output" / "snapdir_001"
    snap.mkdir(parents=True)
    (snap / "snap_001.0").write_bytes(b"x")
    assert bd.guess_logs(snap / "snap_001.0") == folder
    assert bd.guess_logs(snap) == folder
    assert bd.guess_logs(tmp_path / "elsewhere" / "snap_001") is None


# ── The routes ───────────────────────────────────────────────────────────────

@pytest.mark.asyncio
async def test_the_routes_index_list_and_give_series(client, auth_headers, tmp_path):
    folder = write_run(tmp_path / "blackhole_details")
    body = {"source": str(folder), "hubble": 0.7, "omega0": 0.3, "omega_lambda": 0.7}
    early = (await client.post("/v1/simulations/bh_history/list", json=body,
                               headers=auth_headers)).json()
    assert early["valid"] is False and early["needs_index"] is True
    created = (await client.post("/v1/tasks/bh_history", json=body, headers=auth_headers)).json()
    for _ in range(400):
        status = (await client.get(f"/v1/tasks/{created['task_id']}", headers=auth_headers)).json()
        if status["status"] != "running":
            break
        await asyncio.sleep(0.05)
    assert status["status"] == "completed" and status["operation"] == "bh_history"
    assert status["result"]["valid"] and status["result"]["black_holes"] == 5
    listed = (await client.post("/v1/simulations/bh_history/list",
                                json={**body, "limit": 2}, headers=auth_headers)).json()
    assert listed["valid"] and len(listed["rows"]) == 2 and listed["matching"] == 5
    assert listed["source"] == str(folder.resolve())
    # No folder and no snapshot to look beside: the route says what is missing.
    beside = (await client.post("/v1/simulations/bh_history/list",
                                json={"snapshot": "", "limit": 1}, headers=auth_headers)).json()
    assert beside["valid"] is False and "Say where" in beside["error"]
    assert listed["rows"][0]["id"] == 101 and listed["units"]["mass_unit"] == "Msun"
    series = (await client.post("/v1/simulations/bh_history/series",
                                json={**body, "ids": [101, 999], "columns": ["time", "mass"]},
                                headers=auth_headers)).json()
    assert series["valid"] and series["missing"] == [999]
    assert series["series"][0]["id"] == 101 and len(series["series"][0]["columns"]["mass"]) == STEPS
    bad = (await client.post("/v1/simulations/bh_history/series",
                             json={**body, "ids": [101], "columns": ["nope"]},
                             headers=auth_headers)).json()
    assert bad["valid"] is False and "Unknown column" in bad["error"]
    gone = (await client.post("/v1/simulations/bh_history/discard", json=body,
                              headers=auth_headers)).json()
    assert gone["valid"] and gone["discarded"] is True
    again = (await client.post("/v1/simulations/bh_history/list", json=body,
                               headers=auth_headers)).json()
    assert again["needs_index"] is True


@pytest.mark.asyncio
async def test_a_source_outside_the_data_roots_is_refused(client, auth_headers, monkeypatch):
    from app.routers import bh_history

    def refuse(raw):
        raise PermissionError("Path is outside the backend's allowed data roots.")
    monkeypatch.setattr(bh_history, "_normalize_path", refuse)
    out = (await client.post("/v1/simulations/bh_history/list", json={"source": "/etc"},
                             headers=auth_headers)).json()
    assert out["valid"] is False and "outside" in out["error"]


# ── The real sample against the reference code's columns ─────────────────────

def reference_columns(path: str) -> dict[int, np.ndarray]:
    """The 20 columns the simulation group's analysis code writes per black hole,
    from each BHGROWTH line, by splitting the line on its own punctuation (no
    pattern of the reader): x y z time mbh rho mdot_cold rho_cold csnd_cold
    bhvel_cold mdot_hot rho_hot csnd_hot bhvel_hot MdotEdd EpsTotFeed EpsTot dt mdot Mnow."""
    out: dict[int, list] = {}
    with open(path, "rb") as fh:
        for raw in fh:
            if not raw.startswith(b"BHGROWTH"):
                continue
            tokens = raw.decode().replace("(", " ").replace(")", " ").split()
            position = [float(t) for t in tokens[2:5]]
            pairs = [t.split("=", 1) for t in tokens if "=" in t]
            keys = [k for k, _ in pairs]
            assert keys == ["idBH", "time", "mbh", "rho", "mdot", "rho", "csnd", "bhvel", "mdot",
                            "rho", "csnd", "bhvel", "MdotEdd", "EpsTotFeed", "EpsTot", "dt",
                            "mdot", "Mnow"]
            values = [float(v) for _, v in pairs[1:]]
            out.setdefault(int(pairs[0][1]), []).append(position + values)
    return {k: np.array(v) for k, v in out.items()}


@pytest.mark.skipif(not os.environ.get(SAMPLE_ENV) or not Path(os.environ.get(SAMPLE_ENV, "")).is_file(),
                    reason=f"{SAMPLE_ENV} does not name a black-hole details file")
def test_the_reader_agrees_with_the_reference_columns_on_a_real_task_file():
    sample = os.environ[SAMPLE_ENV]
    reference = reference_columns(sample)
    index = bd.build_index(sample, workers=1)
    assert set(int(i) for i in index.bh_table()["id"]) == set(reference)
    assert index.totals()["growth_rows"] == sum(len(v) for v in reference.values())
    units = bd.resolve_units(None, hubble=1.0, comoving=True, t_max=1.0)
    for bh, ref in reference.items():
        rows, repeated = index.rows(bh)
        ref = ref[np.argsort(ref[:, 3], kind="stable")]
        if repeated:                     # the reference code keeps repeated steps
            continue
        assert len(rows) == len(ref)
        for column, name in enumerate(bd.COLUMNS):
            tol = 0 if rows[name].dtype == np.float64 else 1e-6
            assert np.allclose(rows[name], ref[:, column], rtol=tol, atol=0, equal_nan=True), \
                (bh, name)
        # The series' columns are those, in the units asked for (h = 1: Msun/h).
        s = bd.series(index, units, [bh], columns=("mass", "mdot", "eddington"))["series"][0]
        assert np.allclose(s["columns"]["mass"], ref[:, 4] * 1e10, rtol=1e-12)
    # The reference code's own rule for the order of columns 0-2 and 3 holds.
    assert bd.COLUMNS[:5] == ("x", "y", "z", "time", "mbh") and len(bd.COLUMNS) == 20


# ── Review fixes: memo, locks, race with a build, id range, workers ─────────

def test_the_mergers_are_worked_out_once_per_setting_and_handed_out_as_copies(tmp_path, monkeypatch):
    index = bd.build_index(write_run(tmp_path / "bh"), workers=1)
    calls = []
    real = bd.Index._infer_mergers
    monkeypatch.setattr(bd.Index, "_infer_mergers",
                        lambda self, *a: calls.append(a) or real(self, *a))
    first = index.mergers()
    first[0]["absorbed"] = -1                       # a caller's change stays its own
    first.clear()
    assert {m["absorbed"] for m in index.mergers()} == {102, 107}
    index.mergers()
    assert len(calls) == 0                          # the build saved the default setting's
    index.mergers(mass_tolerance=0.6)
    index.mergers(mass_tolerance=0.6)
    assert len(calls) == 1


def test_a_failed_open_of_the_lock_file_does_not_keep_the_thread_lock(tmp_path, monkeypatch):
    if bd.fcntl is None:
        pytest.skip("no flock on this platform")
    root = tmp_path / "root"
    root.mkdir()
    real_open = open

    def refuse(path, *a, **k):
        if str(path).endswith(".lock"):
            raise PermissionError("no")
        return real_open(path, *a, **k)
    with monkeypatch.context() as m:
        m.setattr("builtins.open", refuse)
        with pytest.raises(PermissionError):
            bd._locked(root).__enter__()
    with bd._locked(root):                          # would block for ever if it had leaked
        pass


def test_discarding_waits_for_a_build_that_holds_the_lock(tmp_path):
    import threading
    folder = write_run(tmp_path / "bh")
    bd.build_index(folder, workers=1)
    root = bd.cache_root() / bd._key(Path(folder))
    done = threading.Event()
    with bd._locked(root):
        thread = threading.Thread(target=lambda: (bd.discard_index(folder), done.set()))
        thread.start()
        assert not done.wait(0.3) and (root / "manifest.json").exists()  # the build still has it
    thread.join(5)
    assert done.is_set() and not (root / "manifest.json").exists()
    assert bd.load_index(folder) is None


def test_a_reader_that_lost_the_tables_to_a_publication_reads_the_new_generation(
        tmp_path, monkeypatch):
    folder = tmp_path / "bh"
    folder.mkdir()
    path = folder / "blackhole_details_0.txt"
    path.write_text(growth(1, 0, 500000.0, 1e-3, 1e-5, 1e-3))
    bd.build_index(folder, workers=1)
    root = bd.cache_root() / bd._key(Path(folder))
    stale = (root / "manifest.json").read_text()
    path.write_text(path.read_text() + growth(1, 1, 500000.0, 1e-3, 1e-5, 1e-3))
    bd.build_index(folder, workers=1)               # the old tables are gone now
    fresh = (root / "manifest.json").read_text()
    assert stale != fresh
    reads = iter([stale, fresh])
    real = Path.read_text
    monkeypatch.setattr(Path, "read_text", lambda self, *a, **k: (
        next(reads) if self.name == "manifest.json" else real(self, *a, **k)))
    state = bd._read_state(root)
    assert state is not None and state[0]["generation"] == json.loads(fresh)["generation"]


def test_the_loaded_index_follows_the_generation_not_the_file_time(tmp_path):
    folder = tmp_path / "bh"
    folder.mkdir()
    path = folder / "blackhole_details_0.txt"
    path.write_text(growth(1, 0, 500000.0, 1e-3, 1e-5, 1e-3))
    first = bd.build_index(folder, workers=1)
    assert bd.load_index(folder) is first
    path.write_text(path.read_text() + growth(1, 1, 500000.0, 1e-3, 1e-5, 1e-3))
    second = bd.build_index(folder, workers=1)
    assert second is not first and bd.load_index(folder) is second


def test_the_default_workers_are_capped_by_the_memory_left(monkeypatch):
    from app import node_status
    monkeypatch.delenv("VISIVO_BH_WORKERS", raising=False)
    monkeypatch.setattr(node_status, "available_memory_bytes", lambda: 3 * bd.WORKER_BYTES + 5)
    assert bd.default_workers() <= 3
    monkeypatch.setattr(node_status, "available_memory_bytes", lambda: 1)
    assert bd.default_workers() == 1
    monkeypatch.setattr(node_status, "available_memory_bytes", lambda: None)
    assert bd.default_workers() >= 1
    monkeypatch.setenv("VISIVO_BH_WORKERS", "7")    # an explicit choice is not second-guessed
    assert bd.default_workers() == 7


@pytest.mark.asyncio
@pytest.mark.parametrize("bad", [-1, 2 ** 64])
async def test_an_id_outside_unsigned_64_bit_is_a_422_not_a_500(client, auth_headers, tmp_path, bad):
    body = {"source": str(write_run(tmp_path / "blackhole_details")), "ids": [bad]}
    r = await client.post("/v1/simulations/bh_history/series", json=body, headers=auth_headers)
    assert r.status_code == 422


def test_a_discard_keeps_the_lock_file_and_never_reuses_a_generation(tmp_path):
    folder = tmp_path / "bh"
    folder.mkdir()
    path = folder / "blackhole_details_0.txt"
    path.write_text(growth(1, 0, 500000.0, 1e-3, 1e-5, 1e-3))
    old = bd.build_index(folder, workers=1)
    root = bd.cache_root() / bd._key(Path(folder))
    assert bd.discard_index(folder) is True
    assert (root / ".lock").exists()                # a waiter's lock stays the one in use
    assert not list(root.glob("*.npy")) and not (root / "shards").exists()
    path.write_text(growth(2, 0, 500000.0, 5e-3, 1e-5, 5e-3) * 3)
    new = bd.build_index(folder, workers=1)
    assert new.manifest["generation"] > old.manifest["generation"]
    # What an Index made before the discard names is not under the new one's file names.
    assert set(new.manifest["shards"]).isdisjoint(old.manifest["shards"])
    assert bd.discard_index(folder) is True and bd.discard_index(folder) is False


def test_a_reader_racing_a_discard_and_a_rebuild_does_not_mix_generations(tmp_path, monkeypatch):
    folder = tmp_path / "bh"
    folder.mkdir()
    path = folder / "blackhole_details_0.txt"
    path.write_text(growth(1, 0, 500000.0, 1e-3, 1e-5, 1e-3))
    old = bd.build_index(folder, workers=1)
    root = old.root
    manifest = root / "manifest.json"
    real = Path.read_text
    fired = []

    def race(self, *a, **k):
        text = real(self, *a, **k)
        if self == manifest and not fired:
            fired.append(1)                         # between the manifest and the tables
            bd.discard_index(folder)
            path.write_text("".join(growth(2, k_, 500000.0, 5e-3, 1e-5, 5e-3) for k_ in range(3)))
            bd.build_index(folder, workers=1)
        return text
    monkeypatch.setattr(Path, "read_text", race)
    state = bd._read_state(root)
    monkeypatch.undo()
    assert state is None or state[0]["generation"] > old.manifest["generation"]
    if state is not None:
        assert int(state[1]["segments"]["id"][0]) == 2


def test_a_discard_that_cannot_save_the_generation_deletes_nothing(tmp_path, monkeypatch):
    folder = write_run(tmp_path / "bh")
    index = bd.build_index(folder, workers=1)
    real = bd._atomic_json

    def refuse(path, value):
        if Path(path).name == ".generation":
            raise OSError("full")
        return real(path, value)
    monkeypatch.setattr(bd, "_atomic_json", refuse)
    with pytest.raises(OSError):
        bd.discard_index(folder)
    assert (index.root / "manifest.json").exists() and bd.load_index(folder) is not None


# ── Issue #729: an existing index opens from the client ──────────────────────

def _random_tables(rng, n_bh=300, n_ev=4000, n_sw=0):
    """Segments (half of the black holes stop early), mass jumps (half of them the mass of
    a stopped black hole, plus noise) and swallow lines, at random."""
    seg = np.empty(n_bh, bd.SEGMENT)
    seg["id"], seg["file"], seg["shard"], seg["start"], seg["count"] = np.arange(n_bh) + 10, 0, 0, 0, 5
    seg["t_first"] = rng.uniform(0.1, 0.3, n_bh)
    seg["t_last"] = np.where(rng.random(n_bh) < 0.5, 0.5, rng.uniform(0.3, 0.5, n_bh))
    seg["mbh_first"] = 10 ** rng.uniform(-4, -2, n_bh)
    seg["mnow_last"] = seg["mbh_max"] = seg["mbh_first"] * 2
    seg["step_last"] = 1e-3
    for a in "xyz":
        seg[a + "_first"], seg[a + "_last"] = rng.uniform(0, 100, (2, n_bh))
    ev = np.empty(n_ev, bd.EVENT)
    ev["id"], ev["file"] = rng.integers(10, 10 + n_bh, n_ev), 0
    ev["t_next"] = rng.uniform(0.1, 0.5, n_ev)
    ev["t_prev"] = ev["t_next"] - rng.uniform(0, 3e-3, n_ev)
    pick = rng.integers(0, n_bh, n_ev)
    ev["jump"] = np.where(rng.random(n_ev) < 0.5, seg["mnow_last"][pick] * rng.uniform(0.7, 1.3, n_ev),
                          10 ** rng.uniform(-9, -4, n_ev))
    ev["mnow_prev"] = 1.0
    for a in "xyz":
        ev[a] = rng.uniform(0, 100, n_ev)
    sw = np.empty(n_sw, bd.SWALLOW)
    sw["file"], sw["time"] = 0, rng.uniform(0.3, 0.5, n_sw)
    sw["absorbed"], sw["absorber"] = rng.integers(10, 10 + n_bh, (2, n_sw))
    tables = bd._empty_tables()
    tables["segments"], tables["events"], tables["swallows"] = np.sort(seg, order="id"), ev, sw
    return tables


def _reference_mergers(index, max_separation, mass_tolerance):
    """The inference as it was first written: every candidate against every mass jump."""
    table, events, swallows = index.bh_table(), index._all_events(), index.tables["swallows"]
    by_id = {int(i): k for k, i in enumerate(table["id"])}
    t_end = float(table["t_last"].max())
    step = np.nan_to_num(table["step_last"], nan=0.0)
    stopped = np.flatnonzero(table["t_last"] < t_end - bd.STOPPED_STEPS * step - 1e-12)
    known = {int(s["absorbed"]) for s in swallows}
    pairs = []
    for k in stopped:
        if int(table["id"][k]) in known:
            continue
        ta, ma = float(table["t_last"][k]), float(table["mnow_last"][k])
        slack = bd.STOPPED_STEPS * float(step[k])
        for j, e in enumerate(events):
            miss = abs(e["jump"] - ma) / ma
            if (e["id"] != table["id"][k] and miss <= mass_tolerance
                    and e["t_prev"] - slack <= ta <= e["t_next"] + slack):
                sep = float(np.sqrt((table["x_last"][k] - e["x"]) ** 2 + (table["y_last"][k] - e["y"]) ** 2
                                    + (table["z_last"][k] - e["z"]) ** 2))
                if sep <= max_separation:
                    pairs.append((float(miss), sep, int(k), j))
    used_events, used_bh, out = set(), set(), []
    for s in swallows:
        k = by_id.get(int(s["absorbed"]))
        slack = bd.STOPPED_STEPS * float(step[k]) if k is not None else 0.0
        used_events.update(int(j) for j in np.flatnonzero(
            (events["id"] == s["absorber"]) & (events["t_prev"] - slack <= s["time"])
            & (s["time"] <= events["t_next"] + slack)))
    for miss, sep, k, j in sorted(pairs):
        if k not in used_bh and j not in used_events:
            used_bh.add(k)
            used_events.add(j)
            out.append((int(table["id"][k]), int(events["id"][j])))
    return sorted(out)


@pytest.mark.parametrize("swallows", [0, 8])
def test_the_merger_search_by_mass_or_by_time_finds_what_the_full_scan_does(swallows):
    """A candidate looks at the steps around where it stopped or at the jumps of about its
    mass, whichever are fewer: the answer is the full scan's, not an approximation."""
    rng = np.random.default_rng(5)
    for _ in range(3):
        index = bd.Index(Path("."), Path("."), {}, _random_tables(rng, n_sw=swallows))
        inferred = sorted((m["absorbed"], m["absorber"]) for m in
                          index.mergers(max_separation=60.0, mass_tolerance=0.3)
                          if m["source"] != "swallow line")
        assert inferred == _reference_mergers(index, 60.0, 0.3) and inferred


def test_the_merger_search_does_not_copy_the_event_table_per_candidate(monkeypatch):
    """The first search copied the (strided) time column of every event at each candidate:
    minutes on a full run. The columns it searches are contiguous and made once."""
    index = bd.Index(Path("."), Path("."), {}, _random_tables(np.random.default_rng(1), n_ev=20000))
    contiguous = []
    real = np.searchsorted

    def spy(a, *args, **kw):
        contiguous.append(a.flags["C_CONTIGUOUS"])
        return real(a, *args, **kw)
    monkeypatch.setattr(np, "searchsorted", spy)
    index.mergers()
    assert contiguous and all(contiguous)


def test_a_look_at_unchanged_logs_says_the_index_is_up_to_date(tmp_path):
    """The bar of a client that opens an index that exists ends at once, with that said
    (it stayed at 0 % while nothing was reported)."""
    folder = write_run(tmp_path / "bh")
    bd.build_index(folder, workers=1)
    notes = []
    again = bd.build_index(folder, workers=1, progress=lambda f, note=None: notes.append((f, note)))
    assert again.totals()["files"] == 3
    assert notes == [(1.0, "The index of 3 files is up to date")]


def test_the_merger_search_bounds_do_not_lose_an_event_to_rounding():
    """0.126 - 3 * 0.008 rounds above 0.102, an event's end that the exact test accepts: the
    recorded swallow must still use up its jump, so the same jump is not inferred as another
    merger (found by review)."""
    tables = _random_tables(np.random.default_rng(1), n_bh=3, n_ev=1, n_sw=1)
    seg, ev = tables["segments"], tables["events"]
    seg["t_last"], seg["step_last"], seg["mnow_last"] = [0.102, 0.126, 0.5], [0.001, 0.008, 0.001], 1.0
    for a in "xyz":
        seg[a + "_last"], ev[a] = 0.0, 0.0
    ev["id"], ev["jump"], ev["t_prev"], ev["t_next"] = 12, 1.0, 0.101, 0.102
    tables["swallows"]["absorbed"], tables["swallows"]["absorber"] = 11, 12
    tables["swallows"]["time"] = 0.126
    index = bd.Index(Path("."), Path("."), {}, tables)
    inferred = [(m["absorbed"], m["absorber"]) for m in index.mergers() if m["source"] != "swallow line"]
    assert inferred == _reference_mergers(index, 50.0, 0.2)
    assert (10, 12) not in inferred   # the jump belongs to the recorded merger of 11


def test_a_folder_of_analysis_tables_is_not_listed_as_black_hole_logs(tmp_path):
    """The name says `bh_`, the content is no log: it stays a folder to walk into."""
    tables = tmp_path / "bh_analysis"
    tables.mkdir()
    (tables / "bh_catalogue.csv").write_text("id,mass\n1,2\n")
    assert bd.folder_kind(tables) is None
    logs = write_run(tmp_path / "bh_details")
    assert bd.folder_kind(logs) == "bh_details" and bd.folder_kind(tmp_path / "nowhere") is None


def test_the_cache_is_one_place_for_the_command_line_and_the_backend(tmp_path, monkeypatch):
    """An index built by ``python -m app.bh_details --workspace W`` is where a backend whose
    exports are W/exports (what the SLURM launcher sets) looks, with no further setting."""
    import subprocess
    import sys
    folder = write_run(tmp_path / "run" / "blackhole_details")
    workspace = tmp_path / "ws"
    env = {k: v for k, v in os.environ.items() if not k.startswith("VISIVO_")}
    env["VISIVO_TOKEN"] = "x"
    backend = Path(bd.__file__).resolve().parents[1]
    done = subprocess.run([sys.executable, "-m", "app.bh_details", str(folder), "--workspace",
                           str(workspace), "--workers", "1"], cwd=backend, env=env,
                          capture_output=True, text=True, timeout=120)
    assert done.returncode == 0, done.stderr[-500:]
    where = str(workspace / "exports" / ".bh_histories")
    assert where in done.stderr
    monkeypatch.delenv("VISIVO_BH_CACHE_DIR")
    monkeypatch.setenv("VISIVO_EXPORTS_DIR", str(workspace / "exports"))
    found = bd.load_index(folder)
    assert found is not None and found.totals()["growth_rows"] == 171
    # The launcher's variable alone (a login node) does the same.
    env["VISIVO_WORKSPACE"] = str(workspace)
    shown = subprocess.run([sys.executable, "-m", "app.bh_details", str(folder), "--workers", "1"],
                           cwd=backend, env=env, capture_output=True, text=True, timeout=120)
    assert where in shown.stderr


@pytest.mark.asyncio
async def test_an_existing_index_opens_by_folder_or_file_with_progress_to_the_end(
        client, auth_headers, tmp_path):
    """The client opens a log file as its folder (the classifier says so); the folder's index,
    made earlier by the command line, is listed at once and the bar ends at the listing."""
    from app.classify import classify_path
    from app.routers import bh_history
    from app.schemas import BhListRequest
    folder = write_run(tmp_path / "blackhole_details")
    bd.build_index(folder, workers=1)                 # "the CLI", same cache
    notes = []
    out = bh_history._run_index(BhListRequest(source=str(folder)),
                                lambda f, note=None: notes.append((f, note)), None)
    assert out.valid and out.black_holes == 5 and out.totals["files"] == 3
    fractions = [f for f, _ in notes]
    assert fractions == sorted(fractions) and fractions[-1] == 1.0
    assert any("matching the mergers" in (n or "") for _, n in notes)
    verdict = classify_path(folder / "blackhole_details_0.txt")
    assert verdict["open_path"] == str(folder)        # the file maps to the folder's index
    # The routes do the same for a file they are given: the folder's index, said in `source`.
    by_file = bh_history._run_list(BhListRequest(source=str(folder / "blackhole_details_2.txt")))
    assert by_file.valid and by_file.black_holes == 5 and by_file.source == str(folder.resolve())
    # A lone file (no sibling task file) stays its own source.
    lone = tmp_path / "lone" / "blackhole_details_0.txt"
    lone.parent.mkdir()
    lone.write_text(growth(1, 0, 5e5, 1e-3, 1e-5, 1e-3))
    only = bh_history._run_index(BhListRequest(source=str(lone), workers=1), None, None)
    assert only.valid and only.black_holes == 1 and only.source == str(lone.resolve())
    # The browser lists the folder as one dataset of its own, openable like a file.
    (tmp_path / "plain").mkdir()
    (tmp_path / "bh_notes").mkdir()                   # named alike, holds no task file
    listed = (await client.get("/v1/files/list", params={"path": str(tmp_path)},
                               headers=auth_headers)).json()
    kinds = {e["name"]: (e["type"], e["dataset"]) for e in listed["entries"]}
    assert kinds["blackhole_details"] == ("directory", "bh_details")
    assert kinds["plain"] == ("directory", "") and kinds["bh_notes"] == ("directory", "")


def test_the_mass_window_keeps_a_jump_the_exact_test_accepts_at_a_tolerance_near_one():
    """With tolerance just under 1 the accepted jumps reach down to almost 0: a relative
    allowance on the lower bound left a jump of 6e-17 out (found by review). The window is
    forced (the time window holds both events)."""
    tolerance = float(np.nextafter(1.0, 0.0))
    tables = _random_tables(np.random.default_rng(1), n_bh=2, n_ev=2)
    seg, ev = tables["segments"], tables["events"]
    seg["t_last"], seg["step_last"], seg["mnow_last"] = [0.305, 0.5], 0.001, 1.0
    for a in "xyz":
        seg[a + "_last"], ev[a] = 0.0, 0.0
    ev["id"], ev["jump"], ev["t_prev"], ev["t_next"] = 11, [6e-17, 10.0], 0.3, 0.31
    index = bd.Index(Path("."), Path("."), {}, tables)
    found = [(m["absorbed"], m["absorber"]) for m in index.mergers(mass_tolerance=tolerance)]
    assert found == _reference_mergers(index, 50.0, tolerance) == [(10, 11)]


def test_an_index_made_from_one_task_file_on_the_command_line_is_the_routes_folder_index(
        tmp_path, monkeypatch):
    """`python -m app.bh_details <a task file>` and the routes agree on the source: the
    folder of that file, so the index the one makes is the one the other finds."""
    from app.routers import bh_history
    from app.schemas import BhListRequest
    folder = write_run(tmp_path / "blackhole_details")
    picked = folder / "blackhole_details_0.txt"
    assert bd.canonical_source(picked) == folder and bd.canonical_source(folder) == folder
    lone = tmp_path / "lone" / "blackhole_details_0.txt"
    lone.parent.mkdir()
    lone.write_text(growth(1, 0, 5e5, 1e-3, 1e-5, 1e-3))
    assert bd.canonical_source(lone) == lone
    bd.build_index(bd.canonical_source(picked), workers=1)      # what the CLI does with a file
    listed = bh_history._run_list(BhListRequest(source=str(picked)))
    assert listed.valid and listed.black_holes == 5 and not listed.needs_index


def test_a_lone_task_file_beside_a_table_is_read_as_itself_by_every_route(tmp_path):
    """What the window's Choose button sends is the picked file: beside `bh_table.csv` a lone
    task file stays its own source and the one file is all that is counted (the window used
    to send the folder and read the table as a second task file)."""
    from app.routers import bh_history
    from app.schemas import BhListRequest
    lone = tmp_path / "blackhole_details_0.txt"
    lone.write_text(growth(1, 0, 5e5, 1e-3, 1e-5, 1e-3))
    (tmp_path / "bh_table.csv").write_text("id,mass\n1,5e5\n")
    assert bd.canonical_source(lone) == lone
    out = bh_history._run_index(BhListRequest(source=str(lone), workers=1), None, None)
    assert out.valid and out.source == str(lone.resolve()) and out.totals["files"] == 1
    listed = bh_history._run_list(BhListRequest(source=str(lone)))
    assert listed.valid and listed.source == str(lone.resolve()) and listed.totals["files"] == 1


# ── Review round of #731: one rule for "listed" and "opens", a file is a task file ──

def test_a_folder_whose_first_task_file_is_empty_is_still_black_hole_logs(tmp_path):
    """An early task that held no black hole writes an empty file, sorted first: the folder
    is listed as logs, and the classifier opens it (the same rule in both places)."""
    from app import classify
    folder = write_run(tmp_path / "blackhole_details")
    (folder / "blackhole_details_0.txt").write_text("")          # empty, and the first by name
    assert bd.folder_kind(folder) == "bh_details"
    verdict = classify._classify_bh_details(folder)
    assert verdict is not None and verdict["opener"] == "bh_history"


def test_a_folder_without_a_log_line_in_its_first_files_is_not_logs(tmp_path):
    from app import classify
    tables = tmp_path / "bh_tables"
    tables.mkdir()
    for i in range(12):                                           # past the files looked into
        (tables / f"bh_table_{i}.txt").write_text("id mass\n1 2\n")
    assert bd.folder_kind(tables) is None
    assert classify._classify_bh_details(tables) is None


def test_a_log_file_beside_unrelated_bh_tables_is_not_mapped_to_a_folder(tmp_path):
    """A lone `blackhole_details_0.txt` next to `bh_table.csv` is its own source; the table
    and a `mylog.txt` are never taken for the run's task files."""
    folder = tmp_path / "data"
    folder.mkdir()
    lone = folder / "blackhole_details_0.txt"
    lone.write_text(growth(1, 0, 5e5, 1e-3, 1e-5, 1e-3))
    (folder / "bh_table.csv").write_text("id,mass\n1,2\n")
    assert bd.details_folder(lone) is None and bd.canonical_source(lone) == lone
    mylog = folder / "mylog.txt"
    mylog.write_text(growth(1, 0, 5e5, 1e-3, 1e-5, 1e-3))
    (folder / "bh_other.txt").write_text(growth(1, 1, 5e5, 1e-3, 1e-5, 1e-3))
    assert bd.canonical_source(mylog) == mylog
    # A file that is no log at all, whatever its name, is itself.
    junk = folder / "blackhole_notes_3.txt"
    junk.write_text("nothing here\n")
    assert bd.canonical_source(junk) == junk


def test_one_task_file_of_a_real_folder_is_the_folder(tmp_path):
    folder = write_run(tmp_path / "blackhole_details")
    for f in sorted(folder.iterdir()):
        assert bd.canonical_source(f) == folder


def test_the_canonical_source_is_kept_until_the_folder_changes(tmp_path, monkeypatch):
    """A series request asks again and again: the folder is read once, and again only when
    it (or the file) has changed."""
    folder = write_run(tmp_path / "blackhole_details")
    picked = folder / "blackhole_details_1.txt"
    bd._CANON.clear()
    calls = []
    real = bd.details_folder
    monkeypatch.setattr(bd, "details_folder", lambda p: calls.append(p) or real(p))
    assert bd.canonical_source(picked) == folder
    assert bd.canonical_source(picked) == folder and bd.canonical_source(picked) == folder
    assert len(calls) == 1
    (folder / "blackhole_details_9.txt").write_text(growth(9, 0, 5e5, 1e-3, 1e-5, 1e-3))
    os.utime(folder, ns=(1, time.time_ns()))                      # the folder's mtime moved
    assert bd.canonical_source(picked) == folder
    assert len(calls) == 2


def test_the_folder_check_reads_a_few_files_and_stops(tmp_path, monkeypatch):
    """A folder of thousands of files: the name check stops after SNIFF_FILES candidates."""
    folder = tmp_path / "bh_details"
    folder.mkdir()
    for i in range(40):
        (folder / f"bh_details_{i}.txt").write_text("")           # all empty: no log line
    opened = []
    real_open = open
    monkeypatch.setattr("builtins.open", lambda p, *a, **k: opened.append(str(p)) or real_open(p, *a, **k))
    assert bd.folder_kind(folder) is None
    assert len(opened) <= bd.SNIFF_FILES


# ── Reader fixes: repeated rows, ties in time, gas precision ─────────────────

def _one_file_index(tmp_path, lines):
    folder = tmp_path / "bh"
    folder.mkdir()
    (folder / "blackhole_details_0.txt").write_text("".join(lines))
    return bd.build_index(folder, workers=1), folder


def test_short_steps_with_the_same_printed_time_mass_and_rate_are_all_kept(tmp_path):
    """Time is printed with six digits: steps that differ in ``dt`` only are real steps."""
    lines = [growth(5, k, 1.0, 1e-3, 0.0, 1e-2, t=0.5, dt=d, mnow=1e-3)
             for k, d in enumerate((1e-9, 2e-9, 3e-9))]
    index, _ = _one_file_index(tmp_path, lines)
    rows, repeated = index.rows(5)
    assert len(rows) == 3 and repeated == 0
    assert sorted(rows["dt"]) == [1e-9, 2e-9, 3e-9]


def test_a_row_identical_in_every_column_is_dropped_even_when_not_adjacent_in_file(tmp_path):
    a = growth(5, 0, 1.0, 1e-3, 0.0, 1e-2, t=0.5, dt=1e-9, mnow=1e-3)
    b = growth(5, 1, 1.0, 1e-3, 0.0, 1e-2, t=0.5, dt=2e-9, mnow=1e-3)
    index, _ = _one_file_index(tmp_path, [a, b, a, b])
    rows, repeated = index.rows(5)
    assert len(rows) == 2 and repeated == 2


def test_a_repeated_row_with_an_absent_value_is_still_a_repeat(tmp_path):
    a = growth(5, 0, 1.0, 1e-3, 1e-6, 1e-2, cold=(1e-6, 0.5, float("nan"), 40.0))
    index, _ = _one_file_index(tmp_path, [a, a])
    rows, repeated = index.rows(5)
    assert len(rows) == 1 and repeated == 1


def test_mass_never_decreases_within_one_printed_time_across_task_files(tmp_path):
    """The black hole moves from task 0 to task 1 and both print the same time: file order
    would give a small loss of mass; the rows are ordered by mass at an equal time."""
    folder = tmp_path / "bh"
    folder.mkdir()
    t = 0.25
    (folder / "blackhole_details_0.txt").write_text(
        growth(9, 0, 1.0, 2.0e-3, 1e-6, 1e-2, t=t, dt=2e-9, mnow=2.002e-3)
        + growth(9, 1, 1.0, 2.002e-3, 1e-6, 1e-2, t=t, dt=3e-9, mnow=2.004e-3))
    (folder / "blackhole_details_1.txt").write_text(
        growth(9, 2, 1.0, 1.999e-3, 1e-6, 1e-2, t=t, dt=1e-9, mnow=2.0e-3))
    rows, repeated = bd.build_index(folder, workers=1).rows(9)
    assert repeated == 0 and len(rows) == 3
    assert np.all(np.diff(rows["mbh"]) >= 0) and np.all(np.diff(rows["mnow"]) >= 0)


def test_equal_time_and_mass_are_ordered_by_mnow(tmp_path):
    folder = tmp_path / "bh"
    folder.mkdir()
    (folder / "blackhole_details_0.txt").write_text(
        growth(9, 0, 1.0, 2e-3, 0.0, 1e-2, t=0.3, dt=1e-9, mnow=2.3e-3))
    (folder / "blackhole_details_1.txt").write_text(
        growth(9, 1, 1.0, 2e-3, 0.0, 1e-2, t=0.3, dt=2e-9, mnow=2.1e-3))
    rows, _ = bd.build_index(folder, workers=1).rows(9)
    assert list(rows["mnow"]) == [2.1e-3, 2.3e-3]


def test_gas_columns_keep_values_below_the_single_precision_range(tmp_path):
    line = growth(5, 0, 1.0, 1e-3, 1e-6, 1e-2, cold=(1e-6, 3.5e-42, 1.5e-39, 40.0),
                  hot=(2e-45, 7e-40, 1e-310, 200.0))
    index, _ = _one_file_index(tmp_path, [line])
    rows, _ = index.rows(5)
    assert rows["cold_rho"].dtype == np.float64
    assert rows["cold_rho"][0] == pytest.approx(3.5e-42, rel=1e-12)
    assert rows["cold_csnd"][0] == pytest.approx(1.5e-39, rel=1e-12)
    assert rows["hot_mdot"][0] == pytest.approx(2e-45, rel=1e-12)
    assert rows["hot_csnd"][0] == pytest.approx(1e-310, rel=1e-6)


def test_an_index_of_an_older_format_is_rebuilt(tmp_path):
    index, folder = _one_file_index(tmp_path, [growth(5, 0, 1.0, 1e-3, 0.0, 1e-2)])
    manifest = Path(index.root) / "manifest.json"
    stale = json.loads(manifest.read_text())
    assert stale["version"] == bd.VERSION
    stale["version"] = bd.VERSION - 1
    manifest.write_text(json.dumps(stale))
    again = bd.build_index(folder, workers=1)
    assert again.manifest["version"] == bd.VERSION
    assert again.rows(5)[0]["cold_rho"].dtype == np.float64


def test_repeated_rows_with_an_absent_mass_are_still_found(tmp_path):
    a = growth(5, 0, 1.0, float("nan"), 0.0, 1e-2, t=0.5, dt=1e-9, mnow=float("nan"))
    b = growth(5, 1, 1.0, float("nan"), 0.0, 1e-2, t=0.5, dt=2e-9, mnow=float("nan"))
    index, _ = _one_file_index(tmp_path, [a, b, a, b])
    rows, repeated = index.rows(5)
    assert len(rows) == 2 and repeated == 2


def test_the_listing_endpoints_are_those_of_the_ordered_history(tmp_path):
    """Two task files end on the same printed time and mass; the history ends on the larger
    ``mnow`` and so must the table of black holes (final mass, position, last time), whatever
    the order of the files."""
    for names in ((0, 1), (1, 0)):
        folder = tmp_path / f"bh{names[0]}"
        folder.mkdir()
        first = growth(9, 0, 1.0, 1.0e-3, 1e-6, 1e-2, t=0.2, dt=1e-9, mnow=1.001e-3)
        end_a = growth(9, 1, 2.0, 2e-3, 0.0, 1e-2, t=0.3, dt=1e-9, mnow=2.3e-3)
        end_b = growth(9, 2, 3.0, 2e-3, 0.0, 1e-2, t=0.3, dt=2e-9, mnow=2.1e-3)
        (folder / f"blackhole_details_{names[0]}.txt").write_text(first + end_a)
        (folder / f"blackhole_details_{names[1]}.txt").write_text(end_b)
        index = bd.build_index(folder, workers=1)
        rows, _ = index.rows(9)
        table = index.bh_table()[0]
        assert rows["mnow"][-1] == 2.3e-3 and rows["x"][-1] == 2.0
        assert table["mnow_last"] == rows["mnow"][-1]
        assert (table["x_last"], table["t_last"]) == (rows["x"][-1], rows["time"][-1])
        assert (table["x_first"], table["mbh_first"]) == (rows["x"][0], rows["mbh"][0])
        listed, units = listing_of(index)
        assert listed["rows"][0]["final_mass"] == pytest.approx(
            float(rows["mnow"][-1]) * units.mass_factor)
        assert listed["rows"][0]["last_time"] == rows["time"][-1]


def test_the_order_inside_a_shard_and_a_repeated_last_row_reach_the_table(tmp_path, monkeypatch):
    """One file, equal time and mass, written in the wrong order and the last step logged
    twice: the last row and the last step come from the ordered, deduplicated history."""
    monkeypatch.setattr(bd, "SHARD_ROWS", 2)
    folder = tmp_path / "bh"
    folder.mkdir()
    a = growth(9, 0, 1.0, 1e-3, 0.0, 1e-2, t=0.1, dt=1e-9, mnow=1e-3)
    late = growth(9, 1, 2.0, 2e-3, 0.0, 1e-2, t=0.3, dt=1e-9, mnow=2.3e-3)
    early = growth(9, 2, 3.0, 2e-3, 0.0, 1e-2, t=0.3, dt=2e-9, mnow=2.1e-3)
    (folder / "blackhole_details_0.txt").write_text(a + late + early + late)
    index = bd.build_index(folder, workers=1)
    rows, repeated = index.rows(9)
    table = index.bh_table()[0]
    assert repeated == 1 and len(rows) == 3
    assert table["mnow_last"] == rows["mnow"][-1] == 2.3e-3 and table["x_last"] == 2.0
    assert table["step_last"] == pytest.approx(rows["time"][-1] - rows["time"][-2])


def test_endpoints_tied_in_time_mass_and_rate_are_told_apart_by_the_rest_of_the_row(tmp_path):
    """Two task files print the same step (same time, masses, rates, dt) at x=3 and x=1: the
    history ends at 3 (the order of the remaining columns) whichever file is named first, and
    so does the table; the same for the first row."""
    for swap in (False, True):
        folder = tmp_path / f"bh{int(swap)}"
        folder.mkdir()
        start = [growth(9, 0, x, 1e-3, 0.0, 1e-2, t=0.1, dt=1e-9, mnow=1e-3) for x in (3.0, 1.0)]
        end = [growth(9, 1, x, 2e-3, 0.0, 1e-2, t=0.3, dt=1e-9, mnow=2e-3) for x in (3.0, 1.0)]
        # each file holds the first row of one position and the final row of the other
        texts = [start[0] + end[1], start[1] + end[0]]
        for name, text in zip((1, 0) if swap else (0, 1), texts):
            (folder / f"blackhole_details_{name}.txt").write_text(text)
        index = bd.build_index(folder, workers=1)
        rows, _ = index.rows(9)
        table = index.bh_table()[0]
        assert [rows["x"][0], rows["x"][-1]] == [1.0, 3.0]
        assert [table["x_first"], table["x_last"]] == [rows["x"][0], rows["x"][-1]]
