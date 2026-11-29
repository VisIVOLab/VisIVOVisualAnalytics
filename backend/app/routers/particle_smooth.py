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
    kernel: Literal["m4", "wendland_c4"] = "m4"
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
                 lambda error: SphGridResponse(valid=False, error=error))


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
                 lambda error: SphGridResponse(valid=False, error=error))
