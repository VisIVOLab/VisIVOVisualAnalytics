"""The inputs of the galaxy stellar mass function and the black-hole luminosity
function of a box (issue #602, backend): the box's comoving volume under both
h conventions, the zoom-in evidence, the declared unit of the BHMD block, and
the route that returns every black hole's accretion rate. The binning and the
luminosity are the client's (tests/test_mass_functions.cpp)."""
from __future__ import annotations

import asyncio
import importlib.util
from pathlib import Path

import numpy as np
import pytest

from app import gadget_snapshot as gs
from app import object_properties as op

_GEN_PATH = Path(__file__).resolve().parents[1] / "scripts" / "generate_demo_data.py"
spec = importlib.util.spec_from_file_location("generate_demo_data_boxpop", _GEN_PATH)
G = importlib.util.module_from_spec(spec)
spec.loader.exec_module(G)

H, BOX_KPC_H = 0.7, 1000.0e3          # a 1000 Mpc/h box, in kpc/h
#: Msun/yr per code unit of the Gadget defaults (1e10 Msun / (kpc/(km/s))).
MDOT_CODE = 1.0e10 * 1.0e5 / 3.085678e21 * 3.15576e7


@pytest.fixture(autouse=True)
def _no_units_env(monkeypatch):
    monkeypatch.delenv(gs.UNITS_ENV, raising=False)
    monkeypatch.delenv("VISIVO_DATA_ROOTS", raising=False)
    gs._cached_snapshot.cache_clear()


def _snapshot(tmp_path, *, rates, low_res=False, with_mdot=True, box=BOX_KPC_H, name="snap_000"):
    rng = np.random.default_rng(3)
    n_bh = len(rates)
    bh = {"POS": rng.uniform(0, box, (n_bh, 3)).astype(np.float32),
          "VEL": np.zeros((n_bh, 3), np.float32), "ID": np.arange(1, n_bh + 1),
          "MASS": np.full(n_bh, 1.0e-3, np.float32),
          "BHMA": np.full(n_bh, 1.0e-3, np.float32)}
    if with_mdot:
        bh["BHMD"] = np.asarray(rates, dtype=np.float32)
    gas = {"POS": rng.uniform(0, box, (50, 3)).astype(np.float32),
           "VEL": np.zeros((50, 3), np.float32), "ID": np.arange(1, 51) + 5000,
           "MASS": np.full(50, 1.0e-4, np.float32)}
    parts = {0: gas, 5: bh}
    if low_res:
        parts[2] = {"POS": rng.uniform(0, box, (20, 3)).astype(np.float32),
                    "VEL": np.zeros((20, 3), np.float32), "ID": np.arange(1, 21) + 9000,
                    "MASS": np.full(20, 5.0, np.float32)}
    files = G.write_gadget(tmp_path / name, parts, num_files=1, time=1.0, hubble=H, box=box,
                           mass_table=[0.0] * 6)
    gs._cached_snapshot.cache_clear()
    return files[0]


async def _open(client, headers, path, ptype, fmt="gadget"):
    out = (await client.post("/v1/catalogue/open",
                             json={"path": f"{path}{gs.REF_SEP}{ptype}", "format": fmt},
                             headers=headers)).json()
    assert out["valid"], out
    return out["dataset_id"]


async def _ask(client, headers, **body):
    return (await client.post("/v1/catalogue/box_population", json=body, headers=headers)).json()


# ── The volume ───────────────────────────────────────────────────────────────

def test_the_box_volume_is_comoving_and_given_in_both_conventions():
    snapshot = {"box_size": BOX_KPC_H, "hubble_param": H, "redshift": 0.0, "scale_factor": 1.0,
                "npart_total": [10, 20, 0, 0, 5, 1],
                "units": {"length_cm": 3.085678e21, "comoving": True, "hubble_units": True,
                          "length": "kpc"}}
    out = op.box_volume(snapshot)
    assert out["edge_mpc_h"] == pytest.approx(1000.0)
    assert out["volume_mpc_h3"] == pytest.approx(1.0e9)
    # Dividing by h makes the box longer: 1000 / 0.7 Mpc.
    assert out["edge_mpc"] == pytest.approx(1000.0 / H)
    assert out["volume_mpc3"] == pytest.approx(1.0e9 / H ** 3)
    assert out["cosmological"] and not out["zoom_suspected"]
    # A number density per Mpc^3 is the one per (Mpc/h)^3 times h^3.
    assert out["volume_mpc3"] * H ** 3 == pytest.approx(out["volume_mpc_h3"])


