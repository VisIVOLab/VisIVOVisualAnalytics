"""Analysing the snapshots of a running simulation (issue #601): a snapshot
being written is told from a whole one and from a broken one, the series
refresh picks up a snapshot written after it was opened, opening a snapshot
being written is refused as such, and a region or SubFind object of a
snapshot is cropped to a Gadget HDF5 file that opens with the same particles,
values, units and header."""
from __future__ import annotations

import asyncio
import importlib.util
import os
import struct
import time
from pathlib import Path

import numpy as np
import pytest

from app import gadget_snapshot as gs
from app import snapshot_state as ss

_GEN_PATH = Path(__file__).resolve().parents[1] / "scripts" / "generate_demo_data.py"


def _generator():
    spec = importlib.util.spec_from_file_location("generate_demo_data_running", _GEN_PATH)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


G = _generator()
MASS_TABLE = [0.0, G.GADGET_DM_MASS, 0.0, 0.0, 0.0, 0.0]
LONG_AGO = 3600.0


@pytest.fixture(autouse=True)
def _no_units_env(monkeypatch):
    monkeypatch.delenv(gs.UNITS_ENV, raising=False)


def _parts(seed=5, **kw):
    return G.gadget_halo_particles(np.random.default_rng(seed), **kw)


def _write(tmp_path, *, fmt=2, endian="<", num_files=3, k=2, parts=None, **kw):
    parts = parts or _parts(n_gas=300, n_dm=500, n_star=100)
    folder = tmp_path / f"snapdir_{k:03d}"
    split = G.gadget_split(parts) if num_files == 3 else None
    files = G.write_gadget(folder / f"snap_{k:03d}", parts, fmt=fmt, endian=endian,
                           num_files=num_files, split=split, mass_table=MASS_TABLE, **kw)
    return files, parts


def _age(files, seconds=LONG_AGO):
    t = time.time() - seconds
    for f in files:
        os.utime(f, (t, t))


def _state(files, **kw):
    return ss.snapshot_state(files[0], **kw)


# ── Classification: gadget binary ────────────────────────────────────────────

@pytest.mark.parametrize("fmt,endian,num_files", [(2, "<", 3), (2, ">", 1), (1, "<", 1),
                                                  (1, ">", 3)])
def test_a_whole_quiet_snapshot_is_complete(tmp_path, fmt, endian, num_files):
    files, _ = _write(tmp_path, fmt=fmt, endian=endian, num_files=num_files)
    _age(files)
    s = _state(files)
    assert s.state == ss.COMPLETE and not s.incomplete and s.reason == ""
    assert s.files_found == s.files_expected == num_files
    assert s.time == pytest.approx(0.5) and s.redshift == pytest.approx(1.0)
    assert s.mtime == pytest.approx(time.time() - LONG_AGO, abs=5)
    # Any file of it, its base name and its folder say the same.
    assert ss.snapshot_state(files[-1]).state == ss.COMPLETE
    assert ss.snapshot_state(files[0].parent).state == ss.COMPLETE


def test_a_whole_snapshot_modified_lately_is_settling_but_opens(tmp_path):
    files, _ = _write(tmp_path)
    s = _state(files, settle_s=30)
    assert s.state == ss.BEING_WRITTEN and not s.incomplete and "settling" in s.reason
    assert _state(files, settle_s=0).state == ss.COMPLETE
    # Whole: never refused for being recent.
    assert gs.open_snapshot(files[0]).counts() == (300, 500, 0, 0, 100, 2)


def test_a_snapshot_that_grows_between_two_polls_is_being_written(tmp_path):
    files, _ = _write(tmp_path, num_files=1)
    _age(files)
    assert _state(files).state == ss.COMPLETE
    with open(files[0], "ab") as fh:
        fh.write(b"\0" * 64)
    _age(files)             # a modification time that did not move (coarse file system)
    s = _state(files)
    assert s.state == ss.BEING_WRITTEN


def test_missing_files_are_being_written_then_broken(tmp_path):
    files, _ = _write(tmp_path, num_files=3)
    files[2].unlink()
    _age(files[:2], 60)
    s = _state(files, abandoned_s=600)
    assert s.state == ss.BEING_WRITTEN and s.incomplete
    assert s.files_found == 2 and s.files_expected == 3 and "snap_002.2" in s.reason
    _age(files[:2], LONG_AGO)
    os.utime(files[0].parent, (time.time() - LONG_AGO,) * 2)
    assert _state(files, abandoned_s=600).state == ss.BROKEN


@pytest.mark.parametrize("fmt", [1, 2])
def test_a_last_file_cut_inside_a_block_is_incomplete(tmp_path, fmt):
    files, _ = _write(tmp_path, fmt=fmt, num_files=3)
    size = files[2].stat().st_size
    with open(files[2], "r+b") as fh:
        fh.truncate(size - 1000)
    s = _state(files)
    assert s.state == ss.BEING_WRITTEN and s.incomplete
    _age(files)
    assert _state(files, abandoned_s=600).state == ss.BROKEN


