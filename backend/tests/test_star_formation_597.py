"""Profiles and star formation of one object (issue #597, backend): the cosmic
clock against astropy for the snapshot's own cosmology, the history's mass
closure and rate definition, the instantaneous rate, the radii in physical kpc
and in units of R_200, the route and its task with FITS/CSV exports, and the
real Trieste run (snap_148, group 0) when it is on the machine."""
from __future__ import annotations

import asyncio
import importlib.util
import math
import threading
from pathlib import Path

import numpy as np
import pytest

from app import gadget_snapshot as gs
from app import star_formation as sf

_GEN_PATH = Path(__file__).resolve().parents[1] / "scripts" / "generate_demo_data.py"
spec = importlib.util.spec_from_file_location("generate_demo_data_sfh", _GEN_PATH)
G = importlib.util.module_from_spec(spec)
spec.loader.exec_module(G)

MASS_TABLE = [0.0, G.GADGET_DM_MASS, 0.0, 0.0, 0.0, 0.0]
A_SNAP, HUBBLE, OMEGA0, OMEGA_L = 0.8, 0.7, 0.3, 0.7
BOX = 1000.0
CENTRE = G.GADGET_HALO["centre"]


@pytest.fixture(autouse=True)
def _no_units_env(monkeypatch):
    monkeypatch.delenv(gs.UNITS_ENV, raising=False)
    gs._cached_snapshot.cache_clear()


# ── The clock ────────────────────────────────────────────────────────────────

@pytest.mark.parametrize("omega0,omega_l,h", [
    (0.24, 0.76, 0.72),        # the Trieste run
    (0.3, 0.7, 0.7),
    (0.3, 0.5, 0.7),           # open: curvature
    (1.0, 0.0, 0.5),           # Einstein-de Sitter
])
def test_the_clock_matches_astropy_for_the_snapshots_cosmology(omega0, omega_l, h):
    from astropy.cosmology import LambdaCDM
    cosmo = LambdaCDM(H0=100 * h, Om0=omega0, Ode0=omega_l, Tcmb0=0)
    clock = sf.CosmicClock(omega0, omega_l, h, 1.0)
    a = np.array([1e-3, 0.01, 0.1, 0.25, 0.5, 0.8, 1.0])
    expected = cosmo.age(1.0 / a - 1.0).to("Myr").value
    np.testing.assert_allclose(clock.time_myr(a), expected, rtol=5e-7)
    # The lookback time of a star formed at a_form, seen at a_snap.
    lookback = clock.time_myr(1.0) - clock.time_myr(0.5)
    assert lookback == pytest.approx(cosmo.lookback_time(1.0).to("Myr").value, rel=5e-7)


def test_einstein_de_sitter_has_its_analytic_age():
    # t = 2 / (3 H0) a^1.5 with 1 / H0 = 9.7779 Gyr / h
    clock = sf.CosmicClock(1.0, 0.0, 1.0, 1.0)
    a = np.array([0.1, 0.5, 1.0])
    hubble_time = 3.0856775814913673e19 / 100.0 / 3.15576e7 / 1e6
    np.testing.assert_allclose(clock.time_myr(a), 2.0 / 3.0 * hubble_time * a ** 1.5, rtol=1e-8)


@pytest.mark.parametrize("omega0,omega_l,h", [(0.24, 0.76, 0.72), (0.3, 0.5, 0.7)])
def test_the_clock_matches_a_tight_quadrature_of_the_definition(omega0, omega_l, h):
    # astropy integrates to ~1e-7; the definition integrated to 1e-13 shows
    # what the clock itself is accurate to.
    from scipy.integrate import quad
    omega_k = 1.0 - omega0 - omega_l
    hubble_time = 3.0856775814913673e19 / (100.0 * h) / 3.15576e7 / 1e6
    clock = sf.CosmicClock(omega0, omega_l, h, 1.0)
    for a in (0.01, 0.1, 0.5, 0.8, 1.0):
        exact = hubble_time * quad(
            lambda x: 1.0 / math.sqrt(omega0 / x + omega_k + omega_l * x * x), 0.0, a,
            epsabs=0, epsrel=1e-13)[0]
        assert float(clock.time_myr(a)) == pytest.approx(exact, rel=1e-10)


def test_the_clock_refuses_what_has_no_expansion_history():
    with pytest.raises(ValueError):
        sf.CosmicClock(0.0, 0.7, 0.7)
    with pytest.raises(ValueError):
        sf.CosmicClock(0.3, 0.7, 0.0)
    with pytest.raises(ValueError):
        sf.CosmicClock(0.3, float("nan"), 0.7)


