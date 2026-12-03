"""The phase diagram and the stellar mass - black-hole mass relation against a
simulation group's own definitions on a Dianoga zoom-in snapshot (issue #707).

The reference is the group's scripts: ``PhaseDiagram`` (x = log10 of the RHO
block in code units, y = log10 of the stored TEMP block, a count histogram of
500 x 500 bins over the data range), ``Magorrian`` (each subhalo's nearest
black hole kept within 2 x RHMS, M* = SMST[4], M_BH = BHMA; or each black hole's
nearest subhalo) and ``magorrian_data`` (groups with no contaminants above a
mass, the most massive black hole within RHMS of SPOS, a central's M* the
stars of its own ID list within 36 comoving kpc/h). They are written again
below in plain numpy, from their description, and compared with the routes
object by object.

Two inputs run the same tests:

* ``synthetic``: a small snapshot made here (5 FoF groups, 11 subhalos, a
  satellite without a black hole, a contaminated group, stars of a
  neighbour's list inside a central's aperture, repeated particle IDs,
  black holes shared by two subhalos); it is in the checkout;
* ``real``: a reduced extract of a Dianoga zoom-in snapshot and the answers of
  the same numpy definitions on the whole snapshot, kept outside the
  repository (``backend/scripts/extract_d10_fixture.py`` makes them). The
  directory is given by ``VISIVO_D10_REFERENCE``; the tests are skipped
  when it is not set or holds no extract."""
from __future__ import annotations

import importlib.util
import json
import os
from pathlib import Path

import numpy as np
import pytest

from app import gadget_snapshot as gs
from app import object_properties as op

REFERENCE_ENV = "VISIVO_D10_REFERENCE"
_REAL = Path(os.environ.get(REFERENCE_ENV, "")).expanduser() if os.environ.get(REFERENCE_ENV) else None
_GEN_PATH = Path(__file__).resolve().parents[1] / "scripts" / "generate_demo_data.py"
spec = importlib.util.spec_from_file_location("generate_demo_data_d10", _GEN_PATH)
G = importlib.util.module_from_spec(spec)
spec.loader.exec_module(G)


@pytest.fixture(autouse=True)
def _no_units_env(monkeypatch):
    monkeypatch.delenv(gs.UNITS_ENV, raising=False)
    monkeypatch.delenv("VISIVO_DATA_ROOTS", raising=False)
    gs._cached_snapshot.cache_clear()


def synthetic_fixture() -> dict:
    """A small snapshot with the arrays of ``extract_d10_fixture.py`` (so the
    two feed the same writers): groups, subhalos with their SubFind ID lists,
    stars, black holes and gas. Every number is drawn here; the objects are
    laid out so that each definition has something to decide:

    * group 0 (above the mass cut): a central with two black holes within its
      half-mass radius (the nearest is the lighter), a satellite whose only black
      hole lies between 1 and 2 half-mass radii, a satellite with no black hole;
    * group 1: heavy but contaminated; group 2: below the cut, a satellite and
      its central share the black hole between them;
    * group 3: a central with a black hole and two satellites without one;
    * group 4: a lone central whose ID list holds no star.
    Stars of the centrals: the central's list within and beyond the 36-unit
    aperture, a neighbour's listed stars and unlisted stars inside it, and
    repeated particle IDs."""
    rng = np.random.default_rng(707)
    box, hubble = 20000.0, 0.7
    nsub = np.array([3, 2, 2, 3, 1])
    mtot = np.array([150.0, 160.0, 20.0, 140.0, 130.0])   # 1e10 Msun/h: 2.1e12 ... 2.8e11 Msun
    ncon = np.array([0, 12, 0, 0, 0])
    g_pos = np.array([[4000.0 + 3000.0 * g, 9000.0, 11000.0] for g in range(5)])
    s_pos, s_rhms, s_grnr = [], [], []
    for g, n in enumerate(nsub):
        for k in range(n):
            off = np.zeros(3) if k == 0 else rng.normal(0, 1, 3) * 90.0
            s_pos.append(g_pos[g] + off)
            s_rhms.append(40.0 if k == 0 else 25.0)
            s_grnr.append(g)
    s_pos, s_rhms = np.array(s_pos), np.array(s_rhms)
    first = np.concatenate([[0], np.cumsum(nsub)[:-1]])

    def around(centre, r_lo, r_hi, n=1):
        d = rng.normal(size=(n, 3))
        d /= np.linalg.norm(d, axis=1)[:, None]
        return centre + d * rng.uniform(r_lo, r_hi, (n, 1))

    # Black holes: (position, BHMA in 1e10 Msun/h).
    bh = []

    def add_bh(centre, lo, hi, ma):
        bh.append((around(centre, lo, hi)[0], ma))
    add_bh(s_pos[0], 3, 8, 0.004)                   # g0 central: nearest, light
    add_bh(s_pos[0], 15, 30, 0.2)                   # g0 central: farther, heavy
    add_bh(s_pos[1], 30, 45, 0.03)                  # g0 satellite A: 1.2-1.8 RHMS
    add_bh(s_pos[3], 5, 15, 0.1)                    # g1 central
    add_bh(s_pos[5], 5, 15, 0.05)                   # g2 central
    bh.append((0.5 * (s_pos[5] + s_pos[6]) + 1.0, 0.012))   # between the g2 central and satellite
    add_bh(s_pos[7], 5, 15, 0.07)                   # g3 central
    add_bh(s_pos[10], 5, 15, 0.09)                  # g4 central
    for k in range(3):                              # far from every subhalo
        bh.append((np.array([15000.0 + 800.0 * k, 3000.0, 3000.0]), 0.02 * (k + 1)))
    bh_pos = np.array([b[0] for b in bh])
    bh_ma = np.array([b[1] for b in bh])

    # Stars. ``listed[s]`` is the SubFind ID list of subhalo s.
    next_id = [200_000]

    def new_ids(n):
        ids = np.arange(next_id[0], next_id[0] + n, dtype=np.uint32)
        next_id[0] += n
        return ids
    star_pos, star_id, listed = [], [], {s: [] for s in range(len(s_pos))}

    def add_stars(centre, n, lo, hi, owner):
        ids = new_ids(n)
        star_pos.append(around(centre, lo, hi, n))
        star_id.append(ids)
        if owner is not None:
            listed[owner].append(ids)
        return ids
    for c in (0, 7):
        add_stars(s_pos[c], 400, 0.0, 34.0, c)          # in the aperture and the list
        add_stars(s_pos[c], 50, 40.0, 90.0, c)          # listed, beyond the aperture
        add_stars(s_pos[c], 60, 0.0, 34.0, None)        # in the aperture, in no list
    add_stars(s_pos[0], 30, 0.0, 20.0, 1)               # a satellite's stars near the central
    dup = star_id[0][:3]                                # repeated particle ids, both in the aperture
    star_pos.append(around(s_pos[0], 0.0, 30.0, 3))
    star_id.append(dup.copy())
    star_pos, star_id = np.concatenate(star_pos), np.concatenate(star_id)
    star_mass = rng.uniform(1e-4, 4e-4, len(star_id))
    for s in range(len(s_pos)):                         # the rest of each list: other types' particles
        listed[s].append(np.arange(3_000_000_000 + 100 * s, 3_000_000_000 + 100 * s + 10 + s,
                                   dtype=np.uint32))
    lists = [np.concatenate(listed[s]) for s in range(len(s_pos))]
    s_len = np.array([len(x) for x in lists])
    s_off = np.concatenate([[0], np.cumsum(s_len)[:-1]])
    g_len = np.array([int(s_len[first[g]:first[g] + nsub[g]].sum()) for g in range(5)])
    smst = rng.uniform(0.01, 3.0, (len(s_pos), 6)).astype(np.float32)
    n_gas = 3000
    return dict(
        time=np.float64(0.5), hubble=np.float64(hubble), box=np.float64(box),
        omega0=np.float64(0.3), omega_l=np.float64(0.7),
        g_number=np.arange(5), g_len=g_len.astype(np.uint32), g_mtot=mtot.astype(np.float32),
        g_pos=g_pos.astype(np.float32), g_ncon=ncon.astype(np.uint32),
        g_nsub=nsub.astype(np.uint32),
        s_index=np.arange(len(s_pos)), s_len=s_len.astype(np.uint32),
        s_off=s_off.astype(np.uint32), s_pos=s_pos.astype(np.float32),
        s_rhms=s_rhms.astype(np.float32), s_smst=smst, s_grnr=np.array(s_grnr, dtype=np.uint32),
        pid=np.concatenate(lists).astype(np.uint32),
        star_pos=star_pos.astype(np.float32), star_id=star_id,
        star_mass=star_mass.astype(np.float32),
        bh_pos=bh_pos.astype(np.float32), bh_id=np.arange(9_000_000, 9_000_000 + len(bh_ma),
                                                           dtype=np.uint32),
        bh_mass=(bh_ma * 1.5).astype(np.float32), bh_ma=bh_ma.astype(np.float32),
        gas_rho=np.exp(rng.normal(-2.0, 1.5, n_gas)).astype(np.float32),
        gas_temp=np.exp(rng.normal(9.0, 2.0, n_gas)).astype(np.float32),
        cut_msun=np.float64(1.0e12))