def test_a_file_cut_between_two_blocks_lacks_a_block_the_others_have(tmp_path):
    files, _ = _write(tmp_path, fmt=2, num_files=3)
    layout = gs.scan_file(files[1])
    last = layout.blocks[-1]
    # The block's name record (16 bytes) and the data record's opening marker
    # (4) precede its data.
    with open(files[1], "r+b") as fh:
        fh.truncate(last.offset - 4 - 16)
    assert [b.name for b in gs.scan_file(files[1]).blocks] == [b.name for b in layout.blocks[:-1]]
    s = _state(files)
    assert s.incomplete and last.name in s.reason


def test_block_sizes_that_disagree_with_the_header_are_incomplete(tmp_path):
    files, _ = _write(tmp_path, fmt=2, num_files=1)
    with open(files[0], "r+b") as fh:
        # HEAD data starts at byte 20 in format 2: npart[0] += 10.
        fh.seek(20)
        n0 = struct.unpack("<i", fh.read(4))[0]
        fh.seek(20)
        fh.write(struct.pack("<i", n0 + 10))
    s = _state(files)
    assert s.state == ss.BEING_WRITTEN and s.incomplete and "POS" in s.reason


def test_an_empty_or_barely_started_file_is_being_written(tmp_path):
    first = tmp_path / "snapdir_003" / "snap_003.0"
    first.parent.mkdir()
    first.write_bytes(b"")
    s = ss.snapshot_state(first)
    assert s.state == ss.BEING_WRITTEN and s.incomplete
    first.write_bytes(struct.pack("<i", 256) + b"\0" * 100)       # cut inside the header
    assert ss.snapshot_state(first).incomplete


def test_a_file_that_is_not_a_snapshot_is_unknown(tmp_path):
    p = tmp_path / "table_001.csv"
    p.write_text("a,b\n1,2\n")
    assert ss.snapshot_state(p).state == ss.UNKNOWN
    assert ss.snapshot_state(tmp_path / "nope_001.bin").state == ss.BROKEN


# ── Classification: HDF5 ─────────────────────────────────────────────────────

def _h5_snapshot(path, parts, *, num_files=1, file=0, share=None, units=True, comoving=True,
                 time_=0.5, drop=None, only_pos=False):
    """One file of a Gadget HDF5 snapshot holding ``share`` of every type
    (a (start, stop) per type; default all)."""
    h5py = pytest.importorskip("h5py")
    names = {"POS": "Coordinates", "VEL": "Velocities", "ID": "ParticleIDs", "MASS": "Masses",
             "U": "InternalEnergy", "RHO": "Density", "NE": "ElectronAbundance",
             "HSML": "SmoothingLength", "BHMA": "BH_Mass", "NH": "NeutralHydrogenAbundance"}
    counts = [len(parts[t]["POS"]) if t in parts else 0 for t in range(6)]
    share = share or [(0, n) for n in counts]
    this = [b - a for a, b in share]
    with h5py.File(path, "w") as h:
        hd = h.create_group("Header")
        hd.attrs["NumPart_ThisFile"] = np.array(this, dtype=np.int32)
        hd.attrs["NumPart_Total"] = np.array(counts, dtype=np.uint32)
        hd.attrs["NumPart_Total_HighWord"] = np.zeros(6, dtype=np.uint32)
        hd.attrs["MassTable"] = np.array(MASS_TABLE)
        hd.attrs["Time"], hd.attrs["Redshift"] = time_, 1.0 / time_ - 1.0
        hd.attrs["BoxSize"], hd.attrs["HubbleParam"] = 1000.0, 0.7
        hd.attrs["Omega0"], hd.attrs["OmegaLambda"] = 0.3, 0.7
        hd.attrs["NumFilesPerSnapshot"] = num_files
        if units:
            u = h.create_group("Units").attrs
            u["UnitLength_in_cm"], u["UnitMass_in_g"] = 3.085678e24, 1.989e43
            u["UnitVelocity_in_cm_per_s"] = 1.0e5
        h.create_group("Parameters").attrs["ComovingIntegrationOn"] = int(comoving)
        h.create_group("Config").attrs["PERIODIC"] = 1
        for t in range(6):
            if not this[t]:
                continue
            g = h.create_group(f"PartType{t}")
            for block, arr in parts[t].items():
                if t == 1 and block == "MASS":
                    continue
                if drop == (t, block) or (only_pos and block != "POS"):
                    continue
                data = np.asarray(arr)[share[t][0]:share[t][1]]
                g.create_dataset(names[block], data=data.astype("u4" if block == "ID" else "f4"))
    return path