def test_lengths_stored_without_h_are_not_divided_by_it():
    snapshot = {"box_size": 500.0, "hubble_param": 0.7, "npart_total": [1] * 6,
                "units": {"length_cm": 3.085678e24, "comoving": True, "hubble_units": False,
                          "length": "Mpc"}}
    out = op.box_volume(snapshot)
    assert out["edge_mpc"] == pytest.approx(500.0)
    assert out["edge_mpc_h"] == pytest.approx(350.0)


def test_low_resolution_particles_mark_a_zoom_in():
    snapshot = {"box_size": 1000.0, "hubble_param": H,
                "npart_total": [1, 2, 543870, 1606625, 4, 5],
                "units": {"length_cm": 3.085678e21, "comoving": True, "hubble_units": True}}
    out = op.box_volume(snapshot)
    assert out["zoom_suspected"]
    assert out["low_resolution_particles"] == {"2": 543870, "3": 1606625}
    assert "zoom-in" in out["notes"][0] and "volume of that region" in out["notes"][0]


def test_a_snapshot_without_a_box_has_no_volume():
    with pytest.raises(ValueError, match="no box size"):
        op.box_volume({"box_size": 0.0, "units": {"length_cm": 3.085678e21}})


def test_the_reader_declares_the_accretion_rate_in_msun_per_year(tmp_path):
    path = _snapshot(tmp_path, rates=[1.0, 2.0])
    component = gs.open_snapshot(str(path)).component(5)
    declared = component.describe()["physical"]["bh_mdot"]
    assert declared["unit"] == "Msun/yr"
    # 1e10 Msun / 0.978 Gyr: the h of the mass and of the time cancel.
    assert declared["factor"] == pytest.approx(MDOT_CODE, rel=1e-12)
    assert declared["factor"] == pytest.approx(10.227, abs=1e-3)


# ── The route ────────────────────────────────────────────────────────────────

@pytest.mark.asyncio
async def test_the_rates_of_the_accreting_black_holes_come_in_msun_per_year(
        client, auth_headers, tmp_path):
    rates = np.array([0.0, 1.0e-3, 2.5e-2, 0.0, -1.0, np.nan, 0.4])
    path = _snapshot(tmp_path, rates=rates)
    bh = await _open(client, auth_headers, path, 5)
    out = await _ask(client, auth_headers, dataset_id=bh, bh_dataset_id=bh)
    assert out["valid"], out["error"]
    holes = out["black_holes"]
    expected = np.array([1.0e-3, 2.5e-2, 0.4], dtype=np.float32).astype(np.float64) * MDOT_CODE
    np.testing.assert_allclose(sorted(holes["rates_msun_yr"]), sorted(expected), rtol=1e-12)
    assert holes["n_total"] == 7 and holes["n_accreting"] == 3
    assert holes["n_not_accreting"] == 3 and holes["n_not_finite"] == 1
    assert "Msun/yr" in holes["definition"] and "BHMD" in holes["definition"]
    assert out["volume"]["volume_mpc_h3"] == pytest.approx(1.0e9)
    assert not out["volume"]["zoom_suspected"] and out["warnings"] == []


@pytest.mark.asyncio
async def test_the_volume_alone_needs_no_black_holes_and_a_zoom_in_is_flagged(
        client, auth_headers, tmp_path):
    path = _snapshot(tmp_path, rates=[1.0], low_res=True, with_mdot=False)
    gas = await _open(client, auth_headers, path, 0)
    out = await _ask(client, auth_headers, dataset_id=gas)
    assert out["valid"], out["error"]
    assert out["black_holes"] == {}
    assert out["volume"]["zoom_suspected"] and out["volume"]["low_resolution_particles"] == {
        "2": 20}
    assert "zoom-in" in out["warnings"][0]


@pytest.mark.asyncio
async def test_what_cannot_be_read_is_refused_with_the_reason(client, auth_headers, tmp_path):
    path = _snapshot(tmp_path, rates=[1.0, 2.0], with_mdot=False)
    bh = await _open(client, auth_headers, path, 5)
    gas = await _open(client, auth_headers, path, 0)
    no_block = await _ask(client, auth_headers, dataset_id=gas, bh_dataset_id=bh)
    assert not no_block["valid"] and "no 'bh_mdot' column" in no_block["error"]
    wrong_type = await _ask(client, auth_headers, dataset_id=bh, bh_dataset_id=gas)
    assert not wrong_type["valid"] and "type 5" in wrong_type["error"]
    other = _snapshot(tmp_path, rates=[1.0], name="snap_001")
    other_bh = await _open(client, auth_headers, other, 5)
    mixed = await _ask(client, auth_headers, dataset_id=gas, bh_dataset_id=other_bh)
    assert not mixed["valid"] and "different snapshots" in mixed["error"]
    path2 = _snapshot(tmp_path, rates=np.ones(10), name="snap_002")
    bh2 = await _open(client, auth_headers, path2, 5)
    many = await _ask(client, auth_headers, dataset_id=bh2, bh_dataset_id=bh2, max_rates=4)
    assert not many["valid"] and "too large" in many["error"]


