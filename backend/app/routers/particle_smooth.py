"""SPH-smoothed slices and gridded cubes of gas particles (issue #599): any
quantity of a gas table interpolated with the SPH kernel on a plane (an
axis-aligned one, or the camera's) or on a uniform grid over a box, written as
a FITS image or cube in the workspace that opens in the image or the cube
window. The science is in app/particle_smooth.py; this module reads the
selection as the profile routes do (app/routers/particle_profiles.py: the same
filters, the same out-of-core reading of a Gadget snapshot or chunked reading
of a loaded table, the same task protocol) and writes through the cube writer
of the uniform views (app/compute/amr_views.py).

Everything stays on the node that ran it: the product is a file of the
workspace, named in the result, that a client opens in place
(``/v1/datasets/open`` with ``path``) or fetches
(``/v1/exports/download?filename=``), so a Remote backend sends only the
image or the grid.
"""
from __future__ import annotations

import logging
import math
from pathlib import Path
from typing import Literal

import numpy as np
from fastapi import APIRouter, Depends
from pydantic import BaseModel, Field

from .. import particle_profiles as pp
from .. import particle_smooth as ps
from ..auth import verify_token
from ..dependencies import (
    _require_dataset, acquire_task_slot, make_workspace_path, task_slot_busy_error,
)
from ..schemas import TabularFilter, TaskCreateResponse
from ..sessions import Session, get_session
from .catalogue import _entry_periods
from .particle_profiles import _check_numeric, _field_names, _selection_chunks, _task

router = APIRouter(tags=["catalogue"])
logger = logging.getLogger("visivo.backend")
_auth = Depends(verify_token)

#: The names SPH codes' smoothing lengths and densities have as columns (the
#: snapshot reader's, and the HDF5 names the projected maps look for).
_SMOOTHING = ("hsml", "smoothinglength", "smoothing_length")
_DENSITY = ("rho", "density")
#: Estimating the smoothing lengths needs the selection's positions in memory.
_MAX_ESTIMATED_ROWS = 50_000_000
_Vector = tuple[float, float, float]


class SmoothPlane(BaseModel):
    """The plane of a slice, in the table's coordinates. ``centre`` is the
    middle of the image; with ``axis`` the plane is perpendicular to that
    axis (images as yt draws them: z -> (x, y), x -> (y, z), y -> (z, x)) at
    ``coordinate`` (None: the centre's own); with ``normal`` it is any plane:
    ``normal`` points towards the viewer (a camera's negated direction of
    projection), ``up`` the image's +y (None: the table's z)."""
    centre: _Vector
    axis: Literal["x", "y", "z"] | None = None
    coordinate: float | None = None
    normal: _Vector | None = None
    up: _Vector | None = None


class SmoothRequest(BaseModel):
    dataset_id: str
    #: The quantity: any numeric column, derived ones (temperature, entropy)
    #: included.
    field: str
    filters: list[TabularFilter] = []
    position_fields: list[str] = ["x", "y", "z"]
    #: The smoothing length (read as the kernel's support H, Gadget's
    #: convention). None: the table's own (hsml...); a table with none gets
    #: ``neighbours``-nearest estimates, as the projected maps do (a loaded
    #: table only).
    hsml_field: str | None = None
    #: None: "mass" and "rho" when the table has them. A particle's volume is
    #: mass / density; without both it is (4 pi / 3) H^3 / ``neighbours``.
    mass_field: str | None = None
    density_field: str | None = None
    kernel: Literal["m4", "wendland_c4", "wendland_c6"] = "m4"
    kernel_scale: float = Field(1.0, gt=0.0, le=1.0e3)
    neighbours: int = Field(32, ge=1, le=512)
    #: ``volume``: the SPH interpolant, V_j A_j W; ``mass``: the mass-weighted
    #: mean, m_j A_j W over m_j W (always normalised).
    weighting: Literal["volume", "mass"] = "volume"
    #: Divide by the kernel sum (Shepard). None: yes, always for ``mass``.
    normalise: bool | None = None
    #: None: the dataset's own box (a periodic Gadget snapshot); 0: no
    #: wrapping; a length: that period on the three position fields.
    period: float | None = Field(None, ge=0.0)
    max_voxels: int | None = Field(None, ge=8)


