"""The legacy Gadget-2/3 FoF catalogue (``group_tab_NNN.N``, issue #640).

Synthetic catalogues written as Gadget-3's fof.c writes them
(scripts/generate_demo_data.py: write_group_tab) beside synthetic snapshots:
every column read back across files, both byte orders, single and double
precision, the optional SFR / black-hole blocks, classification (a file, its
folder, the snapshot's folder), the same columns and units as the HDF5
catalogue, the position frame (the snapshot kept centred on the origin), and
one test on the real Trieste run (snap_148_adamiano) when it is present."""
from __future__ import annotations

import importlib.util
import math
import struct
from pathlib import Path

import h5py
import numpy as np
import pytest

from app import gadget_snapshot as gs
from app.classify import classify_path

_GEN_PATH = Path(__file__).resolve().parents[1] / "scripts" / "generate_demo_data.py"


def _generator():
    spec = importlib.util.spec_from_file_location("generate_demo_data_legacy_fof", _GEN_PATH)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


G = _generator()
BOX = 1000.0
MASS_TABLE = [0.0, G.GADGET_DM_MASS, 0.0, 0.0, 0.0, 0.0]


@pytest.fixture(autouse=True)
def _no_units_env(monkeypatch):
    monkeypatch.delenv(gs.UNITS_ENV, raising=False)
    monkeypatch.delenv("VISIVO_DATA_ROOTS", raising=False)


def _groups(n=23, seed=3, extras=3):
    """Groups sorted by length (as FoF writes them), with consistent types."""
    rng = np.random.default_rng(seed)
    lent = rng.integers(0, 400, size=(n, 6)).astype(np.int64)
    lent[:, [2, 3]] = 0
    lent[:, 1] += 50
    order = np.argsort(-lent.sum(1), kind="stable")
    lent = lent[order]
    masst = (lent * np.array([2.0e-3, 6.0e-3, 0, 0, 1.0e-3, 5.0e-3])).astype(np.float64)
    return {"len": lent.sum(1), "lentype": lent, "masstype": masst, "mass": masst.sum(1),
            "cm": rng.uniform(100, 900, size=(n, 3)), "vel": rng.normal(0, 300, size=(n, 3)),
            "extra": [rng.uniform(0, 10, n) for _ in range(extras)]}


def _snapshot(folder, *, name="snap_148", centred=False, time=0.5):
    parts = G.gadget_halo_particles(np.random.default_rng(5))
    # As a zoom-in run: a few coarse particles fill the whole box around the
    # halo, so the frame is seen from where the particles reach.
    coarse = np.random.default_rng(6).uniform(0, BOX, size=(64, 3))
    dm = parts[1]
    k = len(coarse)
    n0 = len(np.asarray(dm["POS"]))     # rows before the coarse ones
    for block, values in list(dm.items()):
        values = np.asarray(values)
        if block == "POS":
            dm[block] = np.concatenate([values, coarse])
        elif values.ndim and values.shape[0] == n0:
            pad = (values.max() + 1 + np.arange(k, dtype=values.dtype) if block == "ID"
                   else np.repeat(values[:1], k, axis=0))
            dm[block] = np.concatenate([values, pad])
    if centred:
        for t in parts:
            parts[t]["POS"] = np.asarray(parts[t]["POS"]) - BOX / 2
    return G.write_gadget(folder / name, parts, num_files=3, split=G.gadget_split(parts),
                          mass_table=MASS_TABLE, time=time, box=BOX, hubble=0.72)


def _catalogue(tmp_path, groups=None, *, num_files=4, snapshot=True, centred=False, **kw):
    groups = groups or _groups()
    if snapshot:
        _snapshot(tmp_path, centred=centred)
    files = G.write_group_tab(tmp_path / "group", 148, groups, num_files=num_files, **kw)
    return files, groups


# ── Reading it back ──────────────────────────────────────────────────────────

