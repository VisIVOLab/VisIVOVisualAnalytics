"""Ray-traced particle rendering as a task (issue #101): stills and movie
frames of a table of points, rendered by app/particle_raytrace.py on any
backend (it needs no GPU and no server-side rendering).

A task renders one frame per camera it is given. The frames are 8-bit PNGs
in the workspace; a still keeps its light (the floating-point image before
the tone curve) too, so it can be graded again (``/tone``) or saved as FITS
without rendering it again. A movie's exposure is fixed on its first frame,
so its brightness does not flicker from frame to frame.
"""
from __future__ import annotations

import asyncio
import contextlib
import hashlib
import io
import logging
import math
import os
import shutil
import json
import threading
import time
from collections import OrderedDict
from pathlib import Path
from typing import Literal

import numpy as np
from fastapi import APIRouter, Depends, Header, HTTPException
from fastapi.responses import FileResponse, Response
from pydantic import BaseModel, Field

from ..auth import verify_token
from ..dependencies import _require_dataset, get_exports_dir
from ..product_cache import dataset_identity
from ..response_headers import (X_EXPOSURE, X_PARTICLE_CLIPPED, X_PARTICLE_COUNT,
                                X_PARTICLE_DROPPED, X_PARTICLE_FIELDS, X_PARTICLE_ORIGIN,
                                X_PARTICLE_SCALE, X_PARTICLE_STEP, X_PROJECTED_KERNEL,
                                X_PROJECTED_UNIT, X_PROJECTED_VALUE_UNIT, X_RENDER_MS, X_SPH_KERNEL,
                                X_TASK_ID)
from ..schemas import TaskCreateResponse
from ..sessions import Session, get_session
from ..tasks import TASKS
from .. import work_scope
from ..compute.abort import ComputationAborted

router = APIRouter(tags=["particle-render"])
logger = logging.getLogger("visivo.backend")
_auth = Depends(verify_token)

_SOLID = (0.8, 0.85, 1.0)   # the point session's colour without a field


class RaytraceCamera(BaseModel):
    position: tuple[float, float, float]
    focal_point: tuple[float, float, float]
    view_up: tuple[float, float, float]
    view_angle: float = Field(30.0, gt=0.0, lt=180.0)
    parallel: bool = False
    parallel_scale: float = Field(1.0, gt=0.0)


class RaytraceColour(BaseModel):
    """The point viewer's colours: a column through the client's own colour
    function (``points``: ``[[x, r, g, b], …]``, as the point session takes
    it) or a named map; no field, one colour."""
    field: str | None = None
    points: list[list[float]] | None = None
    lut: str = "Inferno"
    min: float | None = None
    max: float | None = None
    log: bool = False


class RaytraceTone(BaseModel):
    exposure: float | None = Field(None, gt=0.0)   # None: automatic
    ev: float = Field(0.0, ge=-20.0, le=20.0)      # stops over that exposure
    # A projected map: the decades of density its brightness spans (None: from
    # the 1st to the 99.9th percentile of the lit pixels).
    decades: float | None = Field(None, gt=0.0, le=20.0)
    curve: Literal["asinh", "log", "exponential", "linear"] = "asinh"
    stretch: float = Field(10.0, gt=0.0, le=1.0e6)
    gamma: float = Field(2.2, gt=0.0, le=10.0)
    saturation: float = Field(1.0, ge=0.0, le=4.0)


class ParticleRenderRequest(BaseModel):
    dataset_id: str
    # The position columns; empty: the table's own (a sky catalogue's are the
    # computed @x/@y/@z, placed by ``sky``).
    x: str | None = None
    y: str | None = None
    z: str | None = None
    sky: dict | None = None       # {"frame", "distance_mode", "cosmology"}
    filters: list[dict] = []
    colour: RaytraceColour = RaytraceColour()
    # Each particle's size: a column (a smoothing length), or estimated from
    # its ``neighbours`` nearest particles; times ``radius_scale``.
    radius_field: str | None = None
    # ``auto``: a request that names no radius column is sized by the
    # snapshot component's own smoothing lengths when it has them (Gadget's
    # HSML), else by the neighbours (issue #728); ``neighbours``: always by the
    # neighbours, a visual smoothing the HSML would otherwise replace.
    size_from: Literal["auto", "neighbours"] = "auto"
    radius_scale: float = Field(1.0, gt=0.0, le=1.0e3)
    neighbours: int = Field(32, ge=1, le=512)
    # The period of the three position axes, for the neighbours of a periodic
    # box found across its faces: None the table's own (a periodic Gadget
    # snapshot's BoxSize), 0 none.
    period: float | None = Field(None, ge=0.0)
    # Its light: a column (``intensity_log10``: the column holds log10 of
    # it), or the same for every particle; a ``density`` or an amount
    # ``per_particle`` (app/particle_raytrace.py).
    intensity_field: str | None = None
    intensity_log10: bool = False
    # Contrast: the light raised to this power. Above 1 the faint, diffuse
    # particles fade and the dense structure stands out (2: a gas's density
    # squared, as an emissivity ∝ ρ² would show it).
    intensity_power: float = Field(1.0, gt=0.0, le=8.0)
    quantity: Literal["density", "per_particle"] = "per_particle"
    absorption: float = Field(0.0, ge=0.0, le=50.0)
    # ``light``: a 3-D render, the particles emitting and absorbing light.
    # ``projected``: a map of the projected density (the light, as a mass),
    # as cosmological simulations are shown: no perspective, within ``slab``
    # of the focal plane (data units; None: all), coloured by ``colour_by``.
    mode: Literal["light", "projected"] = "light"
    slab: float | None = Field(None, gt=0.0)
    # The hue of a projected map: the density itself (through ``colour.lut``),
    # the mean of the colour column (through the view's colours), or the
    # local velocity dispersion (through ``colour.lut``, from ``velocity``,
    # or the columns named VX/VY/VZ).
    colour_by: Literal["density", "colour", "velocity_dispersion"] = "density"
    velocity: tuple[str, str, str] | None = None
    # The kernel a projected map draws each particle with (issue #477): the
    # cubic spline M4, Wendland C4 or C6 integrated along the line of sight, of
    # support H the smoothing length, or the Gaussian of the 3-D render.
    # ``auto``: M4 when the size is an SPH code's smoothing-length column
    # (_SPH_LENGTHS), else the Gaussian, so other tables look as they did.
    kernel: Literal["auto", "m4", "wendland_c4", "wendland_c6", "gauss"] = "auto"
    width: int = Field(1920, ge=16, le=8192)
    height: int = Field(1080, ge=16, le=8192)
    cameras: list[RaytraceCamera] = Field(..., min_length=1, max_length=7200)
    tone: RaytraceTone = RaytraceTone()


# The stop flags of the renders running: a frame loop on a worker thread
# checks its own between frames (cancelling the asyncio task does not reach it).
_STOPS: dict[str, threading.Event] = {}


def _render_dir(task_id: str) -> Path:
    # Hidden: the workspace listings skip it; the client saves what it keeps.
    return get_exports_dir() / ".renders" / task_id


def _colours(columns, rows: np.ndarray, colour: RaytraceColour) -> np.ndarray:
    """(N, 3) RGB in [0, 1], through the lookup table the point session uses."""
    from ..render_session._common import _build_color_tf, _parse_tf_points  # noqa: PLC0415
    from ..render_session.points import _sampled_lut  # noqa: PLC0415
    if not colour.field:
        return np.tile(np.array(_SOLID, dtype=np.float32), (len(rows), 1))
    if colour.field not in columns:
        raise ValueError(f"Unknown colour field: {colour.field!r}")
    values = np.asarray(columns[colour.field][rows], dtype=np.float64)
    finite = values[np.isfinite(values)]
    lo, hi = (float(finite.min()), float(finite.max())) if finite.size else (0.0, 1.0)
    if colour.log:
        # A log scale starts at the smallest positive value when the column
        # reaches zero (a temperature, a density with empty cells).
        positive = finite[finite > 0]
        lo = float(positive.min()) if positive.size else lo
    cmin = colour.min if colour.min is not None else lo
    cmax = colour.max if colour.max is not None else hi
    if not cmax > cmin:
        cmin, cmax = lo, (hi if hi > lo else lo + 1.0)
    log = bool(colour.log) and cmin > 0
    if colour.points:
        # The client's own colours, placed at data values (on its log scale
        # when it has one).
        import vtk  # noqa: PLC0415
        ctf = vtk.vtkColorTransferFunction()
        for x, r, g, b in _parse_tf_points(colour.points, 4):
            ctf.AddRGBPoint(x, r, g, b)
        if log:
            ctf.SetScale(1)
        lut = _sampled_lut(ctf, cmin, cmax, log)
    elif log:
        # A named map runs evenly over its range: on a log scale, over the
        # logarithms. Values at or below zero take its lowest colour.
        with np.errstate(divide="ignore", invalid="ignore"):
            values = np.log10(np.maximum(values, cmin))
        cmin, cmax = math.log10(cmin), math.log10(cmax)
        lut = _sampled_lut(_build_color_tf(colour.lut, cmin, cmax), cmin, cmax, False)
    else:
        lut = _sampled_lut(_build_color_tf(colour.lut, cmin, cmax), cmin, cmax, False)
    from vtk.util.numpy_support import numpy_to_vtk, vtk_to_numpy  # noqa: PLC0415
    rgba = vtk_to_numpy(lut.MapScalars(numpy_to_vtk(values.astype(np.float32), deep=True), 0, -1))
    return (rgba[:, :3].astype(np.float32) / 255.0)


