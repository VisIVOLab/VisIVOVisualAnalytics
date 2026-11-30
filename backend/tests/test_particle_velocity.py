"""Velocity vectors and streamlines from particle data (issue #34): the three
components of a particle snapshot's velocity deposited on a grid with the SPH
kernel, against known flows (uniform, solid-body rotation, radial infall), the
two weightings, the units of a snapshot, and the closing criterion: the
streamlines of the deposited field are those of the same field given on the
grid, through the file and the loader the velocity viewer uses."""
from __future__ import annotations

import asyncio

import numpy as np
import pytest
from astropy.io import fits

from app import particle_smooth as ps
from app.velocity_field import VelocityField, _spacing_origin, load_multicomponent_fits


# ── Particles of a known flow ────────────────────────────────────────────────

def _lattice(m, seed=3, ngb=64):
    """A jittered lattice of m^3 particles in the unit box with the support
    that holds ``ngb`` of them: a smooth sampling, so the interpolant's error
    is the method's and not the dice's."""
    rng = np.random.default_rng(seed)
    cell = (np.indices((m, m, m)).reshape(3, -1).T + 0.5) / m
    pos = cell + rng.uniform(-0.3, 0.3, cell.shape) / m
    return pos, (ngb / (4.0 / 3.0 * np.pi * m ** 3)) ** (1.0 / 3.0)


def _deposit(pos, h, velocity, grid, mass=1.0, **kw):
    """The three components of ``velocity`` (n, 3) on ``grid``, one pass each as
    the route does: float32 (3, nz, ny, nx)."""
    n = len(pos)
    out = []
    for c in range(3):
        blocks = []
        chunk = (pos, np.full(n, h), np.broadcast_to(np.asarray(mass, float), n).copy(),
                 velocity[:, c].astype(float), 0, 1.0)
        ps.smooth_grid(iter([chunk]), grid, normalise=True, sink=blocks.append, **kw)
        out.append(np.concatenate(blocks))
    return np.stack(out)


def _centres(grid):
    """Voxel centres, each (nz, ny, nx), as x, y, z."""
    axes = [grid.lo[a] + (np.arange(grid.shape[a]) + 0.5) * grid.step[a] for a in range(3)]
    z, y, x = np.meshgrid(axes[2], axes[1], axes[0], indexing="ij")
    return x, y, z


GRID = ps.cube_grid((0.25, 0.25, 0.25), (0.75, 0.75, 0.75), 10)     # kernels from outside reach in


def test_a_uniform_flow_is_recovered_exactly():
    pos, h = _lattice(24)
    v = np.tile([30.0, -12.0, 5.0], (len(pos), 1))
    got = _deposit(pos, h, v, GRID)
    for c, want in enumerate((30.0, -12.0, 5.0)):
        np.testing.assert_allclose(got[c], want, rtol=1e-6)      # Shepard: a constant is a constant


def test_solid_body_rotation_is_recovered():
    pos, h = _lattice(30)
    omega, centre = 80.0, np.array([0.5, 0.5, 0.5])
    r = pos - centre
    v = omega * np.column_stack([-r[:, 1], r[:, 0], np.zeros(len(pos))])
    got = _deposit(pos, h, v, GRID)
    x, y, z = _centres(GRID)
    want = (omega * -(y - 0.5), omega * (x - 0.5), np.zeros_like(x))
    vmax = omega * 0.35
    for c in range(3):
        assert np.abs(got[c] - want[c]).max() < 0.03 * vmax
    # The rotation's sense: v . (z x r) > 0 (counter-clockwise about +z).
    assert (got[1] * (x - 0.5) - got[0] * (y - 0.5)).min() > 0


def test_radial_infall_points_at_the_centre():
    pos, h = _lattice(30)
    k, centre = 60.0, np.array([0.5, 0.5, 0.5])
    v = -k * (pos - centre)                                   # a Hubble-like inflow
    got = _deposit(pos, h, v, GRID)
    x, y, z = _centres(GRID)
    for c, coord in enumerate((x, y, z)):
        assert np.abs(got[c] + k * (coord - 0.5)).max() < 0.03 * k * 0.35
    radial = got[0] * (x - 0.5) + got[1] * (y - 0.5) + got[2] * (z - 0.5)
    assert radial.max() < 0                                   # inward everywhere