@pytest.mark.parametrize("endian,fsize", [("<", 4), (">", 4), ("<", 8), (">", 8)])
def test_every_column_reads_back_across_the_files(tmp_path, endian, fsize):
    files, g = _catalogue(tmp_path, endian=endian, fsize=fsize)
    snap = gs.open_snapshot(files[1])               # any file stands for the catalogue
    assert [Path(f.path).name for f in snap.files] == [f.name for f in files]
    assert snap.is_subfind and snap.describe()["catalogue_kind"] == "subfind"
    assert snap.header.npart_total[0] == len(g["len"])
    groups = snap.component(0)
    assert groups.name == "FoF groups" and groups.num_rows == len(g["len"])
    assert [c["name"] for c in gs.gadget_components(files[2])] == ["FoF groups"]
    ftype = np.float32 if fsize == 4 else np.float64
    assert np.array_equal(groups.column("group_length"), g["len"])
    assert np.array_equal(groups.column("group_offset"),
                          np.concatenate([[0], np.cumsum(g["len"])[:-1]]))
    assert np.array_equal(groups.column("group_mass"), g["mass"].astype(ftype))
    for k, axis in enumerate("xyz"):
        assert np.array_equal(groups.column(axis), g["cm"][:, k].astype(ftype))
    for k, axis in enumerate(("vx", "vy", "vz")):
        assert np.array_equal(groups.column(axis), g["vel"][:, k].astype(ftype))
    for t in range(6):
        assert np.array_equal(groups.column(f"grouplentype_{t}"), g["lentype"][:, t])
        assert np.array_equal(groups.column(f"groupmasstype_{t}"),
                              g["masstype"][:, t].astype(ftype))
    for name, extra in zip(("groupsfr", "groupbhmass", "groupbhmdot"), g["extra"]):
        assert np.array_equal(groups.column(name), extra.astype(ftype))
    rows = np.array([20, 0, 7, 11])
    assert np.array_equal(groups.take("x", rows), g["cm"][rows, 0].astype(ftype))
    assert np.array_equal(groups.take("grouplentype_4", rows), g["lentype"][rows, 4])


def test_the_consistency_a_real_catalogue_has_holds_for_the_synthetic_one(tmp_path):
    files, g = _catalogue(tmp_path)
    groups = gs.open_snapshot(files[0]).component(0)
    length = np.asarray(groups.column("group_length"), dtype=np.int64)
    assert np.array_equal(length, sum(np.asarray(groups.column(f"grouplentype_{t}"),
                                                 dtype=np.int64) for t in range(6)))
    offset = np.asarray(groups.column("group_offset"), dtype=np.int64)
    assert np.array_equal(offset[1:], offset[:-1] + length[:-1])
    assert offset[-1] + length[-1] == int(g["len"].sum())


@pytest.mark.parametrize("extras,names", [
    (0, []), (1, ["groupsfr"]),
    (3, ["groupsfr", "groupbhmass", "groupbhmdot"]),
    (2, ["groupextra0", "groupextra1"])])
def test_the_optional_float_blocks_are_told_by_the_file_size(tmp_path, extras, names):
    files, _ = _catalogue(tmp_path, _groups(extras=extras))
    comp = gs.open_snapshot(files[0]).component(0)
    assert [n for n in comp.names if n.startswith("group") and n not in (
        "group_length", "group_offset", "group_mass") and "type" not in n] == names


def test_a_file_without_groups_and_a_catalogue_in_one_file(tmp_path):
    files, g = _catalogue(tmp_path, _groups(n=3), num_files=5)
    sizes = [f.stat().st_size for f in files]
    assert min(sizes) == 24                          # a task that found no group
    snap = gs.open_snapshot(files[0])
    assert snap.component(0).num_rows == 3
    single, _ = _catalogue(tmp_path / "one", g, num_files=1)
    assert gs.open_snapshot(single[0]).component(0).num_rows == len(g["len"])


def test_a_missing_file_or_a_wrong_total_is_refused(tmp_path):
    files, _ = _catalogue(tmp_path)
    files[2].unlink()
    with pytest.raises(ValueError, match="missing"):
        gs.open_snapshot(files[0])
    files2, _ = _catalogue(tmp_path / "again")
    raw = bytearray(files2[1].read_bytes())
    struct.pack_into("<i", raw, 4, 99)               # another TotNgroups
    files2[1].write_bytes(bytes(raw))
    with pytest.raises(ValueError, match="announces|belongs|files hold"):
        gs.open_snapshot(files2[0])


