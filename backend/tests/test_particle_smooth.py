"""SPH-smoothed slices and gridded cubes (issue #599): the interpolation
against analytic fields, mass conservation between the particles and the grid,
periodic wrap, kernels that reach in from outside the box, both kernels, and
the routes on a Gadget snapshot read out of core and on a loaded table."""
from __future__ import annotations

import asyncio
from pathlib import Path

import numpy as np
import pytest
from astropy.io import fits

from app import particle_smooth as ps
from app.particle_raytrace import sph_kernel


def _run(chunks, grid, **kw):
    out = []
    counts = ps.smooth_grid(iter(chunks), grid, sink=out.append, **kw)
    return np.concatenate(out), counts


def _chunk(pos, support, weight, value, fraction=1.0):
    n = len(pos)
    return (np.asarray(pos, float), np.broadcast_to(np.asarray(support, float), n).copy(),
            np.broadcast_to(np.asarray(weight, float), n).copy(),
            np.broadcast_to(np.asarray(value, float), n).copy(), 0, fraction)


def _box(n, seed=1, ngb=64):
    """``n`` uniform particles in the unit box, of mass 1/n and density 1,
    each with the support that holds ``ngb`` of them."""
    rng = np.random.default_rng(seed)
    pos = rng.uniform(0.0, 1.0, (n, 3))
    return pos, (ngb / (4.0 / 3.0 * np.pi * n)) ** (1.0 / 3.0)


# ── The kernel ───────────────────────────────────────────────────────────────

@pytest.mark.parametrize("kernel", ps.SPH_KERNELS)
def test_kernel_table_is_the_projected_maps_kernel_and_integrates_to_one(kernel):
    table = ps.kernel_table(kernel)
    q = np.linspace(0.0, 1.0, 20001)
    np.testing.assert_allclose(np.interp(q, np.linspace(0, 1, table.size - 1), table[:-1]),
                               sph_kernel(kernel, q), rtol=1e-6, atol=1e-9)
    assert 4.0 * np.pi * np.trapezoid(sph_kernel(kernel, q) * q * q, q) == pytest.approx(1.0, abs=1e-6)


def test_one_particle_gives_its_kernel_at_each_voxel_centre():
    grid = ps.cube_grid((-1, -1, -1), (1, 1, 1), shape=(8, 8, 8))
    pos, support, vol, value = [[0.13, -0.21, 0.07]], 0.9, 0.5, 3.0
    for kernel in ps.SPH_KERNELS:
        got, _ = _run([_chunk(pos, support, vol, value)], grid, kernel=kernel, normalise=False)
        c = np.array([lo + (np.arange(8) + 0.5) * s for lo, s in zip(grid.lo, grid.step)])
        r = np.sqrt((c[0][None, None, :] - pos[0][0]) ** 2 + (c[1][None, :, None] - pos[0][1]) ** 2
                    + (c[2][:, None, None] - pos[0][2]) ** 2)
        want = vol * value * sph_kernel(kernel, r / support) / support ** 3
        np.testing.assert_allclose(got, want, rtol=2e-6, atol=2e-6 * want.max())


# ── Analytic fields ──────────────────────────────────────────────────────────

@pytest.mark.parametrize("kernel", ps.SPH_KERNELS)
def test_uniform_distribution_is_flat_at_the_input_value_with_shepard(kernel):
    pos, h = _box(60_000)
    grid = ps.cube_grid((0, 0, 0), (1, 1, 1), 24)
    got, counts = _run([_chunk(pos, h, 1.0 / len(pos), 5.0)], grid, kernel=kernel, normalise=True,
                       periods=(1.0, 1.0, 1.0))
    np.testing.assert_allclose(got, 5.0, rtol=1e-6)
    assert counts["particles"] == 60_000 and counts["kept"] > counts["particles"]  # images


@pytest.mark.parametrize("kernel", ps.SPH_KERNELS)
def test_density_of_a_uniform_box_and_the_mass_it_holds(kernel):
    n = 60_000
    pos, h = _box(n, ngb=250)
    grid = ps.cube_grid((0, 0, 0), (1, 1, 1), 24)
    got, _ = _run([_chunk(pos, h, 1.0 / n, 1.0)], grid, kernel=kernel, normalise=False,
                  periods=(1.0, 1.0, 1.0))
    # A periodic box: the sum of m W over the voxels is the mass, the density 1.
    assert float(got.sum(dtype=np.float64)) * np.prod(grid.step) == pytest.approx(1.0, rel=2e-4)
    assert got.mean() == pytest.approx(1.0, rel=2e-4)


def test_gaussian_distribution_on_a_lattice_gives_the_analytic_density():
    # A lattice of equal volumes whose masses follow a Gaussian: the SPH sum
    # is a smooth estimate (no sampling noise), within h^2 / sigma^2 of it.
    n, sigma, side = 48, 1.0, 8.0
    delta = side / n
    axis = -side / 2 + (np.arange(n) + 0.5) * delta
    pos = np.stack(np.meshgrid(axis, axis, axis, indexing="ij"), -1).reshape(-1, 3)
    rho = np.exp(-0.5 * (pos ** 2).sum(1) / sigma ** 2) / ((2 * np.pi) ** 1.5 * sigma ** 3)
    vol = np.full(len(pos), delta ** 3)
    grid = ps.cube_grid((-2, -2, -2), (2, 2, 2), shape=(17, 17, 17))
    got, _ = _run([_chunk(pos, 2.5 * delta, vol, rho)], grid, kernel="wendland_c4",
                  normalise=False)
    c = np.array([lo + (np.arange(17) + 0.5) * s for lo, s in zip(grid.lo, grid.step)])
    r2 = (c[0][None, None, :] ** 2 + c[1][None, :, None] ** 2 + c[2][:, None, None] ** 2)
    want = np.exp(-0.5 * r2 / sigma ** 2) / ((2 * np.pi) ** 1.5 * sigma ** 3)
    # Unnormalised, the sum of V rho W equals rho smoothed by the kernel: the
    # peak is lowered by about h^2 |laplacian| / 6.
    np.testing.assert_allclose(got, want, rtol=0.03, atol=1e-4 * want.max())
    assert float((rho * vol).sum()) == pytest.approx(1.0, rel=1e-3)