# The neighbour search is most of what preparing a big table costs (about 90 s
# for the gas of a 45 M-particle snapshot), and the sizes it gives depend on the
# rows, the axes, the sky frame, the period and the neighbour count alone: not on
# the mode, the kernel, the light or the colours. A view switched from the light to
# the projected map (or back) asks for the same sizes again, and is answered from
# here instead of searching again (#642). Two entries, as _PREPARED keeps two views.
#
# A search that took long is kept on disk as well (issue #728), in the workspace
# (never beside the data: a cluster's data root is read-only), so a second view
# after the first was evicted, a restarted backend or another worker process does
# not search again either. The file is named from the same key, whose files'
# versions (path, size, times) change with the table: a rewritten snapshot misses.
_NEIGHBOUR_SIZES: OrderedDict[str, np.ndarray] = OrderedDict()
_NEIGHBOUR_SIZES_KEEP = 2
_NEIGHBOUR_LOCK = threading.Lock()
#: The searches under way, by key: ``[lock, waiters]``. A second request for
#: the same rows waits for the first and reads its sizes, instead of running the
#: same search beside it (two views of one table, a preview and a still).
_NEIGHBOUR_FLIGHT: dict[str, list] = {}
#: A search shorter than this is not worth a file: it is redone as fast as read.
NEIGHBOUR_DISK_MIN_SECONDS = 2.0
#: The disk cache's size, in GiB (``VISIVO_NEIGHBOUR_CACHE_GB``; 0 turns it off):
#: 4 bytes a particle, so a gas of 200 million particles is 0.8 GB. Small by
#: default: with no workspace set the files go to a home folder that may be
#: quota-bound; a site with room for more raises it.
NEIGHBOUR_DISK_GIB = 2.0
#: A temporary file older than this is a writer that died: swept.
NEIGHBOUR_TMP_STALE_SECONDS = 3600.0
_NEIGHBOUR_FORMAT = "neighbour-sizes-1"


def _neighbour_sizes_key(entry: dict, req: ParticleRenderRequest, axes, spec) -> str | None:
    """What shapes the sizes of the neighbour search, or None when the table has
    no identity to hold them against (a point session's, which passes no entry)."""
    identity = dataset_identity(entry) if entry else ""
    if not identity:
        return None
    # Not the dataset id: it is the session's name for the files the identity and the
    # spec already name, and a backend that registers them again gives another.
    fields = req.model_dump(include={"sky", "filters", "neighbours", "period"})
    # The table spec too: it carries the coordinate fields, format and byte order a
    # re-registered dataset may change under the same files.
    return (_NEIGHBOUR_FORMAT + identity
            + json.dumps([fields, list(axes), spec], sort_keys=True, default=str))


def _neighbour_limit() -> float:
    """The disk cache's size in bytes (0: off)."""
    try:
        return max(0.0, float(os.environ.get("VISIVO_NEIGHBOUR_CACHE_GB", NEIGHBOUR_DISK_GIB))) * 2 ** 30
    except ValueError:
        return NEIGHBOUR_DISK_GIB * 2 ** 30


def _neighbour_file(key: str) -> Path | None:
    if _neighbour_limit() <= 0:
        return None
    from .. import dependencies  # noqa: PLC0415 - the workspace, as the app's other caches find it
    return (dependencies.get_exports_dir() / ".neighbour_sizes"
            / (hashlib.sha256(key.encode()).hexdigest()[:32] + ".npy"))


def _read_neighbour_sizes(key: str, count: int) -> np.ndarray | None:
    """The sizes kept on disk for ``key``, when there are some for ``count``
    particles; a file that cannot be read (cut short, another size) is a miss."""
    path = _neighbour_file(key)
    if path is None or not path.is_file():
        return None
    try:
        sizes = np.load(path, allow_pickle=False)
        if sizes.dtype == np.float32 and sizes.shape == (count,):
            os.utime(path)   # used just now: the last to be evicted
            return sizes
    except (OSError, ValueError, EOFError):
        pass
    with contextlib.suppress(OSError):
        path.unlink()
    return None


def _write_neighbour_sizes(key: str, sizes: np.ndarray) -> None:
    """Keep ``sizes`` on disk under ``key`` (written aside and renamed, so a
    reader never sees half a file), and evict the least recently used files
    above the size limit. Best effort: a full or read-only workspace only costs
    the next search."""
    path = _neighbour_file(key)
    limit = _neighbour_limit()
    if path is None or sizes.nbytes > limit:
        return
    tmp = path.with_name(f".{path.stem}.{os.getpid()}.{threading.get_ident()}.tmp")
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(tmp, "wb") as fh:
            np.save(fh, np.ascontiguousarray(sizes, dtype=np.float32), allow_pickle=False)
        os.replace(tmp, path)
        _evict_neighbour_files(path, limit)
    except OSError:
        with contextlib.suppress(OSError):
            tmp.unlink()


def _evict_neighbour_files(keep: Path, limit: float) -> None:
    """Bring the folder of ``keep`` under ``limit`` bytes, the least recently
    used first (``keep`` stays). Temporary files count in the total (a writer
    in progress occupies the space it will fill), and one older than
    NEIGHBOUR_TMP_STALE_SECONDS is a writer that died: removed."""
    now = time.time()
    files = []
    for f in keep.parent.iterdir():
        try:
            st = f.stat()
        except OSError:
            continue
        if f.suffix == ".tmp":
            if now - st.st_mtime > NEIGHBOUR_TMP_STALE_SECONDS:
                with contextlib.suppress(OSError):
                    f.unlink()
                continue
            files.append((float("inf"), st.st_size, f))   # in use: counted, never evicted here
        elif f.suffix == ".npy":
            files.append((st.st_mtime, st.st_size, f))
    total = sum(size for _, size, _ in files)
    for stamp, size, old in sorted(files, key=lambda t: t[0]):
        if total <= limit or stamp == float("inf"):
            break
        if old == keep:
            continue
        with contextlib.suppress(OSError):
            old.unlink()
            total -= size


def _neighbour_radius(entry: dict, req: ParticleRenderRequest, axes, spec, search,
                      count: int | None = None) -> np.ndarray:
    """``search()``'s sizes, from the last searches of the same rows when there
    are some, else from the workspace's files; ``count``: the particles it sizes."""
    key = _neighbour_sizes_key(entry, req, axes, spec)
    if key is None:
        return search()

    def remembered() -> np.ndarray | None:
        with _NEIGHBOUR_LOCK:
            if key in _NEIGHBOUR_SIZES:
                _NEIGHBOUR_SIZES.move_to_end(key)
                return _NEIGHBOUR_SIZES[key]
        return None

    sizes = remembered()
    if sizes is not None:
        return sizes
    with _NEIGHBOUR_LOCK:
        flight = _NEIGHBOUR_FLIGHT.setdefault(key, [threading.Lock(), 0])
        flight[1] += 1
    try:
        with flight[0]:
            # One search for the key at a time: whoever waited finds the sizes
            # of the one that ran.
            sizes = remembered()
            if sizes is not None:
                return sizes
            sizes = _read_neighbour_sizes(key, count) if count is not None else None
            if sizes is None:
                started = time.monotonic()
                sizes = search()
                if time.monotonic() - started >= NEIGHBOUR_DISK_MIN_SECONDS:
                    _write_neighbour_sizes(key, sizes)
            with _NEIGHBOUR_LOCK:
                _NEIGHBOUR_SIZES[key] = sizes
                while len(_NEIGHBOUR_SIZES) > _NEIGHBOUR_SIZES_KEEP:
                    _NEIGHBOUR_SIZES.popitem(last=False)
            return sizes
    finally:
        with _NEIGHBOUR_LOCK:
            flight[1] -= 1
            if not flight[1]:
                _NEIGHBOUR_FLIGHT.pop(key, None)