class SphSliceRequest(SmoothRequest):
    plane: SmoothPlane
    #: The window in the table's units; ``height`` None: as wide.
    width: float = Field(..., gt=0.0)
    height: float | None = Field(None, gt=0.0)
    pixels: int = Field(1024, ge=1, le=16384)


class SphCubeRequest(SmoothRequest):
    #: The box, in the table's units and axes.
    lo: _Vector
    hi: _Vector
    #: Voxels along the longest side (the others keep the voxels near-cubic),
    #: or ``shape``: the three counts.
    resolution: int | None = Field(128, ge=1, le=8192)
    shape: list[int] | None = None


class SphGridResponse(BaseModel):
    valid: bool
    error: str
    kind: str = ""
    #: The file on the node that ran it, and its name in the workspace.
    path: str = ""
    filename: str = ""
    shape: list[int] = []
    plan: dict = {}
    units: dict = {}
    provenance: dict = {}
    statistics: dict = {}


class SphPlanResponse(BaseModel):
    valid: bool
    error: str
    plan: dict = {}


def _slice_grid(request: SphSliceRequest) -> ps.Grid:
    plane = request.plane
    centre = list(plane.centre)
    if plane.axis is not None:
        normal, up = ps.axis_plane(plane.axis)
        if plane.coordinate is not None:
            centre["xyz".index(plane.axis)] = plane.coordinate
    elif plane.normal is not None:
        normal, up = plane.normal, plane.up
    else:
        raise ps.SmoothError("Give the plane's axis, or its normal.")
    grid = ps.slice_grid(centre, normal, up, request.width, request.height or request.width,
                         request.pixels)
    if grid.voxels > ps.SLAB_VOXELS:
        raise ps.SmoothError(f"A slice of {grid.voxels:,} pixels is more than the "
                             f"{ps.SLAB_VOXELS:,} one image holds: fewer pixels, or a cube.")
    return grid


def _cube_grid(request: SphCubeRequest) -> ps.Grid:
    return ps.cube_grid(request.lo, request.hi, request.resolution, request.shape)


def _grid_plan(grid: ps.Grid, request: SmoothRequest) -> dict:
    plan = grid.plan(request.max_voxels or ps.DEFAULT_MAX_VOXELS)
    if not plan["fits"]:
        raise ps.SmoothError(plan["reason"])
    return plan


def _first(names, candidates) -> str | None:
    """The first of ``names`` whose lower case is among ``candidates``, in
    the order of ``candidates``."""
    by_lower = {str(n).lower(): n for n in names}
    return next((by_lower[c] for c in candidates if c in by_lower), None)


def _source(entry, request: SmoothRequest) -> tuple[ps.Source, list[str], str]:
    """``(source, columns to read, where the smoothing lengths come from)``
    of the request: columns checked, defaults chosen as the projected maps do."""
    fields = _field_names(entry)
    position = tuple(request.position_fields)
    if len(position) != 3:
        raise ps.SmoothError("Three position fields are needed.")
    support = request.hsml_field or _first(fields, _SMOOTHING)
    mass = request.mass_field if request.mass_field is not None else _first(fields, ("mass",))
    density = (request.density_field if request.density_field is not None
               else _first(fields, _DENSITY))
    mass, density = mass or None, density or None
    if request.weighting == "mass" and not mass:
        raise ps.SmoothError("Mass weighting needs a mass column.")
    if request.weighting == "mass" and request.normalise is False:
        raise ps.SmoothError("The mass-weighted mean is always normalised.")
    if support is None and entry.get("dataframe") is None:
        raise ps.SmoothError("This table has no smoothing-length column (hsml): name one in "
                             "hsml_field.")
    src = ps.Source(position, request.field, support, mass, density, request.weighting,
                    request.kernel_scale, request.neighbours)
    columns = [*position, request.field, *([support] if support else [])]
    if request.weighting == "mass":
        columns.append(mass)
    elif mass and density:
        columns += [mass, density]
    _check_numeric(entry, list(dict.fromkeys(columns)))
    smoothing = (f"column {support}" if support
                 else f"distance to neighbour {request.neighbours} (estimated)")
    return src, list(dict.fromkeys(columns)), smoothing