def test_hdf5_snapshots_complete_incomplete_and_unopenable(tmp_path):
    pytest.importorskip("h5py")
    parts = _parts(n_gas=300, n_dm=500, n_star=100)
    ok = _h5_snapshot(tmp_path / "a" / "snap_004.hdf5", parts) if (tmp_path / "a").mkdir() is None else None
    _age([ok])
    assert ss.snapshot_state(ok).state == ss.COMPLETE
    # An HDF5 file whose end is not on disk yet does not open.
    cut = tmp_path / "b_004.hdf5"
    cut.write_bytes(ok.read_bytes()[:900])
    s = ss.snapshot_state(cut)
    assert s.state == ss.BEING_WRITTEN and s.incomplete and "HDF5" in s.reason
    _age([cut])
    assert ss.snapshot_state(cut, abandoned_s=600).state == ss.BROKEN
    # A dataset missing for a type with particles.
    miss = _h5_snapshot(tmp_path / "c_004.hdf5", parts, drop=(0, "POS"))
    s = ss.snapshot_state(miss)
    assert s.incomplete and "POS" in s.reason
    # A second file of two that is not written yet.
    two = tmp_path / "d"
    two.mkdir()
    half = [(0, 150), (0, 250), (0, 0), (0, 0), (0, 50), (0, 2)]
    rest = [(150, 300), (250, 500), (0, 0), (0, 0), (50, 100), (2, 2)]
    f0 = _h5_snapshot(two / "snap_004.0.hdf5", parts, num_files=2, share=half)
    s = ss.snapshot_state(f0)
    assert s.incomplete and s.files_found == 1 and s.files_expected == 2
    f1 = _h5_snapshot(two / "snap_004.1.hdf5", parts, num_files=2, share=rest)
    _age([f0, f1])
    # (The second file appeared between two polls: settling, whatever the ages.)
    assert ss.snapshot_state(f0).state == ss.BEING_WRITTEN
    assert ss.snapshot_state(f0, settle_s=0).state == ss.COMPLETE
    with pytest.raises(gs.SnapshotBeingWritten):
        f1.unlink()
        _age([f0], 5)
        gs.open_snapshot(f0)


# ── Opening a snapshot being written ─────────────────────────────────────────

def test_opening_a_snapshot_being_written_is_refused_as_such(tmp_path):
    files, _ = _write(tmp_path, num_files=3)
    files[1].unlink()
    with pytest.raises(gs.SnapshotBeingWritten, match="being written"):
        gs.open_snapshot(files[0])
    with pytest.raises(gs.SnapshotBeingWritten):
        gs.snapshot_files(files[0])
    # A ValueError still, so callers that treat an unreadable snapshot as one do.
    assert issubclass(gs.SnapshotBeingWritten, ValueError)
    assert not gs.has_type(files[0], 0)
    # Broken for good: the plain error, not "being written".
    _age([f for f in files if f.exists()], LONG_AGO)
    os.utime(files[0].parent, (time.time() - LONG_AGO,) * 2)
    with pytest.raises(ValueError) as caught:
        gs.open_snapshot(files[0])
    assert not isinstance(caught.value, gs.SnapshotBeingWritten)


@pytest.mark.asyncio
async def test_the_open_routes_answer_409_for_a_snapshot_being_written(client, auth_headers,
                                                                       tmp_path):
    files, _ = _write(tmp_path, num_files=3)
    files[2].unlink()
    ref = f"{files[0]}{gs.REF_SEP}0"
    for url, body in (("/v1/catalogue/open", {"path": ref, "format": "csv"}),
                      ("/v1/files/classify", {"path": ref}),
                      ("/v1/files/classify", {"path": str(files[0].parent)})):
        r = await client.post(url, json=body, headers=auth_headers)
        assert r.status_code == 409, (url, r.text)
        assert r.json()["error_code"] == "snapshot_being_written"
        assert "being written" in r.json()["error"]


# ── The series refresh ───────────────────────────────────────────────────────

async def _open(client, headers, path, ptype=0):
    ref = f"{path}{gs.REF_SEP}{ptype}"
    r = (await client.post("/v1/catalogue/open", json={"path": ref, "format": "csv"},
                           headers=headers)).json()
    assert r["valid"], r
    return r["dataset_id"]