def test_the_reference_velocity_shifts_every_voxel():
    pos, h = _lattice(20)
    rng = np.random.default_rng(1)
    v = rng.normal(size=(len(pos), 3)) * 10.0 + [100.0, 0.0, -40.0]
    a = _deposit(pos, h, v, GRID)
    b = _deposit(pos, h, v - [100.0, 0.0, -40.0], GRID)
    np.testing.assert_allclose(a - b, np.broadcast_to(
        np.array([100.0, 0.0, -40.0])[:, None, None, None], a.shape), atol=1e-3)


# ── The weighting ────────────────────────────────────────────────────────────

def test_mass_and_volume_weighting_differ_where_the_populations_differ():
    """Two populations on the same sites: A heavy and dense (m 3, rho 3: volume
    1) moving +10, B light and dilute (m 1, rho 1/4: volume 4) moving -10. The
    mass-weighted mean is (3*10 - 1*10)/4 = +5; the volume-weighted (1*10 -
    4*10)/5 = -6."""
    pos, h = _lattice(16)
    n = len(pos)
    cols = {"x": np.r_[pos[:, 0], pos[:, 0]], "y": np.r_[pos[:, 1], pos[:, 1]],
            "z": np.r_[pos[:, 2], pos[:, 2]], "hsml": np.full(2 * n, h),
            "mass": np.r_[np.full(n, 3.0), np.full(n, 1.0)],
            "rho": np.r_[np.full(n, 3.0), np.full(n, 0.25)],
            "vx": np.r_[np.full(n, 10.0), np.full(n, -10.0)]}
    grid = ps.cube_grid((0.3, 0.3, 0.3), (0.7, 0.7, 0.7), 6)
    results = {}
    for weighting in ("mass", "volume"):
        src = ps.Source(("x", "y", "z"), "vx", "hsml", "mass", "rho", weighting)
        pos_, support, weight, value, dropped = ps.chunk_inputs(cols, src)
        blocks = []
        ps.smooth_grid(iter([(pos_, support, weight, value, dropped, 1.0)]), grid,
                       normalise=True, sink=blocks.append)
        results[weighting] = np.concatenate(blocks)
    np.testing.assert_allclose(results["mass"], 5.0, rtol=1e-5)
    np.testing.assert_allclose(results["volume"], -6.0, rtol=1e-5)


# ── The file the velocity viewer opens ───────────────────────────────────────

def test_the_header_is_a_four_axis_velocity_field(tmp_path):
    grid = ps.cube_grid((0, 0, 0), (2, 2, 2), 4)
    units = {"value_unit": "km/s", "value_factor": 1.0, "kpc_per_unit": 1.0}
    meta = {"weighting": "mass", "normalise": True, "volume": "mass (mass) as the weight",
            "kernel": "m4", "kernel_scale": 1.0, "smoothing": "column hsml", "periods": [None] * 3,
            "counts": {"particles": 5, "dropped": 0, "kept": 5, "unresolved": 0, "covered": 64}}
    hdr = ps.velocity_header(grid, units, meta, reference=(1.0, 2.0, 3.0))
    assert hdr["NAXIS"] == 4 and hdr["NAXIS4"] == 3 and hdr["NAXIS1"] == 4
    assert hdr["SPHFLD"] == "vx, vy, vz" and hdr["VELREF"] == "1, 2, 3"
    assert "assumed" not in hdr["VFRAME"]
    path = tmp_path / "v.fits"
    data = np.zeros((3, 4, 4, 4), dtype=">f4")
    fits.PrimaryHDU(data=data, header=hdr).writeto(path)
    field = load_multicomponent_fits(str(path), box_mpc=3.0)
    assert field.shape == (4, 4, 4) and "assumed" not in field.frame
    assert not any("assumed" in w for w in field.warnings)


# ── The route, on a Gadget snapshot read out of core ─────────────────────────

BOX = 100.0
LATTICE = 20


