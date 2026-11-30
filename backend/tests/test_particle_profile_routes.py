"""The profile and phase-diagram routes and tasks on a Gadget snapshot read
out of core and on the same particles loaded as a VBT table (issue #426)."""
from __future__ import annotations

import asyncio
import threading

import numpy as np
import pytest

BOX = 1000.0
N = 20_000


def _halo(seed=21):
    """An NFW halo (c = 8, r200 = 100) centred on the box face x = 0."""
    from scipy.special import lambertw
    rng = np.random.default_rng(seed)
    c = 8.0
    mu = rng.uniform(0, 1, N) * (np.log(1 + c) - c / (1 + c))
    x = -1.0 / np.real(lambertw(-np.exp(-mu - 1.0))) - 1.0
    cos_t = rng.uniform(-1, 1, N)
    phi = rng.uniform(0, 2 * np.pi, N)
    sin_t = np.sqrt(1 - cos_t ** 2)
    r = 100.0 / c * x
    pos = np.column_stack([r * sin_t * np.cos(phi), r * sin_t * np.sin(phi), r * cos_t])
    pos += np.array([0.0, 500.0, 500.0])
    pos = np.mod(pos, BOX)
    vel = rng.normal(0, 50.0, (N, 3))
    mass = rng.uniform(1.0, 2.0, N)
    return pos, vel, mass


def _gadget(tmp_path, pos, vel, mass):
    h5py = pytest.importorskip("h5py")
    path = tmp_path / "halo.hdf5"
    with h5py.File(path, "w") as h:
        hd = h.create_group("Header")
        hd.attrs["NumPart_ThisFile"] = np.array([0, N, 0, 0, 0, 0], dtype=np.int32)
        hd.attrs["NumPart_Total"] = np.array([0, N, 0, 0, 0, 0], dtype=np.uint32)
        hd.attrs["MassTable"] = np.zeros(6)
        hd.attrs["NumFilesPerSnapshot"] = 1
        hd.attrs["BoxSize"] = BOX
        hd.attrs["Time"] = 0.5
        hd.attrs["Redshift"] = 1.0
        hd.attrs["HubbleParam"] = 0.7
        hd.attrs["Omega0"] = 0.3
        hd.attrs["OmegaLambda"] = 0.7
        h.create_group("Parameters").attrs["ComovingIntegrationOn"] = 1
        g = h.create_group("PartType1")
        g.create_dataset("Coordinates", data=pos.astype(np.float32))
        g.create_dataset("Velocities", data=vel.astype(np.float32))
        g.create_dataset("Masses", data=mass.astype(np.float32))
        g.create_dataset("ParticleIDs", data=np.arange(N, dtype=np.uint32))
    return str(path)


def _vbt(tmp_path, pos, vel, mass):
    data = np.vstack([pos.T, vel.T, mass[None, :]]).astype("<f4")
    binary = tmp_path / "halo.bin"
    data.tofile(binary)
    (tmp_path / "halo.bin.head").write_text(
        f"float\n7\n{N}\nlittle\nx\ny\nz\nvx\nvy\nvz\nmass\n")
    return str(tmp_path / "halo.bin.head")


async def _open(client, headers, path, fmt):
    body = (await client.post("/v1/catalogue/open", json={"path": path, "format": fmt},
                              headers=headers)).json()
    assert body["valid"], body
    return body["dataset_id"]


async def _wait(client, headers, task_id):
    for _ in range(600):
        status = (await client.get(f"/v1/tasks/{task_id}", headers=headers)).json()
        if status["status"] not in ("pending", "running"):
            return status
        await asyncio.sleep(0.02)
    raise AssertionError("task did not finish")