def test_the_history_edges_end_at_the_age_and_are_bounded():
    edges = sf.history_edges(13920.0, 500.0)
    assert edges[0] == 0.0 and edges[-1] == 13920.0 and len(edges) == 29
    assert np.all(np.diff(edges)[:-1] == 500.0) and np.diff(edges)[-1] == pytest.approx(420.0)
    assert len(sf.history_edges(1000.0, 1000.0)) == 2        # exact multiple: no empty last bin
    with pytest.raises(ValueError, match="at most"):
        sf.history_edges(13920.0, 0.1)
    with pytest.raises(ValueError):
        sf.history_edges(13920.0, 0.0)


# ── The history and the rate, on chunks ──────────────────────────────────────

def _chunks(columns: dict, size: int = 700):
    n = len(next(iter(columns.values())))

    def factory():
        for start in range(0, n, size):
            stop = min(n, start + size)
            yield {k: v[start:stop] for k, v in columns.items()}, stop / n
    return factory


def _stars(seed=3, n=5000):
    rng = np.random.default_rng(seed)
    pos = rng.uniform(-60, 60, (n, 3)) + np.array([500.0, 500.0, 500.0])
    return {"x": pos[:, 0], "y": pos[:, 1], "z": pos[:, 2],
            "age": rng.uniform(0.02, A_SNAP, n), "m": rng.uniform(0.5, 1.5, n)}


def test_the_history_follows_astropy_binning_and_closes_in_mass():
    from astropy.cosmology import LambdaCDM
    stars = _stars()
    clock = sf.CosmicClock(OMEGA0, OMEGA_L, HUBBLE, A_SNAP)
    centre, radius, width, factor = [500.0, 500.0, 500.0], 40.0, 250.0, 1.0e10 / HUBBLE
    out = sf.star_formation_history(
        _chunks(stars), pos_fields=["x", "y", "z"], centre=centre, periods=[None] * 3,
        radius=radius, age_field="age", mass_field="m", mass_factor=factor, clock=clock,
        a_snap=A_SNAP, bin_width_myr=width)
    # By hand with astropy: stars inside the sphere, lookback from the snapshot.
    cosmo = LambdaCDM(H0=100 * HUBBLE, Om0=OMEGA0, Ode0=OMEGA_L, Tcmb0=0)
    d = np.sqrt((stars["x"] - 500) ** 2 + (stars["y"] - 500) ** 2 + (stars["z"] - 500) ** 2)
    inside = d <= radius
    lookback = (cosmo.age(1 / A_SNAP - 1).to("Myr").value
                - cosmo.age(1 / stars["age"][inside] - 1).to("Myr").value)
    edges = np.array(out["lookback_edges_myr"])
    expected, _ = np.histogram(lookback, bins=edges, weights=stars["m"][inside] * factor)
    np.testing.assert_allclose(out["mass_msun"], expected, rtol=1e-6, atol=1e-3)
    # Closure: the histogram times the widths is the mass formed in the aperture.
    widths = np.diff(edges)
    assert sum(r * w * 1e6 for r, w in zip(out["sfr_msun_yr"], widths)) == pytest.approx(
        float(stars["m"][inside].sum()) * factor, rel=1e-12)
    assert out["binned_mass_msun"] == pytest.approx(float(stars["m"][inside].sum()) * factor)
    assert out["selected_rows"] == out["binned_rows"] == int(inside.sum())
    assert sum(out["count"]) == int(inside.sum())
    # Edges: the last bin ends at the age of the universe at the snapshot, and
    # cosmic time is the snapshot's age less the lookback.
    assert edges[-1] == pytest.approx(out["snapshot_cosmic_time_myr"])
    np.testing.assert_allclose(out["cosmic_edges_myr"],
                               out["snapshot_cosmic_time_myr"] - edges)
    assert all(m >= 0 for m in out["mass_msun"])
    # Mass assembled up to each bin's cosmic end; the last (oldest) bin's end is its own.
    assert out["cumulative_mass_msun"][0] == pytest.approx(out["binned_mass_msun"])
    assert out["cumulative_mass_msun"][-1] == pytest.approx(out["mass_msun"][-1])