def _periods(entry, request: SmoothRequest) -> list[float | None]:
    if request.period is not None:
        return [float(request.period) or None] * 3
    own = _entry_periods(entry)
    return [own.get(f) for f in request.position_fields]


def _estimated_supports(entry, request: SmoothRequest, periods) -> np.ndarray:
    """The supports of a table without smoothing lengths: the distance to the
    ``neighbours``-th particle of the selection, as the projected maps give
    (routers/particle_render.py: twice the half-distance SPLASH's h is), with
    the box's wrap. The selection's positions in memory (a loaded table)."""
    from ..particle_raytrace import smoothing_lengths  # noqa: PLC0415
    names = list(request.position_fields)
    chunks, rows = [], 0
    for cols, _ in _selection_chunks(entry, request.filters, names)():
        rows += len(cols[names[0]])
        if rows > _MAX_ESTIMATED_ROWS:   # refuse before the rest is read and joined
            raise ps.SmoothError(f"{rows:,}+ particles without a smoothing-length column is "
                                 "more than can be estimated here: name an hsml_field.")
        chunks.append(np.column_stack([cols[n] for n in names]))
    pos = np.concatenate(chunks) if chunks else np.empty((0, 3))
    if not len(pos):
        return np.empty(0)
    # One support per row of the selection, NaN (no kernel) for a row without a
    # finite position: the chunks index this array by row.
    finite = np.isfinite(pos).all(axis=1)
    out = np.full(len(pos), np.nan)
    if finite.any():
        out[finite] = 2.0 * smoothing_lengths(
            pos[finite], request.neighbours, boxsize=[p or 0.0 for p in periods])
    return out


def _units(entry, request: SmoothRequest, smoothing: str) -> dict:
    """The factors that make the result physical, as the projected maps have
    them (projected_units.map_units): the quantity's unit and factor, physical
    kpc per table unit; relative for a table that states no units."""
    from ..point_table import is_particle_format, resolve_component  # noqa: PLC0415
    from ..projected_units import map_units  # noqa: PLC0415
    component = None
    if is_particle_format(entry.get("format")) and entry.get("dataframe") is None:
        component = resolve_component(entry["path"])
    return map_units(component, axes=tuple(request.position_fields), weight=None, power=1.0,
                     clipped=0, light_unit=1.0, colour_by="colour", value_field=request.field,
                     velocity=None, radius_scale=request.kernel_scale, smoothing=smoothing,
                     kernel=request.kernel)


class _Range:
    """The finite range of the values written, for the result."""

    def __init__(self) -> None:
        self.lo, self.hi, self.finite, self.total = np.inf, -np.inf, 0, 0

    def add(self, block: np.ndarray) -> None:
        ok = np.isfinite(block)
        self.total += block.size
        self.finite += int(ok.sum())
        if ok.any():
            self.lo, self.hi = min(self.lo, float(block[ok].min())), max(self.hi, float(block[ok].max()))

    def as_dict(self) -> dict:
        return {"voxels": self.total, "finite_voxels": self.finite,
                "min": self.lo if self.finite else None, "max": self.hi if self.finite else None}