def _flow_snapshot(tmp_path, velocity, comoving=False, with_mass=True):
    """A gas component on a jittered lattice of LATTICE^3 particles in a periodic box of
    BOX code lengths, with Velocities from ``velocity(pos)`` (stored values)."""
    h5py = pytest.importorskip("h5py")
    rng = np.random.default_rng(5)
    cell = (np.indices((LATTICE,) * 3).reshape(3, -1).T + 0.5) / LATTICE
    pos = (cell + rng.uniform(-0.3, 0.3, cell.shape) / LATTICE) * BOX
    n = len(pos)
    hsml = (64 / (4 / 3 * np.pi * n)) ** (1 / 3) * BOX
    path = tmp_path / "flow.hdf5"
    with h5py.File(path, "w") as h:
        hd = h.create_group("Header")
        hd.attrs["NumPart_ThisFile"] = np.array([n, 0, 0, 0, 0, 0], dtype=np.int32)
        hd.attrs["NumPart_Total"] = np.array([n, 0, 0, 0, 0, 0], dtype=np.uint32)
        hd.attrs["MassTable"] = np.zeros(6)
        hd.attrs["NumFilesPerSnapshot"] = 1
        hd.attrs["BoxSize"] = BOX
        hd.attrs["Time"] = 0.5 if comoving else 1.0
        hd.attrs["Redshift"] = 1.0 if comoving else 0.0
        hd.attrs["HubbleParam"] = 0.7
        hd.attrs["Omega0"] = 0.3
        hd.attrs["OmegaLambda"] = 0.7
        h.create_group("Parameters").attrs["ComovingIntegrationOn"] = int(comoving)
        g = h.create_group("PartType0")
        g.create_dataset("Coordinates", data=pos.astype(np.float32))
        g.create_dataset("Velocities", data=velocity(pos).astype(np.float32))
        if with_mass:
            g.create_dataset("Masses", data=np.full(n, 2.0, dtype=np.float32))
            g.create_dataset("Density", data=np.full(n, 2.0 * n / BOX ** 3, dtype=np.float32))
        g.create_dataset("SmoothingLength", data=np.full(n, hsml, dtype=np.float32))
        g.create_dataset("InternalEnergy", data=np.ones(n, dtype=np.float32))
        g.create_dataset("ParticleIDs", data=np.arange(n, dtype=np.uint32))
    return str(path), pos


async def _open(client, headers, path):
    body = (await client.post("/v1/catalogue/open", json={"path": path, "format": "gadget"},
                              headers=headers)).json()
    assert body["valid"], body
    return body["dataset_id"]


async def _task(client, headers, route, body):
    created = await client.post(route, json=body, headers=headers)
    assert created.status_code == 200, created.text
    task_id = created.json()["task_id"]
    for _ in range(1500):
        status = (await client.get(f"/v1/tasks/{task_id}", headers=headers)).json()
        if status["status"] not in ("pending", "running"):
            return status
        await asyncio.sleep(0.02)
    raise AssertionError("task did not finish")


REGION = {"lo": [25.0] * 3, "hi": [75.0] * 3, "resolution": 12, "period": 0}
OMEGA, INFALL = 0.8, 0.25          # km/s per code length: a spiral inflow about the box centre


def _spiral(pos):
    r = pos - BOX / 2
    return np.column_stack([-OMEGA * r[:, 1] - INFALL * r[:, 0],
                            OMEGA * r[:, 0] - INFALL * r[:, 1], -0.5 * INFALL * r[:, 2]])


def _trace(field, seeds, length):
    """Streamlines of ``field`` (a VelocityField) through ``seeds``, both ways,
    as the velocity viewer builds them (vtkStreamTracer on the vtkImageData of
    to_vtk_image): the points of each line, in seed order."""
    import vtk
    from app.velocity_field import to_vtk_image
    seed_points = vtk.vtkPolyData()
    points = vtk.vtkPoints()
    for s in seeds:
        points.InsertNextPoint(*s)
    seed_points.SetPoints(points)
    tracer = vtk.vtkStreamTracer()
    tracer.SetInputData(to_vtk_image(field))
    tracer.SetSourceData(seed_points)
    tracer.SetIntegratorTypeToRungeKutta45()
    tracer.SetIntegrationDirectionToForward()
    tracer.SetMaximumPropagation(length)
    tracer.SetInitialIntegrationStep(0.05)
    tracer.Update()
    out = tracer.GetOutput()
    lines = []
    ids = out.GetLines()
    ids.InitTraversal()
    cell = vtk.vtkIdList()
    while ids.GetNextCell(cell):
        lines.append(np.array([out.GetPoint(cell.GetId(i)) for i in range(cell.GetNumberOfIds())]))
    return lines


