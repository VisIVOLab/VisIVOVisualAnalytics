"""The density-temperature phase diagram of all the gas of a Gadget snapshot
(issue #594, backend): the derived n_H and overdensity columns against hand
computation, the diagram out of core on format 1, format 2 and HDF5
snapshots, its mass closure, the mass-fraction contour levels, and the FITS
and CSV exports with their provenance."""
from __future__ import annotations

import importlib.util
import math
from pathlib import Path

import numpy as np
import pytest

from app import gadget_snapshot as gs
from app import particle_profiles as pp

_GEN_PATH = Path(__file__).resolve().parents[1] / "scripts" / "generate_demo_data.py"
spec = importlib.util.spec_from_file_location("generate_demo_data_phase", _GEN_PATH)
G = importlib.util.module_from_spec(spec)
spec.loader.exec_module(G)
MASS_TABLE = [0.0, G.GADGET_DM_MASS, 0.0, 0.0, 0.0, 0.0]
OMEGA_B = 0.045

# Constants of the hand computation, written out here and not imported, so
# that a change of the module's value is noticed.
M_P, G_CGS, KPC, MSUN = 1.67262192e-24, 6.6743e-8, 3.085678e21, 1.989e33


@pytest.fixture(autouse=True)
def _no_units_env(monkeypatch):
    monkeypatch.delenv(gs.UNITS_ENV, raising=False)
    gs._cached_snapshot.cache_clear()


def _write(tmp_path, *, fmt=2, num_files=1, time=0.5, hubble=0.7, omega_b=OMEGA_B,
           folder="run/snapdir", seed=5):
    """A gas-and-friends snapshot, with the run's parameter file (and so
    OmegaBaryon) one folder up when ``omega_b`` is given."""
    parts = G.gadget_halo_particles(np.random.default_rng(seed))
    files = G.write_gadget(tmp_path / folder / "snap_002", parts, fmt=fmt,
                           num_files=num_files, mass_table=MASS_TABLE, time=time,
                           hubble=hubble)
    if omega_b is not None:
        (tmp_path / folder).parent.joinpath("parameters-usedvalues").write_text(
            "UnitLength_in_cm 3.085678e21\nUnitMass_in_g 1.989e43\n"
            f"UnitVelocity_in_cm_per_s 1e5\nComovingIntegrationOn 1\nOmegaBaryon {omega_b}\n")
    gs._cached_snapshot.cache_clear()
    return files, parts


def _write_hdf5(tmp_path, *, omega_b=OMEGA_B, n=3000, seed=9):
    h5py = pytest.importorskip("h5py")
    rng = np.random.default_rng(seed)
    path = tmp_path / "gas.hdf5"
    with h5py.File(path, "w") as h:
        hd = h.create_group("Header")
        hd.attrs["NumPart_ThisFile"] = np.array([n, 0, 0, 0, 0, 0], dtype=np.int32)
        hd.attrs["NumPart_Total"] = np.array([n, 0, 0, 0, 0, 0], dtype=np.uint32)
        hd.attrs["NumPart_Total_HighWord"] = np.zeros(6, dtype=np.uint32)
        hd.attrs["MassTable"] = np.zeros(6)
        hd.attrs["NumFilesPerSnapshot"] = 1
        hd.attrs["BoxSize"] = 1000.0
        hd.attrs["Time"], hd.attrs["Redshift"] = 0.5, 1.0
        hd.attrs["HubbleParam"], hd.attrs["Omega0"], hd.attrs["OmegaLambda"] = 0.7, 0.3, 0.7
        params = h.create_group("Parameters")
        params.attrs["ComovingIntegrationOn"] = 1
        if omega_b is not None:
            params.attrs["OmegaBaryon"] = omega_b
        g = h.create_group("PartType0")
        g.create_dataset("Coordinates", data=rng.uniform(0, 1000, (n, 3)).astype("f4"))
        g.create_dataset("Velocities", data=rng.normal(0, 100, (n, 3)).astype("f4"))
        g.create_dataset("Masses", data=rng.uniform(1e-4, 2e-4, n).astype("f4"))
        g.create_dataset("ParticleIDs", data=np.arange(n, dtype="u4"))
        g.create_dataset("InternalEnergy", data=rng.uniform(50, 5000, n).astype("f4"))
        g.create_dataset("Density", data=10 ** rng.uniform(-6, 0, n).astype("f4"))
        g.create_dataset("ElectronAbundance", data=np.full(n, 1.16, dtype="f4"))
    gs._cached_snapshot.cache_clear()
    return str(path)