@pytest.fixture(scope="module", params=["synthetic", "real"])
def fx(request):
    """The arrays of one input (see the module docstring); ``_ref`` is the
    answers of the group's script on the whole snapshot (real input only)."""
    if request.param == "synthetic":
        return synthetic_fixture()
    if _REAL is None or not ((_REAL / "fixture.npz").is_file()
                             and (_REAL / "reference.json").is_file()):
        pytest.skip(f"the reduced snapshot extract is not available "
                    f"(set {REFERENCE_ENV} to its folder)")
    out = dict(np.load(_REAL / "fixture.npz"))
    # Just below the heaviest group with no contaminants: that one group qualifies.
    mass = out["g_mtot"].astype(np.float64) * 1e10 / float(out["hubble"])
    out["cut_msun"] = np.float64(0.999 * mass[out["g_ncon"] == 0].max())
    out["_ref"] = json.loads((_REAL / "reference.json").read_text())
    return out


@pytest.fixture(scope="module")
def ref(fx):
    return fx.get("_ref")


def _msun(fx) -> float:
    """Code mass (1e10 Msun/h) to Msun, with the snapshot's own h."""
    return 1e10 / float(fx["hubble"])


def _write_subfind3(path: Path, fx: dict, *, ncon=None, wide: bool = False) -> Path:
    """A SubFind output of Gadget-3 as the group's run writes it (format 2, one
    file; ``wide``: 64-bit particle IDs, a LONGIDS run): per group GLEN GOFF MTOT GPOS NCON NSUB FSUB, per subhalo SLEN SOFF
    SPOS RHMS GRNR SMST, and the ID list PID."""
    e, f4, u4 = "<", "<f4", "<u4"
    wide = wide or int(np.max(fx["pid"], initial=0)) > 0xFFFFFFFF
    blk = G._gadget_block
    ng, ns, nid = len(fx["g_number"]), len(fx["s_index"]), len(fx["pid"])
    nsub = fx["g_nsub"].astype(np.int64)
    first = np.concatenate([[0], np.cumsum(nsub)[:-1]])
    glen = np.array([int(fx["s_len"][first[g]:first[g] + nsub[g]].sum()) for g in range(ng)])
    goff = np.concatenate([[0], np.cumsum(glen)[:-1]])
    npart = [ng, ns, nid, 0, 0, 0]
    head = G._gadget_header(npart, [0.0] * 6, float(fx["time"]), 1.0 / float(fx["time"]) - 1.0,
                            npart, 1, float(fx["box"]), float(fx["omega0"]),
                            float(fx["omega_l"]), float(fx["hubble"]), e)
    ncon = fx["g_ncon"] if ncon is None else ncon
    body = b"".join([
        blk("HEAD", head, e),
        blk("GLEN", glen.astype(u4).tobytes(), e), blk("GOFF", goff.astype(u4).tobytes(), e),
        blk("MTOT", fx["g_mtot"].astype(f4).tobytes(), e),
        blk("GPOS", fx["g_pos"].astype(f4).tobytes(), e),
        blk("NCON", np.asarray(ncon).astype(u4).tobytes(), e),
        blk("NSUB", nsub.astype(u4).tobytes(), e), blk("FSUB", first.astype(u4).tobytes(), e),
        blk("SLEN", fx["s_len"].astype(u4).tobytes(), e),
        blk("SOFF", fx["s_off"].astype(u4).tobytes(), e),
        blk("SPOS", fx["s_pos"].astype(f4).tobytes(), e),
        blk("RHMS", fx["s_rhms"].astype(f4).tobytes(), e),
        blk("GRNR", fx["s_grnr"].astype(u4).tobytes(), e),
        blk("SMST", fx["s_smst"].astype(f4).tobytes(), e),
        blk("PID", fx["pid"].astype("<u8" if wide else u4).tobytes(), e)])
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(body)
    return path