@pytest.mark.asyncio
async def test_series_refresh_picks_up_a_snapshot_written_after_opening(client, auth_headers,
                                                                        tmp_path):
    run = tmp_path / "run"
    made = []
    for k in (0, 1):
        files, _ = _write(run, k=k, parts=_parts(seed=k, n_gas=300, n_dm=500, n_star=100))
        _age(files)
        made.append(files)
    did = await _open(client, auth_headers, made[1][0])
    body = {"dataset_id": did, "state": True}
    s = (await client.post("/v1/points/series", json=body, headers=auth_headers)).json()
    assert s["valid"] and s["count"] == 2 and s["index"] == 1
    assert [x["state"] for x in s["states"]] == ["complete", "complete"]
    assert s["newest_complete"] == 1 and s["states"][1]["files"] == 3
    # Without the flag the answer is as before.
    plain = (await client.post("/v1/points/series", json={"dataset_id": did},
                               headers=auth_headers)).json()
    assert "states" not in plain
    # The run writes the next snapshot: two of three files so far.
    files, _ = _write(run, k=2, parts=_parts(seed=2, n_gas=300, n_dm=500, n_star=100))
    files[2].unlink()
    s = (await client.post("/v1/points/series", json=body, headers=auth_headers)).json()
    assert s["count"] == 3 and s["index"] == 1
    assert s["states"][2]["state"] == "being_written"
    assert "missing" in s["states"][2]["reason"] and s["states"][2]["files_expected"] == 3
    assert s["newest_complete"] == 1                   # the one to step to is not the new one
    # The last file lands and settles.
    G.write_gadget(run / "snapdir_002" / "snap_002", _parts(seed=2, n_gas=300, n_dm=500,
                                                            n_star=100),
                   num_files=3, split=G.gadget_split(_parts(seed=2, n_gas=300, n_dm=500,
                                                            n_star=100)),
                   mass_table=MASS_TABLE)
    _age(sorted((run / "snapdir_002").iterdir()))
    s = (await client.post("/v1/points/series", json=body, headers=auth_headers)).json()
    assert s["states"][2]["state"] == "being_written"      # grew since the last poll
    s = (await client.post("/v1/points/series", json={**body, "settle_seconds": 0},
                           headers=auth_headers)).json()
    assert s["states"][2]["state"] == "complete" and s["newest_complete"] == 2
    # Only the newest members are examined on a long series; the open one always is.
    s = (await client.post("/v1/points/series", json={**body, "state_tail": 1},
                           headers=auth_headers)).json()
    assert [x is None for x in s["states"]] == [True, False, False]
    # A shorter settling time is honoured.
    r = (await client.post("/v1/points/series", json={**body, "settle_seconds": 0},
                           headers=auth_headers)).json()
    assert r["valid"]


# ── Crop and bring home ──────────────────────────────────────────────────────

async def _wait(client, headers, task_id):
    for _ in range(1500):
        status = (await client.get(f"/v1/tasks/{task_id}", headers=headers)).json()
        if status["status"] not in ("pending", "running"):
            return status
        await asyncio.sleep(0.02)
    raise AssertionError("task did not finish")


async def _crop(client, headers, body):
    created = await client.post("/v1/tasks/snapshot_crop", json=body, headers=headers)
    assert created.status_code == 200, created.text
    status = await _wait(client, headers, created.json()["task_id"])
    return status["result"]


BOX = {"op": "inside", "box": {"fields": ["x", "y", "z"], "min": [480.0, 480.0, 480.0],
                               "max": [530.0, 520.0, 520.0], "period": 0.0}}


def _inside(pos):
    lo, hi = np.array([480.0, 480.0, 480.0]), np.array([530.0, 520.0, 520.0])
    return np.all((pos >= lo) & (pos <= hi), axis=1)


@pytest.mark.parametrize("fmt,endian,num_files", [(2, "<", 3), (1, ">", 1)])
@pytest.mark.asyncio
async def test_a_box_crop_round_trips_values_units_header_and_ids(client, auth_headers,
                                                                  tmp_path, fmt, endian,
                                                                  num_files):
    pytest.importorskip("h5py")
    files, parts = _write(tmp_path, fmt=fmt, endian=endian, num_files=num_files)
    _age(files)
    source = gs.open_snapshot(files[0])
    did = await _open(client, auth_headers, files[0])
    plan = await _crop(client, auth_headers, {"dataset_id": did, "filters": [BOX],
                                              "plan_only": True})
    assert plan["valid"], plan
    assert plan["workspace_filename"] == "" and plan["bytes_written"] == 0
    result = await _crop(client, auth_headers, {"dataset_id": did, "filters": [BOX],
                                                "output_basename": "halo_core.hdf5"})
    assert result["valid"], result
    assert result["plan"]["rows"] == plan["plan"]["rows"] and result["plan"]["rows"] > 0
    out = Path(result["output_path"])
    assert out.name == result["workspace_filename"] == "halo_core.hdf5"
    assert out.stat().st_size == result["bytes_written"] > result["plan"]["bytes"]
    # Opens like any snapshot, and the exports download hands it over.
    r = await client.get("/v1/exports/download", params={"filename": out.name},
                         headers=auth_headers)
    assert r.status_code == 200 and r.content == out.read_bytes()
    assert r.headers["content-type"].startswith("application/x-hdf5")
    cropped = gs.open_snapshot(out)
    assert cropped.fmt == "Gadget HDF5"
    for t in (0, 1, 4, 5):
        src = source.component(t)
        pos = np.stack([src.column(a) for a in "xyz"], axis=1)
        keep = np.flatnonzero(_inside(pos.astype(np.float64)))
        comp = cropped.component(t) if cropped.counts()[t] else None
        assert (comp.num_rows if comp else 0) == keep.size, t
        if not keep.size:
            continue
        # Same columns, same values, same dtype, rows in the original's order.
        assert set(comp.names) == set(src.names)
        for name in src.names:
            assert np.array_equal(comp.column(name), np.asarray(src.take(name, keep))), (t, name)
            assert comp.column_dtype(name) == src.column_dtype(name)
        assert np.array_equal(comp.column("id"), src.take("id", keep))
    a, b = source, cropped
    assert b.counts() == tuple(int(c) for c in b.header.npart) and sum(b.counts()) == plan[
        "plan"]["rows"]
    for attr in ("time", "redshift", "box_size", "omega0", "omega_lambda", "hubble", "mass"):
        assert getattr(a.header, attr) == pytest.approx(getattr(b.header, attr)), attr
    ua, ub = a.units.describe(), b.units.describe()
    for key in ("length_cm", "mass_g", "velocity_cm_s", "comoving", "hubble_units", "periodic"):
        assert ua[key] == ub[key], key
    # Physical values agree too (the units are what makes them physical).
    assert a.component(0).physical() is not None
    assert b.component(0).units() == a.component(0).units()
    # The record of what it is.
    import h5py
    with h5py.File(out, "r") as f:
        assert f["VisIVO_Crop"].attrs["schema"] == "visivo-crop/1"
        assert f["Header"].attrs["NumFilesPerSnapshot"] == 1