def test_the_history_does_not_depend_on_the_chunk_size_or_a_periodic_wrap():
    stars = _stars(seed=8)
    # A centre near the box face: the aperture wraps round it.
    stars["x"] = (stars["x"] - 500.0) % BOX                  # stars around x = 0 / 1000
    clock = sf.CosmicClock(OMEGA0, OMEGA_L, HUBBLE, A_SNAP)

    def run(size):
        return sf.star_formation_history(
            _chunks(stars, size), pos_fields=["x", "y", "z"], centre=[0.0, 500.0, 500.0],
            periods=[BOX, BOX, BOX], radius=35.0, age_field="age", mass_field="m",
            mass_factor=1.0, clock=clock, a_snap=A_SNAP, bin_width_myr=500.0)
    one, many = run(10_000), run(333)
    assert one["mass_msun"] == pytest.approx(many["mass_msun"], rel=1e-12)
    dx = np.abs((stars["x"] + BOX / 2) % BOX - BOX / 2)
    d = np.sqrt(dx ** 2 + (stars["y"] - 500) ** 2 + (stars["z"] - 500) ** 2)
    assert one["selected_rows"] == int((d <= 35.0).sum()) > 0


def test_stars_without_a_valid_age_or_mass_are_counted_apart():
    stars = _stars(n=300)
    stars["age"][0], stars["age"][1], stars["age"][2] = 0.0, np.nan, A_SNAP * 1.5   # no valid a_form
    stars["age"][3] = A_SNAP * (1 + 1e-9)       # rounding of the scale factor: kept, in bin 0
    stars["m"][4] = np.nan                       # no valid mass
    clock = sf.CosmicClock(OMEGA0, OMEGA_L, HUBBLE, A_SNAP)
    out = sf.star_formation_history(
        _chunks(stars), pos_fields=["x", "y", "z"], centre=[500.0] * 3, periods=[None] * 3,
        radius=1e9, age_field="age", mass_field="m", mass_factor=2.0, clock=clock,
        a_snap=A_SNAP, bin_width_myr=1000.0)
    assert out["selected_rows"] == 300
    assert out["invalid_age_rows"] == 3 and out["invalid_mass_rows"] == 1
    assert out["binned_rows"] + out["invalid_age_rows"] + out["invalid_mass_rows"] == 300
    good = np.isfinite(stars["m"])
    total = float(stars["m"][good].sum()) * 2.0
    assert out["binned_mass_msun"] + out["invalid_age_mass_msun"] == pytest.approx(total)
    assert out["count"][0] >= 1


def test_the_instantaneous_rate_is_the_sum_inside_the_aperture():
    rng = np.random.default_rng(2)
    n = 4000
    pos = rng.uniform(-50, 50, (n, 3)) + 500.0
    sfr = np.where(rng.random(n) < 0.3, rng.uniform(0.1, 3.0, n), 0.0)
    gas = {"x": pos[:, 0], "y": pos[:, 1], "z": pos[:, 2], "sfr": sfr,
           "mass": rng.uniform(1.0, 2.0, n)}
    out = sf.instantaneous_sfr(
        _chunks(gas), pos_fields=["x", "y", "z"], centre=[500.0] * 3, periods=[None] * 3,
        radius=30.0, sfr_field="sfr", mass_field="mass", sfr_factor=1.0, mass_factor=10.0)
    inside = np.linalg.norm(pos - 500.0, axis=1) <= 30.0
    assert out["sfr_msun_yr"] == pytest.approx(float(sfr[inside].sum()))
    assert out["gas_rows"] == int(inside.sum())
    assert out["star_forming_rows"] == int((sfr[inside] > 0).sum())
    assert out["gas_mass_msun"] == pytest.approx(float(gas["mass"][inside].sum()) * 10.0)
    assert out["star_forming_gas_mass_msun"] == pytest.approx(
        float(gas["mass"][inside & (sfr > 0)].sum()) * 10.0)
    # Nothing in the aperture: a rate of 0, not an error.
    none = sf.instantaneous_sfr(
        _chunks(gas), pos_fields=["x", "y", "z"], centre=[0.0] * 3, periods=[None] * 3,
        radius=1.0, sfr_field="sfr", mass_field="mass", sfr_factor=1.0, mass_factor=1.0)
    assert none["sfr_msun_yr"] == 0.0 and none["gas_rows"] == 0


def test_a_stopped_pass_raises_cancelled():
    stop = threading.Event()
    stop.set()
    with pytest.raises(sf.ProfileCancelled):
        sf.instantaneous_sfr(
            _chunks(_stars()), pos_fields=["x", "y", "z"], centre=[500.0] * 3,
            periods=[None] * 3, radius=10.0, sfr_field="age", mass_field="", sfr_factor=1.0,
            mass_factor=1.0, stop=stop)


