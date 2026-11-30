"""Per-object properties of a SubFind/FoF catalogue (issue #596, backend):
stellar, gas and black-hole mass and SFR of every group or subhalo by the
catalogue's own columns, its member runs or an aperture; the cell-grid kernel
against a brute-force sum; the black-hole rules; the minimums; the refusals;
the route, its task and exports; and the real Trieste run (snap_148) when it
is on the machine."""
from __future__ import annotations

import asyncio
import importlib.util
import time
from pathlib import Path

import numpy as np
import pytest

from app import gadget_snapshot as gs
from app import object_properties as op

h5py = pytest.importorskip("h5py")

_GEN_PATH = Path(__file__).resolve().parents[1] / "scripts" / "generate_demo_data.py"
spec = importlib.util.spec_from_file_location("generate_demo_data_objprops", _GEN_PATH)
G = importlib.util.module_from_spec(spec)
spec.loader.exec_module(G)

A, H, BOX = 0.5, 0.7, 1000.0
OMEGA0, OMEGA_L = 0.3, 0.7
MSUN = 1.0e10 / H                 # Msun per code mass
KPC = A / H                       # physical kpc per code length


@pytest.fixture(autouse=True)
def _no_units_env(monkeypatch):
    monkeypatch.delenv(gs.UNITS_ENV, raising=False)
    monkeypatch.delenv("VISIVO_DATA_ROOTS", raising=False)
    gs._cached_snapshot.cache_clear()


# ── The kernel and the grid, against brute force ─────────────────────────────

def _chunks(columns: dict, size: int = 7000):
    n = len(next(iter(columns.values())))

    def factory():
        for start in range(0, n, size):
            stop = min(n, start + size)
            yield {k: v[start:stop] for k, v in columns.items()}, stop / n
    return factory