# ── What is, and is not, a catalogue ─────────────────────────────────────────

def test_a_file_is_known_by_its_name_and_a_size_that_fits(tmp_path):
    files, _ = _catalogue(tmp_path)
    assert gs.detect(files[0]) == (gs.LEGACY_GROUP_TAB, "<")
    assert gs.is_group_catalogue(files[0]) and gs.is_gadget(files[0])
    renamed = tmp_path / "other.dat"
    renamed.write_bytes(files[0].read_bytes())
    assert gs.detect(renamed) is None                # named like none
    cut = tmp_path / "group_tab_149.0"
    cut.write_bytes(files[0].read_bytes()[:-3])
    assert gs.detect(cut) is None                    # no size fits
    noise = tmp_path / "group_tab_150.0"
    noise.write_bytes(np.random.default_rng(1).bytes(4096))
    assert gs.detect(noise) is None


def test_classification_of_a_file_its_folder_and_the_snapshot_folder(tmp_path):
    files, g = _catalogue(tmp_path)
    for target in (files[3], files[0].parent):
        v = classify_path(Path(target))
        assert v["kind"] == "particles" and v["opener"] == "catalogue" and v["confident"]
        assert v["open_path"] == f"{files[0]}{gs.REF_SEP}0"
        assert [(c["name"], c["num_rows"]) for c in v["components"]] == [
            ("FoF groups", len(g["len"]))]
        assert "group catalogue" in v["detail"] and "snap_148.0" in v["detail"]
    v = classify_path(tmp_path)                      # the snapshot's folder: the particles
    assert v["open_path"].endswith("snap_148.0" + gs.REF_SEP + "0")
    assert "group_tab_148.0" in v["detail"]
    # The snapshot file picked on its own names the catalogue beside it just the same.
    v = classify_path(tmp_path / "snap_148.0")
    assert "group_tab_148.0" in v["detail"]
    assert gs.catalogue_in_dir(tmp_path, tmp_path / "snap_148.0") == files[0]


def test_the_subhalo_file_is_named_not_read(tmp_path):
    sub = tmp_path / "subhalo_tab_148.0"
    sub.write_bytes(struct.pack("<6i", 5, 1, 7, 1, 2, 2) + bytes(200))
    v = classify_path(sub)
    assert v["opener"] == "unsupported" and "subhalo_tab" in v["detail"]


# ── Same columns and units as the HDF5 catalogue ─────────────────────────────

def _hdf5_catalogue(path, g, time=0.5):
    with h5py.File(path, "w") as h:
        hd = h.create_group("Header").attrs
        n = len(g["len"])
        for key, value in (("Ngroups_ThisFile", n), ("Nsubhalos_ThisFile", 0),
                           ("Ngroups_Total", n), ("Nsubhalos_Total", 0), ("Nids_ThisFile", 0)):
            hd[key] = np.uint64(value)
        hd["NumFiles"] = np.int32(1)
        hd["Time"] = time
        hd["Redshift"] = 1 / time - 1
        hd["BoxSize"] = BOX
        hd["HubbleParam"] = 0.72
        hd["Omega0"] = 0.3
        h.create_group("Parameters").attrs["ComovingIntegrationOn"] = 1
        grp =h.create_group("Group")
        grp["GroupPos"] = g["cm"].astype("f4")
        grp["GroupVel"] = g["vel"].astype("f4")
        grp["GroupMass"] = g["mass"].astype("f4")
        grp["GroupLen"] = g["len"].astype("i4")
        grp["GroupLenType"] = g["lentype"].astype("i4")
        grp["GroupMassType"] = g["masstype"].astype("f4")
        grp["GroupSFR"] = g["extra"][0].astype("f4")
        grp["GroupBHMass"] = g["extra"][1].astype("f4")
        grp["GroupBHMdot"] = g["extra"][2].astype("f4")
    return path