def test_the_tables_are_written_with_their_units(tmp_path):
    from astropy.io import fits
    import pandas as pd
    clock = sf.CosmicClock(OMEGA0, OMEGA_L, HUBBLE, A_SNAP)
    stars = _stars(n=800)
    out = sf.star_formation_history(
        _chunks(stars), pos_fields=["x", "y", "z"], centre=[500.0] * 3, periods=[None] * 3,
        radius=1e9, age_field="age", mass_field="m", mass_factor=1e3, clock=clock,
        a_snap=A_SNAP, bin_width_myr=1000.0)
    sf.write_history_fits(tmp_path / "h.fits", out, cards=[("SNAPPATH", "/data/café/snap.0")],
                          notes=["a note\nwith a line break"])
    with fits.open(tmp_path / "h.fits") as hdul:
        table = hdul["SFH"]
        assert table.columns["SFR"].unit == "Msun/yr" and table.columns["LOOKBACK_LO"].unit == "Myr"
        assert np.sum(table.data["MASS_FORMED"]) == pytest.approx(out["binned_mass_msun"])
        assert table.header["NBINNED"] == out["binned_rows"]
        assert table.header["SNAPPATH"].startswith("/data/caf")
    sf.write_history_csv(tmp_path / "h.csv", out, comments=["centre: a\nb"])
    frame = pd.read_csv(tmp_path / "h.csv", comment="#")
    assert list(frame["count"]) == out["count"] and len(frame) == out["bins"]
    np.testing.assert_allclose(frame["sfr"], out["sfr_msun_yr"], rtol=1e-12)
    # Cosmic time runs forward: a bin's cosmic start is the next one's end.
    assert frame["cosmic_lo"].iloc[1] == pytest.approx(frame["cosmic_hi"].iloc[2])


# ── Through the routes, on a synthetic snapshot ──────────────────────────────

def _write(tmp_path, *, with_initial_mass=True, seed=5, name="snap_002", time=A_SNAP):
    parts = G.gadget_halo_particles(np.random.default_rng(seed))
    rng = np.random.default_rng(seed + 1)
    ng, ns = len(parts[0]["POS"]), len(parts[4]["POS"])
    star_forming = rng.random(ng) < 0.4
    parts[0]["SFR"] = np.where(star_forming, rng.uniform(0.05, 2.0, ng), 0.0)
    parts[4]["AGE"] = rng.uniform(0.05, A_SNAP, ns)
    if with_initial_mass:
        parts[4]["iM"] = parts[4]["MASS"] * 1.4
    files = G.write_gadget(tmp_path / "run" / name, parts, num_files=2, mass_table=MASS_TABLE,
                           time=time, hubble=HUBBLE, omega0=OMEGA0, omega_l=OMEGA_L, box=BOX)
    gs._cached_snapshot.cache_clear()
    return files, parts


async def _open(client, headers, path, ptype):
    out = (await client.post("/v1/catalogue/open",
                             json={"path": f"{path}::gadget-type={ptype}", "format": "gadget"},
                             headers=headers)).json()
    assert out["valid"], out
    return out


def _expected(parts, centre, radius_code):
    pos = np.asarray(parts[4]["POS"], dtype=np.float32).astype(np.float64)
    d = np.linalg.norm(pos - centre, axis=1)
    return d <= radius_code


@pytest.mark.asyncio
async def test_the_route_gives_the_rate_and_the_history_of_an_aperture(
        client, auth_headers, tmp_path):
    files, parts = _write(tmp_path)
    gas = await _open(client, auth_headers, files[0], 0)
    stars = await _open(client, auth_headers, files[0], 4)
    centre = [CENTRE, CENTRE, CENTRE]
    kpc_per_code = A_SNAP / HUBBLE
    aperture_kpc = 30.0 * kpc_per_code           # 30 code units
    out = (await client.post("/v1/catalogue/star_formation", json={
        "gas_dataset_id": gas["dataset_id"], "star_dataset_id": stars["dataset_id"],
        "centre": {"mode": "point", "point": centre}, "aperture": aperture_kpc,
        "radius_unit": "kpc", "bin_width_myr": 700.0}, headers=auth_headers)).json()
    assert out["valid"], out["error"]
    assert out["aperture"]["radius_table"] == pytest.approx(30.0)
    assert out["aperture"]["radius_kpc"] == pytest.approx(aperture_kpc)
    # Rate: the gas SFR block, in Msun/yr, inside 30 code units.
    gpos = np.asarray(parts[0]["POS"], dtype=np.float32).astype(np.float64)
    inside = np.linalg.norm(gpos - centre, axis=1) <= 30.0
    sfr = np.asarray(parts[0]["SFR"], dtype=np.float32).astype(np.float64)
    assert out["sfr"]["sfr_msun_yr"] == pytest.approx(float(sfr[inside].sum()), rel=1e-6)
    assert out["sfr"]["gas_rows"] == int(inside.sum()) > 0
    # History: the initial mass (1.4 x the current), in Msun.
    sel = _expected(parts, centre, 30.0)
    mass = np.asarray(parts[4]["MASS"], dtype=np.float32).astype(np.float64)
    formed = float(mass[sel].sum()) * 1.4 * 1e10 / HUBBLE
    h = out["history"]
    assert h["mass_field"] == "initial_mass"
    assert h["binned_mass_msun"] == pytest.approx(formed, rel=1e-5)
    widths = np.diff(h["lookback_edges_myr"])
    assert float(np.sum(np.array(h["sfr_msun_yr"]) * widths * 1e6)) == pytest.approx(
        formed, rel=1e-5)
    assert h["selected_rows"] == int(sel.sum()) == h["binned_rows"]
    assert out["cosmology"]["omega0"] == OMEGA0 and out["cosmology"]["hubble_param"] == HUBBLE
    # The aperture in table units gives the same answer.
    again = (await client.post("/v1/catalogue/star_formation", json={
        "star_dataset_id": stars["dataset_id"], "centre": {"mode": "point", "point": centre},
        "aperture": 30.0, "radius_unit": "table", "bin_width_myr": 700.0},
        headers=auth_headers)).json()
    assert again["valid"] and again["sfr"] is None
    assert again["history"]["mass_msun"] == pytest.approx(h["mass_msun"], rel=1e-12)