@pytest.mark.asyncio
async def test_chosen_types_and_blocks_are_all_that_is_kept(client, auth_headers, tmp_path):
    pytest.importorskip("h5py")
    files, _ = _write(tmp_path)
    _age(files)
    result = await _crop(client, auth_headers, {
        "path": str(files[0]), "types": [0, 4], "blocks": ["VEL", "U"],
        "filters": [BOX], "output_basename": "gas_stars.hdf5"})
    assert result["valid"], result
    assert sorted(result["plan"]["types"]) == ["0", "4"]
    assert result["plan"]["types"]["0"]["blocks"] == ["POS", "VEL", "ID", "MASS", "U"]
    snap = gs.open_snapshot(result["output_path"])
    assert snap.counts()[1] == 0 and snap.counts()[0] > 0
    # (MASS: the mass table gives gas and stars none.)
    assert set(snap.blocks) == {"POS", "VEL", "ID", "MASS", "U"}


@pytest.mark.asyncio
async def test_a_crop_over_the_size_limit_is_refused_with_its_plan(client, auth_headers,
                                                                   tmp_path, _isolated_exports):
    pytest.importorskip("h5py")
    files, _ = _write(tmp_path)
    _age(files)
    result = await _crop(client, auth_headers, {"path": str(files[0]), "max_bytes": 1000})
    assert not result["valid"] and result["error_code"] == "too_large"
    assert result["plan"]["exceeds_limit"] and result["plan"]["bytes"] > 1000
    assert result["plan"]["rows"] == 902
    assert list(_isolated_exports.iterdir()) == []      # nothing left behind


@pytest.mark.asyncio
async def test_an_empty_selection_and_bad_requests_leave_nothing(client, auth_headers, tmp_path,
                                                                 _isolated_exports):
    pytest.importorskip("h5py")
    files, _ = _write(tmp_path)
    _age(files)
    far = {"op": "inside", "box": {"fields": ["x", "y", "z"], "min": [0.0, 0.0, 0.0],
                                   "max": [10.0, 10.0, 10.0], "period": 0.0}}
    for body, text in (({"path": str(files[0]), "filters": [far]}, "no particles"),
                       ({"path": str(files[0]), "types": [2]}, "no particles of type 2"),
                       ({"path": str(files[0]), "blocks": ["XYZZ"]}, "Unknown block"),
                       ({}, "dataset_id or the snapshot's path")):
        result = await _crop(client, auth_headers, body)
        assert not result["valid"] and text in result["error"], (body, result)
    assert list(_isolated_exports.iterdir()) == []


@pytest.mark.asyncio
async def test_a_snapshot_being_written_is_not_cropped(client, auth_headers, tmp_path):
    files, _ = _write(tmp_path, num_files=3)
    files[1].unlink()
    result = await _crop(client, auth_headers, {"path": str(files[0])})
    assert not result["valid"] and result["error_code"] == "snapshot_being_written"
    # Whole but modified this second: also not yet.
    files, _ = _write(tmp_path, k=3, num_files=1)
    result = await _crop(client, auth_headers, {"path": str(files[0])})
    assert result["error_code"] == "snapshot_being_written"
    result = await _crop(client, auth_headers, {"path": str(files[0]), "settle_seconds": 0,
                                                "plan_only": True})
    assert result["valid"], result