@pytest.mark.asyncio
async def test_the_centre_searchs_message_ends_with_the_search(client, auth_headers, tmp_path,
                                                               monkeypatch):
    """The task says what the centre search is doing, and says nothing during
    the profile passes that follow, or once the task has ended."""
    from app import particle_profiles as pp
    from app.tasks import TASKS
    pos, vel, mass = _halo()
    gadget = await _open(client, auth_headers, _gadget(tmp_path, pos, vel, mass), "gadget")
    real_search, real_profile = pp.shrinking_sphere_centre, pp.radial_profile
    seen = {}

    def running_message():
        return [t.message for t in list(TASKS._tasks.values())
                if t.operation == "catalogue_profile" and t.status == "running"]

    def search(*args, **kwargs):
        out = real_search(*args, **kwargs)
        seen["during_search"] = running_message()
        return out

    def profile(*args, **kwargs):
        seen["during_profile"] = running_message()
        return real_profile(*args, **kwargs)

    monkeypatch.setattr(pp, "shrinking_sphere_centre", search)
    monkeypatch.setattr(pp, "radial_profile", profile)
    created = (await client.post("/v1/tasks/catalogue_profile", json={
        "dataset_id": gadget, "columns": [], "bins": 8, "centre": {"mode": "shrinking_sphere"}},
        headers=auth_headers)).json()
    status = await _wait(client, auth_headers, created["task_id"])
    assert status["status"] == "completed" and status["result"]["valid"]
    assert seen["during_search"][0].startswith("Centre search by shrinking spheres")
    assert seen["during_profile"] == [""]
    assert status["message"] == ""

    def refused(*args, **kwargs):
        seen["during_search"] = running_message()
        raise pp.ProfileCancelled("stop")

    monkeypatch.setattr(pp, "shrinking_sphere_centre", search)
    monkeypatch.setattr(pp, "shrinking_sphere_centre",
                        lambda *a, **k: (k["note"]("Centre search, pass 1 of 2: 10 % read"),
                                         refused())[1])
    created = (await client.post("/v1/tasks/catalogue_profile", json={
        "dataset_id": gadget, "columns": [], "centre": {"mode": "shrinking_sphere"}},
        headers=auth_headers)).json()
    status = await _wait(client, auth_headers, created["task_id"])
    assert status["status"] == "cancelled" and status["message"] == ""
    assert seen["during_search"] == ["Centre search, pass 1 of 2: 10 % read"]


@pytest.mark.asyncio
async def test_profile_out_of_core_equals_in_memory_and_wraps(client, auth_headers, tmp_path,
                                                                monkeypatch):
    from app.routers import catalogue as cat
    monkeypatch.setattr(cat, "PARTICLE_CHUNK_ROWS", 3_001)
    monkeypatch.setattr(cat, "DIAGNOSTIC_CHUNK_ROWS", 4_999)
    pos, vel, mass = _halo()
    gadget = await _open(client, auth_headers, _gadget(tmp_path, pos, vel, mass), "gadget")
    vbt = await _open(client, auth_headers, _vbt(tmp_path, pos, vel, mass), "vbt")
    request = {"columns": ["radial_velocity"], "bins": 12,
               "centre": {"mode": "shrinking_sphere"}}
    created = (await client.post("/v1/tasks/catalogue_profile",
                                 json={"dataset_id": gadget, **request},
                                 headers=auth_headers)).json()
    status = await _wait(client, auth_headers, created["task_id"])
    assert status["status"] == "completed" and status["operation"] == "catalogue_profile"
    assert status["message"] == ""                  # nothing is left to say once it ends
    out_of_core = status["result"]
    assert out_of_core["valid"], out_of_core["error"]
    in_memory = (await client.post("/v1/catalogue/profile",
                                   json={"dataset_id": vbt, "period": BOX, **request},
                                   headers=auth_headers)).json()
    assert in_memory["valid"], in_memory["error"]

    found = np.asarray(out_of_core["centre"]["centre"])
    delta = found - np.array([0.0, 500.0, 500.0])
    delta -= BOX * np.round(delta / BOX)
    assert np.linalg.norm(delta) <= 1.0                  # 1 % of r200 = 100
    np.testing.assert_allclose(out_of_core["centre"]["centre"], in_memory["centre"]["centre"],
                               atol=1e-6 * BOX)
    assert out_of_core["profile"]["count"] == in_memory["profile"]["count"]
    np.testing.assert_allclose(out_of_core["profile"]["mass"], in_memory["profile"]["mass"],
                               rtol=1e-9)
    assert sum(out_of_core["profile"]["count"]) + out_of_core["profile"]["inside_r_min"][
        "count"] + out_of_core["profile"]["outside_r_max"]["count"] == N
    assert out_of_core["profile"]["r_max"] <= BOX / 2
    assert out_of_core["units"]["radius"] and out_of_core["provenance"]["selection"] == [
        "complete dataset"]
    assert "minimum-image" in out_of_core["provenance"]["frame"]
    physical = out_of_core["units"]["physical"]
    assert physical["radius"]["unit"] == "kpc"
    assert physical["radius"]["factor"] == pytest.approx(0.5 / 0.7, rel=1e-3)
    assert physical["velocity"]["factor"] == pytest.approx(np.sqrt(0.5), rel=1e-6)
    assert physical["density"]["factor"] == pytest.approx(
        (1e10 / 0.7) / (0.5 / 0.7) ** 3, rel=1e-3)
    assert physical["density"]["unit"] == "Msun/kpc^3"

    unwrapped = (await client.post("/v1/catalogue/profile",
                                   json={"dataset_id": vbt, "period": 0, **request},
                                   headers=auth_headers)).json()
    far = np.asarray(unwrapped["centre"]["centre"]) - np.array([0.0, 500.0, 500.0])
    far -= BOX * np.round(far / BOX)
    assert np.linalg.norm(far) > 1.0