@pytest.mark.asyncio
async def test_the_task_route_gives_the_same_answer(client, auth_headers, tmp_path):
    path = _snapshot(tmp_path, rates=[0.5, 0.25, 0.0])
    bh = await _open(client, auth_headers, path, 5)
    created = (await client.post("/v1/tasks/box_population",
                                 json={"dataset_id": bh, "bh_dataset_id": bh},
                                 headers=auth_headers)).json()
    for _ in range(200):
        status = (await client.get(f"/v1/tasks/{created['task_id']}",
                                   headers=auth_headers)).json()
        if status["status"] != "running":
            break
        await asyncio.sleep(0.05)
    assert status["status"] == "completed" and status["operation"] == "box_population"
    assert status["result"]["black_holes"]["n_accreting"] == 2
    sync = await _ask(client, auth_headers, dataset_id=bh, bh_dataset_id=bh)
    assert (status["result"]["black_holes"]["rates_msun_yr"]
            == sync["black_holes"]["rates_msun_yr"])


# ── The real run ─────────────────────────────────────────────────────────────

REAL = Path("/Users/fvitello/Downloads/DemoData/Gadget/snap_148_adamiano")


@pytest.mark.skipif(not (REAL / "snap_148.0").is_file(),
                    reason="the Trieste snap_148 run is not on this machine")
@pytest.mark.asyncio
async def test_the_trieste_run_is_a_zoom_in_with_accreting_black_holes(client, auth_headers):
    bh = await _open(client, auth_headers, REAL / "snap_148.0", 5)
    out = await _ask(client, auth_headers, dataset_id=bh, bh_dataset_id=bh)
    assert out["valid"], out["error"]
    holes, volume = out["black_holes"], out["volume"]
    rates = np.array(holes["rates_msun_yr"])
    print("snap_148:", {k: holes[k] for k in ("n_total", "n_accreting", "n_not_accreting")},
          f"rates {rates.min():.3g} - {rates.max():.3g} Msun/yr, sum {rates.sum():.3g};",
          {k: volume[k] for k in ("edge_mpc_h", "volume_mpc3", "volume_mpc_h3",
                                  "low_resolution_particles")}, out["timing_s"])
    assert holes["n_total"] == 2625 and holes["n_accreting"] > 0
    assert volume["zoom_suspected"] and volume["edge_mpc_h"] == pytest.approx(1000.0)
    assert volume["volume_mpc_h3"] == pytest.approx(1.0e9)
    # The luminosity function's range and the stellar masses of the catalogue, for the record.
    log_l = np.log10(0.1 * rates * 1.989e33 / 3.15576e7 * 2.99792458e10 ** 2)
    counts, edges = np.histogram(log_l, bins=np.arange(np.floor(log_l.min()), 48.5, 4.0))
    print("log L_bol range", float(log_l.min()), float(log_l.max()), "counts per 4 dex:", counts)
    top = log_l > 44
    print(f"{int(top.sum())} black holes above 1e44 erg/s (eps 0.1); "
          f"brightest {10 ** log_l.max():.3g} erg/s")
    cat = await _open(client, auth_headers, REAL / "group" / "group_tab_148.0", 0, "csv")
    table = (await client.post("/v1/catalogue/object_properties", json={
        "catalogue_dataset_id": cat, "membership": "catalogue"}, headers=auth_headers)).json()
    assert table["valid"], table["error"]
    mstar = np.array([np.nan if v is None else v for v in table["table"]["stellar_mass_msun"]])
    log_m = np.log10(mstar[mstar > 0])
    smf, _ = np.histogram(log_m, bins=np.arange(8.0, 13.5, 0.5))
    print(f"{len(log_m)} of {table['rows']} groups have stars; per 0.5 dex from 8: {smf.tolist()};"
          f" max M* {10 ** log_m.max():.3g} Msun")