def test_mass_is_conserved_between_the_particles_and_the_grid_inside_a_box():
    # Kernels wholly inside the box: the grid holds the particles' mass.
    rng = np.random.default_rng(5)
    n = 4000
    pos = rng.uniform(0.3, 0.7, (n, 3))
    mass = rng.uniform(1.0, 2.0, n)
    rho = np.full(n, 3.0)
    h = rng.uniform(0.04, 0.09, n)
    grid = ps.cube_grid((0, 0, 0), (1, 1, 1), 40)
    for kernel in ps.SPH_KERNELS:
        got, _ = _run([_chunk(pos, h, mass / rho, rho)], grid, kernel=kernel, normalise=False)
        assert float(got.sum(dtype=np.float64)) * np.prod(grid.step) == pytest.approx(
            mass.sum(), rel=2e-3)


def test_particles_whose_centre_is_outside_the_box_but_kernel_reaches_in_are_kept():
    grid = ps.cube_grid((0, 0, 0), (1, 1, 1), shape=(10, 10, 10))
    pos, support = [[-0.1, 0.5, 0.5]], 0.3
    got, counts = _run([_chunk(pos, support, 1.0, 1.0)], grid, normalise=False)
    assert counts["kept"] == 1 and got[:, :, 0].max() > 0 and got[:, :, 5:].max() == 0
    c = (np.arange(10) + 0.5) / 10
    r = np.sqrt((c[None, None, :] + 0.1) ** 2 + (c[None, :, None] - .5) ** 2
                + (c[:, None, None] - .5) ** 2)
    want = sph_kernel("m4", r / support) / support ** 3
    np.testing.assert_allclose(got, want, rtol=2e-6, atol=2e-6 * want.max())
    far = _run([_chunk([[-0.5, 0.5, 0.5]], support, 1.0, 1.0)], grid, normalise=False)
    assert far[1]["kept"] == 0 and not far[0].any()


def test_periodic_wrap_adds_the_image_across_the_face():
    grid = ps.cube_grid((0.9, 0.46, 0.46), (1.0, 0.54, 0.54), shape=(10, 4, 4))
    chunk = _chunk([[0.01, 0.5, 0.5]], 0.08, 1.0, 1.0)
    plain, _ = _run([chunk], grid, normalise=False)
    wrapped, counts = _run([chunk], grid, normalise=False, periods=(1.0, 1.0, 1.0))
    assert not plain.any() and wrapped.max() > 0 and counts["kept"] == 1
    # The image is at x = 1.01: the voxels hold the kernel round it.
    x = 0.9 + (np.arange(10) + 0.5) * 0.01
    r = np.sqrt((x - 1.01) ** 2 + 2 * (0.49 - 0.5) ** 2)
    want = sph_kernel("m4", r / 0.08) / 0.08 ** 3
    np.testing.assert_allclose(wrapped[1, 1, :], want, rtol=2e-6, atol=2e-6 * want.max())


def test_periodic_wrap_does_not_depend_on_how_far_a_coordinate_is_stored():
    """Particles a hundred periods apart (a chunk of unwrapped coordinates)
    each need one image only: no 'too many periods' refusal."""
    grid = ps.cube_grid((0.0, 0.4, 0.4), (1.0, 0.6, 0.6), shape=(10, 2, 2))
    pos = np.array([[0.5, 0.5, 0.5], [100.5, 0.5, 0.5], [0.97, 0.5, 0.5], [-99.97, 0.5, 0.5]])
    one = np.ones(len(pos))
    kept = ps.kept_particles(grid, pos, 0.1 * one, one, one, periods=(1.0, 1.0, 1.0))
    # Two at x = 0.5; 0.97 (reach 1.07) and its image at -0.03; the particle
    # stored at -99.97 sits at 0.03 and its image at 1.03 reaches back to 0.93.
    assert sorted(np.round(kept[:, 0], 6)) == [-0.03, 0.03, 0.5, 0.5, 0.97, 1.03]
    # The same particles stored in their own period give the same field.
    far, _ = _run([_chunk(pos, 0.1, 1.0, 1.0)], grid, normalise=False, periods=(1.0, 1.0, 1.0))
    home = [[0.5, 0.5, 0.5], [0.5, 0.5, 0.5], [0.97, 0.5, 0.5], [0.03, 0.5, 0.5]]
    near, _ = _run([_chunk(home, 0.1, 1.0, 1.0)], grid, normalise=False, periods=(1.0, 1.0, 1.0))
    np.testing.assert_allclose(far, near, rtol=1e-6, atol=1e-12)
    # A genuinely huge image count is still refused.
    with pytest.raises(ps.SmoothError):
        ps.kept_particles(grid, pos[:1], np.array([1e4]), one[:1], one[:1],
                          periods=(1.0, 1.0, 1.0))
    # A row without a finite position has no kernel and does not break the rest.
    bad = np.array([[np.nan, 0.5, 0.5], [0.5, 0.5, 0.5]])
    kept = ps.kept_particles(grid, bad, np.array([0.1, 0.1]), one[:2], one[:2],
                             periods=(1.0, 1.0, 1.0))
    assert len(kept) == 1


# ── Slices ───────────────────────────────────────────────────────────────────