@pytest.mark.asyncio
async def test_phase_diagram_task_closes_the_mass_of_a_selection(client, auth_headers,
                                                                  tmp_path):
    pos, vel, mass = _halo(seed=22)
    vbt = await _open(client, auth_headers, _vbt(tmp_path, pos, vel, mass), "vbt")
    selection = [{"op": "inside", "sphere": {"fields": ["x", "y", "z"],
                                             "center": [0.0, 500.0, 500.0], "radius": 60.0,
                                             "period": BOX}}]
    body = {"dataset_id": vbt, "filters": selection, "weight_field": "mass", "period": BOX,
            "x": {"field": "radius", "scale": "log", "bins": 24},
            "y": {"field": "radial_velocity", "bins": 20},
            "centre": {"mode": "point", "point": [0.0, 500.0, 500.0]}}
    created = (await client.post("/v1/tasks/catalogue_phase_diagram", json=body,
                                 headers=auth_headers)).json()
    status = await _wait(client, auth_headers, created["task_id"])
    result = status["result"]
    assert result["valid"], result["error"]
    d = pos - np.array([0.0, 500.0, 500.0])
    d -= BOX * np.round(d / BOX)
    inside = np.sum(d * d, axis=1) <= 3600.0
    expected = float(mass.astype(np.float32).astype(np.float64)[inside].sum())
    diagram = result["diagram"]
    assert diagram["selected_rows"] == int(inside.sum())
    assert diagram["selected_weight"] == pytest.approx(expected, rel=1e-9)
    assert diagram["binned_weight"] + diagram["outside_weight"] + diagram["dropped_weight"] \
        == pytest.approx(expected, rel=1e-12)
    assert result["centre"]["centre_velocity_from"]["particles"] >= 1000
    assert result["provenance"]["selection"][0].startswith("sphere: inside")


@pytest.mark.asyncio
async def test_a_profile_task_can_be_cancelled(client, auth_headers, tmp_path, monkeypatch):
    from app.routers import particle_profiles as routes
    pos, vel, mass = _halo(seed=23)
    vbt = await _open(client, auth_headers, _vbt(tmp_path, pos, vel, mass), "vbt")
    gate, release = threading.Event(), threading.Event()
    real = routes._selection_chunks

    def slow(entry, filters, columns):
        chunks = real(entry, filters, columns)

        def gated():
            for item in chunks():
                gate.set()
                release.wait(5)
                yield item
        return gated
    monkeypatch.setattr(routes, "_selection_chunks", slow)
    created = (await client.post("/v1/tasks/catalogue_profile",
                                 json={"dataset_id": vbt, "period": BOX},
                                 headers=auth_headers)).json()
    await asyncio.to_thread(gate.wait, 5)
    cancelled = await client.delete(f"/v1/tasks/{created['task_id']}", headers=auth_headers)
    assert cancelled.status_code == 200
    release.set()
    status = (await client.get(f"/v1/tasks/{created['task_id']}", headers=auth_headers)).json()
    assert status["status"] == "cancelled"