def _identity_entry(spec: str) -> dict:
    """The entry :func:`dataset_identity` reads, for a caller that holds only
    the table ``spec`` (the point session, the splat widths): the file or files
    the table reads, so its neighbour sizes are cached by their version too."""
    if str(spec).startswith("{"):
        try:
            return {"paths": list(json.loads(spec).get("paths") or [])}
        except (ValueError, AttributeError):
            return {}
    return {"path": str(spec)}


def _prepare(entry: dict, req: ParticleRenderRequest, columns: tuple[str, ...] = (),
             *, sizes_only: bool = False, spec: str | None = None) -> dict:
    """Positions, sizes, colours and light of the particles drawn; with
    ``columns``, those of them the table has, of the same rows (``"columns"``,
    float64), for a caller that weighs the particles itself
    (app/routers/particle_layers.py). ``sizes_only``: stop once the sizes are
    made, and return the rows drawn with their sizes in the table's units
    (``"rows"``, ``"radius"``, ``"num_rows"``), for the
    interactive splats (issue #603), which size theirs as this view does.
    ``spec``: the table to open, for a caller that holds none of the
    dataset's entry (the point session)."""
    from ..particle_raytrace import normalised_light, smoothing_lengths  # noqa: PLC0415
    from ..point_sample import place_rows  # noqa: PLC0415
    from ..point_table import filter_mask, open_point_table, sky_arguments  # noqa: PLC0415
    from .render import point_table_spec  # noqa: PLC0415
    spec = spec or point_table_spec(entry)
    if spec is None:
        raise ValueError("Ray-traced rendering needs a table of points.")
    table = open_point_table(spec)
    component = _snapshot_component(spec)
    req = with_default_size(req, table.columns, component)
    req, kernel_source = with_run_kernel(req, component)
    if req.sky and table.sky is not None:
        table.set_sky_positions(*sky_arguments(req.sky))
    axes = (req.x or table.axes[0], req.y or table.axes[1], req.z or table.axes[2])
    for name in axes:
        if name not in table.columns:
            raise ValueError(f"Unknown position field: {name!r}")
    # The population drawn (by every filter but those on the position: in a
    # catalogue mixing gas and stars, the only way to choose a species) and
    # the cut of it the position filters make: the smoothing lengths of a
    # cut's particles take their neighbours from the whole population.
    spatial, other = _split_filters(req.filters, axes)
    population = np.arange(table.num_rows, dtype=np.int64)
    if other:
        population = population[filter_mask(table.columns, other, population)]
    rows = population[filter_mask(table.columns, spatial, population)] if spatial else population
    # Float32 coordinates local to the rows and their map back to the
    # table's, in float64 (point_sample.place_rows, as the remote point
    # session and the VR page read them): a float32 cast of the positions
    # merged 1e9, 1e9 + 1 and 1e9 + 2 into one particle. Still 12 bytes a
    # particle; a row without a finite position within float32's range is
    # left out, as before. One scale on every axis (uniform_scale), so the
    # kernels stay round: 1 unless an axis's offsets could not keep their
    # precision (a span beyond float32's range or below 1e-30).
    from ..render_session.points import uniform_scale  # noqa: PLC0415
    with work_scope.stage("Reading positions", 0.0, 0.3):
        placed = uniform_scale(place_rows(table.columns, axes, rows))
    rows, pos = placed.rows, placed.xyz
    origin, scale = placed.origin.copy(), float(placed.scale[0])
    del placed
    periods = _axis_periods(table.columns, axes, req.period)
    boxsize = [p / scale if p else 0.0 for p in periods]
    if req.intensity_field and req.intensity_field not in table.columns:
        raise ValueError(f"Unknown intensity field: {req.intensity_field!r}")
    # A snapshot's projected map weighs its particles by their mass unless
    # told otherwise: a surface density, in Msun/kpc^2 (issue #393).
    weight = req.intensity_field or (
        "mass" if req.mode == "projected" and component is not None
        and "mass" in table.columns else None)
    if not len(rows):
        raise ValueError("No particle to draw: no row has a position and a positive intensity.")
    # A component that declares the size of its rows (the cells of an AMR mesh,
    # app/amr_cells.py: their side) is drawn with it, not with a size
    # estimated from the neighbours; a radius field the request names wins.
    radius_field = req.radius_field
    declared = None
    if not radius_field and component is not None:
        declared = getattr(component, "size_column", None)
        if declared not in table.columns:
            declared = None
        radius_field = declared
    if radius_field:
        if radius_field not in table.columns:
            raise ValueError(f"Unknown radius field: {radius_field!r}")
        radius = np.asarray(table.columns[radius_field][rows], dtype=np.float32)
        positive = np.isfinite(radius) & (radius > 0)
        if not positive.any():
            raise ValueError(f"The radius field {radius_field!r} has no positive value.")
        radius = np.where(positive, radius, radius[positive].min())
        if scale != 1.0:   # the table's units, into the local frame's
            # In float64: a scale above float32's range (a span up to 6.8e38)
            # would be inf in float32 and turn every radius into 0.
            radius = (radius.astype(np.float64) / float(scale)).astype(np.float32)
    else:
        # Before the light leaves rows out: a particle's neighbours are its
        # population's, whatever their intensity (a zero SFR, a blank).
        with work_scope.stage("Sizing the particles", 0.3, 0.9):
            radius = _neighbour_radius(
                entry or _identity_entry(spec), req, axes, spec,
                lambda: smoothing_lengths(pos, req.neighbours, boxsize=boxsize,
                                          region=_region(table.columns, axes, population,
                                                         origin, scale, periods)
                                          if spatial else None),
                count=len(pos))
    sigma = None
    if req.mode == "projected" and req.colour_by == "velocity_dispersion":
        from ..particle_raytrace import velocity_dispersion  # noqa: PLC0415
        names = req.velocity or _velocity_columns(table.columns)
        if names is None or any(n not in table.columns for n in names):
            raise ValueError("No velocity columns (VX, VY, VZ) for the velocity dispersion.")
        vel = np.stack([np.asarray(table.columns[n][rows], dtype=np.float32) for n in names],
                       axis=1)
        sigma = velocity_dispersion(
            pos, np.nan_to_num(vel), req.neighbours, boxsize=boxsize,
            region=_region(table.columns, axes, population, origin, scale, periods,
                           names) if spatial else None)
    work_scope.note("Weighing the light and colouring the particles")
    if weight:
        light, keep, stats = normalised_light(table.columns[weight][rows],
                                              bool(req.intensity_field and req.intensity_log10),
                                              req.intensity_power)
        rows, pos, radius = rows[keep], pos[keep], radius[keep]
        sigma = sigma[keep] if sigma is not None else None
    else:
        light = np.ones(len(rows), dtype=np.float32)
        stats = {"dropped_rows": 0, "clipped_rows": 0, "light_span_decades": 0.0}
    light_unit = stats.pop("light_unit", 1.0)
    if not len(rows):
        raise ValueError("No particle to draw: no row has a position and a positive intensity.")
    kernel = _projected_kernel(req)
    # An estimated length is half the distance to the neighbours-th particle:
    # an SPH kernel's support reaches that particle.
    # A declared cell side is drawn as a kernel of the rms width
    # particle_raytrace.CELL_RMS of it.
    if declared:
        from ..particle_raytrace import cell_radius_factor  # noqa: PLC0415
        support = cell_radius_factor(kernel)
    else:
        support = 2.0 if kernel != "gauss" and not radius_field else 1.0
    radius = (radius * (req.radius_scale * support)).astype(np.float32)
    # A 3-D render draws a Gaussian, not the SPH kernel: of the width whose
    # projected second moment is the kernel's (0.387 H for M4, 0.289 H for
    # Wendland C6), not of width H, the kernel's support (issue #728). The same
    # widths size the interactive splats (/v1/particle_render/lengths), which
    # draw "the ray-traced widths".
    width = _light_width(req, radius_field)
    if width != 1.0:
        radius = (radius * np.float32(width)).astype(np.float32)
    if sizes_only:
        # Back in the table's units, in float64 so a scale beyond float32's
        # range does not overflow; float32 again for the wire.
        return {"rows": rows, "num_rows": int(table.num_rows),
                "radius": (radius.astype(np.float64) * scale).astype(np.float32)}
    # Positions and sizes in the local frame; ``frame`` (origin, scale) maps
    # it to the table's coordinates, table = origin + scale * local, and
    # _local_camera moves the camera into it.
    particles = {"positions": pos, "radius": radius, "intensity": light,
                 "frame": (origin, scale), "stats": stats,
                 "sph_kernel": sph_kernel_header(req, kernel_source)}
    if req.mode == "projected":
        from ..projected_units import map_units  # noqa: PLC0415
        particles["kernel"] = kernel
        particles["map_units"] = map_units(
            component, kernel=kernel, axes=axes, weight=weight, power=req.intensity_power,
            clipped=stats["clipped_rows"], light_unit=light_unit,
            log10=bool(req.intensity_field and req.intensity_log10),
            radius_scale=req.radius_scale, kernel_source=kernel_source,
            smoothing=(f"cell size ({declared})" if declared
                       else f"column {radius_field}" if radius_field
                       else f"{req.neighbours} neighbours" if support == 1.0
                       else f"distance to neighbour {req.neighbours}"),
            colour_by=req.colour_by, value_field=req.colour.field,
            velocity=req.velocity or _velocity_columns(table.columns))
    if req.mode == "light":
        # The interactive GPU view can apply the point viewer's LUT itself.
        # Keep the scalar instead of baking RGB: changing its range, scale or
        # palette then needs no second pass over (and transfer of) the table.
        # Stills and movies still receive RGB and use the reference renderer.
        if getattr(req, "colour_values", False) and req.colour.field:
            if req.colour.field not in table.columns:
                raise ValueError(f"Unknown colour field: {req.colour.field!r}")
            particles["value"] = np.asarray(table.columns[req.colour.field][rows],
                                             dtype=np.float32)
        else:
            particles["colour"] = _colours(table.columns, rows, req.colour)
    elif req.colour_by == "colour" and req.colour.field:
        if req.colour.field not in table.columns:
            raise ValueError(f"Unknown colour field: {req.colour.field!r}")
        particles["value"] = np.asarray(table.columns[req.colour.field][rows], dtype=np.float32)
    elif sigma is not None:
        particles["value"] = sigma
    if columns:
        particles["columns"] = {name: np.asarray(table.columns[name][rows], dtype=np.float64)
                                for name in columns if name in table.columns}
    return particles