@pytest.mark.asyncio
async def test_streamlines_of_the_particles_match_those_of_the_gridded_flow(
        client, auth_headers, tmp_path, monkeypatch):
    from app.routers import catalogue as cat
    monkeypatch.setattr(cat, "PARTICLE_CHUNK_ROWS", 1_999)       # out of core, in pieces
    path, _ = _flow_snapshot(tmp_path, _spiral)
    gas = await _open(client, auth_headers, path)
    status = await _task(client, auth_headers, "/v1/tasks/particle_velocity_field",
                         {"dataset_id": gas, **REGION})
    assert status["status"] == "completed" and status["operation"] == "particle_velocity_field"
    result = status["result"]
    assert result["valid"], result["error"]
    assert result["shape"] == [12, 12, 12] and result["provenance"]["weighting"] == "mass"
    assert result["units"]["value_unit"] == "km/s" and result["statistics"]["particles"] == LATTICE ** 3
    box_mpc = result["viewer_box_mpc"]
    kpc = result["units"]["kpc_per_unit"]
    assert box_mpc == pytest.approx(11 * (50.0 / 12) * kpc / 1000.0)

    with fits.open(result["path"]) as hdul:
        data, header = hdul[0].data, hdul[0].header
    assert data.shape == (3, 12, 12, 12) and header["NAXIS4"] == 3
    assert header["BUNIT"] == "km s-1" and header["SPHWGT"] == "mass" and header["VELREF"] == "none"
    assert 1000 < header["SPHKEPT"] < LATTICE ** 3 and header["CUNIT1"] == "kpc"

    # The field on the grid: the flow at each voxel centre.
    step = 50.0 / 12
    axis = 25.0 + (np.arange(12) + 0.5) * step
    z, y, x = np.meshgrid(axis, axis, axis, indexing="ij")
    flat = _spiral(np.column_stack([x.ravel(), y.ravel(), z.ravel()])).T.reshape(3, 12, 12, 12)
    vmax = float(np.abs(flat).max())
    assert np.abs(data - flat).max() < 0.04 * vmax               # the deposit: the flow, within the method's error

    # What the viewer does: load the file with the box it is given, trace.
    deposited = load_multicomponent_fits(result["path"], box_mpc)
    spacing, origin, known = _spacing_origin((12, 12, 12), box_mpc)
    gridded = VelocityField(flat[0].astype(np.float32), flat[1].astype(np.float32),
                            flat[2].astype(np.float32), spacing, origin, "km/s", "table axes", known)
    assert deposited.spacing == gridded.spacing and deposited.origin == gridded.origin
    half = 0.5 * box_mpc
    seeds = [(sx * 0.6 * half, sy * 0.6 * half, sz * 0.3 * half)
             for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)]
    length = 2.5 * box_mpc
    a, b = _trace(gridded, seeds, length), _trace(deposited, seeds, length)
    assert len(a) == len(b) == len(seeds)
    worst = 0.0
    for line_a, line_b in zip(a, b):
        # The lines are sampled at different steps: compare them at equal arc length.
        arc = lambda p: np.r_[0.0, np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]  # noqa: E731
        sa, sb = arc(line_a), arc(line_b)
        common = min(sa[-1], sb[-1])
        assert common > 0.5 * box_mpc                            # they run a good way, not stop at the seed
        samples = np.linspace(0.0, common, 40)
        pa = np.column_stack([np.interp(samples, sa, line_a[:, k]) for k in range(3)])
        pb = np.column_stack([np.interp(samples, sb, line_b[:, k]) for k in range(3)])
        worst = max(worst, float(np.linalg.norm(pa - pb, axis=1).max()) / box_mpc)
    assert worst < 0.03                                          # 3% of the box, the whole way

    # It is a velocity field to the classifier and the velocity route.
    from app.classify import classify_path
    assert classify_path(result["path"])["opener"] == "velocity"
    opened = (await client.post("/v1/velocity/open", json={"path": result["path"]},
                                headers=auth_headers)).json()
    assert opened["valid"], opened
    assert opened["summary"]["shape"] == [12, 12, 12]