def _run(entry, request: SmoothRequest, kind: str, progress=None, stop=None) -> SphGridResponse:
    from astropy.io import fits  # noqa: PLC0415

    from ..compute.amr_views import stream_cube  # noqa: PLC0415
    if entry["kind"] != "catalogue":
        raise ps.SmoothError("This endpoint requires a catalogue dataset.")
    grid = _slice_grid(request) if kind == "slice" else _cube_grid(request)
    plan = _grid_plan(grid, request)
    src, columns, smoothing = _source(entry, request)
    normalise = True if request.normalise is None else bool(request.normalise)
    periods = _periods(entry, request)
    supports = (_estimated_supports(entry, request, periods) if src.support is None else None)
    units = _units(entry, request, smoothing)
    factor = float(units.get("value_factor", 1.0))

    def chunks():
        offset = 0
        for cols, fraction in _selection_chunks(entry, request.filters, columns)():
            n = len(cols[src.position[0]])
            mine = supports[offset:offset + n] if supports is not None else None
            offset += n
            yield (*ps.chunk_inputs(cols, src, mine), fraction)

    span = _Range()
    path = make_workspace_path(f"sph_{kind}_{request.field}.fits", reserve=True)
    done = False
    try:
        counts: dict = {}
        meta = {"field": request.field, "weighting": request.weighting, "normalise": normalise,
                "volume": ps.volume_source(src), "kernel": request.kernel,
                "kernel_scale": request.kernel_scale, "smoothing": smoothing,
                "periods": periods, "counts": counts}

        def produce(sink):
            def out(block):
                block = block * np.float32(factor) if factor != 1.0 else block
                span.add(block)
                sink(block)
            counts.update(ps.smooth_grid(chunks(), grid, kernel=request.kernel,
                                         normalise=normalise, periods=periods, sink=out,
                                         stop=stop, progress=progress))
            _require_reach(counts, kind, periods)
            return counts

        if kind == "cube":
            # The header states the counts, known only after the pass: the
            # cube's header is written first, so it is rewritten in place.
            header = ps.fits_header(grid, kind, units, {**meta, "counts": _no_counts()})
            stream_cube(path, header, grid.voxels, produce)
            _patch_counts(path, grid, kind, units, meta)
        else:
            blocks = []
            produce(blocks.append)
            header = ps.fits_header(grid, kind, units, meta)
            hdu = fits.PrimaryHDU(data=np.ascontiguousarray(blocks[0][0]), header=header)
            hdu.writeto(path, overwrite=True)
        done = True
    except ps.SmoothCancelled as exc:
        raise pp.ProfileCancelled() from exc
    finally:
        if not done:        # no half-written product left in the workspace
            Path(path).unlink(missing_ok=True)
    logger.info("[particle-smooth] %s field=%s shape=%s kept=%s", kind, request.field,
                grid.shape, counts.get("kept"))
    return SphGridResponse(
        valid=True, error="", kind=kind, path=str(path), filename=Path(path).name,
        shape=list(grid.shape), plan=plan,
        units={k: units[k] for k in ("value_unit", "value_factor", "kpc_per_unit")
               if k in units},
        provenance={"dataset": entry.get("path", ""), "field": request.field,
                    "weighting": request.weighting, "normalised": normalise,
                    "volume": meta["volume"], "kernel": request.kernel,
                    "kernel_scale": request.kernel_scale, "smoothing": smoothing,
                    "periods": periods,
                    "formula": f"Price (2007), PASA 24, 159: {ps.formula(request.weighting, normalise)}"},
        statistics={**counts, **span.as_dict()})


def _require_reach(counts: dict, kind: str, periods) -> None:
    """Refuse an empty product: when no particle's kernel touches the plane or
    box every voxel is NaN, and a blank image that opens as if it were data
    only confuses. The message says what to move."""
    if not counts.get("particles"):
        raise ps.SmoothError("No particle selected: the filters leave no row.")
    if counts.get("covered"):    # a voxel centre inside some kernel (zeros measured count)
        return
    where = "plane" if kind == "slice" else "box"
    wrap = "" if any(periods) else ", or turn periodic wrapping on"
    raise ps.SmoothError(
        f"No value could be made on the {where} from the {counts['particles']:,} particles "
        f"(none has a kernel that covers a {'pixel' if kind == 'slice' else 'voxel'} centre): "
        f"move its centre{'' if kind == 'slice' else ' or corners'} into the data's "
        f"extent{wrap}, or widen the kernel scale.")