def _hand(rho_code, *, h, a, omega_b, length_cm=KPC, mass_g=1.989e43):
    """n_H and the overdensity from the definitions, in float64."""
    rho = rho_code.astype(np.float64) * mass_g / length_cm ** 3 * h ** 2 / a ** 3
    n_h = 0.76 * rho / M_P
    h0 = 100.0 * h * 1e5 / (1e3 * KPC)
    rho_crit = 3.0 * h0 ** 2 / (8.0 * math.pi * G_CGS)
    return n_h, rho / (omega_b * rho_crit / a ** 3)


# ── The derived columns ───────────────────────────────────────────────────────

@pytest.mark.parametrize("time,hubble", [(0.5, 0.7), (0.25, 0.5), (0.8, 0.6774)])
def test_n_h_and_overdensity_follow_the_definitions(tmp_path, time, hubble):
    files, parts = _write(tmp_path, time=time, hubble=hubble)
    gas = gs.open_snapshot(files[0]).component(0)
    rho = np.asarray(parts[0]["RHO"], dtype=np.float32)
    n_h, over = _hand(rho, h=hubble, a=time, omega_b=OMEGA_B)
    assert np.allclose(gas.column("n_h"), n_h, rtol=1e-6)
    assert np.allclose(gas.column("overdensity"), over, rtol=1e-6)
    # The rows read one by one (sampled and filtered paths) agree.
    rows = np.array([0, 123, 1999])
    assert np.allclose(gas.take("n_h", rows), n_h[rows], rtol=1e-6)
    assert np.allclose(gas.take("overdensity", rows), over[rows], rtol=1e-6)
    assert np.allclose(gas.columns()["overdensity"][rows], over[rows], rtol=1e-6)
    # n_H = X_H rho_phys / m_p and the density column of the component agree.
    assert np.allclose(gas.column("n_h"), 0.76 * gas.physical_density() / M_P, rtol=1e-6)
    # a cancels in the ratio: comoving density over Omega_b rho_crit.
    assert gas.mean_baryon_density() == pytest.approx(
        OMEGA_B * 3 * (100 * hubble * 1e5 / (1e3 * KPC)) ** 2 / (8 * math.pi * G_CGS)
        / time ** 3, rel=1e-12)
    assert gas.units()["n_h"] == "cm^-3 physical"
    assert gas.units()["overdensity"] == "dimensionless"
    assert gas.physical()["n_h"] == {"factor": 1.0, "unit": "cm^-3"}
    assert gas.column_dtype("n_h") == np.float32 and gas.column_dtype("overdensity") == np.float32
    notes = gas.describe()["derived"]
    assert "X_H = 0.76" in notes["n_h"] and f"h = {hubble:g}" in notes["n_h"]
    assert f"a = {time:g}" in notes["n_h"] and "UnitMass / UnitLength^3 h^2 / a^3" in notes["n_h"]
    assert f"Omega_b = {OMEGA_B:g}" in notes["overdensity"] and "rho_crit" in notes["overdensity"]


def test_overdensity_is_offered_only_with_a_stated_omega_baryon(tmp_path, monkeypatch):
    files, _ = _write(tmp_path, omega_b=None)
    gas = gs.open_snapshot(files[0]).component(0)
    # The header has Omega0 only: no Omega_b is invented.
    assert "n_h" in gas.names and "overdensity" not in gas.names
    assert "overdensity" not in gas.describe()["derived"]
    # An Omega_b of 0 (a parameter file's placeholder) is none.
    files, _ = _write(tmp_path, omega_b=0.0, folder="zero/snapdir")
    assert "overdensity" not in gs.open_snapshot(files[0]).component(0).names
    # The environment states it.
    monkeypatch.setenv(gs.UNITS_ENV, "omega_baryon=0.05")
    gs._cached_snapshot.cache_clear()
    files, parts = _write(tmp_path, omega_b=None, folder="env/snapdir")
    monkeypatch.setenv(gs.UNITS_ENV, "omega_baryon=0.05")
    gs._cached_snapshot.cache_clear()
    gas = gs.open_snapshot(files[0]).component(0)
    _, over = _hand(np.asarray(parts[0]["RHO"], dtype=np.float32), h=0.7, a=0.5, omega_b=0.05)
    assert np.allclose(gas.column("overdensity"), over, rtol=1e-6)
    # A run that is not comoving has no cosmic mean density.
    monkeypatch.setenv(gs.UNITS_ENV, "omega_baryon=0.05,comoving=0")
    gs._cached_snapshot.cache_clear()
    gas = gs.open_snapshot(files[0]).component(0)
    assert "overdensity" not in gas.names and "n_h" in gas.names
    # With a = 1 there: n_H from the density with h only.
    rho = np.asarray(parts[0]["RHO"], dtype=np.float32)
    assert np.allclose(gas.column("n_h"), _hand(rho, h=0.7, a=1.0, omega_b=1.0)[0], rtol=1e-6)