def _write_group_files(tmp_path, a=0.5):
    """An HDF5 snapshot sorted by group, and its Gadget-4 catalogue: subhalo 0
    owns gas rows 0..39 and dark-matter rows 0..99, subhalo 1 dark-matter rows
    100..159; the one group owns both."""
    h5py = pytest.importorskip("h5py")
    parts = _parts(n_gas=300, n_dm=500, n_star=0, n_bh=0)
    parts = {t: v for t, v in parts.items() if t in (0, 1)}
    snap = _h5_snapshot(tmp_path / "snapshot_004.hdf5", parts, time_=a)
    with h5py.File(tmp_path / "fof_subhalo_tab_004.hdf5", "w") as h:
        hd = h.create_group("Header").attrs
        for key, value in (("Ngroups_ThisFile", 1), ("Nsubhalos_ThisFile", 2),
                           ("Ngroups_Total", 1), ("Nsubhalos_Total", 2), ("Nids_ThisFile", 0)):
            hd[key] = np.uint64(value)
        hd["NumFiles"] = np.int32(1)
        hd["Time"], hd["Redshift"], hd["BoxSize"] = a, 1 / a - 1, 1000.0
        p = h.create_group("Parameters").attrs
        p["ComovingIntegrationOn"] = np.int32(1)
        p["HubbleParam"], p["Omega0"], p["OmegaLambda"] = 0.7, 0.3, 0.7
        g = h.create_group("Group")
        g["GroupPos"] = np.full((1, 3), 500.0, "f4")
        g["GroupLenType"] = np.array([[60, 160, 0, 0, 0, 0]], "i4")
        g["GroupOffsetType"] = np.array([[0, 0, 0, 0, 0, 0]], "i8")
        s = h.create_group("Subhalo")
        s["SubhaloPos"] = np.full((2, 3), 500.0, "f4")
        s["SubhaloLenType"] = np.array([[40, 100, 0, 0, 0, 0], [0, 60, 0, 0, 0, 0]], "i4")
        s["SubhaloOffsetType"] = np.array([[0, 0, 0, 0, 0, 0], [0, 100, 0, 0, 0, 0]], "i8")
    return snap, parts


@pytest.mark.asyncio
async def test_a_subfind_object_is_cropped_by_its_members(client, auth_headers, tmp_path):
    snap, parts = _write_group_files(tmp_path)
    _age([snap, tmp_path / "fof_subhalo_tab_004.hdf5"])
    result = await _crop(client, auth_headers, {
        "path": str(snap), "object": {"kind": "subhalo", "index": 1},
        "output_basename": "sub1.hdf5"})
    assert result["valid"], result
    assert result["plan"]["types"].keys() == {"1"} and result["plan"]["rows"] == 60
    out = gs.open_snapshot(result["output_path"])
    assert out.counts() == (0, 60, 0, 0, 0, 0)
    expected = np.asarray(parts[1]["POS"])[100:160].astype("f4")
    assert np.array_equal(out.component(1).column("x"), expected[:, 0])
    assert np.array_equal(out.component(1).column("id"),
                          np.asarray(parts[1]["ID"])[100:160].astype("u4"))
    # Subhalo 0: gas and dark matter, with a box on top of the object.
    result = await _crop(client, auth_headers, {
        "path": str(snap), "object": {"kind": "subhalo", "index": 0}, "plan_only": True})
    assert result["plan"]["types"]["0"]["rows"] == 40 and result["plan"]["types"]["1"]["rows"] == 100
    both = await _crop(client, auth_headers, {
        "path": str(snap), "object": {"kind": "group", "index": 0}, "filters": [BOX],
        "plan_only": True})
    pos = np.asarray(parts[1]["POS"])[:160].astype("f4").astype(np.float64)
    assert both["plan"]["types"]["1"]["rows"] == int(_inside(pos).sum())
    # Refusals: a number that is not there, and a catalogue of the wrong output.
    bad = await _crop(client, auth_headers, {"path": str(snap),
                                             "object": {"kind": "subhalo", "index": 9}})
    assert not bad["valid"] and "no number 9" in bad["error"]


@pytest.mark.asyncio
async def test_a_cancelled_crop_leaves_no_file(client, auth_headers, tmp_path, monkeypatch,
                                               _isolated_exports):
    pytest.importorskip("h5py")
    from app import snapshot_crop as sc
    monkeypatch.setattr(sc, "CHUNK_ROWS", 7)
    files, _ = _write(tmp_path, num_files=1)
    _age(files)
    created = (await client.post("/v1/tasks/snapshot_crop", json={"path": str(files[0])},
                                 headers=auth_headers)).json()
    await client.delete(f"/v1/tasks/{created['task_id']}", headers=auth_headers)
    status = await _wait(client, auth_headers, created["task_id"])
    assert status["status"] in ("cancelled", "completed")
    if status["status"] == "cancelled":
        # The task reads "cancelled" at once; its worker may still be running
        # (or not yet started on a busy runner) and removes its file when it
        # ends. Wait for the worker itself, not for a fixed time.
        from app.tasks import TASKS
        work = getattr(TASKS.peek(created["task_id"]), "work_handle", None)
        if work is not None:                # its own end, cancelled or not
            done, _ = await asyncio.wait({work}, timeout=120)
            assert done, "the crop's worker did not end"
        for _ in range(50):                 # the discard callback runs just after
            if not list(_isolated_exports.iterdir()):
                break
            await asyncio.sleep(0.02)
        assert list(_isolated_exports.iterdir()) == [], "the worker ended and left its file"


