"""
conftest.py – pytest fixtures for the VisIVO backend test suite.

Provides:
  - synthetic_fits_image  : temporary 2D FITS file (64×64 pixels)
  - synthetic_fits_cube   : temporary 3D FITS cube (32×64×64 pixels)
  - auth_headers          : dict with the X-Visivo-Token header
  - client                : httpx.AsyncClient wired to the FastAPI test app
  - opened_image          : pre-opened image dataset_id + session_id
  - opened_cube           : pre-opened cube  dataset_id + session_id
  - worker_pool           : compute-pool worker started, app.compute loaded
"""

from __future__ import annotations

import os
import tempfile
from pathlib import Path
from typing import AsyncGenerator

import numpy as np
import pytest
import pytest_asyncio
from astropy.io import fits
from httpx import ASGITransport, AsyncClient

# ── Patch VISIVO_TOKEN before the app module is imported ─────────────────────
_TEST_TOKEN = "test-token-visivo-12345"
os.environ["VISIVO_TOKEN"] = _TEST_TOKEN
# The VBT byte-order store (issue #165) is found from the environment by every
# process, worker pools and render sessions included: set before any of them
# starts, so no test reads or writes the user's own workspace store.
os.environ["VISIVO_VBT_BYTE_ORDERS"] = os.path.join(
    __import__("tempfile").mkdtemp(prefix="visivo-vbt-orders-"), "orders.json")
# Beams typed for headers without one (issue #416): same reason.
os.environ["VISIVO_BEAM_OVERRIDES"] = os.path.join(
    __import__("tempfile").mkdtemp(prefix="visivo-beams-"), "beams.json")
# Physical units typed for a simulation volume (issue #524): same reason.
os.environ["VISIVO_PHYSICAL_UNITS"] = os.path.join(
    __import__("tempfile").mkdtemp(prefix="visivo-units-"), "units.json")
# The PLUTO companion files a user chose (issue #585): same reason.
os.environ["VISIVO_PLUTO_COMPANIONS"] = os.path.join(
    __import__("tempfile").mkdtemp(prefix="visivo-pluto-companions-"), "companions.json")


@pytest.fixture(autouse=True)
def _no_kept_pluto_companions():
    from app import pluto_source
    pluto_source.forget_store()
    yield


@pytest.fixture(autouse=True)
def _isolated_exports(monkeypatch, tmp_path_factory):
    """Redirect the Workspace Exports directory into a tmpdir for EVERY test.

    Without this the suite writes real files into ``~/.visivo/exports`` — it had
    accumulated ~100 of them (``test_image_spectral_index_*.fits`` and friends)
    before this fixture existed. An individual test module had its own
    ``isolated_workspace``, but any test that saved a product without opting in
    polluted the user's home. Autouse, because the failure mode is silent.
    """
    from app import dependencies
    workspace = tmp_path_factory.mktemp("exports")
    monkeypatch.setattr(dependencies, "_EXPORTS_DIR", workspace)
    monkeypatch.setattr(dependencies, "get_exports_dir", lambda: workspace)
    return workspace


@pytest.fixture(autouse=True)
def _host_job_hidden(monkeypatch):
    # Memory limits come from the test host's v1 cgroup and SLURM job when it
    # runs in one; no test may see them.
    from app import node_status
    monkeypatch.setattr(node_status, "_CGROUP_V1", None)
    for name in ("SLURM_JOB_ID", "SLURM_MEM_PER_NODE", "SLURM_MEM_PER_CPU", "SLURM_CPUS_ON_NODE"):
        monkeypatch.delenv(name, raising=False)


@pytest.fixture(scope="session")
def auth_headers() -> dict[str, str]:
    """Headers that satisfy the authentication dependency."""
    return {"X-Visivo-Token": _TEST_TOKEN}


# ── Synthetic FITS files ──────────────────────────────────────────────────────

def _write_fits_image(path: str) -> None:
    """Write a 64×64 float32 2D FITS image with realistic WCS headers."""
    rng = np.random.default_rng(42)
    data = rng.standard_normal((64, 64)).astype(np.float32)
    # Inject a few NaNs to test robust statistics.
    data[10:12, 10:12] = np.nan

    hdu = fits.PrimaryHDU(data)
    h = hdu.header
    h["NAXIS"]  = 2
    h["NAXIS1"] = 64
    h["NAXIS2"] = 64
    h["CTYPE1"] = "RA---SIN"
    h["CTYPE2"] = "DEC--SIN"
    h["CRVAL1"] = 83.82208
    h["CRVAL2"] = -5.39111
    h["CRPIX1"] = 32.0
    h["CRPIX2"] = 32.0
    h["CDELT1"] = -2.777e-4
    h["CDELT2"] =  2.777e-4
    h["CUNIT1"] = "deg"
    h["CUNIT2"] = "deg"
    h["BUNIT"]  = "Jy/beam"
    hdu.writeto(path, overwrite=True)


def _write_malformed_unit_fits_image(path: str) -> None:
    data = np.ones((32, 32), dtype=np.float32)
    hdu = fits.PrimaryHDU(data)
    h = hdu.header
    h["NAXIS"] = 2
    h["NAXIS1"] = 32
    h["NAXIS2"] = 32
    h["CTYPE1"] = "RA---NCP"
    h["CTYPE2"] = "DEC--NCP"
    h["CRVAL1"] = 83.0
    h["CRVAL2"] = -5.0
    h["CRPIX1"] = 16.0
    h["CRPIX2"] = 16.0
    h["CDELT1"] = -2.777e-4
    h["CDELT2"] = 2.777e-4
    h["CUNIT1"] = "km/s"
    h["CUNIT2"] = "deg"
    hdu.writeto(path, overwrite=True)