def _discard_product(result) -> None:
    """A task cancelled after its worker's last stop check still finishes and
    writes its file: the file goes, so a cancelled task leaves nothing in the
    workspace (``_task``'s discard hook)."""
    if getattr(result, "path", ""):
        Path(result.path).unlink(missing_ok=True)


def _no_counts() -> dict:
    return {"particles": 0, "dropped": 0, "kept": 0, "unresolved": 0, "covered": 0}


def _patch_counts(path, grid, kind, units, meta) -> None:
    """Write the counts of the pass into the cards of a cube's header, in
    place (the header has the same size: only card values change)."""
    header = ps.fits_header(grid, kind, units, meta)
    text = header.tostring(sep="", endcard=True, padding=True).encode("ascii")
    with open(path, "r+b") as fh:
        fh.write(text)


def _plan_response(build, request) -> SphPlanResponse:
    try:
        grid = build(request)
        return SphPlanResponse(valid=True, error="",
                               plan=grid.plan(request.max_voxels or ps.DEFAULT_MAX_VOXELS))
    except ps.SmoothError as exc:
        return SphPlanResponse(valid=False, error=str(exc))


@router.post("/v1/particle_smooth/slice/plan", response_model=SphPlanResponse,
             tags=["particle-smooth"])
async def smooth_slice_plan(request: SphSliceRequest, _: None = _auth) -> SphPlanResponse:
    """The image a smoothed slice would be: its pixels, window, memory and
    whether it fits, before anything is read."""
    return _plan_response(_slice_grid, request)


@router.post("/v1/particle_smooth/cube/plan", response_model=SphPlanResponse,
             tags=["particle-smooth"])
async def smooth_cube_plan(request: SphCubeRequest, _: None = _auth) -> SphPlanResponse:
    """The grid a smoothed cube would be: shape, voxels, bytes, passes, peak
    memory, and whether it fits ``max_voxels`` (default 2^26, at most 2^30)."""
    return _plan_response(_cube_grid, request)


@router.post("/v1/tasks/particle_smooth_slice", response_model=TaskCreateResponse,
             tags=["particle-smooth"])
async def create_smooth_slice_task(request: SphSliceRequest, token: str = _auth,
                                   session: Session = Depends(get_session)) -> TaskCreateResponse:
    """The SPH-interpolated slice of one quantity as a task: a FITS image in
    the workspace, linear axes in physical kpc centred on the plane, BUNIT the
    quantity's unit, the SPH* cards saying how it was made. The result
    (``GET /v1/tasks/{id}``, an SphGridResponse) names the file: open it with
    ``/v1/datasets/open`` (``path``) or fetch it
    (``/v1/exports/download?filename=``). A refused request still creates the
    task and its result says why (``valid: false``)."""
    entry = _require_dataset(session, request.dataset_id)
    if not await acquire_task_slot(session):
        raise task_slot_busy_error()
    return _task(session, token, "particle_smooth_slice",
                 lambda progress, stop: _run(entry, request, "slice", progress, stop),
                 lambda error: SphGridResponse(valid=False, error=error),
                 discard=_discard_product)


@router.post("/v1/tasks/particle_smooth_cube", response_model=TaskCreateResponse,
             tags=["particle-smooth"])
async def create_smooth_cube_task(request: SphCubeRequest, token: str = _auth,
                                  session: Session = Depends(get_session)) -> TaskCreateResponse:
    """The SPH-interpolated cube of one quantity over a box as a task: a FITS
    cube in the workspace (X/Y/Z in physical kpc in the table's own frame,
    values in the quantity's unit), made slab by slab so memory stays bounded
    whatever its size; a grid above ``max_voxels`` is refused with the limit
    and what would fit. The result and how to open it are those of the
    slice."""
    entry = _require_dataset(session, request.dataset_id)
    if not await acquire_task_slot(session):
        raise task_slot_busy_error()
    return _task(session, token, "particle_smooth_cube",
                 lambda progress, stop: _run(entry, request, "cube", progress, stop),
                 lambda error: SphGridResponse(valid=False, error=error),
                 discard=_discard_product)


# ── A velocity field of the particles (issue #34) ────────────────────────────