def _cloud(seed=1, n_obj=60, n=40_000, box=BOX):
    rng = np.random.default_rng(seed)
    centres = rng.uniform(-box / 2, box / 2, (n_obj, 3))
    radii = rng.uniform(5, 30, n_obj)
    pos = rng.uniform(-box / 2, box / 2, (n, 3))
    pos[: n // 2] = centres[rng.integers(0, n_obj, n // 2)] + rng.normal(0, 12, (n // 2, 3))
    pos = (pos + box / 2) % box - box / 2
    cols = {"x": pos[:, 0], "y": pos[:, 1], "z": pos[:, 2], "m": rng.uniform(1, 2, n),
            "s": rng.uniform(0, 1, n), "id": np.arange(n, dtype=float),
            "pot": rng.normal(-5, 1, n)}
    return centres, radii, pos, cols


def _distance(pos, centre, period):
    d = pos - centre
    if period:
        d -= period * np.round(d / period)
    return np.linalg.norm(d, axis=1)


@pytest.mark.parametrize("period", [BOX, None])
def test_the_aperture_pass_equals_a_brute_force_sum(period):
    centres, radii, pos, cols = _cloud()
    grid = op.ObjectGrid(centres, radii, [period] * 3)
    acc = op.Accumulators(len(centres), 2, 2)
    op.aperture_pass(_chunks(cols), grid, acc, pos_fields=["x", "y", "z"], weights=["m", "s"],
                     payload=["id", "m"], rank_field="m")
    for i in range(len(centres)):
        r = _distance(pos, centres[i], period)
        inside = np.flatnonzero(r <= radii[i])
        assert acc.counts[i] == len(inside)
        np.testing.assert_allclose(acc.sums[i], [cols["m"][inside].sum(), cols["s"][inside].sum()],
                                   rtol=1e-10, atol=1e-12)
        if len(inside):
            best = inside[np.lexsort((r[inside], -cols["m"][inside]))[0]]
            assert acc.best_payload[i, 0] == best
            assert acc.near_payload[i, 0] == inside[np.argmin(r[inside])]
            assert acc.near_d2[i] == pytest.approx(r[inside].min() ** 2)
        else:
            assert np.isnan(acc.best_payload[i, 0]) and acc.sums[i].sum() == 0


def test_a_tie_in_the_rank_goes_to_the_nearest_across_chunks():
    centre = np.array([[0.0, 0.0, 0.0]])
    pos = np.array([[3.0, 0, 0], [1.0, 0, 0], [2.0, 0, 0], [0.5, 0, 0]])
    cols = {"x": pos[:, 0], "y": pos[:, 1], "z": pos[:, 2], "rank": np.array([2.0, 2.0, 2.0, 1.0]),
            "id": np.array([10.0, 11.0, 12.0, 13.0])}
    acc = op.Accumulators(1, 1, 1)
    op.aperture_pass(_chunks(cols, 1), op.ObjectGrid(centre, np.array([10.0]), [None] * 3), acc,
                     pos_fields=["x", "y", "z"], weights=["rank"], payload=["id"],
                     rank_field="rank")
    assert acc.best_payload[0, 0] == 11 and acc.near_payload[0, 0] == 13
    # The lowest value of a column is the highest of its negative.
    acc = op.Accumulators(1, 1, 1)
    op.aperture_pass(_chunks(cols, 1), op.ObjectGrid(centre, np.array([10.0]), [None] * 3), acc,
                     pos_fields=["x", "y", "z"], weights=["rank"], payload=["id"],
                     rank_field="rank", rank_sign=-1.0)
    assert acc.best_payload[0, 0] == 13


def test_non_finite_values_are_not_counted_or_ranked():
    centre = np.zeros((1, 3))
    cols = {"x": np.array([1.0, np.nan, 2.0, 3.0]), "y": np.zeros(4), "z": np.zeros(4),
            "w": np.array([1.0, 5.0, np.nan, 2.0]), "rank": np.array([np.nan, 9.0, 7.0, 4.0]),
            "id": np.arange(4, dtype=float)}
    acc = op.Accumulators(1, 1, 1)
    op.aperture_pass(_chunks(cols), op.ObjectGrid(centre, np.array([10.0]), [None] * 3), acc,
                     pos_fields=["x", "y", "z"], weights=["w"], payload=["id"],
                     rank_field="rank")
    assert acc.counts[0] == 3                      # the row with no position is out
    assert acc.sums[0, 0] == 3.0                   # the NaN weight adds nothing
    assert acc.best_payload[0, 0] == 2             # the NaN rank cannot win; 7 beats 4


def test_the_grid_refuses_an_aperture_over_a_third_of_the_box():
    centres = np.array([[0.0, 0.0, 0.0]])
    with pytest.raises(ValueError, match="third of the box"):
        op.ObjectGrid(centres, np.array([400.0]), [BOX] * 3)
    # No object to search is not an error: a pass over it counts nothing.
    empty = op.ObjectGrid(np.array([[np.nan, 0, 0], [0.0, 0, 0]]), np.array([5.0, 0.0]),
                          [None] * 3)
    assert empty.levels == []
    acc = op.Accumulators(2, 1, 0)
    cols = {"x": np.array([0.0, 1.0]), "y": np.zeros(2), "z": np.zeros(2), "m": np.ones(2)}
    op.aperture_pass(_chunks(cols), empty, acc, pos_fields=["x", "y", "z"], weights=["m"])
    assert list(acc.counts) == [0, 0] and acc.sums.sum() == 0


def test_the_half_mass_radius_is_read_from_the_histogram():
    centres, _, pos, cols = _cloud(seed=4, n_obj=40, n=80_000)
    outer = 30.0
    grid = op.ObjectGrid(centres, np.full(len(centres), outer), [BOX] * 3)
    acc = op.Accumulators(len(centres), 1, 0, op.HALF_BINS)
    op.aperture_pass(_chunks(cols), grid, acc, pos_fields=["x", "y", "z"], weights=["m"],
                     hist_range=(outer * op.HALF_INNER, outer))
    half = op.stellar_half_mass_radius(acc.hist, outer)
    for i in range(len(centres)):
        r = _distance(pos, centres[i], BOX)
        inside = r <= outer
        order = np.argsort(r[inside])
        cumulative = np.cumsum(cols["m"][inside][order])
        k = np.searchsorted(cumulative, 0.5 * cumulative[-1])
        assert half[i] == pytest.approx(r[inside][order][k], rel=0.02)
    assert np.isnan(op.stellar_half_mass_radius(np.zeros((1, op.HALF_BINS + 1)), 10.0)[0])


def test_the_members_pass_sums_each_run_and_picks_the_black_holes():
    rng = np.random.default_rng(3)
    n = 1000
    starts = np.array([100, 0, 400, 700])          # not in order; run 3 empty below
    lengths = np.array([200, 50, 0, 100])
    pos = rng.uniform(0, 10, (n, 3))
    cols = {"x": pos[:, 0], "y": pos[:, 1], "z": pos[:, 2], "m": rng.uniform(1, 2, n),
            "id": np.arange(n, dtype=float)}
    centres = rng.uniform(0, 10, (4, 3))
    acc = op.Accumulators(4, 1, 2)
    op.members_pass(_chunks(cols, 130), starts, lengths, acc, weights=["m"], payload=["m", "id"],
                    rank_field="m", centres=centres, pos_fields=["x", "y", "z"],
                    periods=[None] * 3)
    for i in range(4):
        rows = np.arange(starts[i], starts[i] + lengths[i])
        assert acc.counts[i] == len(rows)
        assert acc.sums[i, 0] == pytest.approx(cols["m"][rows].sum())
        if len(rows):
            r = np.linalg.norm(pos[rows] - centres[i], axis=1)
            assert acc.best_payload[i, 1] == rows[np.lexsort((r, -cols["m"][rows]))[0]]
            assert acc.near_payload[i, 1] == rows[np.argmin(r)]
    with pytest.raises(ValueError, match="overlap"):
        op.members_pass(_chunks(cols), np.array([0, 50]), np.array([100, 100]),
                        op.Accumulators(2, 1, 0), weights=["m"])


def test_centrals_by_rank_or_by_the_first_of_each_group():
    rank = np.array([0, 1, 2, 0, 0, 1])
    flags, how = op.central_flags(rank, None, 6)
    assert list(flags) == [True, False, False, True, True, False] and "SubhaloRankInGr" in how
    flags, how = op.central_flags(None, np.array([0, 0, 0, 1, 2, 2]), 6)
    assert list(flags) == [True, False, False, True, True, False] and "first" in how
    with pytest.raises(ValueError, match="central"):
        op.central_flags(None, None, 3)


# ── A synthetic snapshot sorted by group, and its Gadget-4 catalogue ─────────

#: Five groups: their centres, and how many subhalos each has (the first is
#: the central). The last group straddles the box's face.
GROUP_CENTRES = np.array([[200.0, 300.0, 400.0], [700.0, 100.0, 250.0], [500.0, 800.0, 600.0],
                          [100.0, 900.0, 150.0], [2.0, 500.0, 500.0]])
SUBS_PER_GROUP = [3, 1, 1, 0, 1]
MASS_TABLE = [0.0, 1.0e-3, 0.0, 0.0, 0.0, 0.0]


def _world(tmp_path, *, seed=11, shuffle_stars=False, name="snap_003"):
    """Snapshot files (gas, stars, black holes; sorted by group: each group's
    subhalo runs, then its unbound particles; then the ungrouped ones) and
    the HDF5 catalogue of the groups and subhalos, with per-type masses, SFR
    and black-hole mass that are the sums over the runs."""
    rng = np.random.default_rng(seed)
    types = {t: {"pos": [], "mass": [], "sfr": [], "bhma": [], "pot": []} for t in (0, 4, 5)}
    runs = {"group": [], "subhalo": []}          # per object: {type: (start, length)}
    sub_group, sub_rank, sub_centre = [], [], []
    count = {0: 0, 4: 0, 5: 0}

    def add(t, centre, n, sigma, **extra):
        pos = (centre + rng.normal(0, sigma, (n, 3))) % BOX
        types[t]["pos"].append(pos)
        types[t]["mass"].append(extra.get("mass", rng.uniform(0.5, 1.5, n) * (
            1e-4 if t == 0 else 2e-5 if t == 4 else 1e-2)))
        types[t]["sfr"].append(extra.get("sfr", np.where(rng.random(n) < 0.4,
                                                          rng.uniform(0.1, 2.0, n), 0.0)))
        types[t]["bhma"].append(extra.get("bhma", np.zeros(n)))
        types[t]["pot"].append(extra.get("pot", np.zeros(n)))
        start = count[t]
        count[t] += n
        return start, n

    for g, gc in enumerate(GROUP_CENTRES):
        group_runs = {t: [count[t], 0] for t in (0, 4, 5)}
        for s in range(SUBS_PER_GROUP[g]):
            if s == 0:
                cs = gc
            else:
                direction = rng.normal(size=3)
                cs = gc + 60.0 * direction / np.linalg.norm(direction)
            sub = {}
            sub[4] = add(4, cs, 300 // (s + 1) + 40, 6.0)
            sub[0] = add(0, cs, 200 // (s + 1) + 30, 6.0)
            nb = 3 if s == 0 else 1
            masses = np.array([1.5, 4.0, 0.7])[:nb] * 0.01 * (1 + g) if s == 0 else \
                np.array([0.3 * (1 + g)]) * 0.01
            sub[5] = add(5, cs, nb, 3.0, mass=np.full(nb, 1.0e-2), bhma=masses,
                         pot=-rng.uniform(1.0, 9.0, nb))
            runs["subhalo"].append(sub)
            sub_group.append(g)
            sub_rank.append(s)
            sub_centre.append(cs)
        # Unbound particles of the group ("fuzz"), after its subhalos.
        fuzz = {4: add(4, gc, 120, 20.0), 0: add(0, gc, 80, 20.0),
                5: add(5, gc, 1, 22.0, mass=np.array([1.0e-2]), bhma=np.array([0.004 * (1 + g)]),
                       pot=np.array([-0.5]))}
        for t in (0, 4, 5):
            group_runs[t][1] = count[t] - group_runs[t][0]
        runs["group"].append({t: tuple(v) for t, v in group_runs.items()})
        _ = fuzz
    for t, n in ((4, 400), (0, 400), (5, 2)):      # ungrouped: after every group
        add(t, np.array([BOX / 2] * 3), n, 400.0, **(
            {"bhma": np.full(n, 0.001), "pot": np.full(n, -0.1)} if t == 5 else {}))
    parts = {}
    for t, rec in types.items():
        pos = np.concatenate(rec["pos"]).astype(np.float32)
        mass = np.concatenate(rec["mass"]).astype(np.float32)
        block = {"POS": pos, "VEL": np.zeros_like(pos), "ID": np.arange(1, len(pos) + 1)
                 + 1000 * t, "MASS": mass}
        if t == 0:
            block["SFR"] = np.concatenate(rec["sfr"]).astype(np.float32)
        if t == 5:
            block["BHMA"] = np.concatenate(rec["bhma"]).astype(np.float32)
            block["POT"] = np.concatenate(rec["pot"]).astype(np.float32)
        parts[t] = block
    catalogue = _write_catalogue(tmp_path / "run" / "fof_subhalo_tab_003.hdf5", parts, runs,
                                 sub_group, sub_rank, sub_centre)
    if shuffle_stars:          # the catalogue was written for the sorted snapshot
        order = np.random.default_rng(1).permutation(len(parts[4]["POS"]))
        for key in parts[4]:
            parts[4][key] = parts[4][key][order]
    files = G.write_gadget(tmp_path / "run" / name, parts, num_files=2, mass_table=MASS_TABLE,
                           time=A, hubble=H, omega0=OMEGA0, omega_l=OMEGA_L, box=BOX)
    gs._cached_snapshot.cache_clear()
    return {"files": files, "catalogue": catalogue, "parts": parts, "runs": runs,
            "sub_group": np.array(sub_group), "sub_rank": np.array(sub_rank),
            "sub_centre": np.array(sub_centre)}


def _sum_run(parts, t, run, field):
    start, n = run[t]
    return float(np.asarray(parts[t][field][start:start + n], dtype=np.float64).sum())


def _write_catalogue(path, parts, runs, sub_group, sub_rank, sub_centre):
    def table(kind):
        rs = runs[kind]
        off = np.array([[r[t][0] if t in r else 0 for t in range(6)] for r in rs], dtype=np.int64)
        ln = np.array([[r[t][1] if t in r else 0 for t in range(6)] for r in rs], dtype=np.int64)
        mt = np.zeros((len(rs), 6), dtype=np.float32)
        for i, r in enumerate(rs):
            for t in (0, 4, 5):
                mt[i, t] = _sum_run(parts, t, r, "MASS")
        sfr = np.array([_sum_run(parts, 0, r, "SFR") for r in rs], dtype=np.float32)
        bh = np.array([_sum_run(parts, 5, r, "BHMA") for r in rs], dtype=np.float32)
        return off, ln, mt, sfr, bh
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    g_off, g_len, g_mt, g_sfr, g_bh = table("group")
    s_off, s_len, s_mt, s_sfr, s_bh = table("subhalo")
    with h5py.File(path, "w") as f:
        hd = f.create_group("Header").attrs
        for key, value in (("Ngroups_ThisFile", len(g_len)), ("Nsubhalos_ThisFile", len(s_len)),
                           ("Ngroups_Total", len(g_len)), ("Nsubhalos_Total", len(s_len)),
                           ("Nids_ThisFile", 0)):
            hd[key] = np.uint64(value)
        hd["NumFiles"] = np.int32(1)
        hd["Time"] = A
        hd["Redshift"] = 1 / A - 1
        hd["BoxSize"] = BOX
        p = f.create_group("Parameters").attrs
        p["ComovingIntegrationOn"] = np.int32(1)
        p["HubbleParam"] = H
        p["Omega0"] = OMEGA0
        p["OmegaLambda"] = OMEGA_L
        g = f.create_group("Group")
        g["GroupPos"] = GROUP_CENTRES.astype("f4")
        g["GroupMass"] = g_mt.sum(axis=1)
        g["GroupLen"] = g_len.sum(axis=1).astype("i4")
        g["GroupLenType"] = g_len.astype("i4")
        g["GroupOffsetType"] = g_off
        g["GroupMassType"] = g_mt
        g["GroupSFR"] = g_sfr
        g["GroupBHMass"] = g_bh
        g["GroupNsubs"] = np.array(SUBS_PER_GROUP, "i4")
        g["GroupFirstSub"] = np.array([0, 3, 4, -1, 5], "i4")
        s = f.create_group("Subhalo")
        s["SubhaloPos"] = np.array(sub_centre, "f4") % BOX
        s["SubhaloMass"] = s_mt.sum(axis=1)
        s["SubhaloGroupNr"] = np.array(sub_group, "i4")
        s["SubhaloRankInGr"] = np.array(sub_rank, "i4")
        s["SubhaloLenType"] = s_len.astype("i4")
        s["SubhaloOffsetType"] = s_off
        s["SubhaloMassType"] = s_mt
        s["SubhaloSFR"] = s_sfr
        s["SubhaloBHMass"] = s_bh
    return path


async def _open_world(client, headers, world, *, catalogue_type=1):
    first = world["files"][0]
    out = {"catalogue": await _open(client, headers, world["catalogue"], catalogue_type),
           "stars": await _open(client, headers, first, 4),
           "gas": await _open(client, headers, first, 0),
           "bh": await _open(client, headers, first, 5)}
    return out


def _ids(opened):
    return {"catalogue_dataset_id": opened["catalogue"]["dataset_id"],
            "star_dataset_id": opened["stars"]["dataset_id"],
            "gas_dataset_id": opened["gas"]["dataset_id"],
            "bh_dataset_id": opened["bh"]["dataset_id"]}


def _by_index(out):
    """Rows of a response's table as {index: {column: value}}."""
    table = out["table"]
    return {table["index"][i]: {k: v[i] for k, v in table.items()}
            for i in range(out["rows"])}


def _f64(parts, t, field):
    return np.asarray(parts[t][field], dtype=np.float64)


def _members_expected(world, kind, i):
    run = world["runs"][kind][i]
    parts = world["parts"]
    stars = _sum_run(parts, 4, run, "MASS") * MSUN
    gas = _sum_run(parts, 0, run, "MASS") * MSUN
    sfr = _sum_run(parts, 0, run, "SFR")
    return stars, gas, sfr


def _inside(parts, t, centre, radius_code):
    pos = np.asarray(parts[t]["POS"], dtype=np.float64)
    d = pos - np.asarray(centre, dtype=np.float64)
    d -= BOX * np.round(d / BOX)
    r = np.linalg.norm(d, axis=1)
    return r <= radius_code, r


# ── Catalogue: the catalogue's own columns ───────────────────────────────────

@pytest.mark.asyncio
async def test_catalogue_membership_is_the_catalogues_own_columns_in_physical_units(
        client, auth_headers, tmp_path):
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world, catalogue_type=0)
    out = await _ask(client, auth_headers, catalogue_dataset_id=opened["catalogue"]["dataset_id"],
                     membership="catalogue")
    assert out["valid"], out["error"]
    assert out["rows"] == 5 and out["catalogue"]["kind"] == "group"
    rows = _by_index(out)
    for g in range(5):
        stars, gas, sfr = _members_expected(world, "group", g)
        assert rows[g]["stellar_mass_msun"] == pytest.approx(stars, rel=1e-5)
        assert rows[g]["gas_mass_msun"] == pytest.approx(gas, rel=1e-5)
        assert rows[g]["sfr_msun_yr"] == pytest.approx(sfr, rel=1e-5)
        bh = _sum_run(world["parts"], 5, world["runs"]["group"][g], "BHMA") * MSUN
        assert rows[g]["bh_mass_msun"] == pytest.approx(bh, rel=1e-5)
        assert rows[g]["n_star"] == world["runs"]["group"][g][4][1]
        assert rows[g]["x"] == pytest.approx(GROUP_CENTRES[g, 0], rel=1e-6)
    assert "its own definition" in out["definitions"]["stellar_mass_msun"]
    assert out["cosmology"]["hubble_param"] == H
    # h really is removed: the same column in code units is 0.7 / 1e10 of it.
    code = float(np.asarray(world["parts"][4]["MASS"], dtype=np.float64)[
        slice(*[world["runs"]["group"][0][4][0], sum(world["runs"]["group"][0][4])])].sum())
    assert rows[0]["stellar_mass_msun"] == pytest.approx(code * 1e10 / H, rel=1e-5)
    # Subhalos: the central only.
    subs = await _ask(client, auth_headers, catalogue_dataset_id=_ids(
        await _open_world(client, auth_headers, world, catalogue_type=1))["catalogue_dataset_id"],
        membership="catalogue", centrals_only=True)
    assert subs["valid"], subs["error"]
    assert subs["rows"] == 4 and subs["catalogue"]["kind"] == "subhalo"
    assert list(subs["table"]["central"]) == [1, 1, 1, 1]
    assert "SubhaloRankInGr" in subs["definitions"]["objects"]


@pytest.mark.asyncio
async def test_catalogue_membership_refuses_what_it_cannot_say(client, auth_headers, tmp_path):
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world)
    cat = opened["catalogue"]["dataset_id"]
    sub = await _ask(client, auth_headers, catalogue_dataset_id=cat, membership="catalogue",
                     bh_rule="most_massive")
    assert not sub["valid"] and "sum of an object's black holes" in sub["error"]
    sub = await _ask(client, auth_headers, catalogue_dataset_id=cat, membership="catalogue",
                     centre="potential_minimum")
    assert not sub["valid"] and "snapshot's stars" in sub["error"]
    groups = (await _open_world(client, auth_headers, world, catalogue_type=0))["catalogue"]
    sub = await _ask(client, auth_headers, catalogue_dataset_id=groups["dataset_id"],
                     membership="catalogue", centrals_only=True)
    assert not sub["valid"] and "subhalo catalogue" in sub["error"]
    not_a_catalogue = await _ask(client, auth_headers,
                                 catalogue_dataset_id=opened["stars"]["dataset_id"],
                                 membership="catalogue")
    assert not not_a_catalogue["valid"] and "SubFind or FoF" in not_a_catalogue["error"]


# ── Members: the catalogue's runs of rows ────────────────────────────────────

@pytest.mark.asyncio
@pytest.mark.parametrize("kind,ptype", [("group", 0), ("subhalo", 1)])
async def test_members_equal_the_sums_over_each_objects_runs(
        client, auth_headers, tmp_path, kind, ptype, monkeypatch):
    from app.routers import catalogue as route_catalogue
    monkeypatch.setattr(route_catalogue, "PARTICLE_CHUNK_ROWS", 170)   # runs cross chunks
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world, catalogue_type=ptype)
    out = await _ask(client, auth_headers, **_ids(opened), membership="members",
                     bh_rule="most_massive")
    assert out["valid"], out["error"]
    rows = _by_index(out)
    assert len(rows) == len(world["runs"][kind])
    parts = world["parts"]
    for i, row in rows.items():
        stars, gas, sfr = _members_expected(world, kind, i)
        assert row["stellar_mass_msun"] == pytest.approx(stars, rel=1e-9)
        assert row["gas_mass_msun"] == pytest.approx(gas, rel=1e-9)
        assert row["sfr_msun_yr"] == pytest.approx(sfr, rel=1e-9)
        run = world["runs"][kind][i]
        assert row["n_star"] == run[4][1] and row["n_gas"] == run[0][1] and row["n_bh"] == run[5][1]
        # The most massive black hole of the object, ties the closest.
        start, n = run[5]
        bhma = _f64(parts, 5, "BHMA")[start:start + n]
        assert row["bh_mass_msun"] == pytest.approx(bhma.max() * MSUN, rel=1e-6)
        assert row["bh_total_mass_msun"] == pytest.approx(bhma.sum() * MSUN, rel=1e-6)
        assert row["bh_id"] == _f64(parts, 5, "ID")[start + int(np.argmax(bhma))]
    assert "runs of rows" in out["definitions"]["membership_detail"]
    assert "agree with" in out["provenance"]["order_check"]
    # The members of a subhalo are not the group's: satellites differ.
    assert out["definitions"]["membership"] == "members"