def test_axis_slice_equals_the_plane_of_a_cube_and_tilted_planes_are_flat():
    pos, h = _box(30_000, seed=3)
    rho = 1.0 + np.sin(2 * np.pi * pos[:, 0])
    chunk = _chunk(pos, h, 1.0 / len(pos), rho)
    cube_grid = ps.cube_grid((0, 0, 0), (1, 1, 1), shape=(16, 16, 16))
    cube, _ = _run([chunk], cube_grid, normalise=True, periods=(1.0, 1.0, 1.0))
    z = (5 + 0.5) / 16
    normal, up = ps.axis_plane("z")
    plane = ps.slice_grid((0.5, 0.5, z), normal, up, 1.0, 1.0, 16)
    image, _ = _run([chunk], plane, normalise=True, periods=(1.0, 1.0, 1.0))
    np.testing.assert_allclose(image[0], cube[5], rtol=1e-6, atol=1e-6)
    # Another axis: x -> image (y, z), y -> (z, x).
    nx, ux = ps.axis_plane("x")
    side, _ = _run([chunk], ps.slice_grid((5.5 / 16, 0.5, 0.5), nx, ux, 1.0, 1.0, 16),
                   normalise=True, periods=(1.0, 1.0, 1.0))
    np.testing.assert_allclose(side[0], cube[:, :, 5], rtol=1e-6, atol=1e-6)
    # A tilted plane through a constant field is flat at its value.
    flat = _chunk(pos, h, 1.0 / len(pos), 7.0)
    tilt, _ = _run([flat], ps.slice_grid((0.5, 0.5, 0.5), (1, 2, 3), (0, 0, 1), 0.7, 0.7, 20),
                   normalise=True, periods=(1.0, 1.0, 1.0))
    np.testing.assert_allclose(tilt, 7.0, rtol=1e-6)


def test_plane_basis_is_right_handed_and_refuses_a_degenerate_up():
    for normal, up in (((0, 0, 1), (0, 1, 0)), ((1, 2, 3), None), ((0, 0, -2), (1, 0, 0))):
        r = ps.plane_basis(normal, up)
        np.testing.assert_allclose(r @ r.T, np.eye(3), atol=1e-12)
        np.testing.assert_allclose(np.cross(r[0], r[1]), r[2], atol=1e-12)
    with pytest.raises(ps.SmoothError):
        ps.plane_basis((0, 0, 1), (0, 0, 3))
    with pytest.raises(ps.SmoothError):
        ps.plane_basis((0, 0, 0))


# ── Weighting, chunks, slabs ─────────────────────────────────────────────────

def test_mass_weighted_mean_differs_from_the_volume_weighted_one():
    pos, h = _box(20_000, seed=4)
    pos = np.concatenate([pos, pos])           # two populations on the same points
    n = len(pos) // 2
    value = np.concatenate([np.full(n, 1.0), np.full(n, 2.0)])
    mass = np.concatenate([np.full(n, 3.0), np.full(n, 1.0)])
    grid = ps.cube_grid((0, 0, 0), (1, 1, 1), shape=(8, 8, 8))
    volume, _ = _run([_chunk(pos, h, 1.0, value)], grid, periods=(1.0,) * 3)
    weighted, _ = _run([_chunk(pos, h, mass, value)], grid, periods=(1.0,) * 3)
    np.testing.assert_allclose(volume, 1.5, rtol=1e-6)
    np.testing.assert_allclose(weighted, 1.25, rtol=1e-6)


def test_chunks_and_slabs_do_not_change_the_result(monkeypatch):
    pos, h = _box(30_000, seed=6)
    rho = 1.0 + np.cos(2 * np.pi * pos[:, 1])
    whole = _chunk(pos, h, 1.0 / len(pos), rho)
    grid = ps.cube_grid((0, 0, 0), (1, 1, 1), shape=(20, 18, 16))
    one, _ = _run([whole], grid, normalise=False, periods=(1.0,) * 3)
    parts = [_chunk(pos[i:i + 7000], h, 1.0 / len(pos), rho[i:i + 7000], (i + 7000) / len(pos))
             for i in range(0, len(pos), 7000)]
    monkeypatch.setattr(ps, "SLAB_VOXELS", 20 * 18 * 5)      # 5 planes a slab: 4 passes
    assert ps.Grid.slab_planes.fget(grid) == 5 and grid.passes == 4
    many, counts = _run(parts, grid, normalise=False, periods=(1.0,) * 3)
    np.testing.assert_allclose(many, one, rtol=1e-12, atol=1e-12)
    assert counts["particles"] == 30_000


def test_kernels_narrower_than_a_voxel_are_counted_as_unresolved():
    grid = ps.cube_grid((0, 0, 0), (1, 1, 1), shape=(4, 4, 4))
    _, counts = _run([_chunk([[0.5, 0.5, 0.5]] * 3, [0.01, 0.2, 0.2], 1.0, 1.0)], grid)
    assert counts["unresolved"] == 1


def test_chunk_inputs_drops_what_has_no_kernel_and_reads_the_weight_sources():
    cols = {"x": np.array([0.0, 1.0, np.nan, 3.0]), "y": np.zeros(4), "z": np.zeros(4),
            "h": np.array([1.0, 1.0, 1.0, 0.0]), "m": np.array([2.0, 4.0, 1.0, 1.0]),
            "rho": np.array([1.0, 2.0, 1.0, 1.0]), "a": np.array([1.0, np.nan, 1.0, 1.0])}
    src = ps.Source(("x", "y", "z"), "a", "h", "m", "rho", kernel_scale=2.0)
    pos, support, weight, value, dropped = ps.chunk_inputs(cols, src)
    assert dropped == 3 and len(pos) == 1 and support[0] == 2.0 and weight[0] == 2.0
    only_h = ps.Source(("x", "y", "z"), "a", "h", None, None, neighbours=10)
    _, support, weight, _, _ = ps.chunk_inputs(cols, only_h)
    assert weight[0] == pytest.approx(4.0 / 3.0 * np.pi / 10)
    assert "H^3" in ps.volume_source(only_h) and ps.volume_source(src) == "m / rho"


