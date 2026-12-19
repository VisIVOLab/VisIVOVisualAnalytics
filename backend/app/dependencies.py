import asyncio
import contextlib
import asyncio as _asyncio
import base64
import hashlib
import functools
import logging
import math as _math
import operator
import os
import stat as stat_module
import struct
import sys as _sys
import tempfile
import threading
import time
import urllib.error as _urllib_error
import urllib.request as _urllib_request
import uuid
from concurrent.futures import ProcessPoolExecutor
from concurrent.futures.process import BrokenProcessPool
from datetime import datetime, timezone
from pathlib import Path
from pathlib import Path as _Path
from typing import Any
import numpy as np
import pandas as pd
from astropy.io import fits
from astropy.table import Table
from fastapi import Depends, FastAPI, Header, HTTPException, Query, Request, Response, status
from fastapi.responses import JSONResponse
from .auth import verify_token, multi_user_mode
from .catalogue_hosts import CatalogueUnavailable, NameNotFound, sesame_resolve
from .fits_dataset import ScientificFitsDataset
from .product_cache import PRODUCT_CACHE, file_identity
from .text_table import read_delimited_table
from .sessions import REGISTRY, Session, get_session
from . import compressed_fits as _compressed_fits
from .tasks import TASKS
from .schemas import *
logger = logging.getLogger('visivo.backend')

# Ensure the backend package root (the parent of ``app/``) is on sys.path with an
# ABSOLUTE path. The ProcessPoolExecutor below uses the 'spawn' start method, and
# spawn child processes reconstruct sys.path from the PARENT's sys.path at submit
# time. When the backend is launched from a working directory other than
# ``backend/`` (e.g. the desktop app spawns it, or uvicorn is run from the repo
# root), the parent's only reference to ``app`` may be the empty '' (cwd) entry,
# which resolves to the WRONG directory in the child — so the spawn worker raised
# ``ModuleNotFoundError: No module named 'app'`` when unpickling a worker
# function. Inserting the absolute root here (parent import time, before the pool
# snapshots sys.path) fixes moment/isosurface/etc. tasks regardless of launch cwd.
_BACKEND_ROOT = str(_Path(__file__).resolve().parents[1])
if _BACKEND_ROOT not in _sys.path:
    _sys.path.insert(0, _BACKEND_ROOT)

_WORKERS = int(os.environ.get('VISIVO_WORKERS', '4'))
# Use 'spawn' instead of the default 'fork' so worker processes start
# with a fresh Python interpreter rather than inheriting the parent's
# state. This is REQUIRED when the workers use CuPy / CUDA: CUDA
# contexts cannot cross a fork boundary, and child processes inherit
# a half-initialised state that surfaces as
# ``cudaErrorInitializationError`` on first cupy call. The cost is
# slightly higher worker-startup latency (~50 ms each, once); since
# the pool is process-lifetime, this is amortised away.
#
# The behaviour can be forced with VISIVO_MP_START_METHOD=fork
# (e.g. on CUDA-less builds where the fork penalty isn't worth it).
import multiprocessing as _mp
_MP_METHOD = os.environ.get('VISIVO_MP_START_METHOD', 'spawn')
try:
    _MP_CONTEXT = _mp.get_context(_MP_METHOD)
except ValueError:
    logger.warning(
        "VISIVO_MP_START_METHOD=%r not available; falling back to default fork",
        _MP_METHOD,
    )
    _MP_CONTEXT = _mp.get_context()

# ── GPU round-robin assignment ────────────────────────────────────────────────
# When several CUDA-capable GPUs are visible (e.g. SLURM allocates the whole
# node with --gres gpu:4), we pin each worker to a single device via
# CUDA_VISIBLE_DEVICES BEFORE the worker imports cupy. Otherwise cupy would
# default to device 0 for every worker and 3 GPUs would sit idle.
#
# Detection order:
#   1. CUDA_VISIBLE_DEVICES inherited from the job environment (the
#      respect-SLURM path). Gives us the list of physical IDs allocated to
#      this process.
#   2. Fallback: ask nvidia-smi -L for the host's GPU list (useful when the
#      backend is run outside SLURM).
#   3. None: the pool runs CPU-only; no pinning happens.
#
# Opt out with VISIVO_GPU_ROUND_ROBIN=0 (e.g. when debugging a single GPU
# from multiple workers, or when the user explicitly wants device-0 default).
def _detect_visible_gpus() -> list[str]:
    raw = os.environ.get('CUDA_VISIBLE_DEVICES', '')
    parsed = [g.strip() for g in raw.split(',') if g.strip()]
    if parsed:
        return parsed
    try:
        import subprocess  # noqa: PLC0415
        out = subprocess.check_output(
            ['nvidia-smi', '-L'], text=True, timeout=5,
        )
        return [str(i) for i, line in enumerate(out.splitlines())
                if line.strip().startswith('GPU')]
    except Exception:
        return []


_GPU_ROUND_ROBIN = os.environ.get('VISIVO_GPU_ROUND_ROBIN', '1') == '1'
_VISIBLE_GPUS = _detect_visible_gpus() if _GPU_ROUND_ROBIN else []
_GPU_COUNTER = _MP_CONTEXT.Value('i', 0) if _VISIBLE_GPUS else None
if _VISIBLE_GPUS:
    logger.info(
        "[startup] GPU round-robin enabled: %d worker(s) over GPU(s) %s",
        _WORKERS, ','.join(_VISIBLE_GPUS),
    )


def _worker_init(counter, visible_gpus) -> None:  # pragma: no cover
    """Run once at worker startup. Pin CUDA device + silence VTK noise.

    Pinning happens BEFORE cupy is imported (compute.py is lazy-loaded
    per-task), so each worker sees exactly one GPU and ``cupy.zeros(1)``
    binds to it. With 4 workers and 4 visible GPUs the assignment is
    1:1; with N workers and K<N GPUs it's round-robin (N/K workers per
    GPU).
    """
    import logging as _l
    import os as _os
    # First: a worker whose backend is killed must not wait for tasks for ever
    # (issue #176). No Linux parent-death signal here: the pool starts its
    # workers from whichever thread submits, and that thread may end first.
    from .exit_with_parent import install as _exit_with_parent
    _exit_with_parent()
    _l.getLogger("vtkmodules").setLevel(_l.ERROR)
    if counter is None or not visible_gpus:
        return
    with counter.get_lock():
        idx = counter.value
        counter.value += 1
    pinned = visible_gpus[idx % len(visible_gpus)]
    _os.environ['CUDA_VISIBLE_DEVICES'] = pinned
    # Print rather than log: logging.basicConfig may not have run in
    # the spawn worker yet. Goes to the SLURM job log.
    print(  # noqa: T201
        f"[VisIVO/worker] pid={_os.getpid()} pinned to GPU {pinned} "
        f"(slot {idx} of {len(visible_gpus)})",
        flush=True,
    )


def _new_pool() -> ProcessPoolExecutor:
    return ProcessPoolExecutor(
        max_workers=_WORKERS,
        mp_context=_MP_CONTEXT,
        initializer=_worker_init,
        initargs=(_GPU_COUNTER, _VISIBLE_GPUS),
    )


_POOL = _new_pool()
# Guards the replacement of a broken pool: several requests usually fail
# together, and only the first of them should build the replacement.
_POOL_LOCK = threading.Lock()
# Counts how many times the pool had to be rebuilt, so /health can say so.
_POOL_RESTARTS = 0


def shutdown_pool(timeout_s: float = 3.0) -> None:
    """Stop the worker pool and make sure its children are gone.

    A ProcessPoolExecutor's workers are separate processes: they outlive the
    backend unless it shuts the pool down, and then they outlive the desktop
    client too. Measured on this machine after a day of development: 317 stray
    interpreters holding 16.8 GB.

    Waiting politely is not enough. ``cancel_futures`` drops work that has not
    started, but a task already RUNNING cannot be cancelled — and the client
    gives the backend three seconds before killing it, so a quit during a moment
    map would leave exactly the orphans this exists to prevent. So: stop
    accepting, wait briefly, then terminate whatever is still alive and reap it.

    Deliberately bounded. A shutdown path that can block forever is worse than
    one that leaves a process behind, because it hangs the quit as well.
    """
    import os, signal, time as _time  # noqa: PLC0415 - only needed on this path

    with _POOL_LOCK:
        pool = _POOL
    # Snapshot the children before shutdown(): the executor clears the map as it
    # joins them, and we need the pids to check up on the stragglers.
    children = [p for p in getattr(pool, "_processes", {}).values() if p is not None]
    pool.shutdown(wait=False, cancel_futures=True)

    deadline = _time.monotonic() + max(0.0, timeout_s)
    while _time.monotonic() < deadline:
        if not any(p.is_alive() for p in children):
            break
        _time.sleep(0.05)

    survivors = [p for p in children if p.is_alive()]
    for p in survivors:
        # SIGTERM first: a worker between tasks exits on it cleanly.
        with contextlib.suppress(Exception):
            p.terminate()
    for p in survivors:
        with contextlib.suppress(Exception):
            p.join(0.5)
    hard = [p for p in survivors if p.is_alive()]
    for p in hard:
        # Still there — it is inside a long native call (a VTK pass, a large
        # numpy reduction) that no signal will interrupt politely.
        with contextlib.suppress(Exception):
            os.kill(p.pid, signal.SIGKILL)
            p.join(0.5)
    if children:
        logger.info(
            "[shutdown] worker pool stopped (%d worker(s), %d terminated, %d killed)",
            len(children), len(survivors) - len(hard), len(hard))
    else:
        logger.info("[shutdown] worker pool stopped (no workers had been started)")


def pool_health() -> dict[str, Any]:
    """How the local worker pool is doing, for ``/v1/health``."""
    return {"workers": _WORKERS, "restarts": _POOL_RESTARTS}


def _replace_broken_pool(pool: ProcessPoolExecutor, fn) -> None:
    """Swap in a fresh pool, unless somebody already did it for this one."""
    global _POOL, _POOL_RESTARTS
    with _POOL_LOCK:
        if _POOL is not pool:
            return                      # another caller got there first
        logger.error(
            "[pool] worker pool is broken (a worker process died) around %s; replacing it",
            getattr(fn, "__name__", fn),
        )
        _POOL_RESTARTS += 1
        _POOL = _new_pool()
    try:
        pool.shutdown(wait=False)
    except Exception:                   # noqa: BLE001 - already broken; never mask the caller's error
        logger.debug("[pool] shutdown of the broken pool failed", exc_info=True)


async def _run_in_pool(fn, *args) -> Any:
    """Submit to the local process pool, surviving a worker that dies.

    A ProcessPoolExecutor whose worker is killed (OOM, a segfaulting native
    library, an operator killing the process group) is **permanently broken**:
    every later submit raises, and since this pool is a module global that means
    every slice, preview and probe fails for the lifetime of the backend while
    ``/health`` keeps answering instantly and the client keeps reporting
    "backend ok". Observed exactly that way — a wedged backend whose only
    symptom was "[Errno 32] Broken pipe" in the status bar and a 2-D view that
    never loaded.

    So a broken pool is always replaced. Whether *this* call may be retried
    turns on one question — did its work ever start? — and there is a reliable
    signal for it, which "somebody else replaced the pool first" is not:

    * ``submit()`` **rejected** the task (``run_in_executor`` calls it
      synchronously): the pool was already broken, our work never ran, another
      request's task is what killed the worker. Safe to retry on the new pool.
    * the **future** failed while we awaited it: our task had been accepted, and
      nothing here can tell whether it was the one that killed the worker or an
      innocent bystander that was merely queued behind it. Resubmitting a killer
      would take the replacement pool down too, so this request fails — and the
      next one finds a healthy pool.
    """
    loop = _asyncio.get_running_loop()
    for attempt in (0, 1):
        pool = _POOL
        try:
            future = loop.run_in_executor(pool, fn, *args)
        except BrokenProcessPool:
            _replace_broken_pool(pool, fn)
            if attempt == 0:
                continue                # never ran → retry once on the fresh pool
            raise
        try:
            return await future
        except BrokenProcessPool:
            _replace_broken_pool(pool, fn)
            raise
    raise AssertionError("unreachable: the loop either returns or raises")


_DASK_CLIENT = None
_DASK_SCHEDULER = os.environ.get('VISIVO_DASK_SCHEDULER', '')
# Dask is now ON by default (auto). Modes: 'auto' → use a distributed scheduler
# when VISIVO_DASK_SCHEDULER is set, otherwise fall back to a local *threaded*
# dask.array scheduler for large out-of-core jobs; 'off' disables dask;
# 'local' forces local threaded dask; 'distributed' requires a scheduler.
_DASK_MODE = os.environ.get('VISIVO_DASK_MODE', 'auto').strip().lower()
# Minimum materialised-subset size before the local threaded dask path is worth
# its overhead. Small cubes stay on the fast in-process worker path.
_DASK_MIN_BYTES = int(os.environ.get('VISIVO_DASK_MIN_BYTES', str(512 * 1024 ** 2)))
# Orders the chunked dask.array path (_moment_map_dask) can compute.
_DASK_MOMENT_ORDERS = frozenset({0, 1, 2, 3, 4, 5, 6, 8, 10})
_DASK_AVAILABLE: "bool | None" = None
_VTK_AVAILABLE = False
try:
    import vtk as _vtk
    _VTK_AVAILABLE = True
except ImportError:
    pass
_auth = Depends(verify_token)

# ── Module-level constants used across routers ───────────────────────────────
# These were lost during the refactor that split main.py into routers; the
# routers' `from ..dependencies import *` only picks them up if they are
# defined here AND listed in __all__ below (Python star-imports skip names
# starting with "_" unless explicitly exported).

_FITS_SUFFIXES = {".fits", ".fit", ".fts"}

_COSMOLOGY_MODELS: dict[str, Any] = {}

_HIPS_CACHE_DIR = _Path(
    os.environ.get(
        "VISIVO_HIPS_CACHE",
        str(_Path.home() / ".cache" / "visivo" / "hips"),
    )
)
_HIPS_CACHE_DIR.mkdir(parents=True, exist_ok=True)
_HIPS_CACHE_MAX_BYTES: int = int(
    os.environ.get("VISIVO_HIPS_CACHE_MAX_BYTES", str(2 * 1024 * 1024 * 1024))
)
_HIPS_CACHE_TTL_SECONDS: int = int(
    os.environ.get("VISIVO_HIPS_CACHE_TTL_SECONDS", str(7 * 24 * 3600))
)
_HIPS_CACHE_CLEANUP_INTERVAL_SECONDS: int = int(
    os.environ.get("VISIVO_HIPS_CACHE_CLEANUP_INTERVAL", "60")
)
# Timestamp of the last cleanup run — throttles _maybe_cleanup_hips_cache.
_last_hips_cache_cleanup_ts: float = 0.0


def _iter_hips_cache_files():
    """Yield regular files under the HiPS cache dir, recursively.

    Skips directories and symlinks; tolerant of files vanishing mid-walk.
    """
    root = _HIPS_CACHE_DIR
    if not root.exists():
        return
    for path in root.rglob("*"):
        try:
            if path.is_file() and not path.is_symlink():
                yield path
        except OSError:
            continue


def _purge_expired_hips_cache(now: float | None = None) -> int:
    """Delete cache files older than the TTL. Returns the number removed.

    Tolerant of concurrent deletion (a file vanishing between listing and
    stat/unlink is simply skipped, not an error)."""
    if now is None:
        now = time.time()
    ttl = _HIPS_CACHE_TTL_SECONDS
    removed = 0
    for path in list(_iter_hips_cache_files()):
        try:
            if now - path.stat().st_mtime > ttl:
                path.unlink()
                removed += 1
        except FileNotFoundError:
            continue
        except OSError:
            continue
    return removed