def _write_snapshot(folder: Path, fx: dict, *, extra_stars=None, wide: bool = False) -> Path:
    """The snapshot's gas (RHO, TEMP), stars and black holes (BHMA), as the
    run's blocks. ``extra_stars``: (pos, id, mass) of stars the SubFind ID list
    does not hold (the neighbours a central's aperture picks up)."""
    wide = wide or int(np.max(fx["star_id"], initial=0)) > 0xFFFFFFFF
    rng = np.random.default_rng(3)
    n_gas = len(fx["gas_rho"])
    star_pos, star_id, star_mass = fx["star_pos"], fx["star_id"], fx["star_mass"]
    if extra_stars is not None:
        star_pos = np.concatenate([star_pos, extra_stars[0]])
        star_id = np.concatenate([star_id, extra_stars[1]])
        star_mass = np.concatenate([star_mass, extra_stars[2]])
    parts = {
        0: {"POS": rng.uniform(-100, 100, (n_gas, 3)), "MASS": np.full(n_gas, 1e-3),
            "ID": np.arange(10 ** 9, 10 ** 9 + n_gas), "RHO": fx["gas_rho"], "TEMP": fx["gas_temp"]},
        4: {"POS": star_pos, "MASS": star_mass, "ID": star_id},
        5: {"POS": fx["bh_pos"], "MASS": fx["bh_mass"], "ID": fx["bh_id"], "BHMA": fx["bh_ma"]}}
    G.write_gadget(folder / "snap_000", parts, fmt=2, mass_table=[0.0] * 6, long_ids=wide,
                   time=float(fx["time"]), box=float(fx["box"]), omega0=float(fx["omega0"]),
                   omega_l=float(fx["omega_l"]), hubble=float(fx["hubble"]))
    gs._cached_snapshot.cache_clear()
    return folder / "snap_000"


async def _open(client, headers, path, ptype):
    out = (await client.post("/v1/catalogue/open",
                             json={"path": f"{path}::gadget-type={ptype}", "format": "gadget"},
                             headers=headers)).json()
    assert out["valid"], out
    return out["dataset_id"]


@pytest.fixture
async def d10(client, auth_headers, tmp_path, fx):
    """The snapshot and its SubFind output opened: ids by name."""
    snap = _write_snapshot(tmp_path / "snapdir", fx)
    sub = _write_subfind3(tmp_path / "groups" / "sub_000.0", fx)
    ids = {"sub": await _open(client, auth_headers, sub, 1),
           "group": await _open(client, auth_headers, sub, 0),
           "gas": await _open(client, auth_headers, snap, 0),
           "stars": await _open(client, auth_headers, snap, 4),
           "bh": await _open(client, auth_headers, snap, 5)}
    return ids, tmp_path


async def _props(client, headers, ids, **body):
    request = {"catalogue_dataset_id": ids["sub"], "star_dataset_id": ids["stars"],
               "bh_dataset_id": ids["bh"], **body}
    out = (await client.post("/v1/catalogue/object_properties", json=request,
                             headers=headers)).json()
    return out


# Masses go to Msun with the snapshot's own HubbleParam (never a hard-coded value).


# ── The group's definitions, in plain numpy ───────────────────────────────────

def _quick_subhalo_to_bh(fx):
    """The group's ``Association = 0``: the nearest black hole of each
    subhalo, kept when closer than 2 x RHMS. Per subhalo: (kept, black hole
    row, distance)."""
    out = []
    for s in range(len(fx["s_index"])):
        d = np.linalg.norm(fx["s_pos"][s].astype(np.float64) - fx["bh_pos"].astype(np.float64),
                           axis=1)
        a = int(np.argmin(d))
        out.append((bool(d[a] < 2.0 * fx["s_rhms"][s]), a, float(d[a])))
    return out


def _quick_bh_to_subhalo(fx):
    """Association = 1: the nearest subhalo (of the fixture) of each black hole,
    kept when closer than 2 x that subhalo's RHMS."""
    out = []
    for b in range(len(fx["bh_id"])):
        d = np.linalg.norm(fx["s_pos"].astype(np.float64) - fx["bh_pos"][b].astype(np.float64),
                           axis=1)
        s = int(np.argmin(d))
        out.append((bool(d[s] < 2.0 * fx["s_rhms"][s]), s, float(d[s])))
    return out