def test_a_grid_over_the_voxel_budget_is_refused_with_what_would_fit():
    grid = ps.cube_grid((0, 0, 0), (1, 1, 1), shape=(512, 512, 512))
    plan = grid.plan(1 << 20)
    assert not plan["fits"] and "voxels is more than" in plan["reason"]
    assert grid.plan(1 << 30)["fits"] and plan["passes"] == 8
    with pytest.raises(ps.SmoothError):
        ps.cube_grid((0, 0, 0), (0, 1, 1), 8)


# ── Header ───────────────────────────────────────────────────────────────────

def test_header_states_units_weighting_kernel_and_a_linear_wcs():
    grid = ps.slice_grid((10, 20, 30), (0, 0, 1), (0, 1, 0), 4.0, 2.0, 8)
    units = {"kpc_per_unit": 0.5, "value_unit": "K", "value_factor": 1.0, "comoving": True,
             "scale_factor": 0.5, "redshift": 1.0, "hubble": 0.7, "hubble_units": True}
    meta = {"field": "temperature", "weighting": "mass", "normalise": True,
            "volume": "mass (mass) as the weight", "kernel": "wendland_c6", "kernel_scale": 1.0,
            "smoothing": "column hsml", "periods": [100.0] * 3,
            "counts": {"particles": 5, "dropped": 1, "kept": 6, "unresolved": 0}}
    h = ps.fits_header(grid, "slice", units, meta)
    assert (h["BUNIT"], h["CUNIT1"], h["CDELT1"], h["CTYPE1"]) == ("K", "kpc", 0.25, "LINEAR")
    assert h["CRPIX1"] == pytest.approx(4.5) and h["CRVAL1"] == 0.0 and h["NAXIS2"] == 4
    assert (h["SPHWGT"], h["SPHNORM"], h["KERNEL"], h["HSMLSRC"]) == (
        "mass", True, "WENDLAND_C6", "column hsml")
    assert "Wendland C6" in h.comments["KERNEL"]
    assert h["COMOVING"] and h["REDSHIFT"] == 1.0 and h["SPHPERIO"] == 100.0
    assert h["FOCALX"] == 10.0 and h["PROJAXIS"] == "0 0 -1"
    cube = ps.fits_header(ps.cube_grid((1, 2, 3), (5, 6, 7), shape=(4, 4, 4)), "cube", units, meta)
    assert cube["NAXIS"] == 3 and cube["CRVAL1"] == pytest.approx(1.5 * 0.5)
    assert cube["SPHLO1"] == 1.0 and cube["SPHHI3"] == 7.0


# ── Routes ───────────────────────────────────────────────────────────────────

N_GAS = 20_000
BOX = 100.0


def _gas_snapshot(tmp_path, comoving=True, span=1.0):
    """``span`` > 1: the particles spread over that many boxes (a zoom whose
    header BoxSize is left over from the parent run), kernels scaled with it."""
    h5py = pytest.importorskip("h5py")
    rng = np.random.default_rng(11)
    pos = rng.uniform(0, BOX * span, (N_GAS, 3))
    mass = np.full(N_GAS, 2.0)
    rho = np.full(N_GAS, 2.0 * N_GAS / BOX ** 3)            # m / V: uniform
    hsml = np.full(N_GAS, (64 / (4 / 3 * np.pi * N_GAS)) ** (1 / 3) * BOX * span)
    path = tmp_path / "gas.hdf5"
    with h5py.File(path, "w") as h:
        hd = h.create_group("Header")
        hd.attrs["NumPart_ThisFile"] = np.array([N_GAS, 0, 0, 0, 0, 0], dtype=np.int32)
        hd.attrs["NumPart_Total"] = np.array([N_GAS, 0, 0, 0, 0, 0], dtype=np.uint32)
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
        g.create_dataset("Masses", data=mass.astype(np.float32))
        g.create_dataset("Density", data=rho.astype(np.float32))
        g.create_dataset("SmoothingLength", data=hsml.astype(np.float32))
        # u grows with x: a field to interpolate (temperature follows it).
        g.create_dataset("InternalEnergy", data=(1.0 + pos[:, 0] / BOX).astype(np.float32))
        g.create_dataset("ParticleIDs", data=np.arange(N_GAS, dtype=np.uint32))
    return str(path), pos