def _enforce_hips_cache_size_limit() -> int:
    """Evict least-recently-used files until the cache is under the byte limit.

    LRU is approximated by mtime (refreshed on access via os.utime upstream).
    Returns the number of files removed."""
    entries: list[tuple[float, int, "_Path"]] = []
    total = 0
    for path in list(_iter_hips_cache_files()):
        try:
            st = path.stat()
        except (FileNotFoundError, OSError):
            continue
        entries.append((st.st_mtime, st.st_size, path))
        total += st.st_size

    limit = _HIPS_CACHE_MAX_BYTES
    if total <= limit:
        return 0

    entries.sort(key=lambda e: e[0])  # oldest mtime first (evict first)
    removed = 0
    for _mtime, size, path in entries:
        if total <= limit:
            break
        try:
            path.unlink()
            total -= size
            removed += 1
        except FileNotFoundError:
            total -= size
        except OSError:
            continue
    return removed


def _maybe_cleanup_hips_cache() -> None:
    """Run TTL purge + size enforcement, throttled to once per interval.

    Safe to call on every cache write — it is a cheap no-op between runs."""
    global _last_hips_cache_cleanup_ts
    now = time.time()
    if now - _last_hips_cache_cleanup_ts < _HIPS_CACHE_CLEANUP_INTERVAL_SECONDS:
        return
    _last_hips_cache_cleanup_ts = now
    _purge_expired_hips_cache(now=now)
    _enforce_hips_cache_size_limit()

# ── Workspace Exports directory ────────────────────────────────────────────────
# Persistent landing zone for FITS artefacts produced by VisIVO's "export"
# workers (sub-cube crops, moment-map FITS). Unlike tempdir outputs, files
# here survive across sessions and are browsable / re-openable from the
# client's Workspace Exports panel. Files are flat-namespaced; basename
# collisions are resolved by `make_workspace_path()` with a numeric suffix.
_EXPORTS_DIR = _Path(
    os.environ.get(
        "VISIVO_EXPORTS_DIR",
        str(_Path.home() / ".visivo" / "exports"),
    )
)
_EXPORTS_DIR.mkdir(parents=True, exist_ok=True)


def get_exports_dir() -> _Path:
    """Return the (created) workspace exports directory."""
    return _EXPORTS_DIR


# The stop files of the tasks (app/compute/abort.py) live in the workspace,
# which every worker process sees, in a hidden directory the listings skip.
TASKS.stop_dir_provider = lambda: get_exports_dir() / ".abort"

# Compressed FITS are decompressed into the workspace too (issue #57), hidden
# from the listings like the stop files; a dataset a session holds open is
# never evicted from that cache.
_compressed_fits.cache_dir_provider = lambda: get_exports_dir() / ".decompressed"
_compressed_fits.in_use_provider = REGISTRY.dataset_paths


def make_workspace_path(basename: str, reserve: bool = False) -> _Path:
    """Resolve a user-provided basename into a safe workspace path,
    auto-suffixing on collision (``cube.fits`` → ``cube_1.fits`` → …).

    With ``reserve=True`` the name is claimed atomically (an empty file is
    created), so two concurrent writers cannot be handed the same path. It is
    opt-in because a caller that decides not to write after all — a catalogue
    search that returns no rows — would otherwise leave a phantom artefact in
    the workspace listing. Callers that reserve are responsible for removing
    the placeholder if they fail.

    The basename is sanitised: any directory separators are stripped so
    callers cannot break out of the workspace; an empty / dot-only name
    falls back to ``export.fits``.
    """
    raw = (basename or "").strip()
    # Collapse path traversal: take only the final component, strip leading
    # dots (no hidden files), and refuse the empty string.
    safe = _Path(raw).name.lstrip(".")
    if not safe:
        safe = "export.fits"
    # If no extension, default to .fits (the only artefact type for now).
    if "." not in safe:
        safe = safe + ".fits"
    def _usable(path: _Path) -> bool:
        """Free, and still inside the workspace once symlinks are followed.

        ``exists()`` is False for a DANGLING symlink, so a link left in the
        exports directory pointing at a path outside it would be handed back as
        "free" and the writer would then create the target through it. Nobody
        reaches this without write access to the exports directory, but the
        check is one line and the failure is silent.
        """
        if path.exists() or path.is_symlink():
            return False
        try:
            resolved = path.resolve()
        except OSError:
            return False
        root = _EXPORTS_DIR.resolve()
        return resolved == root / resolved.name and root in resolved.parents

    def _reserve(path: _Path) -> bool:
        """Claim the name, atomically when asked to.

        Checking that a name is free and then returning it is a race: two
        exports started together both see it free, both are handed the same
        path, and the second one to finish overwrites the first — with both
        registered dataset ids pointing at one file. O_EXCL makes the check and
        the claim one operation.
        """
        if not _usable(path):
            return False
        if not reserve:
            return True
        try:
            fd = os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o644)
        except OSError:
            return False
        os.close(fd)
        return True

    candidate = _EXPORTS_DIR / safe
    if _reserve(candidate):
        return candidate
    stem = candidate.stem
    suffix = candidate.suffix
    for n in range(1, 10000):
        alt = _EXPORTS_DIR / f"{stem}_{n}{suffix}"
        if _reserve(alt):
            return alt
    # Pathological: 10k+ collisions on the same basename. Caller likely has a
    # bug; fail loud rather than overwrite.
    raise RuntimeError(
        f"Too many basename collisions for '{safe}' in {_EXPORTS_DIR}"
    )


def make_numbered_workspace_path(stem: str, family: str, variant: str,
                                 reserve: bool = False) -> _Path:
    """``<stem>_<family>_<variant>_<n>.fits`` in the workspace, ``n`` the first
    number from 1 that no file of the family has yet, whatever its variant: the
    results derived from one cube (``WALLABY_baseline_poly1_1.fits``,
    ``WALLABY_baseline_median_2.fits``) are numbered in one series, so a number
    names one of them. ``reserve`` as in make_workspace_path."""
    import glob as _glob  # noqa: PLC0415

    safe_stem = _Path(stem or "cube").name.lstrip(".") or "cube"
    taken = set()
    for f in _EXPORTS_DIR.glob(f"{_glob.escape(safe_stem)}_{family}_*_*.fits"):
        tail = f.stem.rsplit("_", 1)[-1]
        if tail.isdigit():
            taken.add(int(tail))
    n = 1
    while n in taken:
        n += 1
    return make_workspace_path(f"{safe_stem}_{family}_{variant}_{n}.fits", reserve=reserve)


def sweep_partial_exports(max_age_s: float = 3600.0) -> int:
    """Remove the files a run left in ``<exports>/.partial`` (a result written
    there and renamed into place) that are older than ``max_age_s``: what is
    left when a worker was killed or its request abandoned. Returns how many.
    Run at start-up, when nothing of this process is writing."""
    import time as _time  # noqa: PLC0415

    folder = _EXPORTS_DIR / ".partial"
    removed = 0
    if not folder.is_dir():
        return removed
    cutoff = _time.time() - max_age_s
    for f in folder.iterdir():
        try:
            if f.is_file() and f.stat().st_mtime < cutoff:
                f.unlink()
                removed += 1
        except OSError:
            continue
    return removed


def resolve_workspace_path(filename: str) -> _Path:
    """Resolve a workspace-relative filename to its absolute path,
    refusing any input that tries to escape ``_EXPORTS_DIR``.

    Raises ``ValueError`` on traversal attempts; the file does NOT need
    to exist (callers can use the returned path to check existence or
    construct new files).
    """
    raw = (filename or "").strip()
    if not raw:
        raise ValueError("Empty filename.")
    safe = _Path(raw).name
    if safe != raw or safe in (".", ".."):
        raise ValueError(f"Invalid workspace filename: {filename!r}")
    return _EXPORTS_DIR / safe


_HEALPY_AVAILABLE = False
try:
    import healpy as _hp  # type: ignore
    _HEALPY_AVAILABLE = True
except ImportError:
    logger.warning(
        "[startup] healpy not installed – /v1/hips/*/query_tiles will be unavailable."
    )

_RA_CANDIDATES = ["ra", "RA", "Ra", "RAJ2000", "ra_deg", "RAdeg", "ALPHA_J2000"]
_DEC_CANDIDATES = ["dec", "Dec", "DEC", "DEJ2000", "dec_deg", "DECdeg", "DELTA_J2000"]

# Star-import allow-list: Python's `from x import *` skips underscore-prefixed
# names unless they appear in __all__. Routers rely on this module's helpers
# (e.g. _normalize_path, _is_fits) being available, so list them explicitly.
__all__ = [
    "logger",
    "_WORKERS", "_POOL", "pool_health", "shutdown_pool", "_DASK_CLIENT", "_DASK_SCHEDULER", "_VTK_AVAILABLE",
    "_auth",
    "_FITS_SUFFIXES",
    "_COSMOLOGY_MODELS",
    "_HIPS_CACHE_DIR", "_HIPS_CACHE_MAX_BYTES", "_HIPS_CACHE_TTL_SECONDS",
    "_HIPS_CACHE_CLEANUP_INTERVAL_SECONDS", "_last_hips_cache_cleanup_ts",
    "_iter_hips_cache_files", "_purge_expired_hips_cache",
    "_enforce_hips_cache_size_limit", "_maybe_cleanup_hips_cache",
    "_EXPORTS_DIR", "get_exports_dir", "make_workspace_path",
    "resolve_workspace_path",
    "_HEALPY_AVAILABLE",
    "_RA_CANDIDATES", "_DEC_CANDIDATES",
    "_default_worker_count", "_pool_initializer", "_error",
    "_apply_tabular_query", "_number_mask", "_number_isin", "sample_step", "_random_sample_rows",
    "data_roots", "hide_hidden_entries", "_normalize_path", "_parse_vbt_header", "_is_fits", "_has_fits_name",
    "_is_supported_dataset",
    "_normalize_catalogue_field", "_catalogue_field_type",
    "_catalogue_metadata_from_dataframe", "_catalogue_csv_metadata",
    "_catalogue_load_dataframe", "_catalogue_metadata", "_vbt_points_metadata",
    "_within_data_roots",
    "_get_dask_client", "_run", "_run_io", "_run_interactive", "_run_with_limit",
    "acquire_task_slot", "task_slot_busy_error",
    "_run_heavy", "_run_heavy_with_limit",
    "_moment_product_payload", "_moment_fits_export", "_pv_product_payload",
    "_require_dataset", "_require_cube_path", "_fits_metadata", "record_history",
    "assert_safe_fetch_url",
    "_progress_ticker",
    "_load_cosmology_models",
    "_hips_fetch_sync", "_hips_fetch", "_parse_hips_properties",
    "_load_hips_registry_sync", "_parse_hips_registry", "_HIPS_SKY_FRAMES",
    "_best_tile_formats", "_tile_url", "_allsky_url",
    "_tile_cache_path", "_allsky_cache_path", "_get_tiles_for_fov",
    "_resolve_target_sync", "_load_overlay_csv", "_catalogue_overlay_sync",
]

def _default_worker_count() -> int:
    """
    Keep the backend conservative by default.

    On shared HPC/login nodes an unbounded cpu_count()-sized pool is too aggressive for
    data-heavy FITS workloads. Users can still override via VISIVO_WORKERS.
    """
    return max(1, min(os.cpu_count() or 4, 4))


def _pool_initializer(*_legacy_args) -> None:  # pragma: no cover
    """Backward-compat shim.

    The real worker initializer is :func:`_worker_init` defined above the
    ``_POOL`` construction in this module. This stub is retained because the
    star-import allow-list (``__all__``) exports the name; renaming it would
    silently drop references in routers that ``from ..dependencies import *``.
    Calling it directly is a no-op.
    """
    return None


def _error(detail: str, status_code: int = 400, error: str = "BadRequest") -> JSONResponse:
    return JSONResponse(
        status_code=status_code,
        content=ErrorDetail(error=error, detail=detail).model_dump(),
    )


def _apply_tabular_query(
    df: "pd.DataFrame",
    filters: list[TabularFilter],
    sort: TabularSortSpec | None,
    limit: int,
    offset: int,
    even_sample: bool = False,
    phase: int = 0,
    random_sample: bool = False,
    periods: dict[str, float] | None = None,
) -> tuple["pd.DataFrame", int]:
    """Apply filters, sort, and limit/offset to a DataFrame.

    Box and sphere selections make one boolean mask over the rows (no copy of
    the frame, which a VBT read in place cannot index anyway when it is
    big-endian), handed to the numeric page with the scalar filters. They
    wrap round a periodic box: the period a selection states, else
    ``periods`` (column -> length, the dataset's own) (app/periodic.py).

    ``even_sample``: when more rows match than ``limit``, one in every
    ``sample_step(total, limit)`` of them, from the ``phase``-th, instead of a
    page (``offset`` then does not apply). A simulation's table is stored by
    region of space, so its first rows are a few blocks of it; an even sample
    covers it all, and the next phases fill it in.

    ``random_sample`` uses reproducible random picks in contiguous row strata
    spanning all matches. Successive phases visit each stratum without replacement;
    only page-sized index arrays are allocated, even for very large tables.
    It takes precedence over the legacy fixed-stride ``even_sample``.

    Returns ``(result_df, total_rows_before_pagination)``.
    Raises ``ValueError`` for unknown fields or operators.
    """
    _NUMERIC_OPS = {"=", "!=", ">", ">=", "<", "<="}
    scalar_filters, spatial = [], None
    for f in filters:
        if f.box is None and f.sphere is None:
            scalar_filters.append(f)
            continue
        inside = _spatial_mask(df, f, periods)
        inside = inside if f.op == "inside" else ~inside
        spatial = inside if spatial is None else (spatial & inside)
    filters = scalar_filters
    # Numeric filters and no sort (a VBT of points read in place, issue #83):
    # one boolean mask, then only the page's rows are taken. Filtering the
    # frame instead copied every matching row of every column per request —
    # gigabytes on a table of a hundred million rows.
    page = _numeric_filter_page(df, filters, sort, limit, offset, _NUMERIC_OPS,
                                even_sample=even_sample, phase=phase,
                                random_sample=random_sample, mask=spatial)
    if page is not None:
        return page
    if spatial is not None:
        # Text filters or a sort: the general path, on the rows the spatial
        # selection kept (taken byte-order safely, their index kept).
        df = _take_rows(df, np.flatnonzero(spatial))
    for f in filters:
        if f.field not in df.columns:
            raise ValueError(f"Unknown field: {f.field!r}")
        col = df[f.field]
        is_numeric = pd.api.types.is_numeric_dtype(col)
        if f.op in _NUMERIC_OPS:
            if is_numeric:
                try:
                    keep = _number_mask(col, f.op, f.value)
                except ValueError:
                    raise ValueError(
                        f"Cannot convert {f.value!r} to number for field {f.field!r}"
                    )
                df = df[keep]
            else:
                s = col.astype(str)
                if f.op == "=":
                    df = df[s == f.value]
                elif f.op == "!=":
                    df = df[s != f.value]
                elif f.op == ">":
                    df = df[s > f.value]
                elif f.op == ">=":
                    df = df[s >= f.value]
                elif f.op == "<":
                    df = df[s < f.value]
                elif f.op == "<=":
                    df = df[s <= f.value]
        elif f.op == "contains":
            df = df[col.astype(str).str.contains(f.value, case=False, na=False)]
        elif f.op == "in":
            raw_vals = [v.strip() for v in f.value.split(",")]
            if is_numeric:
                try:
                    df = df[_number_isin(col, raw_vals)]
                except ValueError:
                    df = df[col.astype(str).isin(raw_vals)]
            else:
                df = df[col.astype(str).isin(raw_vals)]
        else:
            raise ValueError(f"Unknown filter operator: {f.op!r}")

    if sort and sort.field in df.columns:
        df = df.sort_values(
            by=sort.field, ascending=(sort.direction.lower() != "desc"), na_position="last"
        )

    total = len(df)
    if random_sample and sample_step(total, limit) > 1:
        return _take_rows(df, _random_sample_rows(total, limit, phase)), total
    step = sample_step(total, limit) if even_sample else 1
    if step > 1:
        return df.iloc[phase::step].iloc[:limit], total
    if offset:
        df = df.iloc[offset:]
    if limit > 0:
        df = df.iloc[:limit]
    return df, total