def _analysis_central(fx, subhalo: int, aperture: float = 36.0, extra=None):
    """magorrian_data for one central: the most massive black hole (BHMA) within
    RHMS of SPOS, and the stars within the aperture whose ID is in the
    subhalo's list. ``extra``: stars not in the fixture's lists."""
    s = subhalo
    d = np.linalg.norm(fx["bh_pos"].astype(np.float64) - fx["s_pos"][s].astype(np.float64), axis=1)
    inside = np.flatnonzero(d < fx["s_rhms"][s])
    best = inside[np.argmax(fx["bh_ma"][inside])] if inside.size else None
    pos, ids, mass = fx["star_pos"], fx["star_id"], fx["star_mass"]
    near = np.linalg.norm(pos.astype(np.float64) - fx["s_pos"][s].astype(np.float64),
                          axis=1) < aperture
    listed = fx["pid"][int(fx["s_off"][s]):int(fx["s_off"][s]) + int(fx["s_len"][s])]
    member = near & np.isin(ids, listed)
    return best, float(mass[member].astype(np.float64).sum()), int(member.sum())


# ── The reader ───────────────────────────────────────────────────────────────

def test_the_reader_declares_the_subfind_masses_and_the_temperature_block(tmp_path, fx):
    snap = _write_snapshot(tmp_path / "snapdir", fx)
    sub = _write_subfind3(tmp_path / "groups" / "sub_000.0", fx)
    cat = gs.open_snapshot(str(sub))
    assert cat.is_subfind and cat.header.hubble == pytest.approx(float(fx["hubble"]))
    subs = cat.component(1)
    assert "stellar_mass_4" in subs.names and "half_mass_radius" in subs.names
    physical = subs.physical()
    for k in range(6):
        assert physical[f"stellar_mass_{k}"] == {"factor": pytest.approx(_msun(fx)), "unit": "Msun"}
    assert cat.component(0).physical()["group_mass"] == {"factor": pytest.approx(_msun(fx)),
                                                         "unit": "Msun"}
    # The ID list is a component of its own: its rows are what SOFF and SLEN index.
    ids = cat.component(2)
    assert ids.num_rows == len(fx["pid"]) and "pid" in ids.names
    assert np.array_equal(np.asarray(ids.take("pid", np.arange(5))), fx["pid"][:5])
    gas = gs.open_snapshot(str(snap)).component(0)
    assert gas.units()["temperature_block"] == "K"
    assert gas.physical()["temperature_block"] == {"factor": 1.0, "unit": "K"}


# ── The phase diagram ────────────────────────────────────────────────────────

@pytest.mark.asyncio
async def test_the_phase_diagram_reproduces_the_groups_definition_bin_by_bin(
        client, auth_headers, d10, fx):
    """x = log10 RHO in code units, y = log10 of the stored TEMP block, count
    weighted, 500 bins over the data range: the same 250,000 bins as numpy's
    hist2d of the logarithms of the same values."""
    ids, _ = d10
    body = {"dataset_id": ids["gas"], "weight_field": "",
            "x": {"field": "rho", "scale": "log", "bins": 500},
            "y": {"field": "temperature_block", "scale": "log", "bins": 500}}
    out = (await client.post("/v1/catalogue/phase_diagram", json=body,
                             headers=auth_headers)).json()
    assert out["valid"], out["error"]
    d = out["diagram"]
    rho, temp = fx["gas_rho"].astype(np.float64), fx["gas_temp"].astype(np.float64)
    ref, xe, ye = np.histogram2d(np.log10(rho), np.log10(temp), bins=500)
    counts = np.asarray(d["counts"], dtype=np.float64)
    assert counts.shape == (500, 500) and np.array_equal(counts, ref)
    assert d["binned_rows"] == len(rho) and d["outside_rows"] == 0 and d["dropped_rows"] == 0
    assert np.allclose(np.log10(d["x_edges"]), xe, atol=1e-5)
    assert np.allclose(np.log10(d["y_edges"]), ye, atol=1e-5)
    assert np.array_equal(np.asarray(d["weights"]), ref)            # a count: weight 1
    assert out["units"]["y"] == "K" and out["units"]["weight"] == "count"
    # Their script takes the logarithm of the float32 blocks in float32: a value
    # within one float32 step of a bin edge can fall in the next bin there. That
    # moves a few particles in 10^4, which this does not reproduce on purpose.
    ref32, _, _ = np.histogram2d(np.log10(fx["gas_rho"]), np.log10(fx["gas_temp"]), bins=500)
    assert np.abs(counts - ref32).sum() <= 2 * 0.001 * len(rho)
    # Mass weighted, as the app's gas preset is: the same bins, each particle its mass.
    body["weight_field"] = "mass"
    heavy = (await client.post("/v1/catalogue/phase_diagram", json=body,
                               headers=auth_headers)).json()
    assert heavy["valid"] and heavy["diagram"]["selected_weight"] == pytest.approx(
        1e-3 * len(rho), rel=1e-6)
    assert np.allclose(np.asarray(heavy["diagram"]["weights"]), counts * 1e-3, rtol=1e-6)


