"""An index that already exists lists in seconds, whatever its size (issue #786).

The index is written straight from numpy (shards, tables, manifest) so that a multi-GB one
costs seconds to make, not the hours the text logs would. Its size is
``VISIVO_BH_TEST_GB`` (default 0.2; 4 or more to look at a run-sized one by hand): the
listing must read a bounded number of bytes, and a history only its own slices.
"""
from __future__ import annotations

import json
import os
import time
from pathlib import Path

import numpy as np
import pytest

from app import bh_details as bd

GB = float(os.environ.get("VISIVO_BH_TEST_GB", "0.2"))
N_BH, PER_SEGMENT, N_FILES = 1000, 100, 400
SHARD_BYTES = N_BH * PER_SEGMENT * bd.ROW.itemsize


@pytest.fixture(autouse=True)
def _cache(monkeypatch, tmp_path):
    monkeypatch.setenv("VISIVO_BH_CACHE_DIR", str(tmp_path / "cache"))


def make_index(tmp_path: Path, gigabytes: float = GB) -> tuple[Path, Path, int]:
    """A finished index of version ``VERSION`` with every black hole in every shard: the
    source folder, the index folder and the bytes of the shards."""
    source = tmp_path / "bh"
    source.mkdir()
    files = []
    for k in range(N_FILES):
        path = source / f"blackhole_details_{k}.txt"
        path.write_text("x\n")
        st = path.stat()
        files.append({"name": path.name, "id": k, "size": st.st_size, "mtime_ns": st.st_mtime_ns,
                      "head": bd._head_hash(path, 2), "head_len": 2, "offset": st.st_size,
                      "rows": 1000, "tagged": 1000, "refused": 0})
    root = bd.cache_root() / bd._key(source)
    (root / "shards").mkdir(parents=True)
    n_shards = max(2, int(gigabytes * 1e9 // SHARD_BYTES))
    ids = np.arange(N_BH, dtype="<u8") + 1000
    k = np.tile(np.arange(PER_SEGMENT), N_BH)
    names = []
    for s in range(n_shards):
        frac = s + k / PER_SEGMENT
        rows = np.zeros(N_BH * PER_SEGMENT, bd.ROW)
        rows["id"] = np.repeat(ids, PER_SEGMENT)
        rows["time"] = 0.1 + 1e-3 * frac
        rows["mbh"] = rows["mnow"] = 1e-3 * (1 + 0.1 * frac) * np.repeat(1 + 1e-3 * np.arange(N_BH),
                                                                          PER_SEGMENT)
        names.append(f"s{s:05d}.npy")
        np.save(root / "shards" / names[-1], rows)
    seg = np.zeros(n_shards * N_BH, bd.SEGMENT)
    shard = np.repeat(np.arange(n_shards), N_BH)
    bh = np.tile(np.arange(N_BH), n_shards)
    seg["id"], seg["shard"], seg["file"] = ids[bh], shard, shard % N_FILES
    seg["start"], seg["count"] = bh * PER_SEGMENT, PER_SEGMENT
    mass = 1e-3 * (1 + 1e-3 * bh)
    seg["t_first"], seg["t_last"] = 0.1 + 1e-3 * shard, 0.1 + 1e-3 * (shard + 1)
    seg["mbh_first"] = seg["mnow_first"] = mass * (1 + 0.1 * shard)
    seg["mnow_last"] = seg["mbh_last"] = seg["mbh_max"] = mass * (1 + 0.1 * (shard + 1))
    seg["step_last"] = 1e-5
    for a in "xyz":
        seg[a + "_first"] = seg[a + "_last"] = 50.0
    seg = seg[np.lexsort((seg["t_first"], seg["id"]))]
    rng = np.random.default_rng(786)
    n_ev = 5000 * n_shards
    ev = np.zeros(n_ev, bd.EVENT)
    ev["id"], ev["t_next"] = rng.integers(1000, 1000 + N_BH, n_ev), rng.uniform(0.1, 0.2, n_ev)
    ev["t_prev"] = ev["t_next"] - 1e-4
    ev["jump"] = 10 ** rng.uniform(-9, -4, n_ev)
    seeds = np.zeros(20, bd.SEED)
    seeds["time"] = 0.1
    manifest = {"version": bd.VERSION, "source": str(source.resolve()), "generation": 1,
                "tables": 1, "shards": names, "files": files, "next_file": N_FILES,
                "indexed_seconds": 1.0}
    for name, table in (("segments", seg), ("events", ev), ("seeds", seeds),
                        ("swallows", np.empty(0, bd.SWALLOW))):
        np.save(root / f"{name}.1.npy", table)
    (root / "manifest.json").write_text(json.dumps(manifest))
    return source, root, n_shards * SHARD_BYTES


class Loads:
    """What ``np.load`` was asked for: the bytes of every table read whole, the files mapped."""

    def __init__(self, monkeypatch):
        self.whole, self.mapped = {}, []
        real = np.load

        def load(path, *a, mmap_mode=None, **k):
            if mmap_mode is None:
                self.whole[Path(path).name] = os.path.getsize(path)
            else:
                self.mapped.append(Path(path).name)
            return real(path, *a, mmap_mode=mmap_mode, **k)
        monkeypatch.setattr(np, "load", load)

    @property
    def bytes(self) -> int:
        return sum(self.whole.values())


def cold():
    """What a new backend process has: nothing loaded."""
    bd._LOADED.clear()


def list_it(index):
    units = bd.resolve_units(None, hubble=0.7, omega0=0.3, omega_lambda=0.7, t_max=0.2)
    return bd.listing(index, units)


def test_an_index_made_before_the_summary_gets_it_once_and_lists_alike(tmp_path):
    source, root, _ = make_index(tmp_path)
    cold()
    assert not list(root.glob("summary.*"))
    first = list_it(bd.build_index(source, workers=1))        # the one slow listing
    assert len(list(root.glob("summary.*"))) == 2
    cold()
    second = list_it(bd.build_index(source, workers=1))
    first.pop("totals"), second.pop("totals")
    assert first == second
    assert first["black_holes"] == N_BH


def test_listing_an_existing_index_reads_a_bounded_number_of_bytes(tmp_path, monkeypatch):
    source, root, total = make_index(tmp_path)
    bd.build_index(source, workers=1)                          # the summary is saved
    cold()
    loads = Loads(monkeypatch)
    opened = []
    real = bd._head_hash
    monkeypatch.setattr(bd, "_head_hash", lambda *a: opened.append(a) or real(*a))
    t0 = time.perf_counter()
    out = list_it(bd.build_index(source, workers=1))
    seconds = time.perf_counter() - t0
    assert out["black_holes"] == N_BH and out["stale"] is False
    # Not a shard, not the segments, not the events: the summary and the small tables.
    # (the tables are opened, header only, to see that the index is whole; no shard is)
    assert not [m for m in loads.mapped if m.startswith("s0")]
    assert not {"segments.1.npy", "events.1.npy"} & set(loads.whole)
    assert loads.bytes < 1e6 + 0.005 * total, (loads.whole, total)
    assert not opened                       # no task file is opened to know it did not change
    assert seconds < 5.0, seconds


def test_a_history_reads_its_own_segments_and_slices_only(tmp_path, monkeypatch):
    source, root, total = make_index(tmp_path)
    bd.build_index(source, workers=1)
    cold()
    index = bd.load_index(source)
    loads = Loads(monkeypatch)
    t0 = time.perf_counter()
    rows, repeated = index.rows(1000 + 7)
    seconds = time.perf_counter() - t0
    n_shards = int(total // SHARD_BYTES)
    assert len(rows) == n_shards * PER_SEGMENT and repeated == 0
    assert (rows["id"] == 1007).all() and (np.diff(rows["time"]) > 0).all()
    assert not {"segments.1.npy", "events.1.npy"} & set(loads.whole)
    assert loads.bytes < 1e6                                   # the summary, nothing else
    assert "segments.1.npy" in loads.mapped
    assert len([m for m in loads.mapped if m.startswith("s0")]) == n_shards
    assert seconds < 5.0, seconds
    # and the answer is the one the whole table gives
    full = bd.Index(source, root, json.loads((root / "manifest.json").read_text()),
                    {n: np.load(root / f"{n}.1.npy") for n in bd._empty_tables()})
    again, _ = full.rows(1007)
    assert np.array_equal(rows, again)
    assert index.rows(5)[0].size == 0                          # an id the logs do not hold


def test_the_summary_is_what_the_full_tables_give_and_follows_a_new_generation(tmp_path):
    source, root, _ = make_index(tmp_path)
    saved = bd.build_index(source, workers=1)
    from_tables = bd.Index(source, root, saved.manifest,
                           {n: np.load(root / f"{n}.1.npy") for n in bd._empty_tables()})
    assert np.array_equal(saved.bh_table(), from_tables._make_bh_table())
    # a file that grew is read again: the next generation drops the old summary
    (source / "blackhole_details_3.txt").write_text("x\nBHGROWTH: nothing readable\n")
    bd.build_index(source, workers=1)
    assert {p.name for p in root.glob("summary.*")} == {"summary.2.npy", "summary.2.json"}


def test_a_changed_log_still_invalidates_the_index(tmp_path):
    source, root, _ = make_index(tmp_path)
    index = bd.build_index(source, workers=1)
    assert index.stale() is False
    path = source / "blackhole_details_9.txt"
    path.write_text(path.read_text() + "more\n")
    assert index.stale() is True
    manifest = json.loads((root / "manifest.json").read_text())
    todo, dropped = bd._plan(bd.source_files(source), manifest)
    assert [p.name for p, _, _ in todo] == [path.name] and not dropped
    (source / "blackhole_details_10.txt").unlink()
    assert bd._plan(bd.source_files(source), json.loads((root / "manifest.json").read_text()))[1] == [10]


def test_the_stats_of_many_files_run_together_and_in_order(tmp_path, monkeypatch):
    paths = []
    for k in range(5 * bd.STAT_THREADS):
        p = tmp_path / f"f{k}"
        p.write_text("x" * k)
        paths.append(p)
    assert [st.st_size for st in bd.stat_files(paths)] == list(range(len(paths)))
    assert [st.st_size for st in bd.stat_files(paths[:3])] == [0, 1, 2]


def test_a_log_replaced_with_its_size_and_time_kept_is_read_again(tmp_path):
    from tests.test_bh_history_708 import growth
    folder = tmp_path / "real"
    folder.mkdir()
    path = folder / "blackhole_details_0.txt"
    path.write_text(growth(5, 0, 1.0, 1e-3, 0.0, 1e-2))
    bd.build_index(folder, workers=1)
    before = path.stat()
    text = path.read_text()
    swap = folder / "swap"
    swap.write_text(text.replace("mbh=0.001", "mbh=0.009"))
    assert len(swap.read_text()) == len(text)
    os.utime(swap, ns=(before.st_atime_ns, before.st_mtime_ns))
    os.replace(swap, path)
    assert bd.build_index(folder, workers=1).rows(5)[0]["mbh"].tolist() == [0.009]


def test_two_readers_saving_the_summary_do_not_share_a_temporary_file(tmp_path):
    seen = []
    real = Path.write_text
    Path.write_text = lambda self, *a, **k: seen.append(self.name) or real(self, *a, **k)
    try:
        bd._atomic_json(tmp_path / "x.json", {})
    finally:
        Path.write_text = real
    assert str(os.getpid()) in seen[0] and str(__import__("threading").get_ident()) in seen[0]


def _real_index(tmp_path):
    from tests.test_bh_history_708 import write_run
    folder = write_run(tmp_path / "real")
    index = bd.build_index(folder, workers=1)
    return folder, bd.cache_root() / bd._key(folder), index


@pytest.mark.parametrize("damage", ["missing", "truncated"])
def test_a_damaged_index_is_no_index_and_is_built_again(tmp_path, damage):
    folder, root, index = _real_index(tmp_path)
    wanted = index.rows(101)[0].copy()
    generation = index.manifest["tables"]
    for f in root.glob("summary.*"):
        f.unlink()
    table = root / f"segments.{generation}.npy"
    if damage == "missing":
        table.unlink()
    else:
        table.write_bytes(table.read_bytes()[:200])
    cold()
    assert bd.load_index(folder) is None            # the routes say needs_index
    again = bd.build_index(folder, workers=1)
    assert np.array_equal(again.rows(101)[0], wanted)
    assert again.manifest["tables"] > generation


def test_a_touched_file_with_its_head_as_it_was_is_hashed_once(tmp_path, monkeypatch):
    folder, root, index = _real_index(tmp_path)
    generation = json.loads((root / "manifest.json").read_text())["generation"]
    task = sorted(folder.iterdir())[0]
    os.chmod(task, 0o600)                           # the change time moves, nothing else
    real = bd._head_hash
    seen = []
    monkeypatch.setattr(bd, "_head_hash", lambda *a: seen.append(a) or real(*a))
    bd.build_index(folder, workers=1)
    assert len(seen) == 1
    saved = json.loads((root / "manifest.json").read_text())
    assert saved["generation"] == generation        # no new tables
    rec = next(f for f in saved["files"] if f["name"] == task.name)
    assert rec["ctime_ns"] == task.stat().st_ctime_ns
    bd.build_index(folder, workers=1)
    assert len(seen) == 1                           # and not again


def test_saved_answers_of_another_format_are_not_used(tmp_path):
    folder, root, index = _real_index(tmp_path)
    path = root / f"summary.{index.manifest['tables']}.json"
    good = json.loads(path.read_text())
    assert good["format"] == bd.EXTRAS_FORMAT
    fake = dict(good, format=bd.EXTRAS_FORMAT + 1, mergers=[], seeds=[])
    path.write_text(json.dumps(fake))
    cold()
    fresh = bd.load_index(folder)
    assert {m["absorbed"] for m in fresh.mergers()} == {m["absorbed"] for m in good["mergers"]}
    assert json.loads(path.read_text())["format"] == bd.EXTRAS_FORMAT   # saved again


def test_saving_answers_from_many_threads_at_once_leaves_a_valid_file(tmp_path):
    import threading
    folder, root, index = _real_index(tmp_path)
    cold()
    shared = bd.load_index(folder)
    errors = []

    def save(k):
        try:
            for i in range(50):
                shared._save_extra(f"k{k}_{i}", [i] * 100)
        except Exception as exc:        # noqa: BLE001
            errors.append(exc)
    threads = [threading.Thread(target=save, args=(k,)) for k in range(8)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    assert not errors
    saved = json.loads((root / f"summary.{shared.manifest['tables']}.json").read_text())
    assert saved["format"] == bd.EXTRAS_FORMAT and len(saved) >= 400