@pytest.mark.asyncio
async def test_a_comoving_snapshot_is_in_physical_km_per_s(client, auth_headers, tmp_path):
    """Gadget stores v / sqrt(a): the file is in physical km/s, with the factor the reader declares."""
    path, _ = _flow_snapshot(tmp_path, lambda p: np.tile([40.0, 0.0, -10.0], (len(p), 1)),
                             comoving=True)
    gas = await _open(client, auth_headers, path)
    result = (await _task(client, auth_headers, "/v1/tasks/particle_velocity_field",
                          {"dataset_id": gas, **REGION}))["result"]
    assert result["valid"], result["error"]
    factor = result["units"]["value_factor"]
    assert factor == pytest.approx(np.sqrt(0.5)) and result["units"]["value_unit"] == "km/s"
    with fits.open(result["path"]) as hdul:
        data = hdul[0].data
    np.testing.assert_allclose(data[0], 40.0 * factor, rtol=1e-5)
    np.testing.assert_allclose(data[2], -10.0 * factor, rtol=1e-5)


@pytest.mark.asyncio
async def test_the_bulk_velocity_is_subtracted_on_request(client, auth_headers, tmp_path):
    drift = np.array([300.0, -50.0, 20.0])
    # Gas far outside the box (x < 25) streams away fast: the whole gas's mean is not the box's.
    flow = lambda p: _spiral(p) + drift + np.where(p[:, :1] < 25.0, [900.0, 0.0, 0.0], 0.0)  # noqa: E731
    path, pos = _flow_snapshot(tmp_path, flow)
    gas = await _open(client, auth_headers, path)
    plain = (await _task(client, auth_headers, "/v1/tasks/particle_velocity_field",
                         {"dataset_id": gas, **REGION}))["result"]
    bulk = (await _task(client, auth_headers, "/v1/tasks/particle_velocity_field",
                        {"dataset_id": gas, "subtract_bulk": True, **REGION}))["result"]
    given = (await _task(client, auth_headers, "/v1/tasks/particle_velocity_field",
                         {"dataset_id": gas, "reference_velocity": list(drift), **REGION}))["result"]
    assert bulk["valid"] and given["valid"], (bulk["error"], given["error"])
    inside = ((pos >= 25.0) & (pos <= 75.0)).all(axis=1)          # the box, not the whole gas
    want = flow(pos)[inside].mean(axis=0)                         # equal masses: the plain mean
    assert abs(want[0] - flow(pos).mean(axis=0)[0]) > 50.0
    np.testing.assert_allclose(bulk["provenance"]["reference_velocity"], want, rtol=1e-4)
    np.testing.assert_allclose(given["provenance"]["reference_velocity"], drift)
    with fits.open(plain["path"]) as p, fits.open(given["path"]) as g, fits.open(bulk["path"]) as b:
        np.testing.assert_allclose(p[0].data - g[0].data,
                                   drift[:, None, None, None] * np.ones_like(p[0].data),
                                   atol=2e-3)
        assert g[0].header["VELREF"] == "300, -50, 20"
        # Subtracting the mean leaves a flow with (near) zero mean over the box.
        assert abs(float(np.nanmean(b[0].data[0]))) < 0.1 * np.abs(b[0].data[0]).max()


@pytest.mark.asyncio
async def test_a_table_without_mass_is_volume_weighted_and_bad_requests_are_refused(
        client, auth_headers, tmp_path):
    path, _ = _flow_snapshot(tmp_path, lambda p: np.tile([1.0, 2.0, 3.0], (len(p), 1)),
                             with_mass=False)
    gas = await _open(client, auth_headers, path)
    made = (await _task(client, auth_headers, "/v1/tasks/particle_velocity_field",
                        {"dataset_id": gas, **REGION}))["result"]
    assert made["valid"] and made["provenance"]["weighting"] == "volume"
    assert made["provenance"]["volume"].startswith("(4 pi / 3)")
    for body, words in (({"normalise": False}, "always normalised"),
                        ({"velocity_fields": ["vx", "vy"]}, "Three velocity fields"),
                        ({"weighting": "mass"}, "mass column"),
                        ({"subtract_bulk": True, "reference_velocity": [0, 0, 0]}, "not both"),
                        ({"velocity_fields": ["vx", "vy", "nope"]}, "Unknown")):
        refused = (await _task(client, auth_headers, "/v1/tasks/particle_velocity_field",
                               {"dataset_id": gas, **REGION, **body}))["result"]
        assert not refused["valid"] and words in refused["error"], (body, refused["error"])
    # An empty box is said so, as for the cube.
    empty = (await _task(client, auth_headers, "/v1/tasks/particle_velocity_field",
                         {"dataset_id": gas, "lo": [500.0] * 3, "hi": [510.0] * 3,
                          "resolution": 4, "period": 0}))["result"]
    assert not empty["valid"] and "No value could be made" in empty["error"]