@pytest.mark.asyncio
async def test_members_refuse_a_snapshot_that_is_not_in_the_catalogues_order(
        client, auth_headers, tmp_path):
    world = _world(tmp_path, shuffle_stars=True)
    opened = await _open_world(client, auth_headers, world, catalogue_type=1)
    out = await _ask(client, auth_headers, **_ids(opened), membership="members")
    assert not out["valid"] and "not in the catalogue's order" in out["error"]
    # The same snapshot is fine as an aperture.
    ok = await _ask(client, auth_headers, **_ids(opened), membership="aperture", aperture=30.0)
    assert ok["valid"], ok["error"]


@pytest.mark.asyncio
async def test_members_refuse_a_legacy_catalogue_and_a_catalogue_of_another_output(
        client, auth_headers, tmp_path):
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world, catalogue_type=0)
    ng = 4
    groups = {"len": np.array([50, 40, 30, 20]), "mass": np.ones(ng),
              "cm": GROUP_CENTRES[:ng], "vel": np.zeros((ng, 3)),
              "lentype": np.zeros((ng, 6), dtype=int), "masstype": np.zeros((ng, 6)),
              "extra": [np.ones(ng)]}
    legacy_files = G.write_group_tab(tmp_path / "legacy" / "group", 3, groups)
    legacy = await _open(client, auth_headers, legacy_files[0], 0, "csv")
    out = await _ask(client, auth_headers, **{**_ids(opened),
                                              "catalogue_dataset_id": legacy["dataset_id"]},
                     membership="members")
    assert not out["valid"] and "Gadget-4 HDF5 catalogue" in out["error"]
    # A catalogue written at another time is not this snapshot's.
    other = _world(tmp_path / "other", name="snap_004")
    with h5py.File(other["catalogue"], "r+") as f:
        f["Header"].attrs["Time"] = 0.75
    gs._cached_snapshot.cache_clear()
    mixed = {**_ids(opened), "catalogue_dataset_id": (await _open(
        client, auth_headers, other["catalogue"], 1))["dataset_id"]}
    out = await _ask(client, auth_headers, **mixed, membership="members")
    assert not out["valid"] and "not the same output" in out["error"]
    out = await _ask(client, auth_headers, **mixed, membership="aperture")
    assert not out["valid"] and "not the same output" in out["error"]