# ── Review findings ──────────────────────────────────────────────────────────

def test_a_group_catalogue_is_classified_by_its_own_counts(tmp_path):
    snap, _ = _write_group_files(tmp_path)
    cat = tmp_path / "fof_subhalo_tab_004.hdf5"
    _age([snap, cat])
    s = ss.snapshot_state(cat)
    assert s.state == ss.COMPLETE, s.reason
    folder = tmp_path / "sub"
    G.write_subfind(folder / "sub_004", (500.0, 500.0, 500.0), 250.0, 100.0)
    _age([folder / "sub_004"])
    assert ss.snapshot_state(folder / "sub_004").state == ss.COMPLETE


def test_a_folder_the_run_has_made_but_not_written_into_is_being_written(tmp_path):
    folder = tmp_path / "snapdir_005"
    folder.mkdir()
    s = ss.snapshot_state(folder)
    assert s.state == ss.BEING_WRITTEN and s.incomplete and s.state != ss.COMPLETE
    os.utime(folder, (time.time() - LONG_AGO,) * 2)
    assert ss.snapshot_state(folder, abandoned_s=600).state == ss.BROKEN
    other = tmp_path / "output_00002"
    other.mkdir()
    (other / "info_00002.txt").write_text("x")
    assert ss.snapshot_state(other).state == ss.UNKNOWN


@pytest.mark.asyncio
async def test_a_half_written_hdf5_snapshot_is_409_on_the_open_routes(client, auth_headers,
                                                                      tmp_path):
    pytest.importorskip("h5py")
    parts = _parts(n_gas=300, n_dm=500, n_star=100)
    ok = _h5_snapshot(tmp_path / "snapshot_007.hdf5", parts)
    cut = tmp_path / "snapshot_008.hdf5"
    cut.write_bytes(ok.read_bytes()[:900])
    for url, body in (("/v1/files/classify", {"path": str(cut)}),
                      ("/v1/catalogue/open", {"path": str(cut), "format": "csv"})):
        r = await client.post(url, json=body, headers=auth_headers)
        assert r.status_code == 409, (url, r.text)
        assert r.json()["error_code"] == "snapshot_being_written"


@pytest.mark.asyncio
async def test_the_crop_is_always_hdf5(client, auth_headers, tmp_path):
    pytest.importorskip("h5py")
    files, _ = _write(tmp_path, num_files=1)
    _age(files)
    result = await _crop(client, auth_headers, {"path": str(files[0]), "output_basename": "mycrop"})
    assert result["valid"] and result["workspace_filename"] == "mycrop.hdf5"


@pytest.mark.parametrize("fmt", [1, 2])
def test_a_single_file_cut_right_after_its_positions_is_incomplete(tmp_path, fmt):
    files, _ = _write(tmp_path, fmt=fmt, num_files=1)
    layout = gs.scan_file(files[0])
    pos = next(b for b in layout.blocks if b.name == "POS")
    with open(files[0], "r+b") as fh:
        fh.truncate(pos.offset + pos.nbytes + 4)        # POS and its closing marker
    assert [b.name for b in gs.scan_file(files[0]).blocks][:1] and len(gs.scan_file(files[0]).blocks) == 1
    _age(files)
    s = _state(files, abandoned_s=1e9)
    assert s.state == ss.BEING_WRITTEN and s.incomplete and "VEL" in s.reason
    assert _state(files, abandoned_s=600).state == ss.BROKEN


def test_an_hdf5_snapshot_with_only_its_coordinates_is_incomplete(tmp_path):
    pytest.importorskip("h5py")
    parts = _parts(n_gas=300, n_dm=500, n_star=100)
    path = _h5_snapshot(tmp_path / "snap_009.hdf5", parts, only_pos=True)
    _age([path])
    s = ss.snapshot_state(path, abandoned_s=600)
    assert s.state == ss.BROKEN and s.incomplete and "VEL" in s.reason


def _entropic(path):
    """Set Flag_Entropy_ICs in a format-2 file's header (offset 192 of it)."""
    with open(path, "r+b") as fh:
        fh.seek(20 + 192)
        fh.write(struct.pack("<i", 1))