def _write_fits_cube(path: str) -> None:
    """Write a 32×64×64 float32 spectral cube with WCS headers."""
    rng = np.random.default_rng(7)
    # Simulate an emission line at channel 16.
    data = rng.standard_normal((32, 64, 64)).astype(np.float32) * 0.1
    data[14:18, 25:40, 25:40] += 5.0   # bright line region
    data[5, 30, 30] = np.nan             # isolated NaN

    hdu = fits.PrimaryHDU(data)
    h = hdu.header
    h["NAXIS"]  = 3
    h["NAXIS1"] = 64
    h["NAXIS2"] = 64
    h["NAXIS3"] = 32
    h["CTYPE1"] = "RA---SIN"
    h["CTYPE2"] = "DEC--SIN"
    h["CTYPE3"] = "FREQ"
    h["CRVAL1"] = 83.82208
    h["CRVAL2"] = -5.39111
    h["CRVAL3"] = 115.271e9          # CO(1-0) rest frequency (Hz)
    h["CRPIX1"] = 32.0
    h["CRPIX2"] = 32.0
    h["CRPIX3"] = 16.0
    h["CDELT1"] = -2.777e-4
    h["CDELT2"] =  2.777e-4
    h["CDELT3"] = -0.5e6             # -0.5 MHz / channel
    h["CUNIT1"] = "deg"
    h["CUNIT2"] = "deg"
    h["CUNIT3"] = "Hz"
    h["RESTFRQ"] = 115.271202e9      # CO(1-0) rest frequency (Hz) — enables FREQ→velocity
    h["BUNIT"]  = "Jy/beam"
    hdu.writeto(path, overwrite=True)


@pytest.fixture(scope="session")
def synthetic_fits_image(tmp_path_factory) -> Path:
    p = tmp_path_factory.mktemp("fits") / "test_image.fits"
    _write_fits_image(str(p))
    return p


@pytest.fixture(scope="session")
def malformed_unit_fits_image(tmp_path_factory) -> Path:
    p = tmp_path_factory.mktemp("fits") / "test_image_bad_cunit.fits"
    _write_malformed_unit_fits_image(str(p))
    return p


@pytest.fixture(scope="session")
def synthetic_fits_cube(tmp_path_factory) -> Path:
    p = tmp_path_factory.mktemp("fits") / "test_cube.fits"
    _write_fits_cube(str(p))
    return p


# ── httpx AsyncClient ─────────────────────────────────────────────────────────

@pytest_asyncio.fixture(scope="session")
async def client() -> AsyncGenerator[AsyncClient, None]:
    # Import here so VISIVO_TOKEN env var is already set.
    from app.main import app  # noqa: PLC0415

    async with AsyncClient(
        transport=ASGITransport(app=app),
        base_url="http://testserver",
    ) as ac:
        yield ac


# ── Worker pool ───────────────────────────────────────────────────────────────

# Spawning a pool worker and importing app.compute in it, measured on an M-series
# Mac: about 3 s; the bound leaves room for a loaded CI runner or a cold disk.
_POOL_WARM_TIMEOUT_S = 120.0


@pytest.fixture(scope="session")
def worker_pool() -> None:
    """Start a compute-pool worker and load the compute code into it.

    The pool (app.dependencies._POOL) uses the 'spawn' start method and starts
    its workers on the first submit: a fresh interpreter, then the import of
    app.compute when the first job is unpickled. That costs seconds, once per
    run. Tests that start a task and poll it for about a second (moment, PV)
    passed in the full suite only because an earlier test had already paid it;
    run alone they timed out. Asking for this fixture pays the cost up front,
    under a generous bound, so such a test needs no earlier test. The polls
    keep their short deadlines, which still check that a task completes
    promptly once a worker is up.
    """
    from app import dependencies  # noqa: PLC0415 - after VISIVO_TOKEN is set

    # exec is a builtin, so the job pickles by name and returns None; the
    # worker that runs it keeps app.compute imported for every later job.
    # Tests submit one job at a time, so that worker is the one they get.
    dependencies._POOL.submit(exec, "import app.compute").result(timeout=_POOL_WARM_TIMEOUT_S)


# ── Pre-opened datasets ───────────────────────────────────────────────────────

@pytest_asyncio.fixture(scope="session")
async def opened_image(
    client: AsyncClient,
    auth_headers: dict,
    synthetic_fits_image: Path,
) -> dict[str, str]:
    """Open the synthetic 2D image and return {dataset_id, session_id, headers}."""
    resp = await client.post(
        "/v1/datasets/open",
        json={"path": str(synthetic_fits_image)},
        headers=auth_headers,
    )
    assert resp.status_code == 200
    data = resp.json()
    assert data["valid"], data["error"]
    assert data["kind"] == "image"
    session_id = data["session_id"]
    return {
        "dataset_id": data["dataset_id"],
        "session_id": session_id,
        "headers": {**auth_headers, "X-Visivo-Session": session_id},
    }


@pytest_asyncio.fixture(scope="session")
async def opened_cube(
    client: AsyncClient,
    auth_headers: dict,
    synthetic_fits_cube: Path,
) -> dict[str, str]:
    """Open the synthetic cube and return {dataset_id, session_id, headers}."""
    resp = await client.post(
        "/v1/datasets/open",
        json={"path": str(synthetic_fits_cube)},
        headers=auth_headers,
    )
    assert resp.status_code == 200
    data = resp.json()
    assert data["valid"], data["error"]
    assert data["kind"] == "cube"
    session_id = data["session_id"]
    return {
        "dataset_id": data["dataset_id"],
        "session_id": session_id,
        "headers": {**auth_headers, "X-Visivo-Session": session_id},
    }