# ── Aperture: all objects at once ────────────────────────────────────────────

@pytest.mark.asyncio
async def test_aperture_equals_a_brute_force_sum_for_every_object_even_across_the_box_face(
        client, auth_headers, tmp_path, monkeypatch):
    from app.routers import catalogue as route_catalogue
    monkeypatch.setattr(route_catalogue, "PARTICLE_CHUNK_ROWS", 333)
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world, catalogue_type=1)
    aperture_kpc = 25.0
    radius_code = aperture_kpc / KPC
    out = await _ask(client, auth_headers, **_ids(opened), membership="aperture",
                     aperture=aperture_kpc, aperture_unit="kpc", bh_rule="most_massive")
    assert out["valid"], out["error"]
    parts, rows = world["parts"], _by_index(out)
    assert len(rows) == len(world["sub_centre"]) == 6
    for i, row in rows.items():
        centre = np.asarray(world["sub_centre"][i], dtype=np.float32).astype(np.float64) % BOX
        assert row["aperture_kpc"] == pytest.approx(aperture_kpc)
        for t, count, mass_key in ((4, "n_star", "stellar_mass_msun"), (0, "n_gas",
                                                                        "gas_mass_msun")):
            inside, _ = _inside(parts, t, centre, radius_code)
            assert row[count] == int(inside.sum())
            assert row[mass_key] == pytest.approx(
                _f64(parts, t, "MASS")[inside].sum() * MSUN, rel=1e-9)
        inside, _ = _inside(parts, 0, centre, radius_code)
        assert row["sfr_msun_yr"] == pytest.approx(_f64(parts, 0, "SFR")[inside].sum(), rel=1e-9)
        inside, r = _inside(parts, 5, centre, radius_code)
        assert row["n_bh"] == int(inside.sum())
        if inside.any():
            bhma = _f64(parts, 5, "BHMA")
            best = np.flatnonzero(inside)[np.lexsort((r[inside], -bhma[inside]))[0]]
            assert row["bh_mass_msun"] == pytest.approx(bhma[best] * MSUN, rel=1e-6)
            assert row["bh_id"] == _f64(parts, 5, "ID")[best]
            assert row["bh_distance_kpc"] == pytest.approx(r[best] * KPC, rel=1e-6)
    # The group straddling the face (group 4): stars on both sides are counted.
    straddle = rows[int(np.flatnonzero(world["sub_group"] == 4)[0])]
    pos = np.asarray(parts[4]["POS"], dtype=np.float64)
    assert (pos[:, 0] > BOX - 30).any() and (pos[:, 0] < 30).any()
    assert straddle["n_star"] > 100
    assert out["definitions"]["aperture"].startswith("a fixed physical radius of 25 kpc")