@pytest.mark.asyncio
async def test_the_phase_diagram_options_range_scale_and_unusable_rows(
        client, auth_headers, tmp_path, fx):
    """An explicit range (rows outside it are counted, not binned), a linear
    axis, and the rows a logarithm cannot take (zero or negative density or
    temperature: dropped and counted) all against numpy's histogram2d."""
    gas_fx = dict(fx)
    rho, temp = fx["gas_rho"].copy(), fx["gas_temp"].copy()
    rho[:7] = 0.0                                  # a zero density
    temp[10:14] = -5.0                             # a negative temperature
    gas_fx["gas_rho"], gas_fx["gas_temp"] = rho, temp
    snap = _write_snapshot(tmp_path / "snapdir", gas_fx)
    gas = await _open(client, auth_headers, snap, 0)

    async def ask(x, y, weight=""):
        out = (await client.post("/v1/catalogue/phase_diagram", headers=auth_headers, json={
            "dataset_id": gas, "weight_field": weight, "x": x, "y": y})).json()
        assert out["valid"], out["error"]
        return out["diagram"]
    ok = (rho > 0) & (temp > 0)
    lr, lt = np.log10(rho[ok].astype(np.float64)), np.log10(temp[ok].astype(np.float64))
    # Log axes: the unusable rows are dropped and counted.
    d = await ask({"field": "rho", "scale": "log", "bins": 50},
                  {"field": "temperature_block", "scale": "log", "bins": 40})
    assert d["dropped_rows"] == int((~ok).sum()) and d["binned_rows"] == int(ok.sum())
    ref, _, _ = np.histogram2d(lr, lt, bins=[50, 40])
    assert np.array_equal(np.asarray(d["counts"]), ref)
    # A range given in the quantity's own unit, on both axes.
    x_lo, x_hi = float(np.percentile(rho[ok], 20)), float(np.percentile(rho[ok], 80))
    y_lo, y_hi = float(np.percentile(temp[ok], 10)), float(np.percentile(temp[ok], 90))
    d = await ask({"field": "rho", "scale": "log", "bins": 30, "min": x_lo, "max": x_hi},
                  {"field": "temperature_block", "scale": "log", "bins": 30, "min": y_lo,
                   "max": y_hi})
    inside = ((lr >= np.log10(x_lo)) & (lr <= np.log10(x_hi))
              & (lt >= np.log10(y_lo)) & (lt <= np.log10(y_hi)))
    assert d["binned_rows"] + d["outside_rows"] == int(ok.sum())
    assert abs(d["binned_rows"] - int(inside.sum())) <= 2          # a value on an edge
    # A linear temperature axis, mass weighted.
    d = await ask({"field": "rho", "scale": "log", "bins": 20},
                  {"field": "temperature_block", "scale": "linear", "bins": 20}, "mass")
    ref, _, _ = np.histogram2d(np.log10(rho[(rho > 0)].astype(np.float64)),
                               temp[rho > 0].astype(np.float64), bins=20)
    assert d["dropped_rows"] == int((rho <= 0).sum())
    assert np.asarray(d["weights"]).sum() == pytest.approx(1e-3 * (rho > 0).sum(), rel=1e-6)
    assert np.allclose(np.asarray(d["weights"]), ref * 1e-3, rtol=1e-6)


# ── The two M* - M_BH definitions ────────────────────────────────────────────

@pytest.mark.asyncio
async def test_nearest_bh_equals_the_quick_look_object_by_object(client, auth_headers, d10, fx, ref):
    ids, _ = d10
    out = await _props(client, auth_headers, ids, definition="nearest_bh")
    assert out["valid"], out["error"]
    t = out["table"]
    n = len(fx["s_index"])
    assert out["rows"] == n and t["index"] == list(range(n))
    mine = _quick_subhalo_to_bh(fx)
    kept = [i for i, m in enumerate(mine) if m[0]]
    assert kept, "the fixture has subhalos with a black hole within 2 half-mass radii"
    for i, (ok, a, dist) in enumerate(mine):
        assert (t["n_bh"][i] > 0) == ok
        if not ok:
            assert t["bh_mass_msun"][i] is None
            continue
        assert t["bh_id"][i] == int(fx["bh_id"][a])
        assert t["bh_mass_msun"][i] == pytest.approx(float(fx["bh_ma"][a]) * _msun(fx), rel=1e-6)
        assert t["stellar_mass_msun"][i] == pytest.approx(float(fx["s_smst"][i, 4]) * _msun(fx),
                                                          rel=1e-6)
        assert t["bh_distance_table"][i] == pytest.approx(dist, rel=1e-5)
    assert out["definitions"]["named_definition"]["name"] == "nearest_bh"
    if ref is None:
        return
    # What the group's script gave on the whole snapshot for the same subhalos.
    full = ref["quick_look_subhalo_to_bh"]
    assert [r["subhalo"] for r in full] == [int(s) for s in fx["s_index"]]
    assert [r["accepted"] for r in full] == [m[0] for m in mine]
    for i, r in enumerate(full):
        if r["accepted"]:
            assert t["bh_id"][i] == r["bh_id"]
            assert t["bh_mass_msun"][i] == pytest.approx(r["bh_mass_msun"], rel=1e-6)
            assert t["stellar_mass_msun"][i] == pytest.approx(r["stellar_mass_msun"], rel=1e-6)
            assert t["bh_distance_table"][i] == pytest.approx(r["distance"], rel=1e-5)


@pytest.mark.asyncio
async def test_nearest_subhalo_takes_each_black_hole_to_its_subhalo(client, auth_headers, d10,
                                                                    fx, ref):
    ids, _ = d10
    out = await _props(client, auth_headers, ids, definition="nearest_subhalo")
    assert out["valid"], out["error"]
    t = out["table"]
    mine = _quick_bh_to_subhalo(fx)
    kept = [b for b, m in enumerate(mine) if m[0]]
    assert out["rows"] == len(kept) and [int(v) for v in t["bh_id"]] == [int(fx["bh_id"][b])
                                                                         for b in kept]
    for row, b in enumerate(kept):
        _, s, dist = mine[b]
        assert t["index"][row] == s
        assert t["bh_mass_msun"][row] == pytest.approx(float(fx["bh_ma"][b]) * _msun(fx), rel=1e-6)
        assert t["stellar_mass_msun"][row] == pytest.approx(float(fx["s_smst"][s, 4]) * _msun(fx),
                                                            rel=1e-6)
        assert t["bh_distance_table"][row] == pytest.approx(dist, rel=1e-5)
    # Several black holes can share a subhalo: one row each.
    assert len(set(t["index"])) <= len(t["index"])
    if ref is None:
        return
    # The black holes whose nearest subhalo of the whole snapshot is in the fixture.
    by_id = {int(i): row for row, i in enumerate(t["bh_id"])}
    checked = 0
    for r in ref["quick_look_bh_to_subhalo"]:
        row = by_id.get(r["bh_id"])
        assert (row is not None) == r["accepted"]
        if row is None:
            continue
        checked += 1
        assert int(fx["s_index"][t["index"][row]]) == r["subhalo"]
        assert t["bh_mass_msun"][row] == pytest.approx(r["bh_mass_msun"], rel=1e-6)
        assert t["stellar_mass_msun"][row] == pytest.approx(r["stellar_mass_msun"], rel=1e-6)
        assert t["bh_distance_table"][row] == pytest.approx(r["distance"], rel=1e-5)
    assert checked >= 5