@pytest.mark.asyncio
async def test_without_initial_mass_the_current_mass_is_used_and_said(
        client, auth_headers, tmp_path):
    files, parts = _write(tmp_path, with_initial_mass=False)
    stars = await _open(client, auth_headers, files[0], 4)
    out = (await client.post("/v1/catalogue/star_formation", json={
        "star_dataset_id": stars["dataset_id"],
        "centre": {"mode": "point", "point": [CENTRE] * 3}, "aperture": 400.0,
        "radius_unit": "table"}, headers=auth_headers)).json()
    assert out["valid"], out["error"]
    assert out["history"]["mass_field"] == "mass"
    assert "underestimated" in out["history"]["mass_definition"]
    total = float(np.asarray(parts[4]["MASS"], dtype=np.float32).astype(np.float64).sum())
    assert out["history"]["binned_mass_msun"] == pytest.approx(total * 1e10 / HUBBLE, rel=1e-5)
    # The request can name the column.
    named = (await client.post("/v1/catalogue/star_formation", json={
        "star_dataset_id": stars["dataset_id"], "mass_field": "mass",
        "centre": {"mode": "point", "point": [CENTRE] * 3}, "aperture": 400.0,
        "radius_unit": "table"}, headers=auth_headers)).json()
    assert named["valid"] and "the column the request names" in named["history"]["mass_definition"]


@pytest.mark.asyncio
async def test_refusals_say_what_is_missing(client, auth_headers, tmp_path, monkeypatch):
    files, _ = _write(tmp_path)
    gas = await _open(client, auth_headers, files[0], 0)
    stars = await _open(client, auth_headers, files[0], 4)
    base = {"centre": {"mode": "point", "point": [CENTRE] * 3}, "aperture": 10.0,
            "radius_unit": "table"}

    async def ask(**extra):
        return (await client.post("/v1/catalogue/star_formation", json={**base, **extra},
                                  headers=auth_headers)).json()
    assert "Give gas_dataset_id" in (await ask())["error"]
    # Gas has no age, stars have no sfr.
    assert "no 'age'" in (await ask(star_dataset_id=gas["dataset_id"]))["error"]
    assert "no 'sfr'" in (await ask(gas_dataset_id=stars["dataset_id"]))["error"]
    # No search for a centre.
    bad = await ask(star_dataset_id=stars["dataset_id"], centre={"mode": "shrinking_sphere"})
    assert "known centre" in bad["error"]
    # An aperture of half the box or more would miss particles (minimum image).
    bad = await ask(star_dataset_id=stars["dataset_id"], aperture=500.0)
    assert "half the box" in bad["error"]
    # Gas and stars of two different snapshots are not mixed.
    other_files, _ = _write(tmp_path, seed=9, name="snap_003", time=0.6)
    other = await _open(client, auth_headers, other_files[0], 4)
    bad = await ask(gas_dataset_id=gas["dataset_id"], star_dataset_id=other["dataset_id"])
    assert "different snapshots" in bad["error"]
    # Too many bins.
    bad = await ask(star_dataset_id=stars["dataset_id"], bin_width_myr=0.01)
    assert "at most" in bad["error"]
    # A run that is not comoving stores no scale factors.
    monkeypatch.setenv(gs.UNITS_ENV, "comoving=0")
    gs._cached_snapshot.cache_clear()
    flat = await _open(client, auth_headers, files[0], 4)
    bad = await ask(star_dataset_id=flat["dataset_id"])
    assert "comoving" in bad["error"]