@pytest.mark.asyncio
async def test_a_half_mass_aperture_is_a_multiple_of_the_measured_radius(
        client, auth_headers, tmp_path):
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world, catalogue_type=0)
    k, search_kpc = 2.0, 60.0
    out = await _ask(client, auth_headers, **_ids(opened), membership="aperture", aperture=k,
                     aperture_unit="half_mass_radius", half_mass_search_kpc=search_kpc)
    assert out["valid"], out["error"]
    parts, rows = world["parts"], _by_index(out)
    for g, row in rows.items():
        centre = np.asarray(GROUP_CENTRES[g], dtype=np.float32).astype(np.float64)
        inside, r = _inside(parts, 4, centre, search_kpc / KPC)
        order = np.argsort(r[inside])
        cumulative = np.cumsum(_f64(parts, 4, "MASS")[inside][order])
        half = r[inside][order][np.searchsorted(cumulative, 0.5 * cumulative[-1])] * KPC
        assert row["half_mass_radius_kpc"] == pytest.approx(half, rel=0.03)
        assert row["aperture_kpc"] == pytest.approx(k * row["half_mass_radius_kpc"], rel=1e-12)
        # The masses are those of that radius, brute force.
        for t, key in ((4, "stellar_mass_msun"), (0, "gas_mass_msun")):
            ins, _ = _inside(parts, t, centre, row["aperture_kpc"] / KPC)
            assert row[key] == pytest.approx(_f64(parts, t, "MASS")[ins].sum() * MSUN, rel=1e-9)
    assert "x the object's stellar half-mass radius" in out["definitions"]["aperture"]
    no_stars = await _ask(client, auth_headers, catalogue_dataset_id=_ids(opened)[
        "catalogue_dataset_id"], gas_dataset_id=_ids(opened)["gas_dataset_id"],
        membership="aperture", aperture_unit="half_mass_radius")
    assert not no_stars["valid"] and "give star_dataset_id" in no_stars["error"]


@pytest.mark.asyncio
async def test_objects_with_no_star_in_the_search_radius_count_nothing_and_do_not_fail_the_run(
        client, auth_headers, tmp_path):
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world, catalogue_type=0)
    parts = world["parts"]
    # Every object empty: a search radius nothing falls inside.
    none = await _ask(client, auth_headers, **_ids(opened), membership="aperture", aperture=2.0,
                      aperture_unit="half_mass_radius", half_mass_search_kpc=0.001)
    assert none["valid"], none["error"]
    assert none["rows"] == 5
    for column in ("half_mass_radius_kpc", "aperture_kpc", "bh_mass_msun", "bh_id"):
        assert none["table"][column] == [None] * 5
    for column in ("n_star", "n_gas", "n_bh"):
        assert none["table"][column] == [0] * 5
    assert none["table"]["stellar_mass_msun"] == [0.0] * 5
    assert none["table"]["gas_mass_msun"] == [0.0] * 5 and none["table"]["sfr_msun_yr"] == [0.0] * 5
    # Some empty: exactly those with no star within the search radius.
    def starry(kpc):
        return [bool(_inside(parts, 4, np.asarray(GROUP_CENTRES[g], dtype=np.float32).astype(
            np.float64), kpc / KPC)[0].any()) for g in range(5)]
    search_kpc = next(k for k in (0.1, 0.2, 0.3, 0.5, 0.8, 1.2, 2.0) if 0 < sum(starry(k)) < 5)
    some = await _ask(client, auth_headers, **_ids(opened), membership="aperture", aperture=2.0,
                      aperture_unit="half_mass_radius", half_mass_search_kpc=search_kpc)
    assert some["valid"], some["error"]
    rows = _by_index(some)
    empties = 0
    for g, row in rows.items():
        centre = np.asarray(GROUP_CENTRES[g], dtype=np.float32).astype(np.float64)
        has_stars = bool(_inside(parts, 4, centre, search_kpc / KPC)[0].any())
        if has_stars:
            assert row["half_mass_radius_kpc"] is not None and row["n_star"] > 0
        else:
            empties += 1
            assert row["half_mass_radius_kpc"] is None and row["aperture_kpc"] is None
            assert row["n_star"] == row["n_gas"] == row["n_bh"] == 0
            assert row["stellar_mass_msun"] == 0.0
    assert 0 < empties < 5
    # The potential-minimum search that finds no star keeps the catalogue's centre.
    far = await _ask(client, auth_headers, **_ids(opened), membership="aperture", aperture=20.0,
                     centre="stellar_centre", centre_search_kpc=0.001)
    assert far["valid"], far["error"]