@pytest.mark.asyncio
@pytest.mark.parametrize("decoys", [False, True])
async def test_central_aperture_equals_the_analysis_script(client, auth_headers, tmp_path, fx,
                                                           ref, decoys):
    """A group above a mass with no contaminants: its central's M* is the stars
    of its own ID list within 36 table units; the black hole the most massive
    within RHMS; a satellite's M* the catalogue's. With ``decoys`` the aperture
    also holds stars the ID list does not (a neighbour's): they do not count."""
    extra = None
    if decoys:
        rng = np.random.default_rng(11)
        centre = fx["s_pos"][int(np.flatnonzero(fx["s_len"] > 0)[0])].astype(np.float64)
        direction = rng.normal(size=(400, 3))
        direction /= np.linalg.norm(direction, axis=1)[:, None]
        extra = ((centre + direction * rng.uniform(0, 35, (400, 1))).astype(np.float32),
                 np.arange(3_900_000_000, 3_900_000_400, dtype=np.uint32),
                 np.full(400, 5e-3, dtype=np.float32))
    snap = _write_snapshot(tmp_path / "snapdir", fx, extra_stars=extra)
    sub = _write_subfind3(tmp_path / "groups" / "sub_000.0", fx)
    ids = {"sub": await _open(client, auth_headers, sub, 1),
           "stars": await _open(client, auth_headers, snap, 4),
           "bh": await _open(client, auth_headers, snap, 5)}
    cut = float(fx["cut_msun"])
    out = await _props(client, auth_headers, ids, definition="central_aperture",
                       min_group_mass_msun=cut)
    assert out["valid"], out["error"]
    t = out["table"]
    # The groups above the cut with no contaminants, their subhalos in catalogue order.
    mass = fx["g_mtot"].astype(np.float64) * _msun(fx)
    groups = [g for g in range(len(mass)) if mass[g] >= cut and fx["g_ncon"][g] == 0]
    assert groups and len(groups) < len(mass)
    members = [i for i in range(len(fx["s_index"])) if int(fx["s_grnr"][i]) in groups]
    first = {g: min(i for i in members if int(fx["s_grnr"][i]) == g) for g in groups}
    assert t["index"] == members and out["rows"] == len(members)
    centrals = [k for k, i in enumerate(members) if i in first.values()]
    assert [k for k, c in enumerate(t["central"]) if c == 1] == centrals
    assert [k for k, c in enumerate(t["star_mass_from_ids"]) if c == 1] == centrals
    for k, i in enumerate(members):
        if k in centrals:
            best, stars, _ = _analysis_central(fx, i)
            assert t["stellar_mass_msun"][k] == pytest.approx(stars * _msun(fx), rel=1e-6)
        else:
            # A satellite: the catalogue's own SMST[4].
            assert t["stellar_mass_msun"][k] == pytest.approx(
                float(fx["s_smst"][i, 4]) * _msun(fx), rel=1e-6)
            d = np.linalg.norm(fx["bh_pos"].astype(np.float64)
                               - fx["s_pos"][i].astype(np.float64), axis=1)
            inside = np.flatnonzero(d < fx["s_rhms"][i])
            best = inside[np.argmax(fx["bh_ma"][inside])] if inside.size else None
        # The most massive black hole within RHMS (BHMA), not the nearest.
        assert (t["n_bh"][k] > 0) == (best is not None)
        if best is not None:
            assert t["bh_id"][k] == int(fx["bh_id"][best])
            assert t["bh_mass_msun"][k] == pytest.approx(float(fx["bh_ma"][best]) * _msun(fx),
                                                         rel=1e-6)
    text = out["definitions"]["stellar_mass_msun"]
    assert "SubFind ID list" in text and "36" in text
    if ref is None:
        # The synthetic groups are laid out for these: a satellite with no black hole, a
        # central whose most massive black hole is not its nearest, a list with no star.
        assert any(n == 0 for k, n in enumerate(t["n_bh"]) if k not in centrals)
        g0 = members.index(first[0])
        nearest = int(np.argmin(np.linalg.norm(
            fx["bh_pos"].astype(np.float64) - fx["s_pos"][first[0]].astype(np.float64), axis=1)))
        assert t["bh_id"][g0] != int(fx["bh_id"][nearest])
        lone = members.index(first[4])
        assert t["stellar_mass_msun"][lone] == 0.0
        return
    # What the script gave on the whole snapshot, for the central whose stars the extract holds.
    c = ref["central_analysis"]
    k = members.index(int(np.flatnonzero(fx["s_index"] == c["subhalo"])[0]))
    assert _analysis_central(fx, members[k])[2] == c["stars_in_aperture_and_list"]
    assert t["stellar_mass_msun"][k] == pytest.approx(c["stellar_mass_msun"], rel=1e-6)
    assert t["bh_mass_msun"][k] == pytest.approx(c["bh_mass_msun"], rel=1e-6)
    assert t["bh_id"][k] == c["bh_id"]
    assert t["bh_distance_table"][k] == pytest.approx(c["bh_distance"], rel=1e-4)