def test_the_hdf5_snapshot_states_omega_baryon_and_the_gas_has_the_columns(tmp_path):
    path = _write_hdf5(tmp_path)
    gas = gs.open_snapshot(path).component(0)
    rho = np.asarray(gas.column("rho"), dtype=np.float32)
    n_h, over = _hand(rho, h=0.7, a=0.5, omega_b=OMEGA_B)
    assert np.allclose(gas.column("n_h"), n_h, rtol=1e-6)
    assert np.allclose(gas.column("overdensity"), over, rtol=1e-6)
    gas = gs.open_snapshot(_write_hdf5(tmp_path, omega_b=None)).component(0)
    assert "overdensity" not in gas.names and "n_h" in gas.names


def test_without_a_density_block_neither_column_is_offered(tmp_path):
    parts = G.gadget_halo_particles(np.random.default_rng(5))
    del parts[0]["RHO"]
    files = G.write_gadget(tmp_path / "snap_000", parts, num_files=1, mass_table=MASS_TABLE)
    names = gs.open_snapshot(files[0]).component(0).names
    assert "n_h" not in names and "overdensity" not in names and "temperature" in names


# ── Contour levels ────────────────────────────────────────────────────────────

def test_mass_fraction_levels_of_a_hand_histogram():
    w = np.array([[50.0, 20.0], [20.0, 5.0], [3.0, 2.0]])      # total 100
    levels = {c["fraction"]: c for c in pp.mass_fraction_levels(w, (0.5, 0.9, 0.99, 1.0))}
    assert levels[0.5]["level"] == 50.0 and levels[0.5]["bins"] == 1
    assert levels[0.9]["level"] == 20.0 and levels[0.9]["bins"] == 3
    assert levels[0.9]["enclosed_weight"] == 90.0
    assert levels[0.99]["level"] == 2.0 and levels[0.99]["bins"] == 6
    assert levels[1.0]["level"] == 2.0 and levels[1.0]["bins"] == 6
    # Ties are taken together: both 20s enter at once.
    tied = pp.mass_fraction_levels(np.array([40.0, 20.0, 20.0, 20.0]), (0.5,))[0]
    assert tied["level"] == 20.0 and tied["bins"] == 4 and tied["enclosed_fraction"] == 1.0
    assert pp.mass_fraction_levels(np.zeros((3, 3))) == []
    with pytest.raises(ValueError):
        pp.mass_fraction_levels(w, (0.0,))


def test_mass_fraction_levels_of_a_gaussian_follow_the_analytic_contours():
    # A 2-D Gaussian: the region of mass f is r^2 <= -2 s^2 ln(1 - f), where the
    # density is (1 - f) times its peak.
    n = 400
    edges = np.linspace(-6.0, 6.0, n + 1)
    mid = 0.5 * (edges[1:] + edges[:-1])
    x, y = np.meshgrid(mid, mid, indexing="ij")
    w = np.exp(-0.5 * (x ** 2 + y ** 2))
    w *= 1.0 / w.sum()
    peak = float(w.max())
    for c in pp.mass_fraction_levels(w, (0.5, 0.9, 0.99)):
        assert c["level"] / peak == pytest.approx(1.0 - c["fraction"], rel=0.02)
        assert c["enclosed_fraction"] >= c["fraction"]
        assert c["enclosed_fraction"] == pytest.approx(c["fraction"], abs=0.002)