def test_the_order_check_compares_masses_in_msun_not_in_code_numbers(monkeypatch):
    from app.routers import object_properties as route

    class Stars:
        def take(self, name, rows):
            return masses[rows]

    class Comp:
        names = ["groupmasstype_4"]

        def column(self, name):
            return cat_code

    masses = np.array([1.0, 2.0, 3.0, 4.0])             # snapshot code units, 5 Msun each
    offsets = np.zeros((2, 6), dtype=np.int64)
    lengths = np.zeros((2, 6), dtype=np.int64)
    offsets[:, 4], lengths[:, 4] = [0, 2], [2, 2]
    # The catalogue stores the same masses in units of 10 Msun.
    cat_code = np.array([(1.0 + 2.0) * 5 / 10, (3.0 + 4.0) * 5 / 10])

    def entry(factor):
        return {"component": {"physical": {"mass": {"unit": "Msun", "factor": factor},
                                           "groupmasstype_4": {"unit": "Msun", "factor": 10.0}}},
                "fields": [{"name": "mass"}]}
    monkeypatch.setattr(route, "_component", lambda e: Stars())
    warnings = []
    ok = route._check_order("group", entry(5.0), entry(5.0), offsets, lengths, Comp(), warnings)
    assert "agree with" in ok
    # The same code numbers under equal factors would be a 5x mismatch: refused.
    wrong = {"component": {"physical": {"mass": {"unit": "Msun", "factor": 5.0},
                                        "groupmasstype_4": {"unit": "Msun", "factor": 5.0}}},
             "fields": [{"name": "mass"}]}
    with pytest.raises(ValueError, match="not in the catalogue's order"):
        route._check_order("group", entry(5.0), wrong, offsets, lengths, Comp(), warnings)


# ── The centre ───────────────────────────────────────────────────────────────

@pytest.mark.asyncio
async def test_the_centre_can_be_the_potential_minimum_or_the_stellar_centre(
        client, auth_headers, tmp_path):
    world = _world(tmp_path)
    # Stars of the first group get a potential; the BH table has one already.
    opened = await _open_world(client, auth_headers, world, catalogue_type=0)
    out = await _ask(client, auth_headers, **_ids(opened), membership="aperture", aperture=20.0,
                     centre="potential_minimum", centre_search_kpc=40.0)
    assert not out["valid"] and "'potential' column in the star table" in out["error"]
    near = await _ask(client, auth_headers, **_ids(opened), membership="aperture",
                      aperture=20.0, centre="stellar_centre", centre_search_kpc=60.0)
    assert near["valid"], near["error"]
    parts = world["parts"]
    # Brute force of the same shrinking spheres: 60 kpc, halving to 10 kpc.
    pos = np.asarray(parts[4]["POS"], dtype=np.float64)
    mass = _f64(parts, 4, "MASS")
    rows = _by_index(near)
    for g, row in rows.items():
        c = np.asarray(GROUP_CENTRES[g], dtype=np.float32).astype(np.float64)
        radius = 60.0 / KPC
        while radius >= 10.0 / KPC:
            d = pos - c
            d -= BOX * np.round(d / BOX)
            inside = np.linalg.norm(d, axis=1) <= radius
            if inside.sum() < op.CENTRE_MIN_PARTICLES:
                break
            c = c + (mass[inside, None] * d[inside]).sum(axis=0) / mass[inside].sum()
            radius *= op.CENTRE_FACTOR
        got = np.array([row["x"], row["y"], row["z"]])
        np.testing.assert_allclose(got, c, atol=1e-6 * BOX)
        assert row["centre_shift_kpc"] == pytest.approx(
            np.linalg.norm(c - GROUP_CENTRES[g]) * KPC, abs=1e-3 * KPC + 0.05)
    assert "shrinking spheres" in near["definitions"]["centre"]
    # Without stars, no centre can be found.
    nostar = await _ask(client, auth_headers, catalogue_dataset_id=_ids(opened)[
        "catalogue_dataset_id"], bh_dataset_id=_ids(opened)["bh_dataset_id"],
        membership="aperture", centre="stellar_centre", centre_search_kpc=40.0)
    assert not nostar["valid"] and "star_dataset_id" in nostar["error"]


def test_the_potential_minimum_is_the_lowest_potential_star_in_the_sphere():
    centre = np.array([[0.0, 0.0, 0.0], [100.0, 0.0, 0.0]])
    pos = np.array([[1.0, 0, 0], [3.0, 0, 0], [50.0, 0, 0], [101.0, 0, 0]])
    cols = {"x": pos[:, 0], "y": pos[:, 1], "z": pos[:, 2],
            "pot": np.array([-1.0, -5.0, -9.0, np.nan])}
    out = op.potential_minimum_centres(_chunks(cols), centre, np.array([10.0, 10.0]),
                                       [None] * 3, pos_fields=["x", "y", "z"],
                                       potential_field="pot")
    assert list(out["found"]) == [True, False]          # the NaN potential cannot win
    np.testing.assert_allclose(out["centres"], [[3.0, 0, 0], [100.0, 0, 0]])


# ── The black-hole rules and the filters ─────────────────────────────────────