#: The names SPH codes' smoothing lengths have as columns: Gadget's HSML (and
#: its stars'), as the snapshot reader names them, and their HDF5 name.
_SPH_LENGTHS = ("hsml", "hsml_stars", "smoothinglength", "smoothing_length")


def sph_length_column(names) -> str | None:
    """The column that holds a table's smoothing lengths (_SPH_LENGTHS, in
    any case), or None."""
    by_lower = {str(n).lower(): n for n in names}
    for wanted in _SPH_LENGTHS:
        if wanted in by_lower:
            return by_lower[wanted]
    return None


def with_default_size(req: ParticleRenderRequest, columns, component) -> ParticleRenderRequest:
    """``req`` sized by the snapshot component's smoothing-length column when it
    names no radius column and has not asked for the neighbours (issue #728).

    The neighbour search is what costs minutes on a large snapshot, and a
    component that declares its smoothing lengths (``smoothing_column``: a
    Gadget gas's HSML, the support radius) already has the physical ones. A
    table that declares none (a catalogue, a VBT, the other formats' columns
    named like one: their convention is not verified, so they are chosen with
    ``radius_field``), or a component with a declared cell size (the AMR cells,
    _prepare), is left as it is. The request that results is the one the
    particles are prepared and cached by, so ``auto`` and the column named give
    one entry."""
    if req.radius_field or req.size_from == "neighbours" or component is None:
        return req
    if getattr(component, "size_column", None):
        return req
    column = getattr(component, "smoothing_column", None)
    return req.model_copy(update={"radius_field": column}) if column in columns else req


def with_run_kernel(req: ParticleRenderRequest, component) -> tuple[ParticleRenderRequest, str]:
    """``(req, source)``: ``req`` with the kernel the run states, when it asks
    for ``auto``, is sized by smoothing lengths and its snapshot names the kernel
    (``component.sph_kernel``: the run's compile options or parameters); and
    where the kernel comes from, for the legend: what the run stated, what the
    request named, or that the cubic spline is assumed (a snapshot's header
    carries no kernel; set it to the run's when it is another)."""
    if not _is_sph_length(req.radius_field):
        return req, ""
    if req.kernel != "auto":
        return req, "chosen"
    stated = getattr(component, "sph_kernel", None)
    if stated:
        return req.model_copy(update={"kernel": stated[0]}), f"stated by the run ({stated[1]})"
    return req, "assumed cubic spline (the run does not state it)"


def sph_kernel_header(req: ParticleRenderRequest, source: str) -> str:
    """``"<kernel>;<source>"`` for the legend, from what ``with_run_kernel`` made of
    ``req``: the kernel drawn, and whether the run stated it (``run``), the request
    named it (``chosen``) or the cubic spline is assumed (``assumed``); "" when the
    particles are not sized by smoothing lengths."""
    if not source:
        return ""
    where = "run" if source.startswith("stated") else "chosen" if source == "chosen" else "assumed"
    return f"{'m4' if req.kernel == 'auto' else req.kernel};{where}"


def _is_sph_length(field: str | None) -> bool:
    return bool(field) and field.lower() in _SPH_LENGTHS


def _light_width(req: ParticleRenderRequest, radius_field: str | None) -> float:
    """The width, per unit of the support H, of the Gaussian a 3-D render draws
    for a particle sized by a smoothing-length column: ``gaussian_width`` of the
    kernel the request names (the cubic spline when it names none; a Gaussian
    asked for, 1). 1 for any
    other size: an estimated length or a cell side is already a Gaussian's."""
    if req.mode != "light" or not _is_sph_length(radius_field):
        return 1.0
    from ..particle_raytrace import gaussian_width  # noqa: PLC0415
    # ``gauss``: a column read as the Gaussian's own h, as asked (width 1).
    return gaussian_width("m4" if req.kernel == "auto" else req.kernel)


def _projected_kernel(req: ParticleRenderRequest) -> str:
    """The kernel ``req`` draws its particles with (particle_raytrace.KERNELS):
    the Gaussian in a 3-D render, else the one asked for, ``auto`` resolved
    (see ParticleRenderRequest.kernel)."""
    if req.mode != "projected":
        return "gauss"
    if req.kernel != "auto":
        return req.kernel
    return "m4" if _is_sph_length(req.radius_field) else "gauss"


def _snapshot_component(spec: str):
    """The component of a snapshot a table of points reads (a Gadget particle
    type, a RAMSES family; None for any other table): what states its units."""
    from ..point_table import COMPONENT_FORMATS, component_format, resolve_component  # noqa: PLC0415
    if str(spec).startswith("{") or component_format(spec) not in COMPONENT_FORMATS:
        return None
    return resolve_component(spec)


def _region(columns, axes, population: np.ndarray, origin, scale: float, periods,
            extra=()):
    """``region(lo, hi)`` for particle_raytrace's neighbour searches: the
    population's positions within [lo, hi] in the particles' local frame,
    then the ``extra`` columns (NaN as 0)."""
    from ..point_table import positions_within  # noqa: PLC0415

    def region(lo, hi):
        out = positions_within(columns, axes, population,
                               origin + scale * np.asarray(lo, dtype=np.float64),
                               origin + scale * np.asarray(hi, dtype=np.float64),
                               periods, extra)
        out[:, :3] = (out[:, :3] - origin) / scale
        return np.nan_to_num(out) if extra else out

    return region