def sample_step(total: int, limit: int) -> int:
    """One row in how many makes an even sample of ``limit`` of ``total``."""
    return max(1, -(-total // limit)) if limit > 0 and total > limit else 1


def _random_sample_rows(total: int, limit: int, phase: int) -> np.ndarray:
    """Randomized stratified pages, stable and disjoint for unchanged queries.

    Divide the matching row positions into ``limit`` almost-equal strata. A
    fixed local RNG chooses the first position within each; later phases cycle
    through its remaining positions. Unlike a prefix or a fixed stride this
    covers the entire input without locking onto periodic file ordering.
    Memory is O(limit), independent of the number of rows/columns in the table.
    These are row-order strata, not spatial bins or a density equalization.
    """
    if phase < 0:
        raise ValueError("phase must not be negative")
    if phase >= sample_step(total, limit):
        return np.empty(0, dtype=np.int64)
    bounds = np.arange(limit + 1, dtype=np.int64) * total // limit
    widths = np.diff(bounds)
    offsets = np.random.default_rng(166).integers(widths)
    active = phase < widths
    return bounds[:-1][active] + (offsets[active] + phase) % widths[active]


def _spatial_mask(df, f, periods=None) -> np.ndarray:
    """The rows of ``df`` inside the box or sphere of filter ``f`` (before
    its inside/outside operator), one coordinate column at a time."""
    from .periodic import box_inside, selection_period, separation  # noqa: PLC0415
    spatial = f.box if f.box is not None else f.sphere
    fields = list(spatial.fields)
    if len(fields) != 3:
        raise ValueError("A spatial selection needs exactly three coordinate fields.")
    missing = next((field for field in fields if field not in df.columns), None)
    if missing is not None:
        raise ValueError(f"Unknown field: {missing!r}")
    if f.op not in ("inside", "outside"):
        raise ValueError("A spatial selection operator is 'inside' or 'outside'.")
    if f.box is not None:
        if len(f.box.min) != 3 or len(f.box.max) != 3 \
                or any(not np.isfinite(a) or not np.isfinite(b) or a >= b
                       for a, b in zip(f.box.min, f.box.max)):
            raise ValueError("Every box minimum must be finite and below its maximum.")
        inside = np.ones(len(df), dtype=bool)
        for field, lo, hi in zip(fields, f.box.min, f.box.max):
            inside &= box_inside(df[field].to_numpy(copy=False), lo, hi,
                                 selection_period(f.box.period, field, periods))
        return inside
    if len(f.sphere.center) != 3 \
            or any(not np.isfinite(v) for v in f.sphere.center) \
            or not np.isfinite(f.sphere.radius) or f.sphere.radius <= 0:
        raise ValueError("A sphere needs a finite centre and positive radius.")
    distance2 = np.zeros(len(df), dtype=np.float64)
    for field, origin in zip(fields, f.sphere.center):
        delta = separation(df[field].to_numpy(copy=False), origin,
                           selection_period(f.sphere.period, field, periods))
        distance2 += delta * delta
    return distance2 <= f.sphere.radius * f.sphere.radius


def _take_rows(df, rows):
    """``df.iloc[rows]`` for a VBT table too: pandas cannot index a column
    read big-endian from its file, so such a column is indexed with NumPy and
    turned to this machine's byte order."""
    if all(getattr(t, "byteorder", "=") in ("=", "|") for t in df.dtypes):
        return df.iloc[rows]
    index = df.index[rows]
    columns = {}
    for name in df.columns:
        col = df[name]
        if getattr(col.dtype, "byteorder", "=") in ("=", "|"):
            columns[name] = col.iloc[rows]
        else:
            columns[name] = pd.Series(col.to_numpy(copy=False)[rows].astype(
                col.dtype.newbyteorder("=")), index=index)
    return pd.DataFrame(columns, index=index)


def _whole_number(text):
    """The integer a filter value states, or None when it is not a whole number
    ('2.0' and '1e3' are; 'nan', 'inf' and '2.5' are not)."""
    text = str(text).strip()
    try:
        return int(text)
    except ValueError:
        pass
    # Exact, not through a float: '9007199254740993.0' is that integer, and
    # '9007199254740992.5' is not a whole number at all.
    from decimal import Decimal, InvalidOperation  # noqa: PLC0415
    try:
        value = Decimal(text)
    except InvalidOperation:
        raise ValueError(f"not a number: {text!r}") from None
    if value.is_finite() and value == value.to_integral_value():
        return int(value)
    return None


def _is_integer_column(col) -> bool:
    return isinstance(col.dtype, np.dtype) and np.issubdtype(col.dtype, np.integer)


_COMPARE = {"=": operator.eq, "!=": operator.ne, ">": operator.gt, ">=": operator.ge,
            "<": operator.lt, "<=": operator.le}


def _number_mask(col, op, text):
    """Rows of ``col`` (a Series or array) for which ``col <op> text`` holds.
    An integer column is compared with integers, never through a float64: past
    2**53 the IDs of a large run merge there, and a most-bound-particle lookup
    returns another object's row. A whole number outside the column's range is
    decided by its side of the range (it equals nothing, and is above or below
    every value), so no rounding can make it match. Raises ValueError for a
    value that is not a number."""
    if _is_integer_column(col):
        whole = _whole_number(text)
        if whole is not None:
            info = np.iinfo(col.dtype)
            arr = np.asarray(col)
            if info.min <= whole <= info.max:
                return _COMPARE[op](arr, col.dtype.type(whole))
            above = whole > info.max   # the value is beyond every value of the column
            # column <op> value, where the value is above (below) all of them.
            result = {"=": False, "!=": True, ">": not above, ">=": not above,
                      "<": above, "<=": above}[op]
            return np.full(arr.shape, result, dtype=bool)
        # A finite value between two integers: no row equals it, and the
        # order is the integer next to it, so no float rounds it onto an ID.
        from decimal import Decimal, InvalidOperation  # noqa: PLC0415
        import math  # noqa: PLC0415
        try:
            exact = Decimal(str(text).strip())
        except InvalidOperation:
            raise ValueError(f"not a number: {text!r}") from None
        if exact.is_finite():
            arr = np.asarray(col)
            if op in ("=", "!="):
                return np.full(arr.shape, op == "!=", dtype=bool)
            bound = math.floor(exact) if op in ("<", "<=") else math.ceil(exact)
            # col < 2.5 is col <= 2, col > 2.5 is col >= 3 (and the same for <=, >=).
            return _number_mask(col, "<=" if op in ("<", "<=") else ">=", str(bound))
    return _COMPARE[op](col, float(text))


def _number_isin(col, texts):
    """Rows of ``col`` equal to one of the numbers in ``texts``. An integer
    column keeps the values it can hold, as integers of its own dtype (a mixed
    list would otherwise make NumPy compare everything as float64); a value no
    entry could equal (negative for an unsigned column, out of range, not whole)
    is dropped. Raises ValueError when a value is not a number."""
    if _is_integer_column(col):
        info = np.iinfo(col.dtype)
        kept = []
        for text in texts:
            whole = _whole_number(text)
            if whole is not None and info.min <= whole <= info.max:
                kept.append(whole)
        return np.isin(np.asarray(col), np.array(kept, dtype=col.dtype))
    return col.isin([float(t) for t in texts]) if hasattr(col, "isin") else \
        np.isin(col, [float(t) for t in texts])


def _numeric_filter_page(df, filters, sort, limit, offset, numeric_ops, *,
                         even_sample: bool = False, phase: int = 0,
                         random_sample: bool = False, mask: np.ndarray | None = None):
    """``(page, total)`` when every filter compares a numeric column with a
    number and nothing is sorted; None otherwise (the general path).
    ``mask``: rows already selected (a spatial selection), or None."""
    if sort and sort.field in df.columns:
        return None
    for f in filters:
        if f.field not in df.columns or f.op not in numeric_ops:
            return None
        col = df[f.field]
        if not pd.api.types.is_numeric_dtype(col):
            return None
        try:
            cut = _number_mask(col.to_numpy(copy=False), f.op, f.value)
        except ValueError:
            return None   # the general path says why
        mask = cut if mask is None else (mask & cut)
    if mask is None:
        total = len(df)
        if random_sample and sample_step(total, limit) > 1:
            return _take_rows(df, _random_sample_rows(total, limit, phase)), total
        step = sample_step(total, limit) if even_sample else 1
        if step > 1:
            return df.iloc[phase::step].iloc[:limit], total
        stop = total if limit <= 0 else min(total, offset + limit)
        return df.iloc[offset:stop], total
    rows = np.flatnonzero(mask)
    total = int(rows.size)
    if random_sample and sample_step(total, limit) > 1:
        return _take_rows(df, rows[_random_sample_rows(total, limit, phase)]), total
    step = sample_step(total, limit) if even_sample else 1
    if step > 1:
        return _take_rows(df, rows[phase::step][:limit]), total
    rows = rows[offset:] if limit <= 0 else rows[offset:offset + limit]
    return _take_rows(df, rows), total


def data_roots() -> list[Path] | None:
    """Directories the path-based endpoints may touch.

    Three outcomes, and the distinction between the last two matters:

    * a non-empty list — confined to exactly those roots. Set
      ``VISIVO_DATA_ROOTS`` (os.pathsep-separated) and this holds in both modes.
    * ``[]`` — unconfined. Only when a single token is accepted: the backend then
      acts on behalf of the one person running it, and browsing their own
      filesystem is the point of a remote backend.
    * ``None`` — DENY. Multi-user mode with no roots configured. Failing closed
      is deliberate: the tokens belong to different people, and a default of, say,
      the service account's home would silently share whatever happens to live
      there. The operator must state what is shareable.

    Re-read per call so a deployment can change it without a restart, matching
    ``accepted_tokens()``.
    """
    raw = os.environ.get("VISIVO_DATA_ROOTS", "").strip()
    roots = [Path(part).expanduser().resolve()
             for part in raw.split(os.pathsep) if part.strip()]
    if roots:
        return roots
    return None if multi_user_mode() else []


def hide_hidden_entries() -> bool:
    """True when dot-entries must be invisible: they hold credentials
    (``~/.visivo_token``, ``~/.ssh``) and are never scientific data."""
    return multi_user_mode()


def _normalize_path(raw: str) -> Path:
    """Resolve a client-supplied path, confined to :func:`data_roots`.

    Raises ``PermissionError`` for anything outside them. Callers wrap this in
    the ``valid=False`` envelope, which keeps the refusal non-enumerable: a
    denied path and a missing one look the same to the client.
    """
    roots = data_roots()
    if roots is None:
        raise PermissionError(
            "Path-based access is disabled: a shared backend (VISIVO_TOKENS) must "
            "declare VISIVO_DATA_ROOTS before any filesystem path is served.")
    # Resolved like the roots, so a home that is a symlink into a root matches.
    path = Path.home().resolve() if not raw else Path(raw).expanduser().resolve()
    if roots and not raw and not any(path == root or root in path.parents for root in roots):
        # No path asked (a browser opening): the home when it is allowed, else
        # the first root, the data root (the launcher lists it before the
        # workspace). A home outside the roots used to be refused as "not
        # found", so the browser opened on an error.
        path = roots[0]
    if roots and not any(path == root or root in path.parents for root in roots):
        raise PermissionError("Path is outside the backend's allowed data roots.")
    if hide_hidden_entries() and any(
            part.startswith(".") and part not in (".", "..") for part in path.parts):
        raise PermissionError("Hidden paths are not accessible.")
    return path


def _within_data_roots(path: str) -> bool:
    """Whether :func:`_normalize_path` accepts ``path`` (a symbolic link is
    judged by where it resolves): for the files a dataset reads beyond the
    one asked for, such as the other files of a multi-file snapshot."""
    try:
        _normalize_path(str(path))
    except (PermissionError, OSError, ValueError):
        return False
    return True


# The parser lives with the volume reader (app/volume_source.py), which the
# render and pyramid processes import without the rest of this module.
from .volume_source import parse_vbt_header as _parse_vbt_header  # noqa: E402


def _has_fits_name(path: Path) -> bool:
    """A FITS name, compressed ones included (``.fits.gz``, ``.fz``; #57)."""
    return (path.suffix.lower() in _FITS_SUFFIXES
            or _compressed_fits.has_compressed_name(path))


#: Suffixes of files the backend opens as something other than FITS (or never
#: opens): a file called this is not read to see whether it is FITS.
_NOT_FITS_SUFFIXES = frozenset({
    ".h5", ".hdf5", ".hdf", ".he5", ".bfdata", ".csv", ".tsv", ".txt", ".vot", ".votable",
    ".xml", ".tbl", ".speck", ".bin", ".head", ".flt", ".dbl", ".out", ".json", ".log",
    ".md", ".py", ".sh", ".png", ".jpg", ".jpeg", ".tif", ".tiff", ".pdf", ".zip", ".tar",
    ".tgz", ".xz", ".bz2", ".7z", ".npy", ".npz", ".nc", ".root", ".parquet", ".mp4", ".so",
    ".o", ".pyc",
})
_FITS_BLOCK = 2880


def _fits_card_is_primary(card: bytes) -> bool:
    """Whether 80 bytes are a primary header's first card: ``SIMPLE  = T``."""
    return card[:9] == b"SIMPLE  =" and card[9:80].split(b"/", 1)[0].strip() == b"T"


@functools.lru_cache(maxsize=4096)
def _sniff_fits(path: str, mtime_ns: int, size: int) -> bool:
    """Whether the file starts like a FITS file, plain or gzip-compressed.
    Reads at most the first 80 bytes (of the decompressed stream, for gzip).
    Keyed by mtime and size so a rewritten file is read again. A read that
    fails raises, and lru_cache does not keep an exception: a file that could
    not be read a moment ago is read again."""
    import gzip  # noqa: PLC0415
    with open(path, "rb") as handle:
        head = handle.read(80)
    if head[:2] == _compressed_fits.GZIP_MAGIC:
        # A small gzipped image is far below one FITS block on disk.
        with gzip.open(path, "rb") as stream:
            head = stream.read(80)
    elif size < _FITS_BLOCK:
        return False   # a plain FITS file is whole blocks
    return _fits_card_is_primary(head)


def _is_fits_by_content(path: Path) -> bool:
    """A FITS file under a name that does not say so (the ATCA images
    ``AGN_SHORES_I``, issue #501): a regular file, with no suffix or one not
    known to be something else, whose first card is ``SIMPLE  = T``. The name
    is judged first by the callers; this is the cheap fallback, one bounded
    read, symbolic links followed (``stat`` and ``open`` do)."""
    import zlib  # noqa: PLC0415
    if path.suffix.lower() in _NOT_FITS_SUFFIXES:
        return False
    try:
        st = path.stat()
        if not stat_module.S_ISREG(st.st_mode) or st.st_size < 20:
            return False
        return _sniff_fits(str(path), st.st_mtime_ns, st.st_size)
    except (OSError, EOFError, zlib.error):
        return False


def _is_fits(path: Path) -> bool:
    """A FITS file, by its name first, else by its first card."""
    return path.is_file() and (_has_fits_name(path) or _is_fits_by_content(path))


def _is_supported_dataset(path: Path) -> bool:
    """Accept FITS (compressed too, whatever its name) and HDF5 beamformed /
    dynamic-spectrum files."""
    from .hdf5_dynspec import is_hdf5_path  # noqa: PLC0415 (lazy h5py import)
    if path.is_dir():
        # A CASA image or MIRIAD dataset (issue #495): converted to FITS when opened.
        return _compressed_fits.compression_of(path) in ("casa", "miriad")
    return path.is_file() and (_is_fits(path) or is_hdf5_path(path))


def _normalize_catalogue_field(raw: str) -> str:
    return "".join(ch.upper() for ch in raw if ch.isalnum())


def _catalogue_field_type(dtype: Any) -> str:
    if pd.api.types.is_bool_dtype(dtype):
        return "bool"
    if pd.api.types.is_integer_dtype(dtype):
        return "int"
    if pd.api.types.is_float_dtype(dtype):
        return "float"
    return "string"


def _catalogue_metadata_from_dataframe(frame: pd.DataFrame, fmt: str) -> dict[str, Any]:
    fields: list[dict[str, str]] = []
    normalized_to_actual: dict[str, str] = {}
    for column in frame.columns:
        name = str(column)
        normalized_to_actual[_normalize_catalogue_field(name)] = name
        fields.append({"name": name, "type": _catalogue_field_type(frame[column].dtype)})

    def _first(aliases: tuple[str, ...]) -> str:
        for a in aliases:
            if a in normalized_to_actual:
                return normalized_to_actual[a]
        return ""

    ra_field = _first(("RA", "RADEG", "RAJ2000", "RAJ2000OBS", "ALPHA", "RAICRS"))
    dec_field = _first(("DEC", "DE", "DECDEG", "DEJ2000", "DECJ2000", "DELTA", "DECICRS"))
    # Cartesian (3-D) catalogues — e.g. Partiview .speck or supergalactic XYZ
    # reconstructions — carry positions directly instead of RA/DEC.
    x_field = _first(("X", "SGX", "XMPC", "POSX", "PX"))
    y_field = _first(("Y", "SGY", "YMPC", "POSY", "PY"))
    z_field = _first(("Z", "SGZ", "ZMPC", "POSZ", "PZ"))

    # Galactic catalogues carry l/b instead. Every VLKB table is one of these —
    # compact sources (glon/glat), the band-merged view (glonft/glatft), bubbles
    # (glon_cen/glat_cen) — and refusing them meant a query could be run, saved,
    # and then not opened, which is where the chain used to end.
    glon_field = _first(("GLON", "GLONFT", "GLONCEN", "L", "LII", "LONGITUDE", "GLONDEG"))
    glat_field = _first(("GLAT", "GLATFT", "GLATCEN", "B", "BII", "LATITUDE", "GLATDEG"))

    if ra_field and dec_field:
        system = "sky"
    elif glon_field and glat_field:
        system = "galactic"
    elif x_field and y_field and z_field:
        system = "cartesian"
    else:
        raise ValueError(
            "Catalogue requires RA/DEC, Galactic l/b, or X/Y/Z columns.")

    return {
        "kind": "catalogue",
        "format": fmt,
        "num_rows": int(len(frame.index)),
        "fields": fields,
        "coordinate_fields": {
            "ra": ra_field, "dec": dec_field,
            # A galactic catalogue reports its own columns here: the viewer is
            # told the FRAME rather than handed l/b relabelled as RA/Dec, which
            # would put every source in the wrong place by up to 90 degrees.
            "glon": glon_field, "glat": glat_field,
            "x": x_field, "y": y_field, "z": z_field,
            "system": system,
        },
        # What was done to the table on the way in, for the user to read.
        "notes": [str(n) for n in frame.attrs.get("notes", [])],
    }


#: The word an archive writes where a text cell has no value (the VLKB's).
_NO_VALUE_WORDS = frozenset({"missing"})
#: The number it writes where a numeric cell has none.
_NO_VALUE_NUMBER = -9999


def _mask_no_value(frame: pd.DataFrame) -> pd.DataFrame:
    """The archive's "no value" markers as NaN (issue #857), so that a range, a
    colour scale or a statistic never takes them for measurements.

    * the word ``missing`` in any column; a column of numbers and that word is
      a numeric column, not text;
    * ``-9999`` in a numeric column, except in a POSITION column (RA/Dec, l/b,
      X/Y/Z): there it is a coordinate like any other, and a row is not
      dropped for sitting at -9999 Mpc.

    The desktop applies the same rule to what it reads (Catalogue3DParser.h).
    """
    for name in frame.columns:
        column = frame[name]
        if not (column.dtype == object or pd.api.types.is_string_dtype(column)):
            continue
        text = column.astype("string").str.strip()
        gone = text.str.lower().isin(_NO_VALUE_WORDS).fillna(False).astype(bool)
        if not gone.any():
            continue
        kept = text.where(~gone)
        numeric = pd.to_numeric(kept, errors="coerce")
        if int(numeric.notna().sum()) == int(kept.notna().sum()):
            frame[name] = numeric.astype(float)   # numbers and "missing" only
        else:
            frame[name] = column.where(~gone)
    try:
        coords = _catalogue_metadata_from_dataframe(frame, "csv")["coordinate_fields"]
    except ValueError:
        coords = {}   # no recognised position columns: every column is a value
    positions = {coords.get(k) for k in ("ra", "dec", "glon", "glat", "x", "y", "z")} - {"", None}
    for name in frame.columns:
        column = frame[name]
        if name in positions or pd.api.types.is_bool_dtype(column) \
                or not pd.api.types.is_numeric_dtype(column):
            continue
        marked = column == _NO_VALUE_NUMBER
        if marked.any():
            frame[name] = column.astype(float).where(~marked)
    return frame


#: The column that names a source in the VLKB's band-merged view, which lists a
#: source once per band detection. Only that table is merged: in any other catalogue
#: a repeated name can be a separate measurement (epochs, lines, components).
_SOURCE_KEY_COLUMNS = ("DESIGNATIONFT",)


def _sky_position_pairs(frame: pd.DataFrame) -> list[tuple[str, str]]:
    """The (longitude, latitude) column pairs of ``frame``: RA/Dec and l/b."""
    try:
        coords = _catalogue_metadata_from_dataframe(frame, "csv")["coordinate_fields"]
    except ValueError:
        return []   # no recognised position columns
    pairs = [(coords.get("ra"), coords.get("dec")), (coords.get("glon"), coords.get("glat"))]
    return [(a, b) for a, b in pairs
            if a and b and a in frame.columns and b in frame.columns
            and pd.api.types.is_numeric_dtype(frame[a]) and pd.api.types.is_numeric_dtype(frame[b])]


def _sentinel_positions_as_missing(rows: pd.DataFrame) -> pd.DataFrame:
    """``rows`` with a sky position that holds the archive's -9999 marker in either
    coordinate as NaN in both, so that a merge takes a source's first VALID pair
    (never longitude from one row and latitude from another). ``_mask_no_value``
    leaves positions alone, because a row must not be dropped for its position;
    here the marker only has to lose against a real coordinate."""
    rows = rows.copy()
    for lon, lat in _sky_position_pairs(rows):
        bad = (rows[lon] == _NO_VALUE_NUMBER) | (rows[lat] == _NO_VALUE_NUMBER)
        if bad.any():
            rows[lon] = rows[lon].astype(float).where(~bad)
            rows[lat] = rows[lat].astype(float).where(~bad)
    return rows


def _one_row_per_source(frame: pd.DataFrame) -> pd.DataFrame:
    """Merge the rows that carry the same source designation into one (issue #864).

    A source that repeats keeps the first value present in each column, so a
    band that only the second row lists is not lost, and the first row's order
    decides where the source sits. A sky position keeps the first valid pair:
    a -9999 marker in the first row does not hide the position a later row has
    (issue #922); a source with no valid pair keeps the marker. Rows with no designation are never merged:
    two unnamed rows are not known to be one source. The merge is noted in
    ``frame.attrs["notes"]``, which the open answer carries to the user.
    """
    key = next((str(c) for c in frame.columns
                if _normalize_catalogue_field(str(c)) in _SOURCE_KEY_COLUMNS), None)
    if key is None:
        return frame
    names = frame[key].astype("string").str.strip()
    named = names.notna() & (names != "")
    repeated = named & names.duplicated(keep=False)
    if not repeated.any():
        return frame
    order = pd.Series(np.arange(len(frame)), index=frame.index)
    rows = _sentinel_positions_as_missing(frame[repeated])
    grouped = rows.groupby(names[repeated], sort=False)
    merged = grouped.first()
    for lon, lat in _sky_position_pairs(frame):
        # No valid pair in any row of the source: what the archive wrote stays.
        for column in (lon, lat):
            if column in merged.columns:
                first_row = frame[repeated][column].groupby(names[repeated], sort=False).first()
                merged[column] = merged[column].where(merged[column].notna(), first_row)
    # A column whose rows of one source disagree (two different non-null values)
    # keeps the first, and that is said: the band columns never disagree, a position
    # or a distance can.
    conflicts = [str(c) for c, differs in (grouped.nunique(dropna=True) > 1).any().items()
                 if differs and c != key]
    merged.index = order[repeated].groupby(names[repeated], sort=False).min().to_numpy()
    rest = frame[~repeated]
    rest.index = order[~repeated].to_numpy()
    out = pd.concat([rest, merged]).sort_index().reset_index(drop=True)
    out = out[list(frame.columns)]
    out.attrs.update(frame.attrs)
    out.attrs.setdefault("notes", []).append(
        f"{int(repeated.sum())} rows repeat {len(merged)} sources ({key}): they are "
        f"merged into one row per source, each column keeping its first value present."
        + (f" {len(conflicts)} column{'s' if len(conflicts) > 1 else ''} had different values "
           f"in the merged rows (the first was kept): {', '.join(conflicts[:5])}"
           f"{', ...' if len(conflicts) > 5 else ''}." if conflicts else ""))
    return out


def _read_catalogue_csv(path: Path) -> pd.DataFrame:
    # Comma, tab or semicolon, as the classifier saw it (issue #155); an empty
    # file or one that is not a table is reported by the reader.
    return _one_row_per_source(_mask_no_value(read_delimited_table(path)))


def _catalogue_csv_metadata(path: Path) -> dict[str, Any]:
    return _catalogue_metadata_from_dataframe(_read_catalogue_csv(path), "csv")


def _read_speck(path: Path) -> pd.DataFrame:
    """Parse a Partiview ``.speck`` point file → DataFrame.

    Columns are X, Y, Z (Cartesian, typically Mpc) followed by the attributes
    declared by ``datavar <index> <name>`` header lines. Data rows are lines
    whose first token is numeric (``x y z attr0 attr1 …``, optional trailing
    text label/comment); all other directive lines are ignored.
    """
    idx_names: dict[int, str] = {}
    data_rows: list[list[str]] = []
    with path.open("r", encoding="utf-8", errors="replace") as handle:
        for raw in handle:
            line = raw.split("#", 1)[0].strip()
            if not line:
                continue
            toks = line.split()
            if toks[0].lower() == "datavar" and len(toks) >= 3:
                try:
                    idx_names[int(toks[1])] = toks[2]
                except ValueError:
                    pass
                continue
            try:
                float(toks[0])           # data lines start with a number (the X coord)
            except ValueError:
                continue                 # any other directive (texture, mesh, …)
            data_rows.append(toks)
    ndv = (max(idx_names) + 1) if idx_names else 0
    cols = ["X", "Y", "Z"] + [idx_names.get(i, f"var{i}") for i in range(ndv)]
    rows: list[list[float]] = []
    for toks in data_rows:
        vals: list[float] = []
        for tok in toks[: 3 + ndv]:
            try:
                vals.append(float(tok))
            except ValueError:
                vals.append(float("nan"))
        vals.extend([float("nan")] * (len(cols) - len(vals)))
        rows.append(vals)
    if not rows:
        raise ValueError("No data points found in .speck file.")
    return pd.DataFrame(rows, columns=cols)


def _read_ipac(path: Path) -> pd.DataFrame:
    """Read an IPAC ASCII table (``.tbl``).

    Format: ``\\``-prefixed comment/keyword lines, then ``|``-delimited header
    rows (column names / types / units) followed by whitespace-aligned data —
    e.g. cosmological-snapshot subtables with ``x y z`` (Mpc) + ``vx vy vz`` +
    attribute columns. astropy parses it natively; keeping the column names lets
    the X/Y/Z detection treat it as a Cartesian catalogue.
    """
    fast = _read_ipac_numeric(path)
    if fast is not None:
        return fast
    from astropy.io import ascii as astropy_ascii  # noqa: PLC0415

    return astropy_ascii.read(str(path), format="ipac").to_pandas()


# IPAC type codes that are purely numeric (the spec's r/real, d/double,
# f/float, i/int, l/long, and their abbreviations).
_IPAC_NUMERIC_TYPES = {"r", "real", "d", "double", "f", "float", "i", "int", "l", "long"}
_IPAC_INT_TYPES = {"i", "int", "l", "long"}


def _read_ipac_numeric(path: Path) -> pd.DataFrame | None:
    """Fast path for an all-numeric IPAC table, or None to fall back.

    astropy's IPAC reader is pure Python: a 2.3-million-row snapshot table
    (277 MB) took minutes and more than 18 GB. When every column is declared
    numeric the data block is plain whitespace-separated numbers, which the C
    parser of pandas reads in seconds. Anything else (a string column, whose
    values may contain blanks; a row with the wrong number of fields) goes back
    to astropy, so this only ever changes the speed, never the result.
    """
    pipe_rows: list[str] = []
    header_lines = 0
    with path.open("r", encoding="utf-8", errors="replace") as handle:
        for line in handle:
            stripped = line.strip()
            if stripped.startswith("\\") or not stripped:
                header_lines += 1
                continue
            if stripped.startswith("|"):
                pipe_rows.append(stripped)
                header_lines += 1
                continue
            break
    if not pipe_rows:
        return None

    def cells(row: str) -> list[str]:
        return [c.strip() for c in row.strip("|").split("|")]

    names = cells(pipe_rows[0])
    if not names or any(not n for n in names) or len(set(names)) != len(names):
        return None
    types = cells(pipe_rows[1]) if len(pipe_rows) > 1 else []
    if len(types) != len(names) or any(t.lower() not in _IPAC_NUMERIC_TYPES for t in types):
        return None
    # Declared null markers are per column and literal in astropy ("-999" is
    # null in x but "-999.0" is not, and "-1" in y says nothing about x);
    # pandas would apply them to every column and match them numerically. Such
    # tables keep the exact reader; the big simulation tables declare none. An
    # undeclared "null" token is not a null for astropy either: it leaves the
    # column non-numeric here and falls back too.
    if len(pipe_rows) > 3 and any(cells(pipe_rows[3])):
        return None
    try:
        raw = pd.read_csv(path, skiprows=header_lines, sep=r"\s+", header=None,
                          engine="c", keep_default_na=False,
                          na_values=["nan", "NaN", "NAN", "-nan", "+nan"])
    except (ValueError, pd.errors.ParserError):
        return None
    if raw.shape[1] != len(names):
        return None
    raw.columns = names
    # The DECLARED type decides, as in astropy: a double column of whole
    # numbers is still float, and an int column holding 1.5 is not readable.
    for name, kind in zip(names, types):
        col = raw[name]
        if kind.lower() in _IPAC_INT_TYPES:
            if not pd.api.types.is_signed_integer_dtype(col):
                return None
        elif pd.api.types.is_numeric_dtype(col) and not pd.api.types.is_bool_dtype(col):
            raw[name] = col.astype("float64")
        else:
            return None
    # A short row is NaN-padded by the C parser; a genuine NaN comes from a
    # "nan" token. Re-count tokens only when a NaN exists, so clean tables pay nothing.
    if raw.isna().to_numpy().any() and not _ipac_rows_complete(path, header_lines, len(names)):
        return None
    return raw


def _ipac_rows_complete(path: Path, header_lines: int, ncols: int) -> bool:
    with path.open("r", encoding="utf-8", errors="replace") as handle:
        for i, line in enumerate(handle):
            if i < header_lines or not line.strip():
                continue
            if len(line.split()) != ncols:
                return False
    return True


def _with_units(table) -> pd.DataFrame:
    """A table as a DataFrame, its columns' units kept in ``attrs["units"]``
    (a catalogue's spectral column is read in its own unit, issue #190)."""
    frame = table.to_pandas()
    frame.attrs["units"] = {str(n): str(table[n].unit) for n in table.colnames
                            if getattr(table[n], "unit", None) is not None}
    # A spectral reference frame the table declares (a FITS table's SPECSYS).
    meta = getattr(table, "meta", None) or {}
    specsys = next((meta[k] for k in ("SPECSYS", "specsys", "SSYSOBS") if k in meta), None)
    if specsys:
        frame.attrs["specsys"] = str(specsys).strip()
    return frame


def _ipac_units(path: Path) -> dict[str, str]:
    """The units an IPAC table's header declares (its third ``|`` row)."""
    rows = []
    try:
        with open(path, encoding="utf-8", errors="replace") as fh:
            for line in fh:
                if line.startswith("\\"):
                    continue
                if not line.startswith("|"):
                    break
                rows.append([c.strip() for c in line.strip().strip("|").split("|")])
    except OSError:
        return {}
    if len(rows) < 3:
        return {}
    return {n: u for n, u in zip(rows[0], rows[2]) if n and u and u.lower() not in ("null", "-")}


def _catalogue_load_dataframe(path: Path, fmt: str) -> pd.DataFrame:
    fmt_lower = fmt.strip().lower()
    if fmt_lower == "csv":
        # "csv" is any delimited text: comma, tab or semicolon (issue #155).
        return _read_catalogue_csv(path)
    if fmt_lower in {"votable", "vot", "xml"}:
        return _with_units(Table.read(path, format="votable"))
    if fmt_lower in {"fits", "fit", "fits-table"}:
        return _with_units(Table.read(path, format="fits"))
    if fmt_lower == "speck":
        return _read_speck(path)
    if fmt_lower in {"ipac", "tbl"}:
        frame = _read_ipac(path)
        frame.attrs["units"] = _ipac_units(path)
        return frame
    if fmt_lower == "vbt":
        return _read_vbt_points(path)
    if fmt_lower in ("gadget", "ramses", "yt", "rawpoints", "hdf5", "tipsy", "vtk", "xmltable",
                     "hecuba"):
        # One particle type of a Gadget snapshot (issue #31), one family of a
        # RAMSES output (issue #549), or a file of a legacy-importer descriptor
        # (issue #551), read in place.
        from .point_table import particle_frame  # noqa: PLC0415
        return particle_frame(path)
    raise ValueError(f"Unsupported catalogue format: {fmt}")


def _read_vbt_points(path: Path) -> pd.DataFrame:
    """A VisIVO Binary Table of points as a catalogue (issue #83): one column
    per field, each a view of the binary where it lies (no copy: a table of
    hundreds of millions of rows costs no memory until its rows are read).
    ``path`` is the ``.head`` or the binary beside it."""
    from .volume_source import parse_vbt_header, split_order  # noqa: PLC0415
    text, order = split_order(path)   # an order to read it in (issue #165)
    head = Path(text if text.endswith(".head") else text + ".head")
    header = parse_vbt_header(head, order or None)
    if header["kind"] != "point":
        raise ValueError("A VBT volume opens as a cube, not as a catalogue.")
    binary = Path(str(head)[: -len(".head")])
    dtype = np.dtype(header["np_endian_code"])
    expected = header["field_count"] * header["num_rows"]
    if binary.stat().st_size // dtype.itemsize != expected:
        raise ValueError(f"Binary size mismatch: the header describes {expected} values, "
                         f"{binary.name} holds {binary.stat().st_size // dtype.itemsize}.")
    table = np.memmap(binary, dtype=dtype, mode="r",
                      shape=(header["field_count"], header["num_rows"]))
    return pd.DataFrame({name: table[i] for i, name in enumerate(header["field_names"])},
                        copy=False)


def _catalogue_metadata(path: Path, fmt: str) -> tuple[pd.DataFrame, dict[str, Any]]:
    frame = _catalogue_load_dataframe(path, fmt)
    if frame.empty and len(frame.columns) == 0:
        raise ValueError("Catalogue is empty.")
    from .point_table import is_particle_format, particle_metadata  # noqa: PLC0415
    if is_particle_format(fmt):
        return frame, {**_vbt_points_metadata(frame, fmt.strip().lower()),
                       **particle_metadata(path)}
    return frame, _catalogue_metadata_from_dataframe(frame, fmt.strip().lower())


def _vbt_points_metadata(frame: pd.DataFrame, fmt: str = "vbt") -> dict[str, Any]:
    """A table of particles (a VBT of points, a snapshot's component) is
    cartesian, always: positions from its X/Y/Z columns, else its first three
    (as the former VBT viewer did). Never read as sky or galactic: a particle
    table's L and B are a luminosity and a field, not l and b."""
    names = [str(c) for c in frame.columns]
    by_alias = {_normalize_catalogue_field(n): n for n in names}
    picks = [next((by_alias[a] for a in aliases if a in by_alias), "")
             for aliases in (("X", "POSX", "PX"), ("Y", "POSY", "PY"), ("Z", "POSZ", "PZ"))]
    if not all(picks):
        picks = (names * 3)[:3]
    return {
        "kind": "catalogue",
        "format": fmt,
        "num_rows": int(len(frame.index)),
        "fields": [{"name": n, "type": _catalogue_field_type(frame[n].dtype)} for n in names],
        "coordinate_fields": {"ra": "", "dec": "", "glon": "", "glat": "",
                              "x": picks[0], "y": picks[1], "z": picks[2],
                              "system": "cartesian"},
    }


async def _get_dask_client():
    global _DASK_CLIENT
    if _DASK_CLIENT is None and _DASK_SCHEDULER:
        try:
            from dask.distributed import Client
            _DASK_CLIENT = await Client(_DASK_SCHEDULER, asynchronous=True)
            logger.info(f"Connected to Dask cluster at {_DASK_SCHEDULER}")
        except ImportError:
            logger.warning("VISIVO_DASK_SCHEDULER is set but dask is not installed. Falling back to ProcessPoolExecutor.")
            _DASK_CLIENT = False  # False means tried and failed
        except Exception as e:
            logger.warning(f"Failed to connect to Dask cluster: {e}. Falling back to ProcessPoolExecutor.")
            _DASK_CLIENT = False
    return _DASK_CLIENT if _DASK_CLIENT else None


# ── Sync Dask client for dask.array distributed compute ──────────────────────
# The async client above is convenient for ``await client.submit(fn).result()``
# task-level dispatch (one whole worker_moment per worker). For the
# **chunked** path — ``dask.array.from_array(memmap).compute()`` — we need
# a SYNCHRONOUS Client because the call originates from a thread spun up
# by ``loop.run_in_executor`` and must block until the distributed graph
# completes. We keep a second connection because mixing async and sync
# client APIs on the same instance is fragile and the cost of a second
# scheduler connection is negligible.
_DASK_SYNC_CLIENT = None


def _get_dask_client_sync():
    """Lazy-init a sync ``distributed.Client`` for chunked dask.array work.

    Returns ``None`` if Dask is unavailable / not configured / failed.
    Safe to call from any thread; the first call initialises the connection.
    """
    global _DASK_SYNC_CLIENT
    if _DASK_SYNC_CLIENT is None and _DASK_SCHEDULER:
        try:
            from dask.distributed import Client
            _DASK_SYNC_CLIENT = Client(_DASK_SCHEDULER)
            logger.info(
                "Connected sync Dask client at %s for distributed dask.array work",
                _DASK_SCHEDULER,
            )
        except ImportError:
            _DASK_SYNC_CLIENT = False
        except Exception as e:
            logger.warning(
                "Failed to create sync Dask client at %s: %s. "
                "Chunked moment will fall back to in-process threads.",
                _DASK_SCHEDULER, e,
            )
            _DASK_SYNC_CLIENT = False
    return _DASK_SYNC_CLIENT if _DASK_SYNC_CLIENT else None


def _dask_array_available() -> bool:
    """True if ``dask.array`` can be imported (cached). Needed before routing a
    job to the local threaded dask path, which uses dask.array directly."""
    global _DASK_AVAILABLE
    if _DASK_AVAILABLE is None:
        try:
            import dask.array  # noqa: F401  (probe only)
            _DASK_AVAILABLE = True
        except Exception:
            _DASK_AVAILABLE = False
    return _DASK_AVAILABLE


def _estimate_moment_subset_bytes(dataset, request) -> int:
    """Cheap upper-bound on the float32 bytes a moment over the requested
    channel range would materialise (NAXIS1·NAXIS2·nchannels·4), from the
    header alone — no data read."""
    try:
        nx = int(dataset.header.get("NAXIS1", 0) or 0)
        ny = int(dataset.header.get("NAXIS2", 0) or 0)
        nch_total = int(dataset.header.get("NAXIS3", 0) or 0)
        cs = int(request.channel_start)
        ce = int(request.channel_end)
        nch = (ce - cs + 1) if ce >= cs else nch_total
        if nch <= 0:
            nch = nch_total or 1
        return max(0, nx) * max(0, ny) * max(1, nch) * 4
    except Exception:
        return 0


def _select_moment_backend(order: int, subset_bytes: int):
    """Choose the moment compute backend under VISIVO_DASK_MODE.

    Returns ``(use_dask, dist_client)``:
      * ``(True, client)``  → chunked dask.array over a **distributed** cluster
      * ``(True, None)``    → chunked dask.array over the **local threaded**
                              scheduler (out-of-core, parallel across cores)
      * ``(False, None)``   → the in-process ``worker_moment`` path

    'auto' (default) prefers a configured distributed scheduler, else uses the
    local threaded path once the job is large enough to amortise dask overhead.
    """
    if _DASK_MODE == "off" or order not in _DASK_MOMENT_ORDERS:
        return (False, None)
    # 'local' forces the local threaded scheduler even if a cluster is
    # configured — it must win before we ever consult the distributed client.
    if _DASK_MODE == "local":
        return (True, None) if _dask_array_available() else (False, None)
    sync_client = _get_dask_client_sync()  # non-None only when a scheduler is set
    if sync_client is not None:
        return (True, sync_client)
    if _DASK_MODE == "distributed":
        return (False, None)  # a cluster was required but none is reachable
    if not _dask_array_available():
        return (False, None)
    if subset_bytes >= _DASK_MIN_BYTES:
        return (True, None)  # auto: local threaded dask once big enough
    return (False, None)


async def _run_io(fn, *args) -> Any:
    """Run a blocking **I/O-bound** call in a thread, not in the process pool.

    The pool behind :func:`_run` exists to keep CPU work off the event loop, and
    its slots are the backend's compute capacity. A remote fetch is not compute:
    it is a socket waiting, for as long as the far end takes — up to the whole
    timeout. Parking that in a worker process spends a compute slot on doing
    nothing, and a handful of slow archives can starve the interactive requests
    (slice, preview, probe) that the pool is sized for.

    A thread is the right place for it: the GIL is released while the socket
    waits, nothing is pickled, and the function still runs in this process —
    which also means a test can patch what it calls.
    """
    loop = _asyncio.get_running_loop()
    return await loop.run_in_executor(None, fn, *args)


async def _run(fn, *args) -> Any:
    """Run a CPU-bound function via Dask (if configured) or local ProcessPoolExecutor.

    Use this for INTERACTIVE / short tasks (slice, preview, probe, noise stats,
    subvolume, cutting-plane updates). Heavy / long tasks (moment, isosurface,
    spectral linewidth/baseline/stack) should go through ``_run_heavy`` instead
    so they share the pool fairly with interactive requests.
    """
    client = await _get_dask_client()
    if client:
        future = client.submit(fn, *args)
        return await future
    else:
        return await _run_in_pool(fn, *args)


async def _run_interactive(fn, *args) -> Any:
    """Run a small, latency-sensitive task **always** in the local pool.

    Unlike :func:`_run`, this never routes through Dask. Reason: Dask
    submit/return overhead for tiny tasks (~100-500 ms baseline) plus
    queueing behind in-flight bulk jobs (subvolume slabs, moment chunks)
    can balloon a 200 ms slice fetch to 20 s+ of perceived latency on
    a busy cluster.

    Use this for **interactive** endpoints where the operator's mental
    model is "as fast as a local read":
      * /v1/cube/slice — channel scrubbing
      * /v1/image/preview — single-channel display
      * (potentially) probe, ROI stats during cursor drag
    """
    return await _run_in_pool(fn, *args)


# ── Heavy-task throttle ──────────────────────────────────────────────────────
#
# A global asyncio Semaphore gates how many "heavy" tasks (multi-second
# scientific compute) can occupy worker pool slots simultaneously. We cap it
# at ``VISIVO_WORKERS - 1`` so there is always at least one pool slot free for
# interactive requests (cube slice scroll, ROI subvolume, probe, …) — the GUI
# stays responsive even while a long compute is running.
#
# Set ``VISIVO_HEAVY_SLOTS=N`` to override (e.g. =VISIVO_WORKERS for maximum
# throughput when interactive responsiveness is not needed; =1 to serialise
# heavy tasks completely).
_HEAVY_SLOTS = max(
    1,
    int(os.environ.get(
        "VISIVO_HEAVY_SLOTS",
        str(max(1, _WORKERS - 1)),
    )),
)
_HEAVY_SEM: asyncio.Semaphore | None = None

# E-03: wall-clock ceiling on a single heavy compute. A pathological or
# abandoned request otherwise wedges a worker (and its heavy-semaphore slot)
# indefinitely, and with only VISIVO_HEAVY_SLOTS slots a few such tasks starve
# the pool for everyone. On timeout the awaiting coroutine is cancelled and the
# slot released, so the server stays responsive; note the underlying
# ProcessPool subprocess may run to completion (Python cannot cancel it), so the
# ceiling should be generous. Set VISIVO_HEAVY_TIMEOUT_S=0 to disable.
_HEAVY_TIMEOUT_S = float(os.environ.get("VISIVO_HEAVY_TIMEOUT_S", "900"))

# The same ceiling for work started as a task (the /v1/tasks/* routes, which
# pass a task_id). None by default (0). A task does not hold an HTTP request
# open: the client polls its progress and can cancel it, and a cancellation
# reaches the worker through the stop file. A wall-clock limit there throws
# away valid work on a large cube: an M2 over 450 GB takes about 25 minutes on
# one HPC node (benchmark/RESULTS.md, issue #3). It frees nothing either,
# because the worker of a timed-out call runs to its end. Operators who want a
# ceiling anyway set VISIVO_TASK_TIMEOUT_S; the worker is then asked to stop.
_TASK_TIMEOUT_S = float(os.environ.get("VISIVO_TASK_TIMEOUT_S", "0"))


def _heavy_semaphore() -> asyncio.Semaphore:
    """Lazy-init the semaphore so it binds to the running event loop."""
    global _HEAVY_SEM
    if _HEAVY_SEM is None:
        _HEAVY_SEM = asyncio.Semaphore(_HEAVY_SLOTS)
    return _HEAVY_SEM


async def _run_heavy(fn, *args, task_id: str | None = None, dispatch: Any = None,
                     throttle: bool = True, bounded: bool = True) -> Any:
    """Like ``_run()``, but throttled by the heavy-task semaphore and bounded by
    a wall-clock timeout (E-03).

    Use for long-running scientific compute (moment maps, isosurface, spectral
    linewidth / baseline / stack). Guarantees at least one pool slot remains
    free for interactive requests dispatched via plain ``_run()``. A task that
    exceeds ``VISIVO_HEAVY_TIMEOUT_S`` raises HTTP 504 instead of hanging.

    ``dispatch`` replaces ``_run`` as the way the work is started (the local
    threaded Dask path pins itself to the process pool, the distributed path
    to a thread); ``throttle=False`` takes no pool slot (work that runs on a
    cluster), ``bounded=False`` no timeout.

    The work outlives a caller that times out or is cancelled: the ProcessPool
    subprocess cannot be stopped from here (a worker that polls a stop file,
    app/compute/abort.py, stops itself within one slab). Until it ends it
    keeps its slot, so that admission control counts real worker occupancy,
    and the node counts it as running: on the task's record when ``task_id``
    names one (its cancellation then waits for the worker before removing the
    stop file), among the registry's detached work otherwise. Work for a task
    that was cancelled or deleted while it waited for a slot is not started.
    """
    sem = _heavy_semaphore()
    # A task (task_id given) has its own ceiling, none by default; a
    # synchronous request keeps VISIVO_HEAVY_TIMEOUT_S.
    ceiling = _TASK_TIMEOUT_S if task_id is not None else _HEAVY_TIMEOUT_S
    timeout = ceiling if (bounded and ceiling and ceiling > 0) else None
    # The semaphore is acquired/released MANUALLY (not via `async with`) so
    # that on a timeout or a cancellation the slot is held until the
    # underlying work ACTUALLY finishes; releasing it early would let
    # admission control under-count real worker occupancy and admit unbounded
    # queued heavy work after repeated 504s. Exactly one release per task.
    if throttle:
        await sem.acquire()
    _released = not throttle

    def _release_once(_fut: Any = None) -> None:
        nonlocal _released
        if not _released:
            _released = True
            sem.release()

    if task_id is not None:
        record = TASKS.peek(task_id)
        if record is None or record.status == "cancelled":
            _release_once()
            raise asyncio.CancelledError("cancelled before the computation started")
    task = asyncio.ensure_future((dispatch or _run)(fn, *args))
    # On the record when there is one (so that its cancellation can wait for
    # the worker); a record that vanished between the check and here is not
    # possible on one event loop, but the detached list is the fallback.
    registered = task_id is not None and TASKS.update(task_id, work_handle=task) is not None

    def _abandon() -> None:
        task.add_done_callback(_release_once)
        task.add_done_callback(_settle_abandoned)
        if not registered:
            TASKS.track_work(task)

    try:
        result = await asyncio.wait_for(asyncio.shield(task), timeout=timeout)
        _release_once()
        return result
    except asyncio.TimeoutError:
        # The client gets 504 now; the work runs on, counted, until it ends.
        _abandon()
        fname = getattr(fn, "__name__", str(fn))
        logger.warning("[heavy] timeout after %.0fs in %s%s", ceiling, fname,
                       f" (task {task_id})" if task_id else "")
        if task_id is not None:
            # A task past VISIVO_TASK_TIMEOUT_S: ask its worker to stop (it
            # polls the stop file between slabs or blocks), and fail the task.
            stop_file = getattr(TASKS.peek(task_id), "stop_file", None)
            if stop_file:
                try:
                    Path(stop_file).touch()
                except OSError:
                    logger.warning("[heavy] could not touch stop file %s", stop_file)
                # As after a cancellation: the file goes when the work ends.
                task.add_done_callback(lambda _f, p=stop_file: TASKS._unlink_stop(p))
            detail = (f"The task exceeded VISIVO_TASK_TIMEOUT_S ({ceiling:.0f} s) and "
                      "was stopped. Raise or unset it on the server.")
        else:
            detail = (f"Compute exceeded the {ceiling:.0f} s time limit of a synchronous "
                      "request (VISIVO_HEAVY_TIMEOUT_S). For a large cube or channel "
                      "range, run it as a task (POST /v1/tasks/moment, /v1/tasks/pv, "
                      "or an asynchronous SODA job), which has no time limit, "
                      "reports progress and can be cancelled; or select a smaller "
                      "range, or raise VISIVO_HEAVY_TIMEOUT_S on the server.")
        raise HTTPException(status_code=status.HTTP_504_GATEWAY_TIMEOUT,
                            detail=detail) from None
    except BaseException:
        # The task itself errored, or the caller was cancelled: release now
        # (or when the shielded pool task settles) so the slot is never leaked.
        if task.done():
            _release_once()
        else:
            _abandon()
        raise


def _settle_abandoned(task: "asyncio.Future[Any]") -> None:
    """Take the outcome of a pool task nobody awaits any more, so that an
    aborted worker's ``ComputationAborted`` is logged once and not reported
    as a never-retrieved exception."""
    if task.cancelled():
        return
    exc = task.exception()
    if exc is not None:
        logger.info("[heavy] abandoned computation ended: %s", exc)


# How long a request waits for a per-session compute slot before giving up with
# 429. The slot limit is admission control, not a quota to be enforced to the
# millisecond: a user who clicks Isosurface while the cube's own stats pass is
# still running should have it accepted, not refused. Note that a heavy task
# QUEUEING on the heavy-task semaphore also holds a session slot, so on a big
# cube the slots can all be held by tasks that are not computing yet — refusing
# instantly turned that into a hard "too many requests" on a single click.
# Set VISIVO_TASK_SLOT_WAIT_S=0 for the old fail-fast behaviour.
_TASK_SLOT_WAIT_S = float(os.environ.get("VISIVO_TASK_SLOT_WAIT_S", "15"))
_MAX_CONCURRENT_TASKS_HINT = int(os.environ.get("VISIVO_MAX_CONCURRENT_TASKS", "3"))


async def acquire_task_slot(session: Session) -> bool:
    """Take a per-session compute slot, waiting up to ``VISIVO_TASK_SLOT_WAIT_S``.

    Polling rather than a condition variable: ``Session`` guards its counter with
    a threading lock (it is touched from worker threads too), and awaiting here
    must not block the event loop.
    """
    if session.try_acquire_task_slot():
        return True
    if _TASK_SLOT_WAIT_S <= 0:
        return False
    deadline = time.monotonic() + _TASK_SLOT_WAIT_S
    while time.monotonic() < deadline:
        await asyncio.sleep(0.2)
        if session.try_acquire_task_slot():
            return True
    return False


def task_slot_busy_error() -> HTTPException:
    """The 429 to raise when no slot came free. Says what was tried, so the
    client can report backpressure rather than a bare 'too many requests'."""
    return HTTPException(
        status_code=status.HTTP_429_TOO_MANY_REQUESTS,
        detail=(
            f"All {_MAX_CONCURRENT_TASKS_HINT} compute slots for this session are busy "
            f"(waited {_TASK_SLOT_WAIT_S:.0f}s). Let a running computation finish, then retry."
        ),
    )


async def _run_with_limit(session: Session, fn, *args) -> Any:
    """Like _run(), but enforces per-session concurrent task limit (HTTP 429 on overflow)."""
    if not await acquire_task_slot(session):
        raise task_slot_busy_error()
    try:
        return await _run(fn, *args)
    finally:
        session.release_task_slot()


async def _run_heavy_with_limit(session: Session, fn, *args) -> Any:
    """Like ``_run_with_limit``, but throttled by the heavy-task semaphore.

    Combines the per-session rate limit (HTTP 429 on overflow) with the global
    heavy-task throttle that leaves at least one pool slot free for interactive
    requests. Use for moment / isosurface / spectral compute endpoints.
    """
    if not await acquire_task_slot(session):
        raise task_slot_busy_error()
    try:
        return await _run_heavy(fn, *args)
    finally:
        session.release_task_slot()


def _display_conversion(entry: dict[str, Any], request: Any) -> tuple[float, str] | None:
    """``(scale, BUNIT)`` of the brightness unit a request asks to see (issue
    #582), or None for the file's own."""
    from .display_units import brightness_conversion  # noqa: PLC0415

    shown = getattr(request, "display_unit", "")
    if not shown:
        return None
    return brightness_conversion(ScientificFitsDataset(entry["path"]).intensity_unit, shown)


async def _moment_product_payload(entry: dict[str, Any], request: MomentProductRequest,
                                  task_id: str | None = None) -> tuple[dict[str, Any], bool]:
    """The moment product as the request asks to see it: computed in the file's
    brightness, shown in the unit of ``request.display_unit`` (issue #582).
    The mask threshold is the viewer's, in that unit; the cache holds the
    file's."""
    from .display_units import show_moment_payload  # noqa: PLC0415

    conversion = _display_conversion(entry, request)
    if conversion is not None:
        request = request.model_copy(
            update={"threshold_value": request.threshold_value / conversion[0]})
    payload, cache_hit = await _moment_payload_in_file_units(entry, request, task_id)
    return show_moment_payload(payload, request.moment_order, conversion), cache_hit


async def _moment_payload_in_file_units(entry: dict[str, Any], request: MomentProductRequest,
                                        task_id: str | None = None) -> tuple[dict[str, Any], bool]:
    """The moment product, from the cache or computed; ``task_id`` names the
    task this runs for, which makes the computation interruptible (the stop
    file of app/compute/abort.py) and counted on the task's record."""
    from .compute import _moment_map_dask, worker_moment

    stop_file = TASKS.stop_file(task_id) if task_id else None

    dataset = ScientificFitsDataset(entry["path"])
    # The peak, RMS and minimum maps use no spectral axis: one product whatever the choice.
    choice = None if request.moment_order in (6, 8, 10) else request.spectral_choice()
    cache_params = {
        "moment_order": request.moment_order,
        "channel_start": request.channel_start,
        "channel_end": request.channel_end,
        "mask_enabled": request.mask_enabled,
        "threshold_value": request.threshold_value,
        "threshold_auto": request.threshold_auto,
        # R-03: dispersion (default) vs variance changes the order-2 output.
        "moment2_variance": bool(getattr(request, "moment2_variance", False)),
        # Issue #496: the axis the moments are computed on.
        "spectral": choice,
    }
    cache_key, param_hash = PRODUCT_CACHE.make_key(dataset.path, "moment", cache_params)
    cached = PRODUCT_CACHE.get(cache_key)
    if cached is not None:
        return dict(cached.payload), True

    # Backend selection (VISIVO_DASK_MODE, default 'auto'): route large / high-
    # order moments through the chunked dask.array path so they compute out-of-
    # core and in parallel. A configured distributed cluster fans the work out
    # across nodes; otherwise a local threaded dask scheduler parallelises across
    # cores. Small cubes stay on the fast in-process worker_moment path.
    subset_bytes = _estimate_moment_subset_bytes(dataset, request)
    use_dask, dist_client = _select_moment_backend(request.moment_order, subset_bytes)
    if use_dask and dist_client is not None:
        logger.info(
            "[moment] backend=dask-distributed order=%s subset_bytes=%s",
            request.moment_order, subset_bytes,
        )
        # The cluster does the work: no local pool slot, no local time limit;
        # the thread that drives it is still the task's work (counted, and
        # not started for a cancelled task). Each block read polls the stop
        # file, which a worker sees only when it shares the file system.
        loop = asyncio.get_running_loop()
        result = await _run_heavy(
            _moment_map_dask,
            dataset.path,
            request.moment_order,
            request.channel_start,
            request.channel_end,
            request.threshold_value,
            request.mask_enabled,
            64,                     # chunk_z
            dist_client,            # → distributed cluster
            request.threshold_auto,
            bool(getattr(request, "moment2_variance", False)),
            stop_file,              # seen by workers that share its file system
            choice,
            task_id=task_id,
            dispatch=lambda f, *a: loop.run_in_executor(None, f, *a),
            throttle=False, bounded=False,
        )
    elif use_dask:
        # Local threaded dask.array — CPU-heavy. Run it DIRECTLY on the local
        # process pool under the heavy semaphore, NOT via _run: the latter
        # would re-dispatch to an async Dask cluster if one happens to be
        # reachable, turning "local threaded" into a single remote task.
        # Pinning to _POOL keeps it a local subprocess with scheduler="threads"
        # inside; _run_heavy's accounting (slot held and task counted until
        # the subprocess really ends) is the same as the in-process path's.
        logger.info(
            "[moment] backend=dask-local-threaded order=%s subset_bytes=%s",
            request.moment_order, subset_bytes,
        )
        result = await _run_heavy(
            _moment_map_dask,
            dataset.path,
            request.moment_order,
            request.channel_start,
            request.channel_end,
            request.threshold_value,
            request.mask_enabled,
            64,       # chunk_z
            None,     # dist_client → local threaded scheduler
            request.threshold_auto,
            bool(getattr(request, "moment2_variance", False)),
            stop_file,  # a cancelled task stops within one block
            choice,
            task_id=task_id,
            dispatch=_run_in_pool,
        )
    else:
        # Heavy task — throttled so other interactive requests stay responsive.
        result = await _run_heavy(
            worker_moment,
            dataset.path,
            request.moment_order,
            request.channel_start,
            request.channel_end,
            request.mask_enabled,
            request.threshold_value,
            request.threshold_auto,
            bool(getattr(request, "moment2_variance", False)),
            stop_file,
            choice,
            task_id=task_id,
        )
    PRODUCT_CACHE.put(
        key=cache_key,
        operation="moment",
        dataset_path=dataset.path,
        parameter_hash=param_hash,
        payload=dict(result),
        scientific_metadata={
            "spectral_axis_type": result.get("spectral_axis_type", ""),
            "spectral_axis_unit": result.get("spectral_axis_unit", ""),
            "moment_unit": result.get("moment_unit", ""),
            "bunit": result.get("bunit", ""),
        },
        provenance_metadata=dataset.provenance_context(),
    )
    return result, False


async def _moment_fits_export(entry: dict[str, Any], request: Any, output_path: str,
                              task_id: str | None = None) -> dict[str, Any]:
    """Export Moment as FITS (issue #119): the map of ``/v1/products/moment``
    for the same request, computed the same way (backend selection, memory
    bound, cancellation, product cache), then written by the pool next to
    nothing else. The file therefore holds, bit for bit, the map the viewer
    shows. ``request`` carries the moment fields of MomentProductRequest."""
    from .compute import write_moment_fits

    product_request = MomentProductRequest(
        dataset_id=request.dataset_id,
        moment_order=int(request.moment_order),
        channel_start=int(request.channel_start),
        channel_end=int(request.channel_end),
        mask_enabled=bool(request.mask_enabled),
        threshold_value=float(request.threshold_value),
        threshold_auto=bool(request.threshold_auto),
        moment2_variance=bool(getattr(request, "moment2_variance", False)),
        spectral_quantity=request.spectral_quantity, spectral_frame=request.spectral_frame,
        rest_freq_hz=request.rest_freq_hz, spectral_unit=request.spectral_unit,
        display_unit=request.display_unit,
    )
    payload, _cache_hit = await _moment_product_payload(entry, product_request, task_id)
    stop_file = TASKS.stop_file(task_id) if task_id else None
    # On this node's pool even with a distributed cluster: the Workspace is
    # this node's. A task's writer is its work handle, so a cancelled task
    # removes its reserved name only once nothing can write it any more.
    return await _run_heavy(
        write_moment_fits, entry["path"], output_path, payload,
        product_request.moment_order, product_request.channel_start,
        product_request.channel_end, product_request.mask_enabled,
        product_request.threshold_value, product_request.threshold_auto, stop_file,
        task_id=task_id, dispatch=_run_in_pool)


async def _pv_product_payload(entry: dict[str, Any], request: CubePvRequest,
                              task_id: str | None = None) -> tuple[dict[str, Any], bool]:
    """The PV product, from the cache or computed (see _moment_product_payload
    for ``task_id``)."""
    from .compute import worker_pv
    from .compute.pv_iso import canonical_pv_vertices

    stop_file = TASKS.stop_file(task_id) if task_id else None

    dataset = ScientificFitsDataset(entry["path"])
    # The SAME canonical vertices key the cache and feed the worker.
    vertices = canonical_pv_vertices(request.vertices)
    choice = request.spectral_choice()
    cache_params = {
        "vertices": vertices,
        # Issue #496: the axis of the output's spectral coordinates.
        "spectral": choice,
        "width_pixels": max(1, int(request.width_pixels)),
        # Issue #520: the channels the diagram covers.
        "range": request.spectral_range(),
        "beam": [dataset.beam_source, dataset.beam.major, dataset.beam.minor, dataset.beam.pa],
    }
    # Issue #582: the diagram is stored in the unit it is shown in (only keyed
    # when asked, so the file's own keeps its cached products).
    display = request.display_unit or None
    if display:
        _display_conversion(entry, request)   # a unit the file does not offer is refused here
        cache_params["display"] = display
    cache_key, param_hash = PRODUCT_CACHE.make_key(dataset.path, "pv", cache_params)
    cached = PRODUCT_CACHE.get(cache_key)
    if cached is not None:
        return dict(cached.payload), True

    # Heavy task — throttled so cube interaction (slice scroll, ROI) stays
    # responsive while a PV diagram is being computed.
    result = await _run_heavy(
        worker_pv,
        dataset.path,
        vertices,
        max(1, int(request.width_pixels)),
        stop_file,
        choice,
        request.spectral_range(),
        display,
        task_id=task_id,
    )
    PRODUCT_CACHE.put(
        key=cache_key,
        operation="pv",
        dataset_path=dataset.path,
        parameter_hash=param_hash,
        payload=dict(result),
        scientific_metadata={
            "spectral_axis_type": result.get("spectral_axis_type", ""),
            "spectral_axis_unit": result.get("spectral_axis_unit", ""),
            "bunit": result.get("bunit", ""),
            "beam_major": result.get("beam_major"),
            "beam_minor": result.get("beam_minor"),
            "beam_pa": result.get("beam_pa"),
        },
        provenance_metadata=dataset.provenance_context(),
    )
    return result, False


def assert_safe_fetch_url(
    raw_url: str,
    *,
    allowlist_env: str,
    block_private: bool = True,
) -> None:
    """Validate a client-supplied URL before the server fetches it (anti-SSRF).

    Always requires an http/https scheme and a host. Then, in order:
      * If ``$allowlist_env`` is set (comma-separated hosts), only those hosts
        are allowed; everything else is rejected.
      * Else if ``block_private`` is True, any address that resolves to a
        private / loopback / link-local / reserved / multicast / unspecified
        target is rejected (the SSRF guard).
      * Else (no allowlist, ``block_private`` False) the URL is accepted — used
        where internal/private fetch targets are legitimate (e.g. the SKAVA
        data-mesh, where federated nodes may sit on private networks), so
        hardening stays opt-in and can't break those deployments.

    Raises ``ValueError`` with a client-safe message when the URL is unsafe.
    """
    import ipaddress  # noqa: PLC0415
    import socket  # noqa: PLC0415
    from urllib.parse import urlparse  # noqa: PLC0415

    parsed = urlparse((raw_url or "").strip())
    if parsed.scheme not in ("http", "https"):
        raise ValueError("Only http:// or https:// URLs are allowed.")
    host = parsed.hostname
    if not host:
        raise ValueError("URL has no host component.")

    allow_raw = os.environ.get(allowlist_env, "").strip()
    if allow_raw:
        allowed = {h.strip().lower() for h in allow_raw.split(",") if h.strip()}
        if host.lower() not in allowed:
            raise ValueError(f"Host '{host}' is not in {allowlist_env}.")
        return
    if not block_private:
        return

    port = parsed.port or (443 if parsed.scheme == "https" else 80)
    try:
        infos = socket.getaddrinfo(host, port, proto=socket.IPPROTO_TCP)
    except socket.gaierror as exc:
        raise ValueError(f"Cannot resolve host '{host}': {exc}") from exc
    for info in infos:
        ip = ipaddress.ip_address(info[4][0])
        if (ip.is_private or ip.is_loopback or ip.is_link_local
                or ip.is_reserved or ip.is_multicast or ip.is_unspecified):
            raise ValueError(
                f"Refusing to fetch from non-public address {ip} (SSRF guard). "
                f"Set {allowlist_env} to trust a specific host."
            )


def record_history(
    session: Session,
    *,
    operation: str = "",
    dataset_id: str = "",
    params: dict[str, Any] | None = None,
    result_dataset_id: str = "",
    endpoint: str = "",
    timestamp: str = "",
) -> None:
    """Append one provenance entry to the session history (append-only).

    Compute endpoints call this to auto-record what they did, so the PROV-JSON
    graph and the snapshot list reflect real work. A missing timestamp is
    filled with the current UTC ISO-8601 time. Never raises — provenance must
    never break the actual compute path.
    """
    try:
        session.history.append({
            "timestamp": timestamp or datetime.now(timezone.utc).isoformat(),
            "operation": operation,
            "endpoint": endpoint,
            "dataset_id": dataset_id,
            "result_dataset_id": result_dataset_id,
            "params": params or {},
        })
    except Exception:  # noqa: BLE001 - provenance is best-effort
        logger.debug("[history] failed to record entry op=%s", operation, exc_info=True)


def _require_dataset(session: Session, dataset_id: str) -> dict[str, Any]:
    entry = session.datasets.get(dataset_id)
    if not entry:
        raise HTTPException(
            status_code=status.HTTP_404_NOT_FOUND,
            detail=f"Unknown dataset_id '{dataset_id}'. Open the dataset first via /v1/datasets/open.",
        )
    _ensure_decompressed(entry)
    return entry


def _ensure_decompressed(entry: dict[str, Any]) -> None:
    """A compressed dataset reads its decompressed copy (issue #57). The cache
    never evicts a copy a session holds, but somebody may delete it by hand:
    then it is made again from the source rather than every reader failing
    with "file not found". The source itself gone: the readers say so.

    On the event loop's thread (the async routes) the decompression must not
    run inline, it can take minutes: it starts in the background and the
    request is answered 503 with Retry-After. The copy comes back at the same
    path (the cache key is the source's path, size and time)."""
    source = entry.get("source_path")
    if not source or Path(entry["path"]).exists() or not Path(source).exists():
        return
    try:
        asyncio.get_running_loop()
    except RuntimeError:
        entry["path"] = _decompress_again(source, entry["path"])  # a worker thread: inline
        return
    with _REDECOMPRESSING_GUARD:
        starting = source not in _REDECOMPRESSING
        _REDECOMPRESSING.add(source)
    if starting:
        def _again() -> None:
            try:
                entry["path"] = _decompress_again(source, entry["path"])
                logger.info("[decompress] %s was missing; decompressed again", source)
            except Exception:  # noqa: BLE001 — the next request tries again
                logger.exception("[decompress] could not decompress %s again", source)
            finally:
                with _REDECOMPRESSING_GUARD:
                    _REDECOMPRESSING.discard(source)
        threading.Thread(target=_again, name="visivo-redecompress", daemon=True).start()
    raise HTTPException(
        status_code=status.HTTP_503_SERVICE_UNAVAILABLE,
        detail=f"The decompressed copy of {Path(source).name} was removed from the cache; "
               f"it is being decompressed again. Retry in a moment.",
        headers={"Retry-After": "10"})


def _decompress_again(source: str, lost: str) -> str:
    """The path a dataset whose copy was lost reads now. Usually the same one
    (the cache key is the source's path, size and time); another when the
    source was touched meanwhile. A PSRFITS dataset reads the dynamic-spectrum
    sidecar made from the copy, which is made again with it."""
    made = _compressed_fits.materialize(source)
    if made is None:
        return lost
    if Path(lost).name == made.path.name:
        return str(made.path)
    _kind, geometry = _plain_fits_metadata(made.path)
    return str(geometry.get("resolved_path") or made.path)


_REDECOMPRESSING: set[str] = set()
_REDECOMPRESSING_GUARD = threading.Lock()


def _require_cube_path(session: Session, dataset_id: str) -> str:
    entry = _require_dataset(session, dataset_id)
    if entry["kind"] != "cube":
        raise HTTPException(
            status_code=status.HTTP_422_UNPROCESSABLE_ENTITY,
            detail="This endpoint requires a spectral cube dataset.",
        )
    return entry["path"]


def _fits_metadata(path: Path) -> tuple[str, dict[str, Any]]:
    """Return (kind, geometry) for a FITS or HDF5 dataset.

    For HDF5 inputs (LOFAR BFData or any file with a 2-D float dataset) we
    transparently convert the first dynamic-spectrum plane to a sidecar
    FITS next to the source and reflect ``path`` to point at the sidecar
    so the rest of the pipeline (preview / full image readers, region
    stats, …) reuses the standard FITS code path.
    """
    from .volume_source import field_siblings, is_field_ref, raw_field  # noqa: PLC0415
    if is_field_ref(path):
        raw = raw_field(path)
        # A field of a VBT volume (issue #83) or a PLUTO variable (issue
        # #315), read in place as a cube, or as an image for a 2-D grid.
        dataset = ScientificFitsDataset(str(path))
        geometry = dataset.geometry_metadata()
        geometry["resolved_path"] = str(path)
        geometry["fields"] = field_siblings(path)
        if raw.kind == "vbt":
            geometry["field_name"] = geometry["fields"][raw.index]["name"]
        else:   # a PLUTO output, a raw grid, an HDF5 dataset, a VTK array: its name
            geometry["field_name"] = str(dataset.header.get("PLUTOVAR")
                                         or dataset.header.get("H5DSET")
                                         or dataset.header.get("VTKFLD") or "")
        return str(geometry["kind"]), geometry
    from .hdf5_dynspec import (  # noqa: PLC0415 (lazy h5py import)
        convert_hdf5_to_sidecar_fits, is_hdf5_path,
    )
    if is_hdf5_path(path):
        sidecar = convert_hdf5_to_sidecar_fits(path)
        dataset = ScientificFitsDataset(sidecar)
        geometry = dataset.geometry_metadata()
        # Force kind to 'dynspec' even if the sidecar header somehow looked
        # like a normal 2-D image — the source file is beamformed by
        # construction.
        geometry["kind"] = "dynspec"
        # Reflect the sidecar path so downstream readers see a real FITS.
        geometry["resolved_path"] = str(sidecar)
        return "dynspec", geometry
    # A truncated FITS is refused here, before the PSRFITS conversion reads
    # the table (issue #118); ScientificFitsDataset checks the rest again.
    # A tile-compressed file is checked as the table it is on disk.
    from .fits_truncation import check_not_truncated  # noqa: PLC0415
    if not path.is_dir():       # a dataset directory is converted whole, and checked then
        check_not_truncated(path)
    # A compressed FITS (gzip, or tile-compressed by fpack) is read from its
    # decompressed copy in the workspace cache (issue #57), which every reader
    # can memory-map; the dataset keeps the original as its source_path.
    source = path
    made = _compressed_fits.materialize(path)
    if made is not None:
        path = made.path
    kind, geometry = _plain_fits_metadata(path)
    if made is not None:
        geometry.setdefault("resolved_path", str(made.path))
        geometry["source_path"] = str(source)
        geometry["compression"] = made.compression
    return kind, geometry


def _plain_fits_metadata(path: Path) -> tuple[str, dict[str, Any]]:
    """``_fits_metadata`` of an uncompressed FITS file: PSRFITS or not."""
    from .psrfits import (  # noqa: PLC0415
        convert_psrfits_to_sidecar_fits, is_psrfits,
    )
    # PSRFITS: multi-HDU FITS with a SUBINT binary-table extension. We
    # convert to a 2-D dynspec sidecar (Stokes I, phase-averaged for folded
    # data) so the rest of the pipeline treats it like an HDF5 / FITS dynspec.
    if is_psrfits(path):
        sidecar = convert_psrfits_to_sidecar_fits(path)
        dataset = ScientificFitsDataset(sidecar)
        geometry = dataset.geometry_metadata()
        geometry["kind"] = "dynspec"
        geometry["resolved_path"] = str(sidecar)
        return "dynspec", geometry
    dataset = ScientificFitsDataset(path)
    geometry = dataset.geometry_metadata()
    return str(geometry["kind"]), geometry


async def _progress_ticker(task_id: str, start: float = 0.05, end: float = 0.90, interval_s: float = 5.0) -> None:
    """
    Slowly increment task progress from *start* to *end* at *interval_s* second intervals.

    This gives the polling client visible forward progress during long-running
    ProcessPoolExecutor operations where the worker cannot report back intermediate
    state. The ticker is cancelled by the _runner coroutine as soon as the real
    result arrives.

    With the defaults (start=0.05, end=0.90, interval=5s, step≈4.25%):
      - A 30s computation reaches ~45% before completing.
      - A 120s computation reaches ~90% (cap) after 100s, then jumps to 100%.
    """
    step = max(0.01, (end - start) / 20.0)  # ≈20 ticks from start to end
    progress = start
    try:
        while progress < end:
            await asyncio.sleep(interval_s)
            progress = min(end, progress + step)
            record = TASKS.get(task_id)
            if record is None or record.status != "running":
                return
            TASKS.update(task_id, progress=progress)
    except asyncio.CancelledError:
        pass


def _load_cosmology_models() -> dict[str, Any]:
    """Lazy-load astropy cosmology presets; returns an empty dict if astropy is absent."""
    if _COSMOLOGY_MODELS:
        return _COSMOLOGY_MODELS
    try:
        import astropy.cosmology as _ac
        for _name in ("Planck18", "Planck15", "Planck13", "WMAP9"):
            if hasattr(_ac, _name):
                _COSMOLOGY_MODELS[_name] = getattr(_ac, _name)
    except ImportError:
        logger.warning("[startup] astropy not available – /v1/cosmology/distance will return 503.")
    return _COSMOLOGY_MODELS


def _hips_fetch_sync(url: str) -> bytes:
    """Synchronous remote fetch.  Called in a thread-pool executor."""
    req = _urllib_request.Request(
        url, headers={"User-Agent": "VisIVO-Backend/1.0 (HiPS proxy)"}
    )
    with _urllib_request.urlopen(req, timeout=30) as resp:
        return resp.read()


async def _hips_fetch(url: str) -> bytes:
    """Fetch *url* without blocking the FastAPI event loop."""
    loop = _asyncio.get_event_loop()
    return await loop.run_in_executor(None, _hips_fetch_sync, url)


# ── The CDS HiPS registry ────────────────────────────────────────────────────
#
# Typing a survey URL by hand was the only way into the viewer, which meant you
# had to know one. The MOCServer publishes every registered HiPS, so the client
# can offer the list instead.

_HIPS_REGISTRY_URL = (
    "https://alasky.cds.unistra.fr/MocServer/query"
    "?hips_service_url=*&get=record&fmt=json"
    "&fields=ID,obs_title,hips_service_url,client_category,obs_regime,"
    "hips_order,hips_frame,hips_tile_format,dataproduct_type"
)
# The registry changes rarely and the list is a third of a megabyte, so it is
# kept on disk and only refetched when stale or when the client asks.
_HIPS_REGISTRY_TTL_SECONDS = 7 * 24 * 3600


def _hips_registry_cache_path() -> _Path:
    # Named after the query, so changing the fields we ask for invalidates the
    # cache instead of silently serving a document without them.
    digest = hashlib.sha256(_HIPS_REGISTRY_URL.encode("utf-8")).hexdigest()[:12]
    return _HIPS_CACHE_DIR / f"registry_{digest}.json"


def _parse_hips_registry(payload: bytes) -> list[dict]:
    """Records the viewer can use, out of the MOCServer's JSON.

    The response is not valid UTF-8 — titles carry a latin-1 micro sign — so it
    is decoded leniently rather than refused.
    """
    import json as _json  # noqa: PLC0415

    try:
        records = _json.loads(payload.decode("utf-8", errors="replace"))
    except Exception as exc:  # noqa: BLE001 — a remote document, not our code
        raise ValueError(f"The HiPS registry did not parse: {exc}") from exc
    if not isinstance(records, list):
        raise ValueError("The HiPS registry was not a list of records.")

    surveys: list[dict] = []
    for record in records:
        if not isinstance(record, dict):
            continue
        url = str(record.get("hips_service_url") or "").strip()
        if not url:
            continue
        try:
            max_order = int(str(record.get("hips_order", "")).strip() or 0)
        except ValueError:
            max_order = 0
        # Most of the registry is imagery, but it also lists HiPS catalogues
        # and cubes, which this viewer cannot draw as tiles. Say which is which
        # rather than offering all 1500 and letting a third of them fail.
        kind = str(record.get("dataproduct_type") or "").strip().lower() or "unknown"
        surveys.append({
            "id": str(record.get("ID") or "").strip(),
            "title": str(record.get("obs_title") or record.get("ID") or "").strip(),
            "url": url,
            "category": str(record.get("client_category") or "").strip(),
            "regime": str(record.get("obs_regime") or "").strip(),
            "frame": str(record.get("hips_frame") or "").strip(),
            "tile_formats": str(record.get("hips_tile_format") or "").split(),
            "kind": kind,
            "max_order": max_order,
        })
    surveys.sort(key=lambda s: (s["category"].lower(), s["title"].lower()))
    return surveys


def _load_hips_registry_sync(refresh: bool = False) -> list[dict]:
    """The registry, from disk when it is fresh enough and from CDS otherwise."""
    cache = _hips_registry_cache_path()
    if not refresh:
        try:
            # Everything about reading the cache is best-effort: an unreadable
            # file, one that vanishes between the stat and the read, or one
            # that no longer parses is a cache miss, not a failed request.
            age = time.time() - cache.stat().st_mtime
            if 0.0 <= age < _HIPS_REGISTRY_TTL_SECONDS:
                return _parse_hips_registry(cache.read_bytes())
        except (OSError, ValueError):
            pass

    payload = _hips_fetch_sync(_HIPS_REGISTRY_URL)
    surveys = _parse_hips_registry(payload)
    temporary: _Path | None = None
    try:
        # Written through a temporary file in the same directory and renamed
        # into place, so a write that stops halfway cannot leave a truncated
        # document where the last good copy was, and two of them at once cannot
        # interleave. This is about partial writes, not power loss: a
        # disposable cache does not warrant fsync.
        cache.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=cache.parent, delete=False) as handle:
            temporary = _Path(handle.name)
            handle.write(payload)
        os.replace(temporary, cache)
        temporary = None
    except OSError:
        pass                  # an unwritable cache only costs us the next fetch
    finally:
        if temporary is not None:
            # The rename never happened; do not leave the fragment behind.
            try:
                temporary.unlink()
            except OSError:
                pass
    return surveys


def _parse_hips_properties(text: str) -> dict[str, str]:
    """Parse a Java-style `.properties` file as used by the HiPS standard."""
    props: dict[str, str] = {}
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#") or line.startswith("!"):
            continue
        if "=" in line:
            key, _, value = line.partition("=")
            props[key.strip()] = value.strip()
    return props


def _best_tile_formats(props: dict[str, str]) -> list[str]:
    """Return tile formats ordered by preference (PNG → JPEG → FITS)."""
    raw = props.get("hips_tile_format", "jpeg")
    found = [f.strip().lower() for f in raw.replace(",", " ").split()]
    preference = ["png", "jpeg", "jpg", "fits"]
    return sorted(set(found), key=lambda f: preference.index(f) if f in preference else 99)


def _tile_url(base_url: str, order: int, pix: int, fmt: str) -> str:
    dir_num = (pix // 10000) * 10000
    ext = "jpg" if fmt in ("jpeg", "jpg") else fmt
    return f"{base_url}/Norder{order}/Dir{dir_num}/Npix{pix}.{ext}"


def _allsky_url(base_url: str, order: int, fmt: str) -> str:
    ext = "jpg" if fmt in ("jpeg", "jpg") else fmt
    return f"{base_url}/Norder{order}/Allsky.{ext}"


def _tile_cache_path(survey_id: str, order: int, pix: int, fmt: str) -> _Path:
    return _HIPS_CACHE_DIR / survey_id / str(order) / f"{pix}.{fmt}"


def _allsky_cache_path(survey_id: str, order: int, fmt: str) -> _Path:
    return _HIPS_CACHE_DIR / survey_id / f"allsky_{order}.{fmt}"


# The sky frames a HiPS can be tiled in. Anything else in the registry is a
# planetary body, not a sky, and has no place in a celestial viewer.
_HIPS_SKY_FRAMES = ("equatorial", "galactic", "ecliptic")

_ASTROPY_FRAMES = {
    "galactic": "galactic",
    "ecliptic": "barycentricmeanecliptic",
}


def _hips_frame_to_icrs(frame: str, lon_deg, lat_deg):
    """Longitudes/latitudes in a survey's own frame → ICRS RA/Dec."""
    target = _ASTROPY_FRAMES.get((frame or "").lower())
    if target is None:
        return np.asarray(lon_deg, dtype=float), np.asarray(lat_deg, dtype=float)
    from astropy.coordinates import SkyCoord  # noqa: PLC0415
    import astropy.units as u  # noqa: PLC0415

    coords = SkyCoord(np.asarray(lon_deg, dtype=float) * u.deg,
                      np.asarray(lat_deg, dtype=float) * u.deg,
                      frame=target).icrs
    return coords.ra.deg, coords.dec.deg


def _icrs_to_hips_frame(frame: str, ra_deg: float, dec_deg: float) -> tuple[float, float]:
    """ICRS RA/Dec → the longitude/latitude a survey's own tiles are indexed by."""
    target = _ASTROPY_FRAMES.get((frame or "").lower())
    if target is None:
        return float(ra_deg), float(dec_deg)
    from astropy.coordinates import SkyCoord  # noqa: PLC0415
    import astropy.units as u  # noqa: PLC0415

    coords = SkyCoord(float(ra_deg) * u.deg, float(dec_deg) * u.deg,
                      frame="icrs").transform_to(target)
    return float(coords.spherical.lon.deg), float(coords.spherical.lat.deg)


def _get_tiles_for_fov(
    ra_deg: float, dec_deg: float, fov_deg: float, order: int, frame: str = "equatorial",
    radius_deg: float = 0.0,
) -> list[dict]:
    """HEALPix NESTED tiles covering the given FOV, in ICRS.  Requires healpy.

    A HiPS is tiled in its own frame, and rather more than half the registry is
    galactic. The viewport asks in ICRS and draws in ICRS, so the centre is
    converted into the survey's frame to choose the tiles, and every position
    that comes back is converted out of it again — without which a galactic
    survey landed its tiles wherever those numbers happened to fall on an
    equatorial sky, tens of degrees from the right place.
    """
    nside = _hp.order2nside(order)
    lon_deg, lat_deg = _icrs_to_hips_frame(frame, ra_deg, dec_deg)
    # Centre unit vector, in the survey's own frame
    theta = _math.radians(90.0 - lat_deg)
    phi   = _math.radians(lon_deg)
    vec   = _hp.ang2vec(theta, phi)
    # The radius the client measured for its own viewport when it sent one:
    # only it knows the aspect ratio and the projection, and a 10 degree field
    # in a 600x1200 window reaches 11 degrees at the corner while half the
    # field of view with a sqrt(2) margin gives 7.1. The old estimate remains
    # the fallback for a caller that says nothing.
    radius_rad = _math.radians(radius_deg if radius_deg and radius_deg > 0
                               else fov_deg / 2.0 * 1.42)
    if radius_rad >= _math.pi:
        # A disc that large is the whole sphere, and query_disc will not take a
        # radius above pi. The all-sky projections ask for exactly this.
        pixels = np.arange(12 * nside * nside, dtype=np.int64)
    else:
        pixels = _hp.query_disc(nside, vec, radius_rad, nest=True, inclusive=True)

    pixels = [int(p) for p in pixels]
    if not pixels:
        return []

    # Gather every position first, so a frame conversion is one vectorised call
    # rather than five per tile.
    lons: list[float] = []
    lats: list[float] = []
    for p in pixels:
        theta_c, phi_c = _hp.pix2ang(nside, p, nest=True)
        lons.append(_math.degrees(phi_c))
        lats.append(90.0 - _math.degrees(theta_c))

        corners = _hp.boundaries(nside, p, step=1, nest=True)  # shape (3,4)
        for i in range(4):
            lons.append(_math.degrees(_math.atan2(corners[1, i], corners[0, i])))
            lats.append(90.0 - _math.degrees(_math.acos(
                max(-1.0, min(1.0, corners[2, i])))))

    ra_all, dec_all = _hips_frame_to_icrs(frame, lons, lats)

    result = []
    for index, p in enumerate(pixels):
        base = index * 5
        result.append({
            "pix": p,
            "order": order,
            "ra_center": float(ra_all[base]),
            "dec_center": float(dec_all[base]),
            "corners_ra": [float(ra_all[base + 1 + i]) for i in range(4)],
            "corners_dec": [float(dec_all[base + 1 + i]) for i in range(4)],
        })
    return result


def _normalize_target_name(name: str) -> str:
    """Case- and whitespace-insensitive key so 'M31', 'm31' and '  M31  '
    (and 'NGC 224' vs '  ngc  224 ') share one cache entry."""
    return " ".join((name or "").split()).lower()


@functools.lru_cache(maxsize=128)
def _resolve_target_cached(norm_name: str) -> dict:
    """Actual Sesame resolution, LRU-cached by normalized name. Only two outcomes are
    kept: a position, and "no resolver knows this name" (so a bad name is not asked
    again on every call); the same dict object is returned on a cache hit. Anything
    else (every host down, a refusal, a bug) is raised through the cache, so it is
    not remembered and the next call asks again."""
    try:
        ra_deg, dec_deg, base = sesame_resolve(norm_name)
    except NameNotFound as exc:
        return {
            "valid": False, "error": str(exc),
            "ra_deg": 0.0, "dec_deg": 0.0, "resolved_name": "", "source": "",
        }
    logger.debug("[resolve] %r resolved by %s", norm_name, base)
    return {
        "valid": True, "error": "",
        "ra_deg": ra_deg, "dec_deg": dec_deg,
        "resolved_name": norm_name, "source": "sesame",
    }


def _resolve_target_sync(name: str) -> dict:
    try:
        return _resolve_target_cached(_normalize_target_name(name))
    except Exception as exc:  # noqa: BLE001 — reported to the caller, not cached
        if not isinstance(exc, CatalogueUnavailable):
            logger.warning("[resolve] %r failed: %s", name, exc)
        return {"valid": False, "error": str(exc), "ra_deg": 0.0, "dec_deg": 0.0,
                "resolved_name": "", "source": ""}


def clear_resolver_cache() -> None:
    """Invalidate all cached name→coordinate resolutions."""
    _resolve_target_cached.cache_clear()


@functools.lru_cache(maxsize=32)
def _load_overlay_csv(path: str, version: str = "") -> pd.DataFrame:
    """Read and parse a catalogue CSV, caching up to 32 files (LRU eviction).
    ``version`` is the file's :func:`file_identity`: part of the cache key
    only, so a catalogue rewritten on disk is read again, not served stale.
    Comma, tab or semicolon separated, as the classifier saw it (issue #155)."""
    return read_delimited_table(path)


def _catalogue_overlay_sync(
    path: str, ra_center: float, dec_center: float, fov_deg: float,
    ra_field: str, dec_field: str, max_sources: int, radius_deg: float = 0.0,
) -> dict:
    try:
        # Client-supplied path: confine it like every other filesystem read
        # (data_roots), or a shared backend would serve any readable CSV.
        csv_path = str(_normalize_path(path))
        df = _load_overlay_csv(csv_path, file_identity(csv_path))
    except Exception as exc:
        return {"valid": False, "error": f"Cannot read CSV '{path}': {exc}",
                "sources": [], "total_in_view": 0, "truncated": False}

    # Auto-detect RA/Dec column names
    if not ra_field:
        ra_field = next((c for c in _RA_CANDIDATES  if c in df.columns), "")
    if not dec_field:
        dec_field = next((c for c in _DEC_CANDIDATES if c in df.columns), "")

    if not ra_field or not dec_field:
        return {"valid": False,
                "error": f"Cannot detect RA/Dec columns. Available: {list(df.columns)[:20]}",
                "sources": [], "total_in_view": 0, "truncated": False}

    ra_col  = pd.to_numeric(df[ra_field],  errors="coerce")
    dec_col = pd.to_numeric(df[dec_field], errors="coerce")

    # Angular separation, not a bounding box in right ascension. The box was
    # described as conservative and is not: it widens RA by the cosine of the
    # *centre's* declination, so a view centred at +85 degrees with a 20 degree
    # field threw away a source 6 degrees from the centre because its right
    # ascension was on the other side of the pole. Near a pole every RA is in
    # view, and no interval in RA says so.
    # The radius the client measured, when it sent one: only it knows the
    # viewport's aspect ratio and projection, and a field of view across the
    # width says nothing about how far the corners reach. 0.6 x fov is the
    # fallback for a caller that does not say.
    radius = float(radius_deg) if radius_deg and radius_deg > 0 else fov_deg * 0.6
    radius = min(180.0, max(0.0, radius))

    lam  = np.radians(ra_col.to_numpy(dtype=float))
    phi  = np.radians(dec_col.to_numpy(dtype=float))
    lam0 = _math.radians(ra_center)
    phi0 = _math.radians(dec_center)
    with np.errstate(invalid="ignore"):
        cos_sep = (_math.sin(phi0) * np.sin(phi)
                   + _math.cos(phi0) * np.cos(phi) * np.cos(lam - lam0))
        # Rounding can put the cosine a hair outside [-1, 1], which at a radius
        # of 180 degrees dropped the antipode of the view centre from a
        # whole-sky selection.
        cos_sep = np.clip(cos_sep, -1.0, 1.0)
        if radius >= 180.0:
            keep = np.isfinite(cos_sep)
        else:
            keep = cos_sep >= _math.cos(_math.radians(radius))
        # A row with an unreadable position gives NaN, which compares false and
        # is dropped, exactly as it was before.
        mask = pd.Series(keep, index=df.index)

    filtered  = df[mask]
    total     = int(len(filtered))
    truncated = total > max_sources
    if truncated:
        # Spatial sub-sampling: every N-th row to keep uniform coverage
        step     = max(1, total // max_sources)
        filtered = filtered.iloc[::step].head(max_sources)

    sources = []
    for r, d in zip(filtered[ra_field], filtered[dec_field]):
        try:
            fr, fd = float(r), float(d)
            if np.isfinite(fr) and np.isfinite(fd):
                sources.append({"ra": fr, "dec": fd})
        except (ValueError, TypeError):
            pass

    return {"valid": True, "error": "", "sources": sources,
            "total_in_view": total, "truncated": truncated}