@pytest.mark.asyncio
async def test_the_task_exports_fits_and_csv_and_a_cancel_leaves_no_file(
        client, auth_headers, tmp_path, _isolated_exports, monkeypatch):
    from astropy.io import fits
    import pandas as pd
    files, _ = _write(tmp_path)
    gas = await _open(client, auth_headers, files[0], 0)
    stars = await _open(client, auth_headers, files[0], 4)
    body = {"gas_dataset_id": gas["dataset_id"], "star_dataset_id": stars["dataset_id"],
            "centre": {"mode": "point", "point": [CENTRE] * 3}, "aperture": 40.0,
            "radius_unit": "table", "bin_width_myr": 1000.0,
            "export_formats": ["fits", "csv"], "export_basename": "obj"}
    created = (await client.post("/v1/tasks/star_formation", json=body,
                                 headers=auth_headers)).json()
    for _ in range(200):
        status = (await client.get(f"/v1/tasks/{created['task_id']}", headers=auth_headers)).json()
        if status["status"] != "running":
            break
        await asyncio.sleep(0.05)
    assert status["status"] == "completed" and status["operation"] == "star_formation"
    out = status["result"]
    assert out["valid"], out["error"]
    assert {e["format"] for e in out["exports"]} == {"fits", "csv"}
    names = {e["format"]: e["workspace_filename"] for e in out["exports"]}
    with fits.open(_isolated_exports / names["fits"]) as hdul:
        table = hdul["SFH"]
        assert np.sum(table.data["MASS_FORMED"]) == pytest.approx(
            out["history"]["binned_mass_msun"])
        assert table.header["APERTURE"] == pytest.approx(40.0)
        assert table.header["OMEGA0"] == pytest.approx(OMEGA0)
        assert table.header["MASSFLD"] == "initial_mass"
    frame = pd.read_csv(_isolated_exports / names["csv"], comment="#")
    assert len(frame) == out["history"]["bins"]
    # A cancelled run removes what it wrote.
    for f in _isolated_exports.iterdir():
        f.unlink()
    from app.routers import star_formation as route
    stop = threading.Event()
    real = route.sf.write_history_fits

    def write_then_cancel(*args, **kwargs):
        real(*args, **kwargs)
        stop.set()
    monkeypatch.setattr(route.sf, "write_history_fits", write_then_cancel)
    request = route.StarFormationRequest(**body)
    response = route.StarFormationResponse(**out)
    with pytest.raises(route.pp.ProfileCancelled):
        route._export_history({"path": "snap"}, request, response, stop)
    assert list(_isolated_exports.iterdir()) == []
    # What a cancelled task's result left behind is removed by its discard.
    done = route._export_history({"path": "snap"}, request, response, None)
    assert len(list(_isolated_exports.iterdir())) == 2
    route._discard(route.StarFormationResponse(valid=True, error="", exports=done))
    assert list(_isolated_exports.iterdir()) == []


# ── Radii in physical kpc and in units of R_200 ──────────────────────────────

def _gas_profile_body(dataset_id, **extra):
    return {"dataset_id": dataset_id, "columns": ["temperature", "entropy", "radial_velocity"],
            "centre": {"mode": "point", "point": [CENTRE] * 3}, "period": BOX, "bins": 8,
            **extra}