def _split_filters(filters: list[dict], axes) -> tuple[list[dict], list[dict]]:
    """``(position, other)``: the filters that cut the drawn positions (a box
    or a sphere on position columns, a comparison of one) and the rest. An
    inside box over position and other columns is split into its two parts;
    an outside one, or a sphere on any other column, stays among the rest."""
    position, other = [], []
    for f in filters:
        shape = f.get("box") if isinstance(f.get("box"), dict) else f.get("sphere")
        fields = (shape.get("fields") or []) if isinstance(shape, dict) else [f.get("field")]
        on = [name in axes for name in fields]
        if fields and all(on):
            position.append(f)
        elif (any(on) and isinstance(f.get("box"), dict) and f.get("op", "inside") == "inside"
              and len(fields) == len(f["box"].get("min") or []) == len(f["box"].get("max") or [])):
            box = f["box"]
            parts = [{**f, "box": {**box, **{key: [v for v, p in zip(box.get(key) or [], on)
                                                    if p == side]
                                             for key in ("fields", "min", "max")}}}
                     for side in (True, False)]
            position.append(parts[0])
            other.append(parts[1])
        else:
            other.append(f)
    return position, other


def _axis_periods(columns, axes, explicit: float | None) -> list[float | None]:
    """The period of each position axis (app/periodic.py): ``explicit`` (0:
    none) on all three, else the table's own (a periodic snapshot's box)."""
    from ..periodic import selection_period  # noqa: PLC0415
    periods = getattr(columns, "column_periods", None)
    return [selection_period(explicit, name, periods) for name in axes]


def _velocity_columns(columns) -> tuple[str, str, str] | None:
    """The velocity columns by their usual names (VX, VEL_X, V_X, VELX…)."""
    upper = {str(n).upper().replace("_", ""): n for n in columns}
    for stem in ("V", "VEL", "VELOCITY"):
        names = [upper.get(f"{stem}{a}") for a in "XYZ"]
        if all(names):
            return tuple(names)
    return None


def _save_png(rgb: np.ndarray, path: Path) -> None:
    from PIL import Image  # noqa: PLC0415
    Image.fromarray(rgb).save(path, format="PNG", compress_level=3)