async def _open_catalogue(client, headers, path, fmt):
    body = (await client.post("/v1/catalogue/open", json={"path": path, "format": fmt},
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


@pytest.mark.asyncio
async def test_slice_and_cube_of_a_gadget_gas_out_of_core(client, auth_headers, tmp_path,
                                                          monkeypatch):
    from app.routers import catalogue as cat
    monkeypatch.setattr(cat, "PARTICLE_CHUNK_ROWS", 3_001)
    path, pos = _gas_snapshot(tmp_path)
    gas = await _open_catalogue(client, auth_headers, path, "gadget")
    box = {"lo": [0, 0, 0], "hi": [BOX] * 3, "resolution": 20}
    cube = await _task(client, auth_headers, "/v1/tasks/particle_smooth_cube",
                       {"dataset_id": gas, "field": "rho", "kernel": "wendland_c4",
                        "weighting": "volume", "normalise": False, **box})
    assert cube["status"] == "completed" and cube["operation"] == "particle_smooth_cube"
    result = cube["result"]
    assert result["valid"], result["error"]
    assert result["shape"] == [20, 20, 20] and result["statistics"]["particles"] == N_GAS
    assert result["units"]["value_unit"] == "g/cm^3"
    with fits.open(result["path"]) as hdul:
        data, header = hdul[0].data, hdul[0].header
    assert data.shape == (20, 20, 20) and header["BUNIT"] == "g cm-3"
    assert header["CUNIT1"] == "kpc" and header["SPHWGT"] == "volume" and not header["SPHNORM"]
    assert header["KERNEL"] == "WENDLAND_C4" and header["SPHKEPT"] > N_GAS   # wrapped images
    # The density of the box: uniform; and the mass: sum(rho dV) is the gas mass.
    from app.gadget_snapshot import KPC_CM, MSUN_G
    kpc = result["units"]["kpc_per_unit"]
    voxel_kpc3 = (BOX * kpc / 20) ** 3
    solar = float(data.sum(dtype=np.float64)) * voxel_kpc3 * KPC_CM ** 3 / MSUN_G
    mass_msun = 2.0 * N_GAS * 1e10 / 0.7             # code mass 1e10 Msun/h
    assert solar == pytest.approx(mass_msun, rel=1e-3)
    # Random particles: the plain sum is a noisy density; the Shepard-normalised
    # field of a constant is that constant to rounding.
    flat = await _task(client, auth_headers, "/v1/tasks/particle_smooth_cube",
                       {"dataset_id": gas, "field": "rho", "normalise": True, **box})
    with fits.open(flat["result"]["path"]) as hdul:
        assert hdul[0].header["SPHNORM"] and hdul[0].header["KERNEL"] == "M4"
        assert hdul[0].data.std() / hdul[0].data.mean() < 1e-5

    # A temperature slice (derived column): it follows u along x.
    image = await _task(client, auth_headers, "/v1/tasks/particle_smooth_slice",
                        {"dataset_id": gas, "field": "u", "weighting": "mass",
                         "plane": {"centre": [BOX / 2] * 3, "axis": "z"}, "width": BOX,
                         "pixels": 25})
    got = image["result"]
    assert got["valid"], got["error"]
    with fits.open(got["path"]) as hdul:
        img, hdr = hdul[0].data, hdul[0].header
    assert img.shape == (25, 25) and hdr["SPHWGT"] == "mass" and hdr["SPHNORM"]
    assert hdr["CTYPE1"] == "LINEAR" and hdr["CUNIT2"] == "kpc"
    column = img.mean(axis=0)                           # along image x = table x
    ratio = column[-3] / column[2]
    assert ratio == pytest.approx((1.0 + 22.5 / 25 * 1.0) / (1.0 + 2.5 / 25), rel=0.06)

    # Both open in the viewers.
    for name, kind in ((got["path"], "image"), (result["path"], "cube")):
        opened = (await client.post("/v1/datasets/open", json={"path": name},
                                    headers=auth_headers)).json()
        assert opened["valid"], opened["error"]
        assert opened["kind"] == kind


@pytest.mark.asyncio
async def test_routes_say_why_a_request_is_refused(client, auth_headers, tmp_path):
    path, _ = _gas_snapshot(tmp_path)
    gas = await _open_catalogue(client, auth_headers, path, "gadget")
    plan = (await client.post("/v1/particle_smooth/cube/plan", headers=auth_headers, json={
        "dataset_id": gas, "field": "rho", "lo": [0, 0, 0], "hi": [1, 1, 1], "resolution": 4096,
        "max_voxels": 1 << 20})).json()
    assert plan["valid"] and not plan["plan"]["fits"]
    assert "voxels is more than" in plan["plan"]["reason"]
    fits_plan = (await client.post("/v1/particle_smooth/cube/plan", headers=auth_headers, json={
        "dataset_id": gas, "field": "rho", "lo": [0, 0, 0], "hi": [1, 2, 1],
        "resolution": 64})).json()
    assert fits_plan["valid"] and fits_plan["plan"]["shape"] == [32, 64, 32]
    for body, text in (
            ({"field": "nonsense", "lo": [0, 0, 0], "hi": [1, 1, 1], "resolution": 4}, "Unknown"),
            ({"field": "rho", "lo": [0, 0, 0], "hi": [1, 1, 1], "resolution": 8,
              "max_voxels": 4096, "weighting": "mass", "normalise": False}, "normalised"),
            ({"field": "rho", "lo": [0, 0, 0], "hi": [1, 1, 1], "resolution": 4096,
              "max_voxels": 1000}, "voxels is more than")):
        status = await _task(client, auth_headers, "/v1/tasks/particle_smooth_cube",
                             {"dataset_id": gas, **body})
        assert status["result"]["valid"] is False and text in status["result"]["error"]
    # A slice has no plane without an axis or a normal.
    status = await _task(client, auth_headers, "/v1/tasks/particle_smooth_slice", {
        "dataset_id": gas, "field": "rho", "plane": {"centre": [1, 1, 1]}, "width": 10})
    assert "axis" in status["result"]["error"]
    # A selection that leaves nothing.
    status = await _task(client, auth_headers, "/v1/tasks/particle_smooth_slice", {
        "dataset_id": gas, "field": "rho", "plane": {"centre": [1, 1, 1], "axis": "z"},
        "width": 10, "filters": [{"field": "x", "op": ">", "value": "1e9"}]})
    assert "No particle selected" in status["result"]["error"]


@pytest.mark.asyncio
async def test_a_table_without_smoothing_lengths_gets_neighbour_estimates(client, auth_headers,
                                                                          tmp_path):
    rng = np.random.default_rng(2)
    n = 6000
    pos = rng.uniform(0, 1, (n, 3))
    pos[:3, 0] = np.nan          # rows with no position: no kernel, and no shifted supports
    data = np.vstack([pos.T, np.full(n, 1.0 / n)[None, :], (3.0 + pos[:, :1].T)]).astype("<f4")
    (tmp_path / "t.bin").write_bytes(data.tobytes())
    (tmp_path / "t.bin.head").write_text(f"float\n5\n{n}\nlittle\nx\ny\nz\nmass\ntemp\n")
    table = await _open_catalogue(client, auth_headers, str(tmp_path / "t.bin.head"), "vbt")
    status = await _task(client, auth_headers, "/v1/tasks/particle_smooth_slice", {
        "dataset_id": table, "field": "temp", "plane": {"centre": [0.5] * 3, "axis": "y"},
        "width": 0.6, "pixels": 12, "period": 1.0, "neighbours": 40})
    result = status["result"]
    assert result["valid"], result["error"]
    assert result["provenance"]["smoothing"].startswith("distance to neighbour 40")
    assert result["statistics"]["dropped"] == 3
    with fits.open(result["path"]) as hdul:
        img = hdul[0].data
    assert hdul[0].header["BUNIT"] == "" and np.isfinite(img).all()
    # Image x is the table's z for a slice along y; image y is x: temp = 3 + x.
    rows = img.mean(axis=1)
    assert rows[-1] > rows[0] and rows[0] == pytest.approx(3.0 + 0.5 - 0.3 + 0.025, abs=0.08)
    # Without a column or an estimate to make: refused.
    gas_path, _ = _gas_snapshot(tmp_path)
    gas = await _open_catalogue(client, auth_headers, gas_path, "gadget")
    refused = await _task(client, auth_headers, "/v1/tasks/particle_smooth_slice", {
        "dataset_id": gas, "field": "u", "hsml_field": "nope", "plane": {"centre": [1] * 3,
                                                                          "axis": "z"},
        "width": 1})
    assert "Unknown" in refused["result"]["error"]


def test_an_oversized_estimated_selection_is_refused_while_collecting(monkeypatch):
    from types import SimpleNamespace

    from app.routers import particle_smooth as route
    read = []

    def chunks():
        for i in range(100):
            read.append(i)
            yield {"x": np.zeros(10), "y": np.zeros(10), "z": np.zeros(10)}, i / 100

    monkeypatch.setattr(route, "_selection_chunks", lambda *a: chunks)
    monkeypatch.setattr(route, "_MAX_ESTIMATED_ROWS", 35)
    request = SimpleNamespace(position_fields=("x", "y", "z"), filters=[], neighbours=8)
    with pytest.raises(ps.SmoothError, match="name an hsml_field"):
        route._estimated_supports({}, request, [None] * 3)
    assert read == [0, 1, 2, 3]            # stopped at the chunk that crossed the limit


@pytest.mark.asyncio
async def test_the_provenance_formula_states_what_was_computed(client, auth_headers, tmp_path):
    path, _ = _gas_snapshot(tmp_path)
    gas = await _open_catalogue(client, auth_headers, path, "gadget")
    box = {"lo": [0, 0, 0], "hi": [BOX] * 3, "resolution": 6}
    for body, expected in (({"normalise": False}, "f = sum_j V_j A_j W, V = m/rho"),
                           ({"normalise": True}, "/ sum_j V_j W"),
                           ({"weighting": "mass"}, "sum_j m_j A_j W / sum_j m_j W")):
        status = await _task(client, auth_headers, "/v1/tasks/particle_smooth_cube",
                             {"dataset_id": gas, "field": "u", **box, **body})
        result = status["result"]
        assert result["valid"], result["error"]
        assert expected in result["provenance"]["formula"]
        if body.get("normalise") is False:
            assert "/ sum_j" not in result["provenance"]["formula"]
        with fits.open(result["path"]) as hdul:
            history = [str(c) for c in hdul[0].header["HISTORY"]]
        assert any(expected in line for line in history)


@pytest.mark.asyncio
async def test_a_box_the_positions_do_not_fit_is_not_the_default_period(client, auth_headers,
                                                                        tmp_path):
    """Make slice over a window as wide as the whole table, the dialog's
    default, with the dataset's box: a header BoxSize that the positions
    outgrow 75 times is no period, so the slice is made (it failed with 'far
    more periods than can be wrapped'). A length typed by the user is kept
    and a wrong one refused with what to change."""
    from app.gadget_snapshot import gadget_ref
    from app.point_table import resolve_component
    path, pos = _gas_snapshot(tmp_path, span=75.0)
    assert resolve_component(gadget_ref(path, 0)).periods() == {}
    gas = await _open_catalogue(client, auth_headers, path, "gadget")
    wide = float(pos.max() - pos.min())
    centre = [float(pos[:, i].min() + pos[:, i].max()) / 2 for i in range(3)]
    body = {"dataset_id": gas, "field": "rho", "plane": {"centre": centre, "axis": "z"},
            "width": wide, "pixels": 16}                 # period: the dataset's own
    made = await _task(client, auth_headers, "/v1/tasks/particle_smooth_slice", body)
    assert made["result"]["valid"] is True, made["result"]["error"]
    assert made["result"]["provenance"]["periods"] == [None, None, None]
    wrong = await _task(client, auth_headers, "/v1/tasks/particle_smooth_slice",
                        {**body, "period": BOX})
    error = wrong["result"]["error"]
    assert wrong["result"]["valid"] is False
    assert "periods of the box" in error and "periodic box to None" in error


def test_a_box_that_fits_the_positions_is_still_the_default_period(tmp_path):
    from app.gadget_snapshot import gadget_ref
    from app.point_table import resolve_component
    path, _ = _gas_snapshot(tmp_path)
    assert resolve_component(gadget_ref(path, 0)).periods()["x"] == BOX


def test_a_cropped_copy_does_not_state_the_box_the_source_dropped(tmp_path):
    from app import gadget_snapshot as gs
    from app import snapshot_crop as sc
    path, _ = _gas_snapshot(tmp_path, span=75.0)
    source = gs.open_snapshot(path)
    target = tmp_path / "copy.hdf5"
    sc.crop_snapshot(source, target,
                     lambda c, t: (lambda start, stop: np.arange(start, stop), 0, c.num_rows),
                     types=[0])
    copy = gs.open_snapshot(str(target))
    assert copy.units.periodic is not True
    assert copy.component(0).periods() == {}


def _hdf5_positions(path, spreads, box=BOX, chunked=False, ptypes=(0,)):
    """A comoving HDF5 snapshot whose PartType<k> positions are uniform over
    ``spreads[k]`` boxes; the header's BoxSize is ``box``."""
    h5py = pytest.importorskip("h5py")
    n = N_GAS
    rng = np.random.default_rng(3)
    with h5py.File(path, "w") as h:
        hd = h.create_group("Header")
        counts = np.zeros(6, dtype=np.uint32)
        for t in ptypes:
            counts[t] = n
        hd.attrs["NumPart_ThisFile"] = counts.astype(np.int32)
        hd.attrs["NumPart_Total"] = counts
        hd.attrs["MassTable"] = np.zeros(6)
        hd.attrs["NumFilesPerSnapshot"] = 1
        hd.attrs["BoxSize"] = box
        hd.attrs["Time"], hd.attrs["Redshift"] = 0.5, 1.0
        hd.attrs["HubbleParam"], hd.attrs["Omega0"], hd.attrs["OmegaLambda"] = 0.7, 0.3, 0.7
        h.create_group("Parameters").attrs["ComovingIntegrationOn"] = 1
        for t in ptypes:
            g = h.create_group(f"PartType{t}")
            pos = rng.uniform(0, box * spreads[t], (n, 3)).astype(np.float32)
            if chunked:
                g.create_dataset("Coordinates", data=pos, chunks=(1024, 3), compression="lzf")
            else:
                g.create_dataset("Coordinates", data=pos)
            g.create_dataset("Masses", data=np.ones(n, dtype=np.float32))
            g.create_dataset("ParticleIDs", data=np.arange(n, dtype=np.uint32))


def test_a_crop_keeps_the_box_only_when_every_copied_type_fits_it(tmp_path):
    from app import gadget_snapshot as gs
    from app import snapshot_crop as sc
    path = str(tmp_path / "mixed.hdf5")
    _hdf5_positions(path, {0: 75.0, 4: 1.0}, ptypes=(0, 4))          # wide gas, compact stars
    source = gs.open_snapshot(path)
    assert source.component(0).periods() == {} and source.component(4).periods() != {}
    target = tmp_path / "mixed_copy.hdf5"
    sc.crop_snapshot(source, target,
                     lambda c, t: (lambda start, stop: np.arange(start, stop), 0, c.num_rows),
                     types=[0, 4])
    copy = gs.open_snapshot(str(target))
    assert copy.component(0).periods() == {}


def test_the_box_check_reads_only_its_blocks(tmp_path, monkeypatch):
    from app import gadget_snapshot as gs
    monkeypatch.setenv(gs.PIECE_CACHE_ENV, "0")      # every read goes to the file
    path = str(tmp_path / "big.hdf5")
    _hdf5_positions(path, {0: 1.0}, chunked=True)
    read = []
    original = gs._read_window
    monkeypatch.setattr(gs, "_read_window", lambda d, a, b, c: (read.append(b - a),
                                                                original(d, a, b, c))[1])
    assert gs.open_snapshot(path).component(0).periods() != {}
    block = gs.Component._FIT_BLOCK_ROWS
    # 16 blocks on each of three axes, a chunk of slack each: nowhere near the
    # 20,000 rows (60,000 values) the table holds.
    assert 0 < sum(read) <= 3 * gs.Component._FIT_BLOCKS * 2 * block
    assert sum(read) < 3 * N_GAS


def test_a_replaced_file_gets_its_box_checked_again(tmp_path):
    import os
    from app import gadget_snapshot as gs
    path = str(tmp_path / "same.hdf5")
    _hdf5_positions(path, {0: 1.0})
    assert gs.open_snapshot(path).component(0).periods() != {}
    _hdf5_positions(path, {0: 75.0})                 # same path, rows and BoxSize
    stat = os.stat(path)
    os.utime(path, ns=(stat.st_atime_ns, stat.st_mtime_ns + 10_000_000_000))
    assert gs.open_snapshot(path).component(0).periods() == {}


def test_the_real_cluster_snapshot_has_no_period_its_positions_do_not_fit():
    snap = Path("~/Downloads/DemoData/Gadget/snap_092").expanduser()
    if not snap.is_file():
        pytest.skip("local demo snapshot absent")
    from app.gadget_snapshot import gadget_ref
    from app.point_table import resolve_component
    gas = resolve_component(gadget_ref(snap, 0))
    assert gas.snapshot.header.box_size == 479.0 and gas.periods() == {}


def test_a_huge_shape_is_refused_not_wrapped_to_zero_voxels():
    with pytest.raises(ps.SmoothError):
        ps.cube_grid((0, 0, 0), (1, 1, 1), shape=(2 ** 22,) * 3)
    big = ps.Grid((0, 0, 0), np.eye(3), (0, 0, 0), (1, 1, 1), (2 ** 22,) * 3)
    assert big.voxels == 2 ** 66 and not big.plan()["fits"]


@pytest.mark.asyncio
async def test_a_plane_or_box_no_particle_reaches_is_refused_not_written_blank(
        client, auth_headers, tmp_path):
    path, _ = _gas_snapshot(tmp_path)
    gas = await _open_catalogue(client, auth_headers, path, "gadget")
    far = {"dataset_id": gas, "field": "rho", "period": 0.0}      # wrapping off
    sliced = await _task(client, auth_headers, "/v1/tasks/particle_smooth_slice", {
        **far, "plane": {"centre": [50, 50, 5000], "axis": "z"}, "width": 40, "pixels": 16})
    error = sliced["result"]["error"]
    assert sliced["result"]["valid"] is False and "on the plane" in error
    assert "periodic wrapping on" in error
    boxed = await _task(client, auth_headers, "/v1/tasks/particle_smooth_cube", {
        **far, "lo": [1000, 1000, 1000], "hi": [1100, 1100, 1100], "resolution": 8})
    assert "on the box" in boxed["result"]["error"]
    # The same plane inside the data is a product.
    near = await _task(client, auth_headers, "/v1/tasks/particle_smooth_slice", {
        **far, "plane": {"centre": [50, 50, 50], "axis": "z"}, "width": 40, "pixels": 16})
    assert near["result"]["valid"], near["result"]["error"]


def test_a_stop_is_heard_inside_one_chunk_between_bounded_batches(monkeypatch):
    import threading
    import time
    pos, h = _box(20_000, seed=3)
    grid = ps.slice_grid((0.5, 0.5, 0.5), *ps.axis_plane("z"), 1.0, 1.0, 64)
    rec = np.column_stack([pos, np.full(len(pos), 5 * h), np.full(len(pos), 1.0 / len(pos)),
                           np.ones(len(pos))])
    monkeypatch.setattr(ps, "_BATCH_VOXELS", 1 << 18)         # a few hundred particles a batch
    assert len(ps._batch_ends(grid, 0, 1, rec)) > 10
    stop, calls = threading.Event(), []
    real = ps._deposit_batch

    def flipping(*args):
        calls.append(1)
        real(*args)
        stop.set()                                            # the user cancels after batch one
    monkeypatch.setattr(ps, "_deposit_batch", flipping)
    num = np.zeros((1, 64, 64))
    t0 = time.perf_counter()
    with pytest.raises(ps.SmoothCancelled):
        ps.deposit(grid, 0, 1, rec, "m4", num, np.zeros_like(num), stop)
    assert len(calls) == 1 and time.perf_counter() - t0 < 5


@pytest.mark.parametrize("normalise", [True, False])
def test_a_kernel_between_voxel_centres_covers_nothing_and_a_measured_zero_does(normalise):
    grid = ps.cube_grid((0, 0, 0), (1, 1, 1), shape=(2, 2, 2))
    # Support 0.01 at the box centre: kept, but no voxel centre (0.25 away) is inside.
    _, none = _run([_chunk([[0.5, 0.5, 0.5]], 0.01, 1.0, 3.0)], grid, normalise=normalise)
    assert none["kept"] == 1 and none["covered"] == 0
    # A kernel over every voxel with a value of 0: a real field of zeros.
    zero, some = _run([_chunk([[0.5, 0.5, 0.5]], 1.0, 1.0, 0.0)], grid, normalise=normalise)
    assert some["covered"] == 8 and np.all(zero == 0.0)


@pytest.mark.asyncio
async def test_a_measured_zero_field_and_an_unsampled_one_are_told_apart_by_the_route(
        client, auth_headers, tmp_path):
    path, _ = _gas_snapshot(tmp_path)
    gas = await _open_catalogue(client, auth_headers, path, "gadget")
    body = {"dataset_id": gas, "field": "rho", "period": 0.0, "normalise": False,
            "plane": {"centre": [50, 50, 5000], "axis": "z"}, "width": 40, "pixels": 16}
    # Not normalised: unsampled voxels are 0, not NaN, and it is still refused.
    far = await _task(client, auth_headers, "/v1/tasks/particle_smooth_slice", body)
    assert far["result"]["valid"] is False and "on the plane" in far["result"]["error"]
    near = await _task(client, auth_headers, "/v1/tasks/particle_smooth_slice",
                       {**body, "plane": {"centre": [50, 50, 50], "axis": "z"}})
    assert near["result"]["valid"], near["result"]["error"]


def test_one_particle_above_the_budget_is_stamped_in_bands_with_stop_checks(monkeypatch):
    import threading
    grid = ps.slice_grid((0.5, 0.5, 0.5), *ps.axis_plane("z"), 1.0, 1.0, 256)
    rec = np.array([[0.0, 0.0, 0.0, 0.4, 1.0, 2.0], [-0.2, 0.1, 0.0, 0.2, 0.5, 1.0]])   # frame coordinates
    num = np.zeros((1, 256, 256)); den = np.zeros_like(num)
    ps.deposit(grid, 0, 1, rec, "m4", num, den)
    monkeypatch.setattr(ps, "_BATCH_VOXELS", 4000)     # far below one kernel's 256 x 205 box
    calls = []
    real = ps._deposit_batch
    monkeypatch.setattr(ps, "_deposit_batch", lambda *a: (calls.append(1), real(*a))[1])
    num2 = np.zeros_like(num); den2 = np.zeros_like(num)
    ps.deposit(grid, 0, 1, rec, "m4", num2, den2)
    assert len(calls) > 8                              # bands, each with its own stop check
    np.testing.assert_array_equal(num2, num)
    np.testing.assert_array_equal(den2, den)
    stop = threading.Event()
    stop.set()
    with pytest.raises(ps.SmoothCancelled):
        ps.deposit(grid, 0, 1, rec, "m4", np.zeros_like(num), np.zeros_like(num), stop)


def test_batching_a_chunk_does_not_change_the_result(monkeypatch):
    pos, h = _box(5_000, seed=4)
    grid = ps.cube_grid((0, 0, 0), (1, 1, 1), shape=(12, 12, 12))
    chunk = _chunk(pos, 2 * h, 1.0 / len(pos), 1.0 + pos[:, 0])
    whole, _ = _run([chunk], grid, normalise=False, periods=(1.0,) * 3)
    monkeypatch.setattr(ps, "_BATCH_VOXELS", 1 << 12)
    cut, _ = _run([chunk], grid, normalise=False, periods=(1.0,) * 3)
    np.testing.assert_array_equal(cut, whole)