def test_fraction_one_takes_every_positive_bin():
    c = pp.mass_fraction_levels(np.array([1.0, 1e-14]), (1.0,))[0]
    assert c["bins"] == 2 and c["level"] == 1e-14 and c["enclosed_fraction"] == 1.0


def test_exports_survive_non_ascii_and_multiline_provenance(tmp_path):
    from astropy.io import fits
    import pandas as pd
    diagram = {"x_edges": [1.0, 10.0, 100.0], "y_edges": [1.0, 2.0, 4.0],
               "counts": [[1, 0], [0, 2]], "weights": [[1.0, 0.0], [0.0, 3.0]],
               "selected_rows": 3, "binned_rows": 3, "outside_rows": 0, "dropped_rows": 0}
    axes = {"x": {"field": "n_h", "scale": "log", "unit": "cm^-3"},
            "y": {"field": "temperature", "scale": "linear", "unit": "K"}}
    weight = {"field": "mass", "factor": 2.0, "unit": "Msun"}
    levels = pp.mass_fraction_levels(np.asarray(diagram["weights"]), (0.5,))
    pp.write_phase_fits(tmp_path / "a.fits", diagram, axes=axes, weight=weight,
                        cards=[("SNAPPATH", "/data/café/snap.0")],
                        history=["selection: mass ≤ 5\nsecond line"], levels=levels)
    with fits.open(tmp_path / "a.fits") as hdul:
        assert hdul[0].header["SNAPPATH"].startswith("/data/caf")
        assert np.array_equal(hdul[0].data, np.array([[1.0, 0.0], [0.0, 3.0]]).T * 2.0)
    pp.write_phase_csv(tmp_path / "a.csv", diagram, axes=axes, weight=weight,
                       comments=["selection: a\nb"], levels=levels)
    frame = pd.read_csv(tmp_path / "a.csv", comment="#")
    assert list(frame.columns)[:2] == ["x_index", "y_index"] and len(frame) == 2


def test_every_csv_metadata_line_stays_a_comment(tmp_path):
    import pandas as pd
    diagram = {"x_edges": [1.0, 10.0, 100.0], "y_edges": [1.0, 2.0, 4.0],
               "counts": [[1, 0], [0, 2]], "weights": [[1.0, 0.0], [0.0, 3.0]]}
    axes = {"x": {"field": "density\nextra", "scale": "log", "unit": "u\nv"},
            "y": {"field": "t\r\nemperature", "scale": "linear", "unit": "K"}}
    weight = {"field": "mass\nfield", "factor": 2.0, "unit": "Ms\nun"}
    pp.write_phase_csv(tmp_path / "m.csv", diagram, axes=axes, weight=weight, comments=[],
                       levels=pp.mass_fraction_levels(np.asarray(diagram["weights"]), (0.5,)))
    frame = pd.read_csv(tmp_path / "m.csv", comment="#")
    assert list(frame.columns) == ["x_index", "y_index", "x_lo", "x_hi", "y_lo", "y_hi",
                                   "count", "weight"] and len(frame) == 2


def test_a_cancelled_export_leaves_no_file(tmp_path, monkeypatch, _isolated_exports):
    import threading
    from app.routers import particle_profiles as route
    from app.schemas import PhaseAxis, PhaseDiagramRequest
    diagram = {"x_edges": [1.0, 10.0, 100.0], "y_edges": [1.0, 2.0, 4.0],
               "counts": [[1, 0], [0, 2]], "weights": [[1.0, 0.0], [0.0, 3.0]],
               "selected_rows": 3, "binned_rows": 3, "outside_rows": 0, "dropped_rows": 0,
               "contours": []}
    request = PhaseDiagramRequest(dataset_id="d", x=PhaseAxis(field="a", scale="log"),
                                  y=PhaseAxis(field="b"), export_formats=["fits", "csv"])
    units = {"x": "", "y": "", "weight": "count", "weight_physical": None}
    entry = {"path": "snap", "snapshot": {}}
    stop = threading.Event()
    real = pp.write_phase_fits

    def write_then_cancel(*args, **kwargs):
        real(*args, **kwargs)
        stop.set()                       # the client cancels while the file is written
    monkeypatch.setattr(pp, "write_phase_fits", write_then_cancel)
    with pytest.raises(pp.ProfileCancelled):
        route._export_phase(entry, request, diagram, units, {}, stop)
    assert list(_isolated_exports.iterdir()) == []
    # Cancelled before the first writer: nothing is even reserved.
    monkeypatch.setattr(pp, "write_phase_fits", real)
    with pytest.raises(pp.ProfileCancelled):
        route._export_phase(entry, request, diagram, units, {}, stop)
    assert list(_isolated_exports.iterdir()) == []
    # Not cancelled: both files are written.
    assert len(route._export_phase(entry, request, diagram, units, {},
                                   threading.Event())) == 2