@pytest.mark.asyncio
async def test_refusals_are_explained(client, auth_headers, tmp_path):
    pos, vel, mass = _halo(seed=24)
    vbt = await _open(client, auth_headers, _vbt(tmp_path, pos, vel, mass), "vbt")
    bad = (await client.post("/v1/catalogue/profile",
                             json={"dataset_id": vbt, "columns": ["nope"]},
                             headers=auth_headers)).json()
    assert not bad["valid"] and "Unknown field" in bad["error"]
    bad = (await client.post("/v1/catalogue/phase_diagram",
                             json={"dataset_id": vbt, "x": {"field": "radius"},
                                   "y": {"field": "mass"}}, headers=auth_headers)).json()
    assert not bad["valid"] and "centre" in bad["error"]
    bad = (await client.post("/v1/catalogue/profile",
                             json={"dataset_id": vbt, "centre": {"mode": "point"}},
                             headers=auth_headers)).json()
    assert not bad["valid"] and "three finite" in bad["error"]


@pytest.mark.asyncio
async def test_a_target_row_is_a_centre(client, auth_headers, tmp_path):
    pos, vel, mass = _halo(seed=25)
    vbt = await _open(client, auth_headers, _vbt(tmp_path, pos, vel, mass), "vbt")
    targets = np.array([[10.0, 20.0, 30.0], [1.0, 500.0, 499.0]], dtype="<f4").T.copy()
    (tmp_path / "targets.bin").write_bytes(targets.tobytes())
    (tmp_path / "targets.bin.head").write_text("float\n3\n2\nlittle\nx\ny\nz\n")
    target = await _open(client, auth_headers, str(tmp_path / "targets.bin.head"), "vbt")
    out = (await client.post("/v1/catalogue/profile", json={
        "dataset_id": vbt, "period": BOX, "bins": 8,
        "centre": {"mode": "target", "target_dataset_id": target, "target_row": 1}},
        headers=auth_headers)).json()
    assert out["valid"], out["error"]
    assert out["centre"]["centre"] == pytest.approx([1.0, 500.0, 499.0])
    assert out["centre"]["target_row"] == 1


@pytest.mark.asyncio
async def test_radius_axis_with_a_centre_velocity_and_a_centre_outside_a_box(
        client, auth_headers, tmp_path):
    pos, vel, mass = _halo(seed=26)
    vbt = await _open(client, auth_headers, _vbt(tmp_path, pos, vel, mass), "vbt")
    out = (await client.post("/v1/catalogue/phase_diagram", json={
        "dataset_id": vbt, "period": BOX, "weight_field": "mass",
        "x": {"field": "radius", "scale": "log", "bins": 8}, "y": {"field": "mass", "bins": 8},
        "centre": {"mode": "point", "point": [0.0, 500.0, 500.0], "velocity": [0, 0, 0]}},
        headers=auth_headers)).json()
    assert out["valid"], out["error"]
    box = [{"op": "inside", "box": {"fields": ["x", "y", "z"], "min": [10, 450, 450],
                                    "max": [60, 550, 550], "period": 0}}]
    prof = (await client.post("/v1/catalogue/profile", json={
        "dataset_id": vbt, "period": 0, "filters": box, "bins": 6,
        "centre": {"mode": "point", "point": [100.0, 500.0, 500.0]}},
        headers=auth_headers)).json()
    assert prof["valid"], prof["error"]
    assert prof["profile"]["complete_radius"] == 0.0
    assert not any(prof["profile"]["complete"])
    bad = (await client.post("/v1/catalogue/profile", json={
        "dataset_id": vbt, "centre": {"mode": "point", "point": [0, 500, 500],
                                      "velocity": [0, 0]}}, headers=auth_headers)).json()
    assert not bad["valid"] and "three finite" in bad["error"]