def test_the_columns_and_units_are_the_hdf5_catalogues(tmp_path):
    files, g = _catalogue(tmp_path)
    legacy = gs.open_snapshot(files[0]).component(0)
    h5 = gs.open_snapshot(_hdf5_catalogue(tmp_path / "fof_subhalo_tab_148.hdf5", g)).component(0)
    shared = sorted(set(h5.names) & set(legacy.names))
    assert {"x", "y", "z", "vx", "vy", "vz", "group_mass", "group_length", "groupsfr",
            "groupbhmass", "grouplentype_3", "groupmasstype_5"} <= set(shared)
    assert set(legacy.names) - set(h5.names) == {"group_offset"}
    for name in shared:
        if name in ("vx", "vy", "vz"):               # the conventions differ, and say so
            continue
        assert legacy.units()[name] == h5.units()[name], name
        assert legacy.physical().get(name) == h5.physical().get(name), name
        assert np.array_equal(legacy.column(name), h5.column(name)), name
    d = legacy.describe()
    assert d["catalogue_kind"] == "subfind" and d["object_kind"] == "group"
    assert legacy.units()["x"] == "kpc/h comoving"
    assert legacy.physical()["group_mass"]["unit"] == "Msun"
    assert legacy.physical()["x"]["factor"] == pytest.approx(0.5 / 0.72)   # a / h
    assert legacy.periods() == {"x": BOX, "y": BOX, "z": BOX}


def test_a_group_velocity_is_the_snapshots_own_internal_one(tmp_path):
    files, _ = _catalogue(tmp_path)
    groups = gs.open_snapshot(files[0]).component(0)
    assert groups.units()["vx"] == "km/s (internal, x sqrt(a))"
    assert groups.physical()["vx"]["factor"] == pytest.approx(math.sqrt(0.5))


# ── The cosmology comes from the snapshot ────────────────────────────────────

def test_the_header_is_the_snapshots(tmp_path):
    files, _ = _catalogue(tmp_path)
    snap = gs.open_snapshot(files[0])
    h = snap.header
    assert (h.time, h.box_size, h.hubble, h.omega0) == (0.5, BOX, 0.72, 0.3)
    assert h.redshift == pytest.approx(1.0) and h.num_files == 4
    assert "cosmology from snap_148.0" in snap.fmt
    assert snap.units.comoving and snap.hubble == pytest.approx(0.72)


def test_without_a_snapshot_beside_it_the_catalogue_says_so(tmp_path):
    files, _ = _catalogue(tmp_path, snapshot=False)
    snap = gs.open_snapshot(files[0])
    assert snap.header.box_size == 0.0 and "no snapshot beside it" in snap.fmt
    assert snap.position_shift == 0.0
    assert snap.component(0).num_rows == len(snap.component(0).column("x"))


def test_a_snapshot_outside_the_data_roots_is_not_read(tmp_path, monkeypatch):
    files, _ = _catalogue(tmp_path)
    inside = tmp_path / "group"
    monkeypatch.setenv("VISIVO_DATA_ROOTS", str(inside))
    snap = gs.open_snapshot(files[0])
    assert snap.header.box_size == 0.0


def test_an_unreadable_snapshot_beside_it_does_not_stop_the_catalogue(tmp_path):
    files, _ = _catalogue(tmp_path)
    first = tmp_path / "snap_148.0"
    first.write_bytes(first.read_bytes()[:40])      # cut inside the header record
    snap = gs.open_snapshot(files[0])
    assert snap.header.box_size == 0.0 and "no snapshot beside it" in snap.fmt


def test_a_snapshot_of_another_output_is_not_taken(tmp_path):
    files, _ = _catalogue(tmp_path, snapshot=False)
    G.write_gadget(tmp_path / "snap_147", G.gadget_halo_particles(np.random.default_rng(1)),
                   num_files=1, mass_table=MASS_TABLE, box=BOX)
    assert gs.open_snapshot(files[0]).header.box_size == 0.0
    _snapshot(tmp_path / "snapdir_148", name="snap_148")
    assert gs.open_snapshot(files[0]).header.box_size == BOX     # a snapdir_148 of it