@pytest.mark.asyncio
async def test_a_table_with_its_own_n_h_column_gets_no_gas_provenance(
        client, auth_headers, tmp_path, _isolated_exports):
    from astropy.io import fits
    csv = tmp_path / "t.csv"
    csv.write_text("x,y,z,n_h,temperature\n" + "\n".join(
        f"{i},{i % 9},{i % 4},{10 ** (i % 5)},{1e4 * (1 + i % 7)}" for i in range(200)) + "\n")
    opened = (await client.post("/v1/catalogue/open", json={"path": str(csv), "format": "csv"},
                                headers=auth_headers)).json()
    assert opened["valid"], opened
    out = (await client.post("/v1/catalogue/phase_diagram", json={
        "dataset_id": opened["dataset_id"], "x": {"field": "n_h", "scale": "log"},
        "y": {"field": "temperature", "scale": "log"}, "export_formats": ["fits"]},
        headers=auth_headers)).json()
    assert out["valid"], out["error"]
    assert "conversions" not in out["provenance"]
    with fits.open(_isolated_exports / out["exports"][0]["workspace_filename"]) as hdul:
        assert "XH" not in hdul[0].header


# ── The route, out of core ────────────────────────────────────────────────────

def _body(dataset_id, **extra):
    return {"dataset_id": dataset_id, "weight_field": "mass",
            "x": {"field": "n_h", "scale": "log", "bins": 32},
            "y": {"field": "temperature", "scale": "log", "bins": 24}, **extra}


async def _open(client, headers, path):
    out = (await client.post("/v1/catalogue/open",
                             json={"path": f"{path}::gadget-type=0", "format": "gadget"},
                             headers=headers)).json()
    assert out["valid"], out
    return out["dataset_id"], out


def _direct(gas, diagram):
    """The same histogram by numpy from the component's columns."""
    n_h = np.asarray(gas.column("n_h"), dtype=np.float64)
    t = np.asarray(gas.column("temperature"), dtype=np.float64)
    m = np.asarray(gas.column("mass"), dtype=np.float64)
    h, _, _ = np.histogram2d(n_h, t, bins=[diagram["x_edges"], diagram["y_edges"]], weights=m)
    return h


@pytest.mark.asyncio
@pytest.mark.parametrize("kind", ["format2", "format1", "hdf5"])
async def test_phase_diagram_of_all_the_gas_closes_and_matches_numpy(
        client, auth_headers, tmp_path, kind):
    if kind == "hdf5":
        path = _write_hdf5(tmp_path)
        omega = OMEGA_B
    else:
        files, _ = _write(tmp_path, fmt=2 if kind == "format2" else 1,
                          num_files=3 if kind == "format2" else 1)
        path = str(files[0])
    gas_c = gs.open_snapshot(path).component(0)
    dataset, opened = await _open(client, auth_headers, path)
    # Open out of core: no table of the rows was built.
    assert "n_h" in [f["name"] for f in opened["fields"]]
    assert "overdensity" in [f["name"] for f in opened["fields"]]
    out = (await client.post("/v1/catalogue/phase_diagram", json=_body(dataset),
                             headers=auth_headers)).json()
    assert out["valid"], out["error"]
    d = out["diagram"]
    total = float(np.asarray(gas_c.column("mass"), dtype=np.float64).sum())
    assert d["selected_rows"] == gas_c.num_rows
    assert d["selected_weight"] == pytest.approx(total, rel=1e-12)
    assert (d["binned_weight"] + d["outside_weight"] + d["dropped_weight"]
            == pytest.approx(d["selected_weight"], rel=1e-12))
    assert d["outside_rows"] == 0 and d["binned_rows"] == gas_c.num_rows
    assert np.allclose(np.asarray(d["weights"]), _direct(gas_c, d), rtol=1e-12, atol=0.0)
    # Units, factors and the provenance state the conversions.
    assert out["units"]["x"] == "cm^-3 physical" and out["units"]["y"] == "K"
    assert out["units"]["weight_physical"]["unit"] == "Msun"
    assert out["units"]["weight_physical"]["factor"] == pytest.approx(1e10 / 0.7)
    prov = out["provenance"]
    assert "X_H = 0.76" in prov["derived_columns"]["n_h"]
    conv = prov["conversions"]
    assert conv["hubble_param"] == 0.7 and conv["scale_factor"] == 0.5
    assert conv["hydrogen_mass_fraction"] == 0.76 and conv["omega_baryon"] == OMEGA_B
    assert prov["snapshot"]["scale_factor"] == 0.5
    assert prov["weights"] == "mass-weighted by mass"
    # Contours by default: 50, 90 and 99 % of the binned mass.
    contours = d["contours"]
    assert [c["fraction"] for c in contours] == [0.5, 0.9, 0.99]
    assert contours[0]["level"] > contours[1]["level"] > contours[2]["level"]
    for c in contours:
        assert c["enclosed_fraction"] >= c["fraction"]
        inside = np.asarray(d["weights"])[np.asarray(d["weights"]) >= c["level"]].sum()
        assert inside == pytest.approx(c["enclosed_weight"], rel=1e-12)