class SphVelocityRequest(SphCubeRequest):
    """The three velocity components interpolated on one grid: the gridded
    version of the particles' flow, written as the four-axis FITS the velocity
    viewer opens (streamlines, arrows, basins). Everything else is the cube's:
    the box, the resolution, the kernel, the selection. ``field`` is not used."""
    field: str = ""
    #: The three velocity columns (the snapshot's own vx, vy, vz).
    velocity_fields: list[str] = list(ps.VELOCITY_COMPONENTS)
    #: None: the mass-weighted mean when the table has a mass column (the usual
    #: weighting of a velocity), else the volume-weighted one.
    weighting: Literal["volume", "mass"] | None = None
    #: Subtract the mean velocity of the particles inside the box (mass-weighted
    #: when the table has masses) from every particle, so a halo's own motion
    #: shows and not its drift through the box.
    subtract_bulk: bool = False
    #: Or subtract this velocity, in the unit of the result (km/s for a snapshot).
    reference_velocity: _Vector | None = None


class SphVelocityResponse(SphGridResponse):
    #: Box size (Mpc) that makes the velocity viewer place the grid as it is:
    #: (n - 1) cells of the voxel's size, for a grid of equal sides in a table
    #: that states its lengths; 0 (the viewer's "grid units") otherwise.
    viewer_box_mpc: float = 0.0


def _velocity_plan(grid: ps.Grid, request: SmoothRequest) -> dict:
    """The cube's plan with the three components the file holds."""
    plan = grid.plan(request.max_voxels or ps.DEFAULT_MAX_VOXELS)
    plan["components"] = 3
    plan["bytes_estimate"] = grid.voxels * 4 * 3
    return plan


def _component_requests(entry, request: SphVelocityRequest) -> list[SmoothRequest]:
    """One smoothing request per velocity component, with the weighting settled."""
    if len(request.velocity_fields) != 3:
        raise ps.SmoothError("Three velocity fields are needed.")
    if request.normalise is False:
        raise ps.SmoothError("A velocity field is always normalised (a ratio of two sums): "
                             "a plain sum of m v W is a momentum density, not a velocity.")
    if request.subtract_bulk and request.reference_velocity is not None:
        raise ps.SmoothError("Subtract the box's mean velocity or a given one, not both.")
    mass = (request.mass_field if request.mass_field is not None
            else _first(_field_names(entry), ("mass",)))
    weighting = request.weighting or ("mass" if mass else "volume")
    return [request.model_copy(update={"field": name, "weighting": weighting, "normalise": True})
            for name in request.velocity_fields]


def _inside_box(x: np.ndarray, lo: np.ndarray, hi: np.ndarray, periods) -> np.ndarray:
    """Rows of ``x`` (n, 3) inside the box, an axis with a period by its
    nearest image: the particles the smoothing counts into the box include the
    images across a periodic face, so a box crossing one holds the particles on
    both sides of it."""
    ok = np.ones(len(x), dtype=bool)
    for axis in range(3):
        period = periods[axis]
        a = x[:, axis]
        if period and hi[axis] - lo[axis] < period:
            a = lo[axis] + np.mod(a - lo[axis], period)
        elif period:        # the box is wider than the period: every particle is in
            continue
        ok &= (a >= lo[axis]) & (a <= hi[axis])
    return ok