@pytest.mark.asyncio
async def test_profile_radii_in_physical_kpc_match_the_table_units(client, auth_headers, tmp_path):
    files, _ = _write(tmp_path)
    gas = await _open(client, auth_headers, files[0], 0)
    kpc = A_SNAP / HUBBLE
    code = (await client.post("/v1/catalogue/profile", json=_gas_profile_body(
        gas["dataset_id"], r_min=10.0, r_max=300.0), headers=auth_headers)).json()
    phys = (await client.post("/v1/catalogue/profile", json=_gas_profile_body(
        gas["dataset_id"], r_min=10.0 * kpc, r_max=300.0 * kpc, radius_unit="kpc"),
        headers=auth_headers)).json()
    assert code["valid"] and phys["valid"], (code["error"], phys["error"])
    np.testing.assert_allclose(phys["profile"]["r_hi"], code["profile"]["r_hi"], rtol=1e-12)
    assert phys["profile"]["mass"] == code["profile"]["mass"]
    axis = phys["profile"]["radius_axis"]
    assert axis["unit"] == "kpc" and axis["factor"] == pytest.approx(kpc)
    np.testing.assert_allclose(axis["r_hi"], np.array(phys["profile"]["r_hi"]) * kpc, rtol=1e-12)
    assert axis["r_hi"][-1] == pytest.approx(300.0 * kpc)
    assert "radius_axis" not in code["profile"]
    assert "kpc" in phys["provenance"]["radius_unit"]
    # The gas of an object: temperature, entropy and radial velocity are there.
    for name in ("temperature", "entropy", "radial_velocity"):
        assert phys["profile"]["columns"][name]["mean"][3] is not None
    # Projected surface density in annuli along a chosen axis: the cylindrical profile.
    cyl = (await client.post("/v1/catalogue/profile", json=_gas_profile_body(
        gas["dataset_id"], geometry="cylindrical", axis=[0, 0, 1], columns=[],
        r_min=10.0 * kpc, r_max=300.0 * kpc, radius_unit="kpc"), headers=auth_headers)).json()
    assert cyl["valid"], cyl["error"]
    assert cyl["profile"]["surface_density"][0] > 0
    assert cyl["profile"]["radius_axis"]["r_lo"][0] == pytest.approx(10.0 * kpc)
    assert cyl["profile"]["axis"]["vector"] == [0.0, 0.0, 1.0]
    # An axial profile's heights are converted too.
    axial = (await client.post("/v1/catalogue/profile", json=_gas_profile_body(
        gas["dataset_id"], geometry="axial", axis=[0, 0, 1], columns=[], z_min=-100.0 * kpc,
        z_max=100.0 * kpc, radius_unit="kpc"), headers=auth_headers)).json()
    assert axial["valid"], axial["error"]
    assert axial["profile"]["z_lo"][0] == pytest.approx(-100.0)
    assert axial["profile"]["radius_axis"]["z_lo"][0] == pytest.approx(-100.0 * kpc)


@pytest.mark.asyncio
async def test_profile_radii_in_units_of_r200_from_the_target_row(client, auth_headers, tmp_path):
    files, _ = _write(tmp_path)
    gas = await _open(client, auth_headers, files[0], 0)
    csv = tmp_path / "groups.csv"
    csv.write_text(f"x,y,z,group_r_crit200\n{CENTRE},{CENTRE},{CENTRE},200.0\n"
                   f"{CENTRE},{CENTRE},{CENTRE},0.0\n")
    cat = (await client.post("/v1/catalogue/open", json={"path": str(csv), "format": "csv"},
                             headers=auth_headers)).json()
    assert cat["valid"], cat
    target = {"mode": "target", "target_dataset_id": cat["dataset_id"], "target_row": 0}
    out = (await client.post("/v1/catalogue/profile", json=_gas_profile_body(
        gas["dataset_id"], centre=target, r_min=0.05, r_max=1.0, radius_unit="r200"),
        headers=auth_headers)).json()
    assert out["valid"], out["error"]
    assert out["profile"]["r_hi"][-1] == pytest.approx(200.0)
    assert out["profile"]["radius_axis"]["r_hi"][-1] == pytest.approx(1.0)
    assert out["profile"]["radius_axis"]["unit"] == "R_200"
    assert out["profile"]["radius_axis"]["r_lo"][0] == pytest.approx(0.05)
    # A given reference replaces the row's.
    given = (await client.post("/v1/catalogue/profile", json=_gas_profile_body(
        gas["dataset_id"], centre=target, r_min=0.05, r_max=1.0, radius_unit="r200",
        radius_reference=100.0), headers=auth_headers)).json()
    assert given["valid"] and given["profile"]["r_hi"][-1] == pytest.approx(100.0)
    # A row without a radius, a missing column, no target: each is explained.
    zero = (await client.post("/v1/catalogue/profile", json=_gas_profile_body(
        gas["dataset_id"], centre={**target, "target_row": 1}, r_max=1.0, radius_unit="r200"),
        headers=auth_headers)).json()
    assert not zero["valid"] and "positive R_200" in zero["error"]
    missing = (await client.post("/v1/catalogue/profile", json=_gas_profile_body(
        gas["dataset_id"], centre=target, r_max=1.0, radius_unit="r500"),
        headers=auth_headers)).json()
    assert not missing["valid"] and "legacy group_tab" in missing["error"]
    lonely = (await client.post("/v1/catalogue/profile", json=_gas_profile_body(
        gas["dataset_id"], r_max=1.0, radius_unit="r200"), headers=auth_headers)).json()
    assert not lonely["valid"] and "target centre" in lonely["error"]
    # The same aperture used for the star formation.
    stars = await _open(client, auth_headers, files[0], 4)
    sfh = (await client.post("/v1/catalogue/star_formation", json={
        "star_dataset_id": stars["dataset_id"], "centre": target, "aperture": 0.2,
        "radius_unit": "r200"}, headers=auth_headers)).json()
    assert sfh["valid"], sfh["error"]
    assert sfh["aperture"]["radius_table"] == pytest.approx(40.0)