@pytest.mark.asyncio
async def test_overdensity_axis_and_the_refusal_without_omega_baryon(client, auth_headers,
                                                                      tmp_path):
    files, parts = _write(tmp_path)
    dataset, _ = await _open(client, auth_headers, str(files[0]))
    body = _body(dataset)
    body["x"] = {"field": "overdensity", "scale": "log", "bins": 16}
    out = (await client.post("/v1/catalogue/phase_diagram", json=body,
                             headers=auth_headers)).json()
    assert out["valid"], out["error"]
    assert out["units"]["x"] == "dimensionless"
    n_h, over = _hand(np.asarray(parts[0]["RHO"], dtype=np.float32), h=0.7, a=0.5,
                      omega_b=OMEGA_B)
    # n_H and the overdensity are proportional: the same rows land in the same bins.
    edges = np.asarray(out["diagram"]["x_edges"])
    assert edges[0] <= over.min() * (1 + 1e-6) and edges[-1] >= over.max() * (1 - 1e-6)
    assert "Omega_b" in out["provenance"]["derived_columns"]["overdensity"]
    files2, _ = _write(tmp_path, omega_b=None, folder="bare/snapdir")
    dataset2, _ = await _open(client, auth_headers, str(files2[0]))
    refused = (await client.post("/v1/catalogue/phase_diagram", json={
        **_body(dataset2), "x": {"field": "overdensity", "scale": "log"}},
        headers=auth_headers)).json()
    assert not refused["valid"] and "Omega_b" in refused["error"]


# ── Exports ───────────────────────────────────────────────────────────────────