@pytest.mark.asyncio
async def test_group_cuts_and_named_definition_defaults(client, auth_headers, d10, fx):
    ids, _ = d10
    # No mass cut: every group with no contaminants (197 has some).
    out = await _props(client, auth_headers, ids, definition="central_aperture")
    assert out["valid"], out["error"]
    groups = sorted(set(out["table"]["group"]))
    contaminated = [i for i, n in enumerate(fx["g_ncon"]) if n > 0]
    assert contaminated and groups == [g for g in range(len(fx["g_ncon"]))
                                       if g not in contaminated]
    assert "NCON = 0" in out["definitions"]["objects"]
    # A request's own field wins over the definition's 2 x RHMS acceptance.
    narrow = await _props(client, auth_headers, ids, definition="nearest_bh",
                          bh_search_half_mass_factor=1e-6)
    wide = await _props(client, auth_headers, ids, definition="nearest_bh")
    assert sum(1 for n in narrow["table"]["n_bh"] if n) == 0
    assert sum(1 for n in wide["table"]["n_bh"] if n) > 0
    assert narrow["definitions"]["named_definition"]["fields"]["bh_search_half_mass_factor"] == 1e-6


@pytest.mark.asyncio
async def test_the_new_columns_are_exported_with_their_units(client, auth_headers, d10,
                                                            _isolated_exports):
    from astropy.io import fits
    ids, _ = d10
    out = await _props(client, auth_headers, ids, definition="nearest_subhalo",
                       export_formats=["fits", "csv"])
    assert out["valid"], out["error"]
    assert out["units"]["bh_distance_table"] == "table units"
    names = {e["format"]: e["workspace_filename"] for e in out["exports"]}
    with fits.open(_isolated_exports / names["fits"]) as hdul:
        assert len(hdul["OBJECTS"].data) == out["rows"]
        assert "BH_DISTANCE_TABLE" in hdul["OBJECTS"].columns.names
    csv = (_isolated_exports / names["csv"]).read_text()
    assert "# bh_distance_table [table units]" in csv


@pytest.mark.asyncio
async def test_refusals_say_what_a_definition_needs(client, auth_headers, d10):
    ids, _ = d10
    no_bh = {"catalogue_dataset_id": ids["sub"], "star_dataset_id": ids["stars"]}
    for body, text in (
            ({**no_bh, "definition": "nearest_bh"}, "bh_dataset_id"),
            ({**no_bh, "bh_dataset_id": ids["bh"], "definition": "central_aperture",
              "star_dataset_id": ""}, "star_dataset_id"),
            ({**no_bh, "bh_dataset_id": ids["bh"], "membership": "aperture",
              "bh_search_half_mass_factor": 2.0}, "membership 'catalogue'"),
            ({**no_bh, "bh_dataset_id": ids["bh"], "membership": "catalogue",
              "bh_association": "bh_to_subhalo"}, "bh_search_half_mass_factor"),
            ({"catalogue_dataset_id": ids["group"], "star_dataset_id": ids["stars"],
              "bh_dataset_id": ids["bh"], "definition": "central_aperture"}, "subhalo")):
        out = (await client.post("/v1/catalogue/object_properties", json=body,
                                 headers=auth_headers)).json()
        assert not out["valid"] and text in out["error"], (body, out["error"])


# ── The kernels, against brute force ─────────────────────────────────────────

@pytest.mark.parametrize("period", [None, 1000.0])
def test_nearest_object_against_brute_force(period):
    rng = np.random.default_rng(2)
    centres = rng.uniform(0, 1000, (60, 3))
    radii = rng.uniform(20, 120, 60)
    points = rng.uniform(0, 1000, (500, 3))
    owner, dist = op.nearest_object(points, centres, radii, [period] * 3)
    for p in range(len(points)):
        d = points[p] - centres
        if period:
            d -= period * np.round(d / period)
        r = np.linalg.norm(d, axis=1)
        j = int(np.argmin(r))
        if r[j] < radii[j]:
            assert owner[p] == j and dist[p] == pytest.approx(r[j], rel=1e-12)
        else:
            assert owner[p] == -1 and np.isnan(dist[p])


def test_id_aperture_pass_counts_only_the_objects_own_particles():
    rng = np.random.default_rng(5)
    n_obj, n = 6, 5000
    centres = rng.uniform(-50, 50, (n_obj, 3))
    radii = np.full(n_obj, 15.0)
    pos = centres[rng.integers(0, n_obj, n)] + rng.normal(0, 9, (n, 3))
    ident = np.arange(1000, 1000 + n, dtype=np.float64)
    mass = rng.uniform(1, 2, n)
    owner = rng.integers(-1, n_obj, n)                    # the object whose list holds each id
    lists = {i: ident[owner == i].astype(np.uint32) for i in range(n_obj)}

    def id_lists(i):
        part = lists[i]
        for a in range(0, len(part), 700):             # the list comes in pieces
            yield part[a:a + 700]

    def chunks():
        for a in range(0, n, 1100):
            yield ({"x": pos[a:a + 1100, 0], "y": pos[a:a + 1100, 1], "z": pos[a:a + 1100, 2],
                    "id": ident[a:a + 1100], "mass": mass[a:a + 1100]}, 1.0)
    grid = op.ObjectGrid(centres, radii, [None] * 3)
    acc = op.Accumulators(n_obj, 1, 0)
    op.id_aperture_pass(chunks, grid, id_lists, acc, pos_fields=["x", "y", "z"], id_field="id",
                        weight_field="mass", periods=[None] * 3)
    for i in range(n_obj):
        mine = (owner == i) & (np.linalg.norm(pos - centres[i], axis=1) <= radii[i])
        assert acc.counts[i] == mine.sum()
        assert acc.sums[i, 0] == pytest.approx(mass[mine].sum(), rel=1e-12)