# ── The position frame ───────────────────────────────────────────────────────

def _positions_near_particles(files, parts_centred):
    snap = gs.open_snapshot(files[0])
    pos = np.stack([snap.component(0).column(a) for a in "xyz"], axis=1)
    return snap, pos


def test_a_snapshot_kept_in_the_box_leaves_the_positions_as_written(tmp_path):
    files, g = _catalogue(tmp_path)
    snap, pos = _positions_near_particles(files, False)
    assert snap.position_shift == 0.0 and "position_shift" not in snap.describe()
    assert np.array_equal(pos, g["cm"].astype(np.float32))


def test_a_snapshot_centred_on_the_origin_moves_the_positions_with_it(tmp_path):
    files, g = _catalogue(tmp_path, centred=True)
    snap, pos = _positions_near_particles(files, True)
    assert snap.position_shift == -BOX / 2
    assert snap.describe()["position_shift"] == -BOX / 2 and "centred" in snap.position_note
    assert np.allclose(pos, g["cm"] - BOX / 2, atol=1e-3)
    comp = snap.component(0)
    assert np.allclose(comp.take("y", [0, 5]), g["cm"][[0, 5], 1] - BOX / 2, atol=1e-3)
    assert np.allclose(comp.take_block("GPOS", [3]), (g["cm"][[3]] - BOX / 2), atol=1e-3)
    v = classify_path(files[0])
    assert "centred on the origin" in v["detail"]


@pytest.mark.parametrize("setting,shift", [("box", 0.0), ("centred", -BOX / 2),
                                           ("auto", 0.0)])
def test_the_environment_states_the_frame(tmp_path, monkeypatch, setting, shift):
    monkeypatch.setenv(gs.UNITS_ENV, f"catalogue_frame={setting}")
    files, _ = _catalogue(tmp_path)                  # a snapshot kept in the box
    assert gs.open_snapshot(files[0]).position_shift == shift
    monkeypatch.setenv(gs.UNITS_ENV, "catalogue_frame=nonsense")
    with pytest.raises(ValueError, match="catalogue_frame"):
        gs.units_for(files[0])


def test_a_profile_centre_takes_the_shifted_row(tmp_path):
    """routers/particle_profiles._target_position reads one row's x, y, z
    with Component.take."""
    files, g = _catalogue(tmp_path, centred=True)
    comp = gs.open_snapshot(files[0]).component(0)
    got = [float(np.asarray(comp.take(a, np.array([0])))[0]) for a in "xyz"]
    assert np.allclose(got, g["cm"][0] - BOX / 2, atol=1e-3)


# ── The real run (Trieste, Gadget-3, black holes) ────────────────────────────

REAL = Path("/Users/fvitello/Downloads/DemoData/Gadget/snap_148_adamiano")


@pytest.mark.skipif(not (REAL / "group" / "group_tab_148.143").is_file(),
                    reason="the Trieste snap_148 run is not on this machine")