@pytest.mark.asyncio
async def test_fits_and_csv_export_round_trip(client, auth_headers, tmp_path):
    from astropy.io import fits
    import pandas as pd
    files, parts = _write(tmp_path)
    dataset, _ = await _open(client, auth_headers, str(files[0]))
    out = (await client.post("/v1/catalogue/phase_diagram", json=_body(
        dataset, export_formats=["fits", "csv"], export_basename="ref_phase"),
        headers=auth_headers)).json()
    assert out["valid"], out["error"]
    d = out["diagram"]
    names = {e["format"]: e["workspace_filename"] for e in out["exports"]}
    assert names == {"fits": "ref_phase.fits", "csv": "ref_phase.csv"}
    factor = out["units"]["weight_physical"]["factor"]
    weights = np.asarray(d["weights"])

    got = await client.get("/v1/exports/download", params={"filename": names["fits"]},
                           headers=auth_headers)
    assert got.status_code == 200
    (tmp_path / "out.fits").write_bytes(got.content)
    with fits.open(tmp_path / "out.fits") as hdul:
        primary = hdul[0]
        h = primary.header
        assert primary.data.shape == (24, 32)                       # (y, x)
        assert np.allclose(primary.data, weights.T * factor, rtol=1e-14)
        assert h["BUNIT"] == "Msun" and h["WGTFLD"] == "mass"
        # Mass closure in Msun: the gas mass of the snapshot.
        assert primary.data.sum() == pytest.approx(
            np.asarray(parts[0]["MASS"], dtype=np.float32).astype(float).sum() * 1e10 / 0.7,
            rel=1e-6)
        for n, axis in ((1, "x"), (2, "y")):
            edges = np.asarray(d[f"{axis}_edges"])
            assert h[f"AXTYP{n}"] == "log" and h[f"CRPIX{n}"] == 0.5
            assert h[f"CRVAL{n}"] == pytest.approx(math.log10(edges[0]), rel=1e-14)
            # Pixel p (1-based) spans log10 edges[p-1] .. edges[p].
            lo = h[f"CRVAL{n}"] + (1 - 0.5) * h[f"CDELT{n}"]
            assert lo - 0.5 * h[f"CDELT{n}"] == pytest.approx(math.log10(edges[0]))
            assert h[f"CRVAL{n}"] + len(edges[:-1]) * h[f"CDELT{n}"] == pytest.approx(
                math.log10(edges[-1]), rel=1e-12)
            assert h[f"AXBIN{n}"] == len(edges) - 1
            tab = hdul[f"{axis.upper()}EDGES"].data
            assert np.array_equal(tab["LO"], edges[:-1]) and np.array_equal(tab["HI"], edges[1:])
        assert h["AXFLD1"] == "n_h" and h["AXUNT1"] == "cm^-3 physical" and h["AXUNT2"] == "K"
        assert h["REDSHIFT"] == pytest.approx(1.0) and h["HUBBLE"] == 0.7
        assert h["SCALEF"] == 0.5 and h["XH"] == 0.76 and h["OMEGAB"] == OMEGA_B
        assert "snap_002" in h["SNAPPATH"]
        history = " ".join(str(c) for c in h["HISTORY"])
        assert "X_H = 0.76" in history and "mass-weighted by mass" in history
        assert np.array_equal(hdul["COUNTS"].data, np.asarray(d["counts"]).T)
        levels = hdul["LEVELS"].data
        assert np.allclose(levels["FRACTION"], [0.5, 0.9, 0.99])
        assert np.allclose(levels["LEVEL"], [c["level"] * factor for c in d["contours"]])

    got = await client.get("/v1/exports/download", params={"filename": names["csv"]},
                           headers=auth_headers)
    assert got.status_code == 200 and got.headers["content-type"].startswith("text/csv")
    text = got.text
    lines = [line for line in text.splitlines() if line.startswith("#")]
    x_edges = np.array([float(v) for v in next(
        line for line in lines if line.startswith("# x_edges:")).split(":", 1)[1].split(",")])
    assert np.array_equal(x_edges, np.asarray(d["x_edges"]))
    assert any("SNAPPATH" in line for line in lines) and any("contour: 0.5" in line
                                                              for line in lines)
    (tmp_path / "out.csv").write_text(text)
    frame = pd.read_csv(tmp_path / "out.csv", comment="#", float_precision="round_trip")
    grid = np.zeros((32, 24))
    grid[frame.x_index, frame.y_index] = frame.weight
    assert np.array_equal(grid, weights * factor)
    assert np.array_equal(frame.x_lo.to_numpy(), x_edges[frame.x_index.to_numpy()])
    assert int(frame["count"].sum()) == d["binned_rows"]


@pytest.mark.asyncio
async def test_a_count_histogram_exports_in_counts_and_a_failed_export_leaves_no_file(
        client, auth_headers, tmp_path, monkeypatch, _isolated_exports):
    files, _ = _write(tmp_path)
    dataset, _ = await _open(client, auth_headers, str(files[0]))
    body = _body(dataset, export_formats=["fits"])
    body["weight_field"] = ""
    out = (await client.post("/v1/catalogue/phase_diagram", json=body,
                             headers=auth_headers)).json()
    assert out["valid"], out["error"]
    from astropy.io import fits
    with fits.open(_isolated_exports / out["exports"][0]["workspace_filename"]) as hdul:
        assert hdul[0].header["BUNIT"] == "count"
        assert hdul[0].data.sum() == out["diagram"]["binned_rows"]
    before = sorted(p.name for p in _isolated_exports.iterdir())

    def boom(*args, **kwargs):
        raise OSError("disk full")
    monkeypatch.setattr(pp, "write_phase_csv", boom)
    failed = (await client.post("/v1/catalogue/phase_diagram", json=_body(
        dataset, export_formats=["fits", "csv"], export_basename="again"),
        headers=auth_headers)).json()
    assert not failed["valid"] and "disk full" in failed["error"]
    assert sorted(p.name for p in _isolated_exports.iterdir()) == before