def _projected_image(maps: np.ndarray, req: ParticleRenderRequest,
                     tone: RaytraceTone) -> np.ndarray:
    """A projected map's picture: brightness from the logarithm of the density,
    the hue from the density or from the mean quantity (a 2-D colour table)."""
    from ..particle_raytrace import density_brightness  # noqa: PLC0415
    density, mean = maps[..., 0], maps[..., 1]
    b = density_brightness(density, ev=tone.ev, decades=tone.decades)
    flat = np.arange(b.size)
    # The view's colours with no colour column (one colour): by the density.
    if (req.colour_by == "density" or not np.isfinite(mean).any()
            or (req.colour_by == "colour" and not req.colour.field)):
        rgb = _colours({"b": b.ravel()}, flat, RaytraceColour(field="b", lut=req.colour.lut,
                                                              min=0.0, max=1.0))
        rgb = rgb.reshape(*b.shape, 3) * (b > 0)[..., None]
    else:
        colour = req.colour
        values = np.nan_to_num(mean.ravel(), nan=0.0)
        if req.colour_by == "velocity_dispersion" or not colour.points:
            # A named map, over the spread of the mean on the lit pixels. Only
            # its coloured part (from 30 % up): the brightness is the density's,
            # and the map's dark foot would darken the low values twice.
            lit = mean[np.isfinite(mean)]
            log = colour.log and (lit > 0).any()
            scale = np.log10 if log else (lambda x: x)
            ref = scale(lit[lit > 0]) if log else lit
            lo, hi = float(np.percentile(ref, 1.0)), float(np.percentile(ref, 99.0))
            with np.errstate(divide="ignore", invalid="ignore"):
                frac = (scale(np.maximum(values, 1e-300) if log else values) - lo) / ((hi - lo) or 1.0)
            values = 0.3 + 0.7 * np.clip(np.nan_to_num(frac), 0.0, 1.0)
            colour = RaytraceColour(field="m", lut=colour.lut, min=0.0, max=1.0)
        else:
            colour = colour.model_copy(update={"field": "m"})
        hue = _colours({"m": values}, flat, colour)
        rgb = hue.reshape(*b.shape, 3) * b[..., None]
    return (np.clip(rgb, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)


def _local_camera(camera, particles: dict):
    """The camera (in the table's coordinates) in the particles' local frame,
    and that frame's scale: placed in float64, so the frame is drawn from
    float32 offsets however far from 0 the table lies (``frame``, _prepare).
    A shift and one scale on every axis: the view is the same picture."""
    from ..particle_raytrace import Camera  # noqa: PLC0415
    origin, scale = particles.get("frame", ((0.0, 0.0, 0.0), 1.0))
    origin = np.asarray(origin, dtype=np.float64)
    c = camera.model_dump()
    for key in ("position", "focal_point"):
        c[key] = tuple(float(v) for v in (np.asarray(c[key], dtype=np.float64) - origin) / scale)
    c["parallel_scale"] = c["parallel_scale"] / scale
    return Camera(**c), float(scale)


def _projected_planes(particles: dict, req: ParticleRenderRequest, camera, width: int,
                      height: int) -> np.ndarray:
    """A projected map's two planes, ``(height, width, 2)``: the projected
    density and the weighted mean (particle_raytrace.projected_maps), for
    ``camera`` in the table's coordinates. Shared by a frame and by the maps of
    an object side by side (app/routers/particle_maps.py)."""
    from ..particle_raytrace import projected_maps  # noqa: PLC0415
    cam, scale = _local_camera(camera, particles)
    return projected_maps(particles["positions"], particles["radius"], particles["intensity"],
                          particles.get("value"), cam, width, height,
                          slab=req.slab / scale if req.slab else req.slab,
                          kernel=particles.get("kernel", "gauss"))


def _frame(particles: dict, req: ParticleRenderRequest, camera, width: int, height: int,
           tone: RaytraceTone, exposure: float | None):
    """One frame: (8-bit picture, the data it was made from, the exposure
    before ``ev``). The data: the light (a 3-D render) or the density and the
    mean quantity (a projected map)."""
    from ..particle_raytrace import render, tone_map  # noqa: PLC0415
    cam, scale = _local_camera(camera, particles)
    if req.mode == "projected":
        maps = _projected_planes(particles, req, camera, width, height)
        return _projected_image(maps, req, tone), maps, 1.0
    light = render(particles["positions"], particles["radius"], particles["colour"],
                   particles["intensity"], cam, width, height,
                   absorption=req.absorption, quantity=req.quantity)
    if exposure is None:
        exposure = _auto_exposure(light)
    params = tone.model_dump(exclude={"exposure", "ev", "decades"})
    return (tone_map(light, exposure=exposure * 2.0 ** tone.ev, **params), light,
            float(exposure))


def _run(task_id: str, entry: dict, req: ParticleRenderRequest, stop: threading.Event) -> dict:
    return run_frames(
        task_id, req, stop, lambda: _prepare(entry, req),
        lambda particles, cam, exposure: _frame(particles, req, cam, req.width, req.height,
                                                req.tone, exposure),
        lambda particles: {"particles": int(len(particles["positions"])),
                           **particles.get("stats", {}),
                           **{k: particles[k] for k in ("map_units",) if k in particles}})


def run_frames(task_id: str, req, stop: threading.Event, prepare, frame, summary) -> dict:
    """A render task's work, on a worker thread: ``prepare()`` the data once,
    then each camera's ``frame(data, camera, exposure)`` (a picture, the data
    it was made from, the exposure before ``ev``) saved as a PNG; a still
    keeps its data and request, to be graded again. Shared by the particle
    and the volume renders (app/routers/volume_render.py)."""
    t0 = time.time()
    data = prepare()
    if stop.is_set():   # cancelled or deleted while the data was prepared
        raise asyncio.CancelledError
    out = _render_dir(task_id)
    out.mkdir(parents=True, exist_ok=True)
    exposure = req.tone.exposure
    still = len(req.cameras) == 1
    try:
        for i, cam in enumerate(req.cameras):
            if stop.is_set():
                raise asyncio.CancelledError
            # The first frame's automatic exposure, for every frame.
            rgb, light, exposure = frame(data, cam, exposure)
            _save_png(rgb, out / f"frame_{i:05d}.png")
            if still:
                np.save(out / "light.npy", light)
                (out / "request.json").write_text(req.model_dump_json())
            TASKS.update(task_id,
                         progress=min(0.99, 0.05 + 0.95 * (i + 1) / len(req.cameras)))
        # Stopped during the last frame: not published as done.
        if stop.is_set():
            raise asyncio.CancelledError
    except BaseException:
        # Cancelled, deleted (which may have removed the folder under the
        # frame being written) or failed: nobody will fetch them.
        shutil.rmtree(out, ignore_errors=True)
        raise
    return {"frames": len(req.cameras), "width": req.width, "height": req.height,
            **summary(data), "exposure": float(exposure),
            "seconds": round(time.time() - t0, 2), "hdr": still}


def _auto_exposure(light: np.ndarray) -> float:
    lum = light @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
    lit = lum[lum > 0]
    ref = float(np.percentile(lit, 99.5)) if lit.size else 0.0
    return 1.0 / ref if ref > 0 else 1.0


# ── The interactive preview ─────────────────────────────────────────────

# The particles of the last few views previewed (positions, sizes, colours,
# light), per client: a drag changes only the camera, so a frame is then only
# projected and composited. Keyed by everything that shapes them.
_PREPARED: OrderedDict[str, dict] = OrderedDict()
_PREPARED_KEEP = 2
# One preview at a time: the asyncio lock queues the requests, the thread
# lock serialises the work itself, which runs on after its request is
# abandoned (a client gone): the next waits for it, and _PREPARED is never
# changed by two threads.
_PREVIEW_LOCK = asyncio.Lock()
_PREVIEW_WORK = threading.Lock()
_PARTICLE_FIELDS = ("dataset_id", "x", "y", "z", "sky", "filters", "colour", "radius_field",
                    "radius_scale", "neighbours", "period", "intensity_field", "intensity_log10",
                    "intensity_power", "mode", "colour_by", "velocity", "colour_values",
                    "kernel")


def _particle_key_fields(req: ParticleRenderRequest) -> dict:
    """What in ``req`` shapes the prepared particles. A 3-D render whose
    colours go to the client as the colour column's values (``colour_values``)
    depends on the column alone: its palette, range and log scale are the
    client's, and changing them must not prepare the particles again (the
    smoothing lengths' neighbour search) nor abort a first load (#447). The
    kernel counts as it resolves (a 3-D render's is always the Gaussian)."""
    fields = req.model_dump(include=set(_PARTICLE_FIELDS))
    if fields.get("colour_values") and req.mode == "light" and req.colour.field:
        fields["colour"] = {"field": req.colour.field}
    fields["kernel"] = _projected_kernel(req)
    # The widths of a 3-D render sized by smoothing lengths follow the kernel
    # they match (_light_width): its choice prepares them again.
    fields["width"] = _light_width(req, req.radius_field)
    return fields


def _prepared(entry: dict, req: ParticleRenderRequest, token: str) -> dict:
    from .render import point_table_spec  # noqa: PLC0415
    # Resolved before the key, so a request that names HSML and one that leaves
    # the size to the snapshot share their particles (issue #728).
    spec = point_table_spec(entry)
    component = _snapshot_component(spec) if spec is not None else None
    if component is not None:
        req = with_default_size(req, component.names, component)
    req, kernel_source = with_run_kernel(req, component)
    fields = _particle_key_fields(req)
    # The files' version too: a table rewritten under the same dataset id is
    # prepared again rather than drawn from the particles of the old one.
    key = token + dataset_identity(entry) + json.dumps(fields, sort_keys=True, default=str)
    if key in _PREPARED:
        _PREPARED.move_to_end(key)
        particles = _PREPARED[key]
    else:
        particles = _prepare(entry, req)
        _PREPARED[key] = particles
        while len(_PREPARED) > _PREPARED_KEEP:
            _PREPARED.popitem(last=False)
    # Where the kernel comes from is this request's own (the key holds the kernel as it
    # resolves, so a request that names the run's kernel shares the particles of one that
    # leaves it to "auto"): said again here, not taken from the cached particles.
    header = sph_kernel_header(req, kernel_source)
    return particles if particles.get("sph_kernel", "") == header else {
        **particles, "sph_kernel": header}


class ParticlePreviewRequest(ParticleRenderRequest):
    width: int = Field(640, ge=16, le=2048)
    height: int = Field(360, ge=16, le=2048)
    cameras: list[RaytraceCamera] = Field(..., min_length=1, max_length=1)
    # A draft while the view turns: at most this many particles, an even
    # sample, each carrying the light of those it stands for.
    max_particles: int | None = Field(None, ge=1000)


#: What describes the prepared particles, not one value a particle.
_PER_TABLE = ("frame", "stats", "map_units", "kernel", "sph_kernel")


def _sampled(particles: dict, limit: int | None) -> dict:
    n = len(particles["positions"])
    if not limit or n <= limit:
        return particles
    step = -(-n // limit)
    out = {k: v if k in _PER_TABLE else v[::step] for k, v in particles.items()}
    out["intensity"] = out["intensity"] * np.float32(step)
    return out


@router.post("/v1/particle_render/preview")
async def particle_render_preview(request: ParticlePreviewRequest, token: str = _auth,
                                  session: Session = Depends(get_session)) -> Response:
    """One frame of the view, small enough to follow a drag: a JPEG, with its
    exposure before ``ev`` (``X-Visivo-Exposure``: the one it found when it was
    given none), so the next frames keep it and do not flicker."""
    entry = _require_dataset(session, request.dataset_id)
    from .render import point_table_spec  # noqa: PLC0415
    if point_table_spec(entry) is None:
        raise HTTPException(422, "Ray-traced rendering needs a table of points.")

    def frame() -> tuple[bytes, float, float, dict]:
        with _PREVIEW_WORK:
            return draw()

    def draw() -> tuple[bytes, float, float, dict]:
        t0 = time.time()
        particles = _sampled(_prepared(entry, request, token), request.max_particles)
        rgb, _, exposure = _frame(particles, request, request.cameras[0], request.width,
                                  request.height, request.tone, request.tone.exposure)
        from PIL import Image  # noqa: PLC0415
        buf = io.BytesIO()
        Image.fromarray(rgb).save(buf, format="JPEG", quality=88)
        return buf.getvalue(), exposure, (time.time() - t0) * 1000.0, particles

    # One at a time: a client sends its next frame when this one is back, and
    # two clients would only slow each other down.
    async with _PREVIEW_LOCK:
        try:
            jpeg, exposure, ms, particles = await asyncio.to_thread(frame)
        except ValueError as exc:
            raise HTTPException(422, str(exc)) from exc
    return Response(jpeg, media_type="image/jpeg",
                    headers={X_EXPOSURE: repr(float(exposure)), X_RENDER_MS: f"{ms:.0f}",
                             **_light_headers(particles)})


def _light_headers(particles: dict) -> dict[str, str]:
    """The rows the light left out and capped (normalised_light), and a
    projected map's units (projected_units.map_units), as headers."""
    stats = particles.get("stats", {})
    out = {X_PARTICLE_DROPPED: str(int(stats.get("dropped_rows", 0))),
           X_PARTICLE_CLIPPED: str(int(stats.get("clipped_rows", 0)))}
    units = particles.get("map_units")
    if units:
        out[X_PROJECTED_UNIT] = units["density_unit"]
        out[X_PROJECTED_VALUE_UNIT] = units["value_unit"]
        out[X_PROJECTED_KERNEL] = units["kernel"]
    if particles.get("sph_kernel"):
        out[X_SPH_KERNEL] = particles["sph_kernel"]
    return out


class ParticleDataRequest(ParticleRenderRequest):
    cameras: list[RaytraceCamera] = Field(default_factory=list, max_length=1)
    # More than this many: an even sample, each carrying the light of those
    # it stands for (the step is in X-Visivo-Particle-Step).
    max_particles: int = Field(8_000_000, ge=1000, le=50_000_000)
    # True: positions and sizes in the particles' local frame, float32
    # offsets that keep points far from 0 apart, table = origin + scale *
    # local (X-Visivo-Particle-Origin, X-Visivo-Particle-Scale); the client
    # moves its camera into that frame. False (a client that predates it):
    # the table's own coordinates, a float32 cast of them, as before.
    local_frame: bool = False
    # Send the colour field itself to a current desktop client. Its GPU applies
    # palette/range/log immediately; false preserves the RGB wire format for
    # older consumers and tests of the reference rendering path.
    colour_values: bool = False


@router.post("/v1/particle_render/particles")
async def particle_render_particles(request: ParticleDataRequest, token: str = _auth,
                                    session: Session = Depends(get_session),
                                    task_id: str | None = Header(None, alias=X_TASK_ID)
                                    ) -> Response:
    """The particles a render draws, prepared as for it, for the desktop's GPU
    preview to sum the same kernels: little-endian float32 rows, their fields
    in ``X-Visivo-Particle-Fields``. A 3-D render's rows: position, size,
    emission at the kernel's peak (app/particle_raytrace.py,
    emission_weights) and colour (RGB, or its scalar when ``colour_values``);
    a projected map's: position, size, mass at the peak and the quantity its
    hue averages (0 without one)."""
    from ..particle_raytrace import emission_weights, gaussian_width  # noqa: PLC0415
    entry = _require_dataset(session, request.dataset_id)
    from .render import point_table_spec  # noqa: PLC0415
    if point_table_spec(entry) is None:
        raise HTTPException(422, "Ray-traced rendering needs a table of points.")

    def pack() -> tuple[bytes, int, str, int, np.ndarray, float, dict]:
        with _PREVIEW_WORK:
            return packed()

    def packed() -> tuple[bytes, int, str, int, np.ndarray, float, dict]:
        n_all = len(_prepared(entry, request, token)["positions"])
        particles = _sampled(_prepared(entry, request, token), request.max_particles)
        step = -(-n_all // request.max_particles) if n_all > request.max_particles else 1
        pos, radius = particles["positions"], particles["radius"]
        kernel = particles.get("kernel", "gauss")
        if kernel != "gauss":
            # The GPU draws Gaussians: an SPH map's as wide as its kernel's
            # projected second moment, not of width H.
            radius = (radius * np.float32(gaussian_width(kernel))).astype(np.float32)
        origin, scale = particles.get("frame", ((0.0, 0.0, 0.0), 1.0))
        origin, scale = np.asarray(origin, dtype=np.float64), float(scale)
        if not request.local_frame:
            pos, radius = _table_coordinates(pos, radius, origin, scale)
            origin, scale = np.zeros(3), 1.0
        if request.mode == "projected":
            weight = emission_weights(particles["intensity"], radius, "per_particle")
            value = particles.get("value")
            # A NaN would blank, on the GPU, every pixel the particle covers;
            # as 0 it still counts in the GPU's mean, which projected_maps
            # leaves it out of (the stills).
            value = (np.zeros(len(pos)) if value is None
                     else np.nan_to_num(np.asarray(value, dtype=np.float32)))
            columns = [pos, radius[:, None], weight[:, None], value[:, None]]
            names = "x,y,z,r,w,v"
        elif "value" in particles:
            weight = emission_weights(particles["intensity"], radius, request.quantity)
            # NaN stays NaN: the client colours it with the table's NaN colour,
            # as the stills do (_colours); as 0 it looked like data (#447).
            value = np.asarray(particles["value"], dtype=np.float32)
            columns = [pos, radius[:, None], weight[:, None], value[:, None]]
            names = "x,y,z,r,e,v"
        else:
            weight = emission_weights(particles["intensity"], radius, request.quantity)
            columns = [pos, radius[:, None], weight[:, None], particles["colour"]]
            names = "x,y,z,r,e,red,green,blue"
        rows = np.hstack([np.asarray(c, dtype="<f4") for c in columns])
        return (np.ascontiguousarray(rows).tobytes(), len(rows), names, step, origin, scale,
                particles)

    # With X-Visivo-Task-Id the client follows the preparation (GET
    # /v1/tasks/{id}: the stage, rows read, particles sized) and may stop it
    # (DELETE): preparing 100 M particles takes minutes (issue #723).
    # The record exists before the wait for another preparation, so a Cancel that
    # comes while this one is queued finds it (and the work never starts).
    try:
        with work_scope.tracked("particle_light", token, task_id):
            work_scope.note("Waiting for another view to be prepared")
            async with _PREVIEW_LOCK:
                work_scope.check()
                body, count, names, step, origin, scale, particles = await work_scope.in_thread(pack)
    except ComputationAborted as exc:
        raise HTTPException(409, "Cancelled by the client.") from exc
    except ValueError as exc:
        raise HTTPException(422, str(exc)) from exc
    return Response(body, media_type="application/octet-stream",
                    headers={X_PARTICLE_COUNT: str(count), X_PARTICLE_FIELDS: names,
                             X_PARTICLE_STEP: str(step),
                             X_PARTICLE_ORIGIN: ",".join(repr(float(v)) for v in origin),
                             X_PARTICLE_SCALE: repr(float(scale)),
                             **_light_headers(particles)})


class ParticleLengthsRequest(ParticleRenderRequest):
    cameras: list[RaytraceCamera] = Field(default_factory=list, max_length=1)
    # ``smoothing_length``: the table's smoothing-length column (HSML);
    # ``neighbours``: half the distance to the ``neighbours``-th nearest
    # particle, wrapped round a periodic box (``period``).
    size_mode: Literal["smoothing_length", "neighbours"] = "neighbours"


#: Tables of this many rows or more are not answered densely: 4 bytes a row.
_LENGTHS_MAX_ROWS = 100_000_000
_LENGTHS: OrderedDict = OrderedDict()
_LENGTHS_KEEP = 2


def splat_lengths(spec: str, req: ParticleLengthsRequest) -> tuple[np.ndarray, int]:
    """The width of every row of a table as the ray-traced view sizes its
    Gaussians (issue #603), in the table's units: float32 per table row, NaN
    for a row the view does not draw (outside its filters, no position); and
    how many rows have one. The neighbours are those of the whole population
    the view draws, whatever rows a client holds."""
    from ..point_table import open_point_table  # noqa: PLC0415
    table = open_point_table(spec)
    # Before _prepare, which allocates a row index and the positions of the
    # whole table and may build a neighbour tree.
    if table.num_rows > _LENGTHS_MAX_ROWS:
        raise ValueError("The table is too large for per-particle splat widths; use the "
                         "ray-traced view.")
    if req.size_mode == "smoothing_length":
        column = sph_length_column(table.columns)
        if column is None:
            raise ValueError("This table has no smoothing-length column.")
        req = req.model_copy(update={"radius_field": column})
    else:
        req = req.model_copy(update={"radius_field": None, "size_from": "neighbours"})
    req = req.model_copy(update={"radius_scale": 1.0, "intensity_field": None, "mode": "light"})
    done = _prepare({}, req, sizes_only=True, spec=spec)
    out = np.full(done["num_rows"], np.nan, dtype=np.float32)
    out[done["rows"]] = done["radius"]
    return out, int(len(done["rows"]))


@router.post("/v1/particle_render/lengths")
async def particle_render_lengths(request: ParticleLengthsRequest, token: str = _auth,
                                  session: Session = Depends(get_session)) -> Response:
    """The Gaussian width of every row of the table, as the ray-traced view
    sizes it (issue #603): little-endian float32, one per table row, NaN where
    the view draws none; ``X-Visivo-Particle-Count``: the rows that have one.
    The interactive splats scale them, so both views draw the same widths at
    the same particles."""
    entry = _require_dataset(session, request.dataset_id)
    from .render import point_table_spec  # noqa: PLC0415
    spec = point_table_spec(entry)
    if spec is None:
        raise HTTPException(422, "Splat widths need a table of points.")
    # The kernel too: the widths of smoothing lengths are the Gaussian matched to it.
    fields = request.model_dump(include={"x", "y", "z", "sky", "filters", "radius_field",
                                         "neighbours", "period", "size_mode", "kernel"})
    key = token + dataset_identity(entry) + json.dumps(fields, sort_keys=True, default=str)

    def work() -> tuple[bytes, int]:
        with _PREVIEW_WORK:
            if key not in _LENGTHS:
                lengths, count = splat_lengths(spec, request)
                _LENGTHS[key] = (lengths.astype("<f4").tobytes(), count)
                while len(_LENGTHS) > _LENGTHS_KEEP:
                    _LENGTHS.popitem(last=False)
            _LENGTHS.move_to_end(key)
            return _LENGTHS[key]

    async with _PREVIEW_LOCK:
        try:
            body, count = await asyncio.to_thread(work)
        except ValueError as exc:
            raise HTTPException(422, str(exc)) from exc
    return Response(body, media_type="application/octet-stream",
                    headers={X_PARTICLE_COUNT: str(count)})


def _table_coordinates(pos: np.ndarray, radius: np.ndarray, origin: np.ndarray,
                       scale: float) -> tuple[np.ndarray, np.ndarray]:
    """Local positions and sizes back in the table's coordinates, as float32
    (the rows of a client that does not ask for the local frame): an axis at
    a time, in float64, so the temporaries stay at 8 bytes a particle."""
    out = np.empty(pos.shape, dtype=np.float32)
    for i in range(3):
        out[:, i] = pos[:, i].astype(np.float64) * scale + origin[i]
    return out, (radius if scale == 1.0 else (radius * np.float64(scale)).astype(np.float32))


@router.post("/v1/tasks/particle_render", response_model=TaskCreateResponse)
async def create_particle_render_task(request: ParticleRenderRequest, token: str = _auth,
                                      session: Session = Depends(get_session)) -> TaskCreateResponse:
    entry = _require_dataset(session, request.dataset_id)
    from .render import point_table_spec  # noqa: PLC0415
    if point_table_spec(entry) is None:
        raise HTTPException(422, "Ray-traced rendering needs a table of points "
                                 "(a VBT point table or a catalogue).")
    return start_render_task(
        "particle_render", token,
        lambda task_id, stop: _run(task_id, entry, request, stop))


# The operations whose results the routes below serve, by task id.
RENDER_OPERATIONS = ("particle_render", "volume_render", "particle_layers", "particle_maps")


def start_render_task(operation: str, token: str, work) -> TaskCreateResponse:
    """A render task running ``work(task_id, stop)`` on a worker thread
    (run_frames), its frames served by the routes below."""
    task = TASKS.create(operation, owner_token=token)
    TASKS.update(task.task_id, status="running", progress=0.02)
    stop = threading.Event()
    _STOPS[task.task_id] = stop

    async def _runner() -> None:
        work_future = asyncio.ensure_future(asyncio.to_thread(work, task.task_id, stop))
        # The record lives as long as the thread does, which a cancellation
        # does not stop before the frame it is on is done.
        TASKS.update(task.task_id, work_handle=work_future)
        try:
            result = await asyncio.shield(work_future)
            TASKS.update(task.task_id, status="completed", progress=1.0,
                         result={"valid": True, "error": "", **result})
        except asyncio.CancelledError:
            stop.set()
            TASKS.update(task.task_id, status="cancelled", progress=0.0,
                         error="Cancelled by client.")
            # The stop flag stays findable (a delete sets it again) until the
            # thread has ended and removed what it wrote.
            with contextlib.suppress(BaseException):
                await work_future
        except Exception as exc:   # noqa: BLE001 - reported to the client
            logger.warning("[%s] %s failed: %s", operation, task.task_id, exc)
            TASKS.update(task.task_id, status="failed", progress=1.0, error=str(exc))
        finally:
            _STOPS.pop(task.task_id, None)

    handle = asyncio.create_task(_runner())
    TASKS.update(task.task_id, asyncio_handle=handle)
    return TaskCreateResponse(valid=True, error="", task_id=task.task_id, status="running")


def _owned_render(task_id: str, token: str) -> Path:
    from .tasks import _owned_task  # noqa: PLC0415
    task = _owned_task(task_id, token)
    if task is None or task.operation not in RENDER_OPERATIONS:
        raise HTTPException(404, f"Unknown render task '{task_id}'.")
    if task.status != "completed":
        raise HTTPException(409, f"Render task '{task_id}' is {task.status}.")
    return _render_dir(task_id)


@router.get("/v1/particle_render/{task_id}/frames/{index}")
async def particle_render_frame(task_id: str, index: int, token: str = _auth) -> FileResponse:
    path = _owned_render(task_id, token) / f"frame_{index:05d}.png"
    if index < 0 or not path.is_file():
        raise HTTPException(404, f"No frame {index} in render task '{task_id}'.")
    return FileResponse(path, media_type="image/png")


def _light(task_id: str, token: str) -> np.ndarray:
    path = _owned_render(task_id, token) / "light.npy"
    if not path.is_file():
        raise HTTPException(404, "Only a still keeps its light.")
    return np.load(path)


@router.post("/v1/particle_render/{task_id}/tone")
async def particle_render_tone(task_id: str, tone: RaytraceTone, token: str = _auth) -> Response:
    """The still graded again with another tone curve, as PNG (nothing is
    rendered again)."""
    from ..particle_raytrace import tone_map  # noqa: PLC0415
    from .tasks import _owned_task  # noqa: PLC0415
    if getattr(_owned_task(task_id, token), "operation", None) == "particle_layers":
        raise HTTPException(422, "A layered render is graded again by "
                                 "/v1/particle_layers/{task_id}/compose.")
    light = _light(task_id, token)
    saved = _owned_render(task_id, token) / "request.json"
    if _owned_task(task_id, token).operation == "volume_render":
        from .volume_render import VolumeRenderRequest, regrade  # noqa: PLC0415
        req = VolumeRenderRequest.model_validate_json(saved.read_text())
        rgb = await asyncio.to_thread(regrade, light, req, tone)
        return Response(_png(rgb), media_type="image/png")
    req = ParticleRenderRequest.model_validate_json(saved.read_text()) if saved.is_file() else None
    if req is not None and req.mode == "projected":
        rgb = await asyncio.to_thread(_projected_image, light, req, tone)
    else:
        params = tone.model_dump(exclude={"exposure", "ev", "decades"})
        exposure = tone.exposure if tone.exposure is not None else _auto_exposure(light)
        rgb = await asyncio.to_thread(tone_map, light, exposure=exposure * 2.0 ** tone.ev,
                                      **params)
    return Response(_png(rgb), media_type="image/png")


def _png(rgb: np.ndarray) -> bytes:
    buf = io.BytesIO()
    from PIL import Image  # noqa: PLC0415
    Image.fromarray(rgb).save(buf, format="PNG", compress_level=3)
    return buf.getvalue()


@router.get("/v1/particle_render/{task_id}/light.fits")
async def particle_render_light_fits(task_id: str, token: str = _auth) -> Response:
    """The still's light before the tone curve: a float32 FITS cube, its
    three planes red, green and blue, rows bottom up as FITS shows them; a
    projected map of particles as its density and mean, each in its unit
    (projected_units.projected_fits)."""
    from astropy.io import fits  # noqa: PLC0415
    light = _light(task_id, token)
    from .tasks import _owned_task  # noqa: PLC0415
    task = _owned_task(task_id, token)
    units = (task.result or {}).get("map_units") if task.operation == "particle_render" else None
    if units and light.shape[-1] == 2:
        # A projected map of particles: its planes in their units (issue #393).
        from ..projected_units import projected_fits  # noqa: PLC0415
        req = ParticleRenderRequest.model_validate_json(
            (_owned_render(task_id, token) / "request.json").read_text())
        return Response(projected_fits(light, units, req.cameras[0], req.width, req.height,
                                       req.slab), media_type="application/fits")
    cube = np.ascontiguousarray(np.moveaxis(light, -1, 0)[:, ::-1, :])
    hdu = fits.PrimaryHDU(cube.astype(np.float32))
    if cube.shape[0] == 2:   # a projected map
        hdu.header["CTYPE3"] = ("MAP", "plane 1 projected density, 2 its weighted mean")
        hdu.header["BUNIT"] = ("arbitrary", "relative projected density")
    else:
        hdu.header["CTYPE3"] = ("RGB", "plane 1 red, 2 green, 3 blue")
        hdu.header["BUNIT"] = ("arbitrary", "relative light")
    # Not an SPH estimate: Gaussians drawn for the eye (issue #603).
    from ..projected_units import SMOOTHING_KINDS  # noqa: PLC0415
    hdu.header["SMOOTH"] = (SMOOTHING_KINDS["gauss"], "what the smoothing is")
    hdu.header["ORIGIN"] = "VisIVO Visual Analytics"
    buf = io.BytesIO()
    hdu.writeto(buf)
    return Response(buf.getvalue(), media_type="application/fits")


def _on_evict(record) -> None:
    # A render nobody deleted: its frames go with its record. Off the
    # registry's lock, which the listener is called under.
    if record.operation in RENDER_OPERATIONS:
        threading.Thread(target=shutil.rmtree, args=(_render_dir(record.task_id),),
                         kwargs={"ignore_errors": True}, daemon=True).start()


TASKS.add_eviction_listener(_on_evict)


@router.delete("/v1/particle_render/{task_id}")
async def delete_particle_render(task_id: str, token: str = _auth) -> dict:
    from .tasks import _owned_task  # noqa: PLC0415
    task = _owned_task(task_id, token)
    if task is None or task.operation not in RENDER_OPERATIONS:
        raise HTTPException(404, f"Unknown render task '{task_id}'.")
    # Still rendering: stopped first, or it would write its frames after this
    # (its own cleanup removes what it wrote).
    stop = _STOPS.get(task_id)
    if stop is not None:
        stop.set()
        TASKS.cancel(task_id)
    shutil.rmtree(_render_dir(task_id), ignore_errors=True)
    return {"deleted": True}