@pytest.mark.asyncio
async def test_the_plan_counts_the_three_components(client, auth_headers, tmp_path):
    path, _ = _flow_snapshot(tmp_path, _spiral)
    gas = await _open(client, auth_headers, path)
    plan = (await client.post("/v1/particle_velocity_field/plan", headers=auth_headers,
                              json={"dataset_id": gas, **REGION})).json()
    assert plan["valid"] and plan["plan"]["components"] == 3
    assert plan["plan"]["bytes_estimate"] == 3 * 12 ** 3 * 4 and plan["plan"]["fits"]
    big = (await client.post("/v1/particle_velocity_field/plan", headers=auth_headers,
                             json={"dataset_id": gas, **{**REGION, "resolution": 4096}})).json()
    assert big["valid"] and not big["plan"]["fits"]


@pytest.mark.asyncio
async def test_the_bulk_velocity_of_a_box_across_a_periodic_face_counts_both_sides(
        client, auth_headers, tmp_path):
    """The smoothing counts the images across a periodic face into the box, so its
    mean must too: gas at x < 15 is in a box spanning x 85..115 of a 100-long box."""
    flow = lambda p: np.where(p[:, :1] < 50.0, [500.0, 0.0, 0.0], 0.0) + 0.0 * p  # noqa: E731
    path, pos = _flow_snapshot(tmp_path, flow)
    gas = await _open(client, auth_headers, path)
    result = (await _task(client, auth_headers, "/v1/tasks/particle_velocity_field",
                          {"dataset_id": gas, "lo": [85.0, 25.0, 25.0], "hi": [115.0, 75.0, 75.0],
                           "resolution": 10, "subtract_bulk": True, "period": BOX}))["result"]
    assert result["valid"], result["error"]
    x = np.mod(pos[:, 0] - 85.0, BOX) + 85.0
    inside = ((x <= 115.0) & (pos[:, 1] >= 25) & (pos[:, 1] <= 75)
              & (pos[:, 2] >= 25) & (pos[:, 2] <= 75))
    assert 0 < (pos[inside, 0] < 50).sum() < inside.sum()          # both sides of the face are in
    want = flow(pos[inside]).mean(axis=0)
    np.testing.assert_allclose(result["provenance"]["reference_velocity"], want, atol=1e-3)


@pytest.mark.asyncio
async def test_a_cancelled_velocity_task_leaves_no_file(tmp_path):
    """A worker past its last stop check finishes after the cancel: the task's file goes."""
    import threading
    from app.routers import particle_profiles as ppr
    from app.routers import particle_smooth as sr
    from app.tasks import TASKS

    release, product = threading.Event(), tmp_path / "sph_velocity_field.fits"

    def compute(progress, stop):
        product.write_bytes(b"x" * 10)
        release.wait(5)
        return sr.SphVelocityResponse(valid=True, error="", path=str(product))

    class _Session:
        def release_task_slot(self):
            pass

    created = ppr._task(_Session(), "tok", "particle_velocity_field", compute,
                        lambda error: sr.SphVelocityResponse(valid=False, error=error),
                        discard=sr._discard_product)
    await asyncio.sleep(0.05)
    assert TASKS.cancel(created.task_id)
    await asyncio.sleep(0)
    release.set()
    for _ in range(200):
        if not product.exists():
            break
        await asyncio.sleep(0.01)
    assert not product.exists()
    assert TASKS.peek(created.task_id).status == "cancelled"
    sr._discard_product(sr.SphVelocityResponse(valid=False, error="x"))     # no path: nothing to do