@pytest.mark.asyncio
async def test_an_entropic_function_is_cropped_as_the_energy_it_stands_for(client, auth_headers,
                                                                          tmp_path):
    pytest.importorskip("h5py")
    files, _ = _write(tmp_path, num_files=1)
    _entropic(files[0])
    _age(files)
    source = gs.open_snapshot(files[0])
    assert source.header.flag_entropy_instead_u == 1
    result = await _crop(client, auth_headers, {"path": str(files[0]), "filters": [BOX],
                                                "output_basename": "ent.hdf5"})
    assert result["valid"], result
    cropped = gs.open_snapshot(result["output_path"])
    assert cropped.header.flag_entropy_instead_u == 0
    gas, src = cropped.component(0), source.component(0)
    pos = np.stack([src.column(a) for a in "xyz"], axis=1).astype(np.float64)
    keep = np.flatnonzero(_inside(pos))
    assert keep.size == gas.num_rows > 0
    for name in ("temperature", "sound_speed", "entropy"):
        assert np.allclose(gas.column(name), src.take(name, keep), rtol=1e-5), name


@pytest.mark.asyncio
async def test_a_block_choice_never_drops_the_mass_the_table_does_not_give(client, auth_headers,
                                                                         tmp_path):
    pytest.importorskip("h5py")
    files, _ = _write(tmp_path)
    _age(files)
    source = gs.open_snapshot(files[0])
    result = await _crop(client, auth_headers, {"path": str(files[0]), "blocks": ["U"],
                                                "types": [0, 1, 4], "filters": [BOX],
                                                "output_basename": "u_only.hdf5"})
    assert result["valid"], result
    # Gas and stars have MassTable 0: their MASS stays; dark matter's comes from the table.
    assert "MASS" in result["plan"]["types"]["0"]["blocks"]
    assert "MASS" in result["plan"]["types"]["4"]["blocks"]
    assert "MASS" not in result["plan"]["types"]["1"]["blocks"]
    cropped = gs.open_snapshot(result["output_path"])
    for t in (0, 1, 4):
        c, src = cropped.component(t), source.component(t)
        pos = np.stack([src.column(a) for a in "xyz"], axis=1).astype(np.float64)
        keep = np.flatnonzero(_inside(pos))
        assert np.array_equal(c.column("mass"), np.asarray(src.take("mass", keep))), t


@pytest.mark.asyncio
async def test_entropic_energies_are_converted_per_particle(client, auth_headers, tmp_path):
    """Gas densities that differ from row to row: each row's energy uses its
    own density (a product grid would use the first row's for all)."""
    pytest.importorskip("h5py")
    parts = _parts(n_gas=300, n_dm=500, n_star=100)
    parts[0]["RHO"] = np.linspace(1e-3, 5e-2, 300)       # differs along the rows
    files, _ = _write(tmp_path, num_files=1, parts=parts)
    _entropic(files[0])
    _age(files)
    source = gs.open_snapshot(files[0])
    src = source.component(0)
    assert np.ptp(src.column("rho")) > 0.04
    result = await _crop(client, auth_headers, {"path": str(files[0]), "types": [0],
                                                "output_basename": "ent2.hdf5"})
    assert result["valid"], result
    gas = gs.open_snapshot(result["output_path"]).component(0)
    assert gas.num_rows == 300
    assert np.allclose(gas.column("temperature"), src.column("temperature"), rtol=1e-5)
    assert np.ptp(gas.column("u")) > 0


@pytest.mark.asyncio
async def test_a_reduced_crop_reads_complete(client, auth_headers, tmp_path):
    pytest.importorskip("h5py")
    files, _ = _write(tmp_path)
    _age(files)
    result = await _crop(client, auth_headers, {"path": str(files[0]), "blocks": ["U"],
                                                "filters": [BOX], "output_basename": "red.hdf5"})
    assert result["valid"], result
    assert "VEL" not in result["plan"]["types"]["0"]["blocks"]
    out = Path(result["output_path"])
    _age([out])
    s = ss.snapshot_state(out, abandoned_s=600)
    assert s.state == ss.COMPLETE, s.reason


@pytest.mark.asyncio
async def test_a_result_finished_after_the_cancel_is_discarded():
    """The cancel reaches a worker only through its stop flag, set when the
    runner next runs: a worker already past its last check finishes anyway.
    What it produced is handed to ``discard`` (the crop's file goes), however
    the two interleave (issue #601)."""
    import threading
    from types import SimpleNamespace
    from app.routers import particle_profiles as ppr
    from app.tasks import TASKS

    release = threading.Event()
    seen = {}

    def compute(progress, stop):
        release.wait(5)                     # past the last stop check
        seen["stop_when_done"] = stop.is_set()
        return SimpleNamespace(model_dump=lambda: {"valid": True}, name="product")

    class _Session:
        def release_task_slot(self):
            pass

    discarded = []
    created = ppr._task(_Session(), "tok", "snapshot_crop", compute,
                        lambda error: SimpleNamespace(model_dump=lambda: {}),
                        discard=lambda result: discarded.append(result.name))
    await asyncio.sleep(0.05)
    assert TASKS.cancel(created.task_id)
    await asyncio.sleep(0)                  # the runner may or may not have run yet
    release.set()
    for _ in range(200):
        if discarded:
            break
        await asyncio.sleep(0.01)
    assert discarded == ["product"]
    assert TASKS.peek(created.task_id).status == "cancelled"