@pytest.mark.asyncio
async def test_the_task_route_carries_contours_and_exports(client, auth_headers, tmp_path):
    import asyncio
    files, _ = _write(tmp_path)
    dataset, _ = await _open(client, auth_headers, str(files[0]))
    created = (await client.post("/v1/tasks/catalogue_phase_diagram", json=_body(
        dataset, contour_fractions=[0.25], export_formats=["csv"]),
        headers=auth_headers)).json()
    for _ in range(600):
        status = (await client.get(f"/v1/tasks/{created['task_id']}",
                                   headers=auth_headers)).json()
        if status["status"] not in ("pending", "running"):
            break
        await asyncio.sleep(0.02)
    assert status["status"] == "completed", status
    result = status["result"]
    assert [c["fraction"] for c in result["diagram"]["contours"]] == [0.25]
    assert result["exports"][0]["format"] == "csv"


# The comparison with the group's reference, bin by bin, is tests/test_d10_validation_707.py.


def test_the_fits_axes_are_standard_linear_axes_with_the_quantity_in_cname(tmp_path):
    """CTYPE is eight characters at most (issue #864): LINEAR, the quantity in CNAME and the
    unit in CUNIT where one can be parsed; the file reads with astropy's WCS without warnings."""
    import warnings
    from astropy.io import fits
    from astropy.wcs import WCS
    diagram = {"x_edges": [1.0, 10.0, 100.0], "y_edges": [1.0, 2.0, 4.0],
               "counts": [[1, 0], [0, 2]], "weights": [[1.0, 0.0], [0.0, 3.0]],
               "selected_rows": 3, "binned_rows": 3, "outside_rows": 0, "dropped_rows": 0}
    axes = {"x": {"field": "number_density_of_hydrogen", "scale": "log", "unit": "cm^-3"},
            "y": {"field": "temperature", "scale": "linear", "unit": "K"}}
    pp.write_phase_fits(tmp_path / "p.fits", diagram, axes=axes,
                        weight={"field": "mass", "factor": 1.0, "unit": "Msun"},
                        levels=pp.mass_fraction_levels(np.asarray(diagram["weights"]), (0.5,)))
    with fits.open(tmp_path / "p.fits") as hdul:
        h = hdul[0].header
        assert h["CTYPE1"] == "LINEAR" and h["CTYPE2"] == "LINEAR"
        assert all(len(h[f"CTYPE{n}"]) <= 8 for n in (1, 2))
        assert h["CNAME1"] == "log10(number_density_of_hydrogen)"
        assert h["CNAME2"] == "temperature" and h["CUNIT2"] == "K"
        assert "CUNIT1" not in h                      # log10 of a unit is not a unit
        assert h["AXTYP1"] == "log" and h["AXFLD1"] == "number_density_of_hydrogen"
        with warnings.catch_warnings():
            warnings.simplefilter("error")
            wcs = WCS(h)
        assert wcs.wcs.ctype[0] == "LINEAR" and wcs.wcs.crval[0] == 0.0   # log10(1)


def test_an_old_phase_file_with_a_long_ctype_still_opens(tmp_path):
    """Readers still take what earlier versions wrote: CTYPE LOG10_<FIELD>."""
    from astropy.io import fits
    from astropy.wcs import WCS
    hdu = fits.PrimaryHDU(np.ones((2, 2), dtype=np.float32))
    hdu.header.update({"CTYPE1": "LOG10_NUMBER_DENSITY_OF_HYDROGEN", "CTYPE2": "TEMPERATURE",
                       "CRPIX1": 0.5, "CRPIX2": 0.5, "CRVAL1": 0.0, "CRVAL2": 1.0,
                       "CDELT1": 0.5, "CDELT2": 1.0})
    hdu.writeto(tmp_path / "old.fits")
    with fits.open(tmp_path / "old.fits") as hdul:
        assert hdul[0].data.shape == (2, 2)
        assert WCS(hdul[0].header).naxis == 2