@pytest.mark.asyncio
@pytest.mark.parametrize("mode", ["members", "aperture"])
async def test_each_black_hole_rule_picks_what_it_says(client, auth_headers, tmp_path, mode):
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world, catalogue_type=1)
    parts = world["parts"]
    bhma, pot, ids = _f64(parts, 5, "BHMA"), _f64(parts, 5, "POT"), _f64(parts, 5, "ID")
    pos = np.asarray(parts[5]["POS"], dtype=np.float64)
    extra = {"aperture": 40.0} if mode == "aperture" else {}
    results = {}
    for rule in ("most_massive", "closest", "lowest_potential", "sum"):
        out = await _ask(client, auth_headers, **_ids(opened), membership=mode, bh_rule=rule,
                         **extra)
        assert out["valid"], (rule, out["error"])
        results[rule] = _by_index(out)
    # Subhalo 0: the central of group 0, with three black holes in its run.
    start, n = world["runs"]["subhalo"][0][5]
    members = np.arange(start, start + n)
    if mode == "aperture":
        centre = np.asarray(world["sub_centre"][0], dtype=np.float32).astype(np.float64)
        d = pos - centre
        d -= BOX * np.round(d / BOX)
        r = np.linalg.norm(d, axis=1)
        members = np.flatnonzero(r <= 40.0 / KPC)
    centre = np.asarray(world["sub_centre"][0], dtype=np.float32).astype(np.float64)
    d = pos[members] - centre
    d -= BOX * np.round(d / BOX)
    r = np.linalg.norm(d, axis=1)
    assert results["most_massive"][0]["bh_id"] == ids[members[np.argmax(bhma[members])]]
    assert results["closest"][0]["bh_id"] == ids[members[np.argmin(r)]]
    assert results["lowest_potential"][0]["bh_id"] == ids[members[np.argmin(pot[members])]]
    assert results["sum"][0]["bh_mass_msun"] == pytest.approx(bhma[members].sum() * MSUN,
                                                              rel=1e-6)
    assert "bh_id" not in results["sum"][0] or results["sum"][0].get("bh_id") is None
    # The three single-hole rules agree on the mass of the hole they choose.
    assert results["closest"][0]["bh_mass_msun"] == pytest.approx(
        bhma[members[np.argmin(r)]] * MSUN, rel=1e-6)
    # No black hole: no value, not zero.
    empty = [row for row in results["most_massive"].values() if row["n_bh"] == 0]
    for row in empty:
        assert row["bh_mass_msun"] is None and row["bh_id"] is None
    # lowest_potential needs the block.
    flat = await _ask(client, auth_headers, **{**_ids(opened), "bh_dataset_id": opened["bh"][
        "dataset_id"]}, membership=mode, bh_rule="lowest_potential", bh_mass_field="mass",
        **extra)
    assert flat["valid"], flat["error"]
    assert "dynamical mass" in flat["definitions"]["black_hole"]


@pytest.mark.asyncio
async def test_minimums_centrals_and_the_most_massive_select_the_objects(
        client, auth_headers, tmp_path):
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world, catalogue_type=1)
    base = {**_ids(opened), "membership": "members"}
    everything = await _ask(client, auth_headers, **base)
    assert everything["valid"] and everything["rows"] == 6
    stars = everything["table"]["stellar_mass_msun"]
    cut = sorted(stars)[3] * 0.999
    by_mass = await _ask(client, auth_headers, **base, min_stellar_mass_msun=cut)
    assert by_mass["rows"] == 3 and min(by_mass["table"]["stellar_mass_msun"]) >= cut
    assert by_mass["definitions"]["minimums"]["objects_before"] == 6
    assert by_mass["definitions"]["minimums"]["objects_after"] == 3
    counts = everything["table"]["n_star"]
    by_count = await _ask(client, auth_headers, **base, min_star_particles=max(counts))
    assert by_count["rows"] == counts.count(max(counts))
    centrals = await _ask(client, auth_headers, **base, centrals_only=True)
    assert centrals["rows"] == 4 and all(c == 1 for c in centrals["table"]["central"])
    top = await _ask(client, auth_headers, **base, most_massive=2)
    assert top["rows"] == 2
    cat_mass = everything["table"]["catalogue_mass_msun"]
    assert set(top["table"]["index"]) == set(np.argsort(cat_mass)[-2:].tolist())
    # Satellites and centrals are different objects with different members.
    rows = _by_index(everything)
    assert rows[1]["n_star"] != rows[0]["n_star"] and rows[0]["group"] == rows[1]["group"] == 0
    assert (await _ask(client, auth_headers, **{**base, "star_dataset_id": ""},
                       min_stellar_mass_msun=1.0))["error"].startswith("A minimum stellar mass")


@pytest.mark.asyncio
async def test_refusals_for_the_tables_that_were_given(client, auth_headers, tmp_path):
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world, catalogue_type=1)
    cat = opened["catalogue"]["dataset_id"]
    none = await _ask(client, auth_headers, catalogue_dataset_id=cat, membership="aperture")
    assert not none["valid"] and "star_dataset_id" in none["error"]
    swapped = await _ask(client, auth_headers, catalogue_dataset_id=cat,
                         star_dataset_id=opened["gas"]["dataset_id"], membership="aperture")
    assert not swapped["valid"] and "type 4" in swapped["error"]
    # Tables of two snapshots are not one.
    other = _world(tmp_path / "other", seed=12, name="snap_005")
    stars_other = await _open(client, auth_headers, other["files"][0], 4)
    mixed = await _ask(client, auth_headers, catalogue_dataset_id=cat,
                       star_dataset_id=stars_other["dataset_id"],
                       gas_dataset_id=opened["gas"]["dataset_id"], membership="aperture")
    assert not mixed["valid"] and "different snapshots" in mixed["error"]
    huge = await _ask(client, auth_headers, **_ids(opened), membership="aperture",
                      aperture=1.0e6)
    assert not huge["valid"] and "third of the box" in huge["error"]


# ── The route, its task and the files ────────────────────────────────────────

@pytest.mark.asyncio
async def test_the_task_exports_fits_and_csv_with_every_definition(
        client, auth_headers, tmp_path, _isolated_exports):
    from astropy.io import fits
    import pandas as pd
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world, catalogue_type=0)
    body = {**_ids(opened), "membership": "aperture", "aperture": 25.0,
            "export_formats": ["fits", "csv"], "export_basename": "mstar_mbh"}
    created = (await client.post("/v1/tasks/object_properties", json=body,
                                 headers=auth_headers)).json()
    for _ in range(400):
        status = (await client.get(f"/v1/tasks/{created['task_id']}",
                                   headers=auth_headers)).json()
        if status["status"] != "running":
            break
        await asyncio.sleep(0.05)
    assert status["status"] == "completed" and status["operation"] == "object_properties"
    out = status["result"]
    assert out["valid"], out["error"]
    names = {e["format"]: e["workspace_filename"] for e in out["exports"]}
    with fits.open(_isolated_exports / names["fits"]) as hdul:
        table = hdul["OBJECTS"]
        assert table.columns["STELLAR_MASS_MSUN"].unit == "Msun"
        assert table.columns["SFR_MSUN_YR"].unit == "Msun/yr"
        np.testing.assert_allclose(table.data["STELLAR_MASS_MSUN"],
                                   out["table"]["stellar_mass_msun"], rtol=1e-12)
        assert table.header["HUBBLE"] == pytest.approx(H) and table.header["NOBJ"] == 5
        assert table.header["MEMBERS"] == "aperture"
        history = " ".join(str(v) for v in table.header["HISTORY"])
        assert "fixed physical radius of 25 kpc" in history and "most massive" in history
    frame = pd.read_csv(_isolated_exports / names["csv"], comment="#")
    assert len(frame) == 5
    np.testing.assert_allclose(frame["gas_mass_msun"], out["table"]["gas_mass_msun"], rtol=1e-12)
    assert "# stellar_mass_msun [Msun]" in (_isolated_exports / names["csv"]).read_text()
    # The synchronous route answers the same.
    again = await _ask(client, auth_headers, **{k: v for k, v in body.items()
                                                if not k.startswith("export")})
    assert again["table"]["stellar_mass_msun"] == out["table"]["stellar_mass_msun"]
    # A refused request still makes a task whose result says why.
    refused = (await client.post("/v1/tasks/object_properties", json={
        "catalogue_dataset_id": opened["catalogue"]["dataset_id"], "membership": "members"},
        headers=auth_headers)).json()
    for _ in range(100):
        status = (await client.get(f"/v1/tasks/{refused['task_id']}",
                                   headers=auth_headers)).json()
        if status["status"] != "running":
            break
        await asyncio.sleep(0.05)
    assert status["result"]["valid"] is False and "star_dataset_id" in status["result"]["error"]