@pytest.mark.asyncio
async def test_a_cancelled_task_gives_its_slot_back(client, auth_headers, tmp_path, monkeypatch):
    from app.routers import particle_profiles as routes
    pos, vel, mass = _halo(seed=27)
    vbt = await _open(client, auth_headers, _vbt(tmp_path, pos, vel, mass), "vbt")
    gate, release = threading.Event(), threading.Event()
    real = routes._selection_chunks

    def slow(entry, filters, columns):
        chunks = real(entry, filters, columns)

        def gated():
            for item in chunks():
                gate.set()
                release.wait(5)
                yield item
        return gated
    monkeypatch.setattr(routes, "_selection_chunks", slow)
    first = (await client.post("/v1/tasks/catalogue_profile",
                               json={"dataset_id": vbt, "period": BOX},
                               headers=auth_headers)).json()
    await asyncio.to_thread(gate.wait, 5)
    await client.delete(f"/v1/tasks/{first['task_id']}", headers=auth_headers)
    release.set()
    monkeypatch.setattr(routes, "_selection_chunks", real)
    for _ in range(100):
        again = await client.post("/v1/tasks/catalogue_profile",
                                  json={"dataset_id": vbt, "period": BOX, "bins": 6},
                                  headers=auth_headers)
        if again.status_code == 200:
            break
        await asyncio.sleep(0.05)
    assert again.status_code == 200
    status = await _wait(client, auth_headers, again.json()["task_id"])
    assert status["status"] == "completed" and status["result"]["valid"]


def _gas(tmp_path, pos, vel, mass, seed=31):
    """The halo's particles as gas with a specific internal energy."""
    h5py = pytest.importorskip("h5py")
    path = _gadget(tmp_path, pos, vel, mass)
    rng = np.random.default_rng(seed)
    u = rng.uniform(100.0, 400.0, N)
    with h5py.File(path, "a") as h:
        h["PartType0"] = h["PartType1"]            # a gas group with the same arrays
        h["Header"].attrs["NumPart_ThisFile"] = np.array([N, 0, 0, 0, 0, 0], dtype=np.int32)
        h["Header"].attrs["NumPart_Total"] = np.array([N, 0, 0, 0, 0, 0], dtype=np.uint32)
        del h["PartType1"]
        h["PartType0"].create_dataset("InternalEnergy", data=u.astype(np.float32))
    return path, u.astype(np.float32).astype(np.float64)


@pytest.mark.asyncio
async def test_totals_of_a_gas_selection_in_physical_units(client, auth_headers, tmp_path,
                                                            monkeypatch):
    from app.gadget_snapshot import MSUN_G
    from app.routers import catalogue as cat
    monkeypatch.setattr(cat, "PARTICLE_CHUNK_ROWS", 3_001)
    pos, vel, mass = _halo(seed=31)
    path, u = _gas(tmp_path, pos, vel, mass)
    gas = await _open(client, auth_headers, path, "gadget")
    centre = np.array([0.0, 500.0, 500.0])
    selection = [{"op": "inside", "sphere": {"fields": ["x", "y", "z"],
                                             "center": centre.tolist(), "radius": 60.0,
                                             "period": BOX}}]
    created = (await client.post("/v1/tasks/catalogue_totals",
                                 json={"dataset_id": gas, "filters": selection},
                                 headers=auth_headers)).json()
    status = await _wait(client, auth_headers, created["task_id"])
    assert status["status"] == "completed" and status["operation"] == "catalogue_totals"
    out = status["result"]
    assert out["valid"], out["error"]

    d = pos.astype(np.float32).astype(np.float64) - centre
    d -= BOX * np.round(d / BOX)
    inside = np.sum(d * d, axis=1) <= 3600.0
    m = mass.astype(np.float32).astype(np.float64)[inside]
    v = vel.astype(np.float32).astype(np.float64)[inside]
    totals = out["totals"]
    q = totals["quantities"]
    assert totals["count"] == int(inside.sum()) and totals["rows"]["with_mass"] == totals["count"]
    mass_factor = 1e10 / 0.7                        # 1e10 Msun/h
    kms = np.sqrt(0.5)                              # stored v/sqrt(a), a = 0.5
    assert q["mass"]["value"] == pytest.approx(m.sum() * mass_factor, rel=1e-9)
    assert q["mass"]["unit"] == "Msun"
    v_com = (m[:, None] * v).sum(0) / m.sum()
    np.testing.assert_allclose(q["centre_of_mass_velocity"]["value"], v_com * kms, rtol=1e-9)
    np.testing.assert_allclose(q["momentum"]["value"],
                               (m[:, None] * v).sum(0) * mass_factor * kms, rtol=1e-9)
    erg = MSUN_G * 1e10
    ke_com = 0.5 * float(np.sum(m[:, None] * (v - v_com) ** 2))
    assert q["kinetic_energy_com_frame"]["value"] == pytest.approx(
        ke_com * mass_factor * kms ** 2 * erg, rel=1e-8)
    assert q["kinetic_energy"]["value"] == pytest.approx(
        0.5 * float(np.sum(m[:, None] * v ** 2)) * mass_factor * kms ** 2 * erg, rel=1e-9)
    assert q["thermal_energy"]["value"] == pytest.approx(
        float(np.dot(m, u[inside])) * mass_factor * 1e10 * MSUN_G, rel=1e-9)
    assert q["thermal_energy"]["unit"] == "erg" and q["thermal_energy"]["reason"] is None
    assert out["provenance"]["selection"][0].startswith("sphere: inside")