def test_the_real_catalogue_of_snap_148():
    first = REAL / "group" / "group_tab_148.0"
    v = classify_path(REAL / "group")
    assert v["opener"] == "catalogue" and v["open_path"] == f"{first}{gs.REF_SEP}0"
    snap = gs.open_snapshot(first)
    assert len(snap.files) == 144 and snap.header.num_files == 144
    assert snap.header.npart_total[0] == 29492
    assert sum(f.header.npart[0] for f in snap.files) == 29492
    assert (snap.header.box_size, snap.header.hubble, snap.header.time) == (1.0e6, 0.72, 1.0)
    groups = snap.component(0)
    assert groups.num_rows == 29492
    length = np.asarray(groups.column("group_length"), dtype=np.int64)
    offset = np.asarray(groups.column("group_offset"), dtype=np.int64)
    assert int(length.sum()) == 85857371             # TotNids of every header
    assert offset[0] == 0 and np.array_equal(offset[1:], offset[:-1] + length[:-1])
    assert np.all(np.diff(length) <= 0)              # FoF writes the biggest first
    by_type = sum(np.asarray(groups.column(f"grouplentype_{t}"), dtype=np.int64)
                  for t in range(6))
    assert np.array_equal(by_type, length)
    mass = np.asarray(groups.column("group_mass"), dtype=np.float64)
    types = sum(np.asarray(groups.column(f"groupmasstype_{t}"), dtype=np.float64)
                for t in range(6))
    assert np.max(np.abs(types - mass) / mass) < 2e-3   # float32 sums over 4e7 particles
    assert int(sum(groups.column("grouplentype_5"))) == 2625    # every black hole is in a group
    # The snapshot is kept centred on the origin: the groups follow it.
    assert snap.position_shift == -5.0e5
    pos = np.stack([groups.column(a) for a in "xyz"], axis=1)
    assert np.all(np.abs(pos) <= 5.0e5)
    top = np.array([groups.take(a, [0])[0] for a in "xyz"], dtype=np.float64)
    parent = gs.open_snapshot(REAL / "snap_148.0").component(1)
    rows = np.unique(np.linspace(0, parent.num_rows - 1, 2_000_000).astype(np.int64))
    p = np.stack([np.asarray(parent.take(a, rows), dtype=np.float64) for a in "xyz"], axis=1)
    near = float(np.sqrt(((p - top) ** 2).sum(1)).min())
    assert near < 50.0                               # the biggest group sits among the dark matter


# ── Through the routes ───────────────────────────────────────────────────────

@pytest.mark.asyncio
async def test_the_routes_open_it_and_use_a_group_as_a_profile_centre(
        client, auth_headers, tmp_path):
    g = _groups(n=5)
    g["cm"] = np.array([[500.0, 500.0, 500.0]] + [[100.0 * k, 300.0, 300.0]
                                                   for k in range(1, 5)])
    files, _ = _catalogue(tmp_path, g, centred=True)
    r = (await client.post("/v1/files/classify", json={"path": str(files[0].parent)},
                           headers=auth_headers)).json()
    assert r["opener"] == "catalogue" and r["components"][0]["name"] == "FoF groups"
    cat = (await client.post("/v1/catalogue/open", json={"path": str(files[2]), "format": "csv"},
                             headers=auth_headers)).json()
    assert cat["valid"], cat
    assert cat["num_rows"] == 5 and cat["component"]["catalogue_kind"] == "subfind"
    assert cat["component"]["object_kind"] == "group"
    assert {f["name"] for f in cat["fields"]} >= {"x", "group_mass", "grouplentype_1"}
    gas = (await client.post("/v1/catalogue/open",
                             json={"path": str(tmp_path / "snap_148.0"), "format": "csv"},
                             headers=auth_headers)).json()
    assert gas["valid"], gas
    out = (await client.post("/v1/catalogue/profile", json={
        "dataset_id": gas["dataset_id"], "period": BOX, "bins": 6,
        "centre": {"mode": "target", "target_dataset_id": cat["dataset_id"],
                   "target_row": 0}}, headers=auth_headers)).json()
    assert out["valid"], out["error"]
    # Group 0 sits at (500, 500, 500) in the box: (0, 0, 0) in the centred snapshot.
    assert out["centre"]["centre"] == pytest.approx([0.0, 0.0, 0.0], abs=1e-3)


def test_a_box_with_a_value_just_below_zero_is_not_shifted(tmp_path):
    """Only clear evidence moves a catalogue: particles kept in [0, BoxSize)
    with one coordinate a hair below zero (rounding at the box face) stay
    where they are (#640)."""
    parts = G.gadget_halo_particles(np.random.default_rng(5))
    pos = np.asarray(parts[1]["POS"], dtype=np.float64).copy()
    pos[0, 0] = -1.0e-6
    parts[1]["POS"] = pos
    G.write_gadget(tmp_path / "snap_148", parts, num_files=3, split=G.gadget_split(parts),
                   mass_table=MASS_TABLE, time=0.5, box=BOX, hubble=0.72)
    files = G.write_group_tab(tmp_path / "group", 148, _groups(), num_files=4)
    snap = gs.open_snapshot(files[0])
    assert snap.position_shift == 0.0