def test_the_catalogue_radius_is_converted_to_the_particles_units():
    from app.routers import particle_profiles as route
    from app.schemas import ProfileCentre
    particles = {"component": {"physical": {"x": {"factor": 2.0, "unit": "kpc"}}}}
    centre = ProfileCentre(mode="target")
    scale = route._radius_scale(None, particles, "kpc", centre, ["x", "y", "z"], None)
    assert scale["to_table"] == pytest.approx(0.5)
    with pytest.raises(ValueError, match="declare"):
        route._radius_scale(None, {"component": {}}, "kpc", centre, ["x", "y", "z"], None)
    assert route._radius_scale(None, {}, "table", centre, ["x"], None)["to_table"] == 1.0


# ── The real run ─────────────────────────────────────────────────────────────

REAL = Path("/Users/fvitello/Downloads/DemoData/Gadget/snap_148_adamiano")


@pytest.mark.skipif(not (REAL / "group" / "group_tab_148.143").is_file(),
                    reason="the Trieste snap_148 run is not on this machine")
@pytest.mark.asyncio
async def test_star_formation_of_group_0_of_the_trieste_run(client, auth_headers, _isolated_exports):
    async def open_path(path):
        out = (await client.post("/v1/catalogue/open", json={"path": path, "format": "csv"},
                                 headers=auth_headers)).json()
        assert out["valid"], out
        return out
    cat = await open_path(f"{REAL / 'group' / 'group_tab_148.0'}{gs.REF_SEP}0")
    gas = await open_path(f"{REAL / 'snap_148.0'}{gs.REF_SEP}0")
    stars = await open_path(f"{REAL / 'snap_148.0'}{gs.REF_SEP}4")
    target = {"mode": "target", "target_dataset_id": cat["dataset_id"], "target_row": 0}
    out = (await client.post("/v1/catalogue/star_formation", json={
        "gas_dataset_id": gas["dataset_id"], "star_dataset_id": stars["dataset_id"],
        "centre": target, "aperture": 1000.0, "radius_unit": "kpc", "bin_width_myr": 500.0,
        "export_formats": ["csv"]}, headers=auth_headers)).json()
    assert out["valid"], out["error"]
    h = out["history"]
    # The run's own cosmology: Omega_0 0.24, Omega_Lambda 0.76, h 0.72, a = 1.
    assert out["cosmology"]["omega0"] == 0.24 and out["cosmology"]["hubble_param"] == 0.72
    from astropy.cosmology import LambdaCDM
    age = LambdaCDM(H0=72.0, Om0=0.24, Ode0=0.76, Tcmb0=0).age(0).to("Myr").value
    assert h["snapshot_cosmic_time_myr"] == pytest.approx(age, rel=1e-7)
    assert h["mass_field"] == "initial_mass"
    # Shape: stars formed (millions of them), no negative rate, every formation
    # time inside the age of the universe, closure of mass and rows.
    assert h["selected_rows"] > 1_000_000 and h["selected_rows"] == h["binned_rows"]
    assert h["invalid_age_rows"] == 0 and h["invalid_mass_rows"] == 0
    assert min(h["sfr_msun_yr"]) >= 0 and sum(h["count"]) == h["binned_rows"]
    assert h["lookback_edges_myr"][0] == 0.0
    assert h["lookback_edges_myr"][-1] == pytest.approx(age, rel=1e-7)
    widths = np.diff(h["lookback_edges_myr"])
    assert float(np.sum(np.array(h["sfr_msun_yr"]) * widths * 1e6)) == pytest.approx(
        h["binned_mass_msun"], rel=1e-10)
    assert out["sfr"]["sfr_msun_yr"] >= 0 and out["sfr"]["gas_rows"] > 1_000_000
    # The same aperture in table units (1000 kpc physical = 720 kpc/h, a = 1).
    inner = (await client.post("/v1/catalogue/star_formation", json={
        "star_dataset_id": stars["dataset_id"], "centre": target, "aperture": 50.0,
        "radius_unit": "kpc", "bin_width_myr": 500.0}, headers=auth_headers)).json()
    assert inner["valid"], inner["error"]
    assert inner["aperture"]["radius_table"] == pytest.approx(36.0)
    assert inner["history"]["binned_rows"] == 4076
    assert inner["history"]["binned_mass_msun"] == pytest.approx(1.02187e10, rel=1e-4)