@pytest.mark.asyncio
async def test_totals_of_dark_matter_and_of_an_undeclared_table_say_what_is_missing(
        client, auth_headers, tmp_path):
    pos, vel, mass = _halo(seed=32)
    dark = await _open(client, auth_headers, _gadget(tmp_path, pos, vel, mass), "gadget")
    out = (await client.post("/v1/catalogue/totals", json={"dataset_id": dark},
                             headers=auth_headers)).json()
    assert out["valid"], out["error"]
    q = out["totals"]["quantities"]
    assert q["thermal_energy"]["value"] is None and "internal-energy" in q["thermal_energy"][
        "reason"]
    assert q["kinetic_energy"]["value"] is not None
    # A VBT table declares no physical units: values are null, stored are not.
    tmp = tmp_path / "vbt"
    tmp.mkdir()
    vbt = await _open(client, auth_headers, _vbt(tmp, pos, vel, mass), "vbt")
    out = (await client.post("/v1/catalogue/totals", json={"dataset_id": vbt},
                             headers=auth_headers)).json()
    q = out["totals"]["quantities"]
    assert q["mass"]["value"] is None and "not declared" in q["mass"]["reason"]
    assert q["mass"]["stored"]["value"] == pytest.approx(
        float(mass.astype(np.float32).astype(np.float64).sum()), rel=1e-9)
    assert q["thermal_energy"]["value"] is None and q["thermal_energy"]["stored"] is None
    # An explicit unknown field is refused, not silently dropped.
    bad = (await client.post("/v1/catalogue/totals",
                             json={"dataset_id": vbt, "energy_field": "nope"},
                             headers=auth_headers)).json()
    assert not bad["valid"] and "Unknown field" in bad["error"]