def _one_object_pass(ident, mass, listed):
    """id_aperture_pass for one object at the origin, all particles inside it."""
    n = len(ident)
    pos = np.zeros((n, 3))

    def chunks():
        yield {"x": pos[:, 0], "y": pos[:, 1], "z": pos[:, 2], "id": ident,
               "mass": np.asarray(mass, dtype=np.float64)}, 1.0
    acc = op.Accumulators(1, 1, 0)
    op.id_aperture_pass(chunks, op.ObjectGrid(np.zeros((1, 3)), np.array([1.0]), [None] * 3),
                        lambda i: iter([np.asarray(listed)]), acc, pos_fields=["x", "y", "z"],
                        id_field="id", weight_field="mass", periods=[None] * 3)
    return int(acc.counts[0]), float(acc.sums[0, 0])


def test_id_aperture_pass_with_repeated_ids():
    """A repeated star id keeps its owner on every copy."""
    ident = np.array([2 ** 60, 2 ** 60, 5, 7], dtype=np.uint64)
    assert _one_object_pass(ident, [1.0, 2.0, 4.0, 8.0],
                            np.array([2 ** 60, 5], dtype=np.uint64)) == (3, 7.0)


@pytest.mark.parametrize("listed_dtype", [np.uint64, np.int64, np.uint32])
def test_id_aperture_pass_tells_apart_ids_above_two_to_the_53(listed_dtype):
    """float64 cannot tell 2^53 from 2^53 + 1: the ids stay integers from the
    particle table to the match, so only the listed one counts."""
    big = 2 ** 53
    ident = np.array([big, big + 1, big + 2, big + 3], dtype=np.uint64)
    mass = [10.0, 20.0, 40.0, 80.0]
    assert _one_object_pass(ident, mass, np.array([big + 1], dtype=np.uint64)) == (1, 20.0)
    assert _one_object_pass(ident, mass, np.array([big], dtype=np.uint64)) == (1, 10.0)
    assert _one_object_pass(ident, mass, np.array([big + 3, big + 2], dtype=np.int64)) == (2, 120.0)
    # A list of ids that fit narrower types meets the 64-bit ones just the same.
    small = np.array([5, 6, 2 ** 31 + 1], dtype=np.uint64)
    assert _one_object_pass(small, [1.0, 2.0, 4.0],
                            np.array([6, 2 ** 31 + 1], dtype=listed_dtype)) == (2, 6.0)
    # The two ids are two keys, not one.
    assert len(set(op.id_keys(ident).tolist())) == 4


def test_id_keys_round_float_ids_of_a_loaded_table():
    assert op.id_keys(np.array([5.0, 7.0, 1e9])).tolist() == [5, 7, 10 ** 9]
    # Above 2^63 a float id still has a key; NaN, infinity and negatives have the one no id has.
    keys = op.id_keys(np.array([2.0 ** 63, np.nan, np.inf, -3.0]))
    assert keys.tolist() == [2 ** 63] + [2 ** 64 - 1] * 3
    assert op.id_keys(np.array([5, 7], dtype=np.int32)).dtype == np.uint64


def test_an_unusable_float_id_meets_no_listed_id():
    # A NaN id must not match a list holding 2^64 - 1 (the unusable key's value),
    # nor a negative fractional one id 0, on either side.
    def chunks():
        yield {"x": np.zeros(3), "y": np.zeros(3), "z": np.zeros(3),
               "id": np.array([np.nan, -0.25, 5.0]), "mass": np.array([10.0, 30.0, 20.0])}, 1.0
    acc = op.Accumulators(1, 1, 0)
    op.id_aperture_pass(chunks, op.ObjectGrid(np.zeros((1, 3)), np.ones(1), [None] * 3),
                        lambda i: iter([np.array([2 ** 64 - 1, 0, 5], dtype=np.uint64),
                                        np.array([-0.4, 5.0])]), acc,
                        pos_fields=["x", "y", "z"], id_field="id", weight_field="mass",
                        periods=[None] * 3)
    assert acc.counts.tolist() == [1]
    assert acc.sums[0, 0] == 20.0


@pytest.mark.asyncio
async def test_a_longids_run_keeps_the_stars_of_a_list_apart_from_their_neighbours(
        client, auth_headers, tmp_path, fx):
    """The snapshot and its SubFind lists with 64-bit ids just above 2^53, where
    a float64 pairs 2k with 2k + 1: a listed star next to an unlisted one of the
    aperture (a neighbour's) must not carry it along."""
    shift = np.uint64(2 ** 53 + 1)
    wide = {**fx, "star_id": fx["star_id"].astype(np.uint64) + shift,
            "pid": fx["pid"].astype(np.uint64) + shift}
    # The ids the run carries are exact in uint64; as float64 some of them are not distinct.
    assert len(np.unique(wide["star_id"].astype(np.float64))) < len(np.unique(wide["star_id"]))
    snap = _write_snapshot(tmp_path / "snapdir", wide, wide=True)
    sub = _write_subfind3(tmp_path / "groups" / "sub_000.0", wide, wide=True)
    ids = {"sub": await _open(client, auth_headers, sub, 1),
           "stars": await _open(client, auth_headers, snap, 4),
           "bh": await _open(client, auth_headers, snap, 5)}
    out = await _props(client, auth_headers, ids, definition="central_aperture",
                       min_group_mass_msun=float(fx["cut_msun"]))
    assert out["valid"], out["error"]
    t = out["table"]
    exact_total = 0.0
    for k, i in enumerate(t["index"]):
        if t["central"][k] != 1:
            continue
        _, stars, _ = _analysis_central(wide, i)
        exact_total += stars
        assert t["stellar_mass_msun"][k] == pytest.approx(stars * _msun(fx), rel=1e-6)
    # What a float64 comparison would have given differs, so the test can fail.
    rounded = {**wide, "star_id": wide["star_id"].astype(np.float64),
               "pid": wide["pid"].astype(np.float64)}
    naive = sum(_analysis_central(rounded, i)[1] for k, i in enumerate(t["index"])
                if t["central"][k] == 1)
    if "_ref" not in fx:
        assert naive != pytest.approx(exact_total, rel=1e-9)