def _bulk_velocity(entry, request: SphVelocityRequest, mass: str | None, periods,
                   stop=None) -> np.ndarray:
    """The mean velocity (table units) of the selected particles whose centres
    lie inside the box (across a periodic face too, see :func:`_inside_box`): mass-weighted when the table has a mass column, the
    plain mean otherwise. The box, not the whole selection, because it is the
    flow in view that a reference is wanted for. One light pass: the positions,
    the velocities and the mass only."""
    names, position = request.velocity_fields, list(request.position_fields)
    lo, hi = np.asarray(request.lo, dtype=np.float64), np.asarray(request.hi, dtype=np.float64)
    total, weight = np.zeros(3), 0.0
    columns = [*position, *names, *([mass] if mass else [])]
    for cols, _ in _selection_chunks(entry, request.filters, columns)():
        if stop is not None and stop.is_set():
            raise ps.SmoothCancelled()
        x = np.column_stack([cols[n] for n in position])
        v = np.column_stack([cols[n] for n in names])
        w = cols[mass] if mass else np.ones(len(v))
        ok = (np.isfinite(v).all(axis=1) & np.isfinite(w) & (w > 0)
              & np.isfinite(x).all(axis=1) & _inside_box(x, lo, hi, periods))
        total += (w[ok, None] * v[ok]).sum(axis=0)
        weight += float(w[ok].sum())
    if not weight:
        raise ps.SmoothError("No particle inside the box has a finite velocity"
                             f"{' and mass' if mass else ''}: there is no mean to subtract.")
    return total / weight


def _viewer_box_mpc(grid: ps.Grid, units: dict) -> float:
    """The velocity viewer's box (Mpc) for this grid: its cells are box / (n - 1)
    on every axis, so it fits a grid of equal sides whose lengths the table
    states; any other grid is shown in grid units (0), where the near-cubic
    voxels stay isotropic."""
    kpc = units.get("kpc_per_unit")
    n = grid.shape[0]
    cubic = (all(m == n for m in grid.shape)
             and all(math.isclose(s, grid.step[0]) for s in grid.step))
    return float((n - 1) * grid.step[0] * kpc / 1000.0) if kpc and cubic else 0.0


def _run_velocity(entry, request: SphVelocityRequest, progress=None,
                  stop=None) -> SphVelocityResponse:
    from ..compute.amr_views import stream_cube  # noqa: PLC0415
    if entry["kind"] != "catalogue":
        raise ps.SmoothError("This endpoint requires a catalogue dataset.")
    grid = _cube_grid(request)
    plan = _velocity_plan(grid, request)
    if not plan["fits"]:
        raise ps.SmoothError(plan["reason"])
    reqs = _component_requests(entry, request)
    built = [_source(entry, r) for r in reqs]
    srcs, smoothing = [b[0] for b in built], built[0][2]
    periods = _periods(entry, request)
    supports = (_estimated_supports(entry, request, periods) if srcs[0].support is None else None)
    all_units = [_units(entry, r, smoothing) for r in reqs]
    units = all_units[0]
    if len({(u.get("value_unit"), u.get("value_factor")) for u in all_units}) > 1:
        raise ps.SmoothError("The three velocity columns are not in one unit: "
                             f"{', '.join(request.velocity_fields)}.")
    factor = float(units.get("value_factor", 1.0))

    # The reference velocity: in the table's unit while it is subtracted, in the
    # result's (physical km/s for a snapshot) as the header and the result state it.
    reference = None
    if request.subtract_bulk:
        reference = _bulk_velocity(entry, request, srcs[0].mass, periods, stop)
    elif request.reference_velocity is not None:
        reference = np.asarray(request.reference_velocity, dtype=np.float64) / (factor or 1.0)
    physical_reference = None if reference is None else reference * factor

    def chunks(component: int):
        offset = 0
        for cols, fraction in _selection_chunks(entry, request.filters, built[component][1])():
            n = len(cols[srcs[component].position[0]])
            mine = supports[offset:offset + n] if supports is not None else None
            offset += n
            pos, support, weight, value, dropped = ps.chunk_inputs(cols, srcs[component], mine)
            if reference is not None:
                value = value - reference[component]
            yield pos, support, weight, value, dropped, fraction

    span = _Range()
    counts: dict = {}
    meta = {"weighting": reqs[0].weighting, "normalise": True,
            "volume": ps.volume_source(srcs[0]), "kernel": request.kernel,
            "kernel_scale": request.kernel_scale, "smoothing": smoothing,
            "periods": periods, "counts": counts, "components": request.velocity_fields}
    path = make_workspace_path("sph_velocity_field.fits", reserve=True)
    done = False
    try:
        def produce(sink):
            def out(block):
                block = block * np.float32(factor) if factor != 1.0 else block
                span.add(block)
                sink(block)
            # One pass per component, each filling its own run of planes: the
            # FITS holds vx, then vy, then vz, so the file is written in order.
            for c in range(3):
                got = ps.smooth_grid(
                    chunks(c), grid, kernel=request.kernel, normalise=True, periods=periods,
                    sink=out, stop=stop,
                    progress=(lambda f, c=c: progress((c + f) / 3.0)) if progress else None)
                if c == 0:
                    counts.update(got)
                    _require_reach(counts, "cube", periods)
                else:       # a component's own non-finite values drop rows of theirs
                    counts["dropped"] = max(counts["dropped"], got["dropped"])
            return counts

        header = ps.velocity_header(grid, units, {**meta, "counts": _no_counts()},
                                    physical_reference)
        stream_cube(path, header, 3 * grid.voxels, produce)
        # The counts are known only now: the same cards, so a header of the same size.
        text = ps.velocity_header(grid, units, meta, physical_reference).tostring(
            sep="", endcard=True, padding=True).encode("ascii")
        with open(path, "r+b") as fh:
            fh.write(text)
        done = True
    except ps.SmoothCancelled as exc:
        raise pp.ProfileCancelled() from exc
    finally:
        if not done:        # no half-written product left in the workspace
            Path(path).unlink(missing_ok=True)
    logger.info("[particle-velocity] shape=%s kept=%s weighting=%s", grid.shape,
                counts.get("kept"), meta["weighting"])
    return SphVelocityResponse(
        valid=True, error="", kind="velocity", path=str(path), filename=Path(path).name,
        shape=list(grid.shape), plan=plan,
        units={k: units[k] for k in ("value_unit", "value_factor", "kpc_per_unit") if k in units},
        provenance={"dataset": entry.get("path", ""), "fields": request.velocity_fields,
                    "weighting": meta["weighting"], "normalised": True,
                    "volume": meta["volume"], "kernel": request.kernel,
                    "kernel_scale": request.kernel_scale, "smoothing": smoothing,
                    "periods": periods,
                    "reference_velocity": (None if physical_reference is None
                                           else [float(v) for v in physical_reference]),
                    "formula": f"Price (2007), PASA 24, 159: {ps.formula(meta['weighting'], True)}"},
        statistics={**counts, **span.as_dict()},
        viewer_box_mpc=_viewer_box_mpc(grid, units))