@pytest.mark.asyncio
async def test_a_cylindrical_and_an_axial_profile_through_the_api(client, auth_headers,
                                                                   tmp_path):
    pos, vel, mass = _halo(seed=33)
    vbt = await _open(client, auth_headers, _vbt(tmp_path, pos, vel, mass), "vbt")
    centre = [0.0, 500.0, 500.0]
    base = {"dataset_id": vbt, "period": BOX, "bins": 8,
            "centre": {"mode": "point", "point": centre}, "axis": [0.0, 0.0, 1.0]}
    cyl = (await client.post("/v1/catalogue/profile", headers=auth_headers, json={
        **base, "geometry": "cylindrical", "r_min": 5.0, "r_max": 80.0,
        "z_min": -50.0, "z_max": 50.0})).json()
    assert cyl["valid"], cyl["error"]
    p = cyl["profile"]
    d = pos.astype(np.float32).astype(np.float64) - np.array(centre)
    d -= BOX * np.round(d / BOX)
    big_r = np.hypot(d[:, 0], d[:, 1])
    kept = (d[:, 2] >= -50.0) & (d[:, 2] < 50.0)
    edges = np.array(p["r_lo"] + p["r_hi"][-1:])
    expect = [int(np.sum(kept & (big_r >= a) & (big_r < b)))
              for a, b in zip(edges[:-1], edges[1:])]
    assert p["count"] == expect
    assert p["axis"]["from"] == "given" and p["axis"]["vector"] == [0.0, 0.0, 1.0]
    assert "annuli" in cyl["provenance"]["binning"]
    assert cyl["provenance"]["axis"]["frame"] and cyl["units"]["surface_density"]
    axial = await client.post("/v1/tasks/catalogue_profile", headers=auth_headers, json={
        **base, "geometry": "axial", "r_max": 40.0, "z_min": -60.0, "z_max": 60.0})
    status = await _wait(client, auth_headers, axial.json()["task_id"])
    out = status["result"]
    assert out["valid"], out["error"]
    a = out["profile"]
    zedges = np.linspace(-60.0, 60.0, 9)
    expect = [int(np.sum((big_r < 40.0) & (d[:, 2] >= lo) & (d[:, 2] < hi)))
              for lo, hi in zip(zedges[:-1], zedges[1:])]
    assert a["count"] == expect and a["geometry"] == "axial"
    assert a["density"] is not None and "slabs" in out["provenance"]["binning"]
    # A spherical profile still demands velocities for its polar axis ...
    no_vel = (await client.post("/v1/catalogue/profile", headers=auth_headers, json={
        **base, "velocity_fields": []})).json()
    assert not no_vel["valid"] and "velocity" in no_vel["error"]
    # ... a cylindrical one does not: the axis is given.
    plain = (await client.post("/v1/catalogue/profile", headers=auth_headers, json={
        **base, "velocity_fields": [], "geometry": "cylindrical", "r_min": 5.0,
        "r_max": 80.0})).json()
    assert plain["valid"] and "velocity" not in plain["profile"]



async def _radial_outflow(client, auth_headers, tmp_path, speed=100.0, u0=300.0):
    """Gas flowing outward from (0, 500, 500) at ``speed`` (stored units) with
    a uniform internal energy ``u0``; returns the dataset id."""
    h5py = pytest.importorskip("h5py")
    pos, _, mass = _halo(seed=41)
    d = pos - np.array([0.0, 500.0, 500.0])
    d -= BOX * np.round(d / BOX)
    r = np.linalg.norm(d, axis=1, keepdims=True)
    vel = speed * d / r
    path, _ = _gas(tmp_path, pos, vel, mass)
    with h5py.File(path, "a") as h:
        h["PartType0/InternalEnergy"][...] = np.float32(u0)
    return await _open(client, auth_headers, path, "gadget")


@pytest.mark.asyncio
async def test_radial_mach_number_of_a_known_outflow(client, auth_headers, tmp_path):
    gas = await _radial_outflow(client, auth_headers, tmp_path)
    centre = {"mode": "point", "point": [0.0, 500.0, 500.0], "velocity": [0, 0, 0]}
    # Stored velocity is v/sqrt(a) (a = 0.5); c_s = sqrt(gamma (gamma-1) u), km/s.
    v_phys = 100.0 * np.sqrt(0.5)
    c_s = np.sqrt(10.0 / 9.0 * 300.0)
    out = (await client.post("/v1/catalogue/profile", json={
        "dataset_id": gas, "centre": centre, "bins": 8,
        "columns": ["mach_radial", "radial_velocity", "sound_speed"]},
        headers=auth_headers)).json()
    assert out["valid"], out["error"]
    cols = out["profile"]["columns"]
    mach = np.asarray(cols["mach_radial"]["mean"], dtype=float)
    assert np.all(np.isfinite(mach))
    np.testing.assert_allclose(mach, v_phys / c_s, rtol=2e-3)
    np.testing.assert_allclose(cols["sound_speed"]["mean"], c_s, rtol=1e-5)
    # mach_radial is v_r / c_s: the radial velocity column (stored units)
    # times the declared factor over the sound speed.
    np.testing.assert_allclose(
        mach, np.asarray(cols["radial_velocity"]["mean"]) * np.sqrt(0.5) / c_s, rtol=1e-6)
    assert out["units"]["columns"]["mach_radial"] == "dimensionless"
    assert out["units"]["physical"]["columns"]["mach_radial"]["unit"] == "dimensionless"
    prov = out["provenance"]
    assert "gamma (gamma - 1) u" in prov["derived_columns"]["sound_speed"]
    assert "v_r / c_s" in prov["mach_radial"]

    phase = (await client.post("/v1/catalogue/phase_diagram", json={
        "dataset_id": gas, "centre": centre, "weight_field": "mass",
        "x": {"field": "radius", "scale": "log", "bins": 8},
        "y": {"field": "mach_radial", "bins": 8, "min": 3.0, "max": 5.0}},
        headers=auth_headers)).json()
    assert phase["valid"], phase["error"]
    assert phase["units"]["y"] == "dimensionless"
    assert "mach_radial" in phase["provenance"]
    # Every particle sits at Mach 3.87: all the weight is binned, none outside.
    assert phase["diagram"]["outside_weight"] == 0.0
    # Without a centre there is no radial direction.
    refused = (await client.post("/v1/catalogue/phase_diagram", json={
        "dataset_id": gas, "x": {"field": "mach_radial"}, "y": {"field": "sound_speed"}},
        headers=auth_headers)).json()
    assert not refused["valid"] and "centre" in refused["error"]