@pytest.mark.asyncio
async def test_a_cancelled_export_leaves_no_file(client, auth_headers, tmp_path,
                                                 _isolated_exports, monkeypatch):
    import threading
    from app.routers import object_properties as route
    world = _world(tmp_path)
    opened = await _open_world(client, auth_headers, world, catalogue_type=0)
    stop = threading.Event()
    real = route.op.write_table_fits

    def write_then_cancel(*args, **kwargs):
        real(*args, **kwargs)
        stop.set()
    monkeypatch.setattr(route.op, "write_table_fits", write_then_cancel)
    request = route.ObjectPropertiesRequest(
        **_ids(opened), membership="aperture", aperture=25.0, export_formats=["fits", "csv"])
    out = route.ObjectPropertiesResponse(valid=True, error="", rows=1, table={"index": [0]},
                                         catalogue={"kind": "group"}, definitions={},
                                         provenance={"units": "u", "centre": "c"})
    with pytest.raises(route.pp.ProfileCancelled):
        route._export({"path": "x"}, request, {"index": np.array([0])}, out, stop)
    assert not list(_isolated_exports.iterdir())


# ── The real run ─────────────────────────────────────────────────────────────

REAL = Path("/Users/fvitello/Downloads/DemoData/Gadget/snap_148_adamiano")


async def _open(client, headers, path, ptype, fmt="gadget"):
    out = (await client.post("/v1/catalogue/open",
                             json={"path": f"{path}{gs.REF_SEP}{ptype}", "format": fmt},
                             headers=headers)).json()
    assert out["valid"], out
    return out


async def _ask(client, headers, **body):
    return (await client.post("/v1/catalogue/object_properties", json=body,
                              headers=headers)).json()


@pytest.mark.skipif(not (REAL / "group" / "group_tab_148.143").is_file(),
                    reason="the Trieste snap_148 run is not on this machine")
@pytest.mark.asyncio
async def test_the_trieste_run_catalogue_and_aperture(client, auth_headers):
    from app import gadget_snapshot as gsm
    cat = await _open(client, auth_headers, REAL / "group" / "group_tab_148.0", 0, "csv")
    stars = await _open(client, auth_headers, REAL / "snap_148.0", 4)
    gas = await _open(client, auth_headers, REAL / "snap_148.0", 0)
    bhs = await _open(client, auth_headers, REAL / "snap_148.0", 5)
    ids = {"catalogue_dataset_id": cat["dataset_id"], "star_dataset_id": stars["dataset_id"],
           "gas_dataset_id": gas["dataset_id"], "bh_dataset_id": bhs["dataset_id"]}
    mass_msun = 1.0e10 / 0.72                     # h = 0.72, a = 1: kpc x 1/0.72 too
    # Catalogue: all 29,492 groups, the catalogue's own columns.
    t = time.monotonic()
    whole = await _ask(client, auth_headers, catalogue_dataset_id=cat["dataset_id"],
                       membership="catalogue")
    print(f"catalogue mode: {time.monotonic() - t:.2f} s, group 0:",
          {k: v[0] for k, v in whole["table"].items()})
    assert whole["valid"], whole["error"]
    assert whole["rows"] == 29492
    snap = gsm.open_snapshot(str(REAL / "snap_148.0"))
    groups = gsm.open_snapshot(str(REAL / "group" / "group_tab_148.0")).component(0)
    assert whole["table"]["stellar_mass_msun"][0] == pytest.approx(
        float(groups.column("groupmasstype_4")[0]) * mass_msun, rel=1e-9)
    bh_all = float(np.asarray(snap.component(5).column("bh_mass"), dtype=np.float64).sum())
    assert float(np.nansum(whole["table"]["bh_mass_msun"])) == pytest.approx(
        bh_all * mass_msun, rel=1e-5)             # every black hole is in some group
    # Aperture of 30 physical kpc about the stars' potential minimum, the 100 most massive.
    t = time.monotonic()
    out = await _ask(client, auth_headers, **ids, membership="aperture", aperture=30.0,
                     most_massive=100, centre="potential_minimum")
    print(f"aperture, potential minimum, 100 groups: {time.monotonic() - t:.2f} s",
          out["timing_s"])
    assert out["valid"], out["error"]
    assert out["rows"] == 100
    row0 = _by_index(out)[0]
    print("group 0 (M*, M_BH within 30 kpc of the potential minimum):", row0)
    # Brute force on the whole snapshot for group 0.
    star = snap.component(4)
    pos = np.stack([np.asarray(star.column(f), dtype=np.float64) for f in "xyz"], axis=1)
    c = np.array([row0["x"], row0["y"], row0["z"]])
    d = pos - c
    d -= 1.0e6 * np.round(d / 1.0e6)
    inside = np.linalg.norm(d, axis=1) <= 30.0 * 0.72
    assert row0["n_star"] == int(inside.sum()) > 100_000
    assert row0["stellar_mass_msun"] == pytest.approx(
        float(np.asarray(star.column("mass"), dtype=np.float64)[inside].sum()) * mass_msun,
        rel=1e-9)
    bh = snap.component(5)
    bpos = np.stack([np.asarray(bh.column(f), dtype=np.float64) for f in "xyz"], axis=1)
    db = bpos - c
    db -= 1.0e6 * np.round(db / 1.0e6)
    within = np.linalg.norm(db, axis=1) <= 30.0 * 0.72
    heaviest = np.asarray(bh.column("bh_mass"), dtype=np.float64)[within].max()
    assert row0["bh_mass_msun"] == pytest.approx(heaviest * mass_msun, rel=1e-6)
    assert row0["centre_shift_kpc"] > 100        # the group's centre of mass is far from it
    # Every group at once, about the stars' potential minimum: tens of seconds.
    t = time.monotonic()
    every = await _ask(client, auth_headers, **ids, membership="aperture", aperture=30.0,
                       centre="potential_minimum")
    seconds = time.monotonic() - t
    assert every["valid"], every["error"]
    assert every["rows"] == 29492
    print(f"aperture, all {every['rows']} groups: {seconds:.1f} s", every["timing_s"])
    assert seconds < 300
    mstar = np.array([np.nan if v is None else v for v in every["table"]["stellar_mass_msun"]])
    mbh = np.array([np.nan if v is None else v for v in every["table"]["bh_mass_msun"]])
    both = (mstar > 0) & (mbh > 0)
    print(f"{int(both.sum())} groups with stars and a black hole within 30 kpc; "
          f"M* {mstar[both].min():.3g} - {mstar[both].max():.3g} Msun, "
          f"M_BH {mbh[both].min():.3g} - {mbh[both].max():.3g} Msun")