@router.post("/v1/particle_velocity_field/plan", response_model=SphPlanResponse,
             tags=["particle-smooth"])
async def velocity_field_plan(request: SphVelocityRequest, _: None = _auth) -> SphPlanResponse:
    """The grid a particle velocity field would be (the cube's plan, with the
    file's three components in ``bytes_estimate``), before anything is read."""
    try:
        return SphPlanResponse(valid=True, error="",
                               plan=_velocity_plan(_cube_grid(request), request))
    except ps.SmoothError as exc:
        return SphPlanResponse(valid=False, error=str(exc))


@router.post("/v1/tasks/particle_velocity_field", response_model=TaskCreateResponse,
             tags=["particle-smooth"])
async def create_velocity_field_task(request: SphVelocityRequest, token: str = _auth,
                                     session: Session = Depends(get_session)
                                     ) -> TaskCreateResponse:
    """The particles' velocity (vx, vy, vz) interpolated on a uniform grid over
    a box, as a task: a FITS file in the workspace with the three components on
    a fourth axis, which the velocity viewer opens as streamlines and arrows
    (the same tools as for a gridded flow). Weighted by mass by default, the
    box's mean velocity subtracted on request. The result and how to open
    it are those of the smoothed cube, with ``viewer_box_mpc`` the box size
    that places the grid in the viewer as it is."""
    entry = _require_dataset(session, request.dataset_id)
    if not await acquire_task_slot(session):
        raise task_slot_busy_error()
    return _task(session, token, "particle_velocity_field",
                 lambda progress, stop: _run_velocity(entry, request, progress, stop),
                 lambda error: SphVelocityResponse(valid=False, error=error),
                 discard=_discard_product)