@pytest.mark.asyncio
async def test_radial_mach_number_is_refused_without_a_sound_speed(client, auth_headers,
                                                                   tmp_path):
    pos, vel, mass = _halo(seed=43)
    vbt = await _open(client, auth_headers, _vbt(tmp_path, pos, vel, mass), "vbt")
    out = (await client.post("/v1/catalogue/profile", json={
        "dataset_id": vbt, "period": BOX, "columns": ["mach_radial"],
        "centre": {"mode": "point", "point": [0.0, 500.0, 500.0], "velocity": [0, 0, 0]}},
        headers=auth_headers)).json()
    assert not out["valid"] and "sound_speed" in out["error"]


def test_mach_scale_refuses_velocity_components_with_different_factors():
    """vx, vy, vz must share one factor to km/s, else v_r mixes units (#598)."""
    from app.routers.particle_profiles import _mach_scale
    entry = {"fields": [{"name": n} for n in ("vx", "vy", "vz", "sound_speed")],
             "component": {"physical": {
                 "vx": {"factor": 1.0, "unit": "km/s"}, "vy": {"factor": 2.0, "unit": "km/s"},
                 "vz": {"factor": 3.0, "unit": "km/s"},
                 "sound_speed": {"factor": 1.0, "unit": "km/s"}}}}
    with pytest.raises(ValueError, match="share one factor"):
        _mach_scale(entry, ["vx", "vy", "vz"])


def test_mach_radial_is_nan_for_a_non_finite_sound_speed():
    """An infinite c_s must not give Mach 0 and enter the statistics (#598)."""
    import numpy as np
    from app import particle_profiles as pp
    geometry = pp.Geometry(["x", "y", "z"], ["vx", "vy", "vz"], [0, 0, 0], [None] * 3,
                           [0, 0, 0], mach_scale=1.0)
    columns = {n: np.array([v]) for n, v in
               {"x": 0.0, "y": 1.0, "z": 0.0, "vx": 0.0, "vy": 1.0, "vz": 0.0}.items()}
    columns["sound_speed"] = np.array([np.inf])
    assert np.isnan(geometry.derive(columns)["mach_radial"][0])


def test_mach_scale_is_the_ratio_of_velocity_and_sound_speed_factors():
    """A sound_speed factor other than 1 divides the velocity factor (#598)."""
    from app.routers.particle_profiles import _mach_note, _mach_scale
    physical = {n: {"factor": 2.0, "unit": "km/s"} for n in ("vx", "vy", "vz")}
    physical["sound_speed"] = {"factor": 4.0, "unit": "km/s"}
    entry = {"fields": [{"name": n} for n in physical], "component": {"physical": physical}}
    scale = _mach_scale(entry, ["vx", "vy", "vz"])
    assert scale == 0.5
    assert "ratio of the factors" in _mach_note(scale)
