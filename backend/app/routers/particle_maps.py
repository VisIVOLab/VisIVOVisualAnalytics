"""The projected maps of one object in several quantities, side by side
(issue #393): the surface density and the mass-weighted mean of other
quantities (temperature, entropy) of the same particles, on the same view, with
the same depth and image size, in physical units.

Each map is the one a single projected render makes
(app/routers/particle_render.py: ``_prepare``, ``_projected_planes``; kernels
and units in app/particle_raytrace.py and app/projected_units.py), so a map here
is the map the quantity's own view would give. The task writes one FITS per map
(linear kpc header, the unit of its quantity, the provenance cards) and one PNG
of the row (app/object_maps.py); the routes of /v1/particle_render serve the
frames of a render, these serve the files.
"""
from __future__ import annotations

import asyncio
import re
import threading
import time
from io import BytesIO
from typing import Literal

import numpy as np
from fastapi import APIRouter, Depends, HTTPException
from fastapi.responses import FileResponse
from pydantic import BaseModel, Field

from ..auth import verify_token
from ..dependencies import _require_dataset
from ..schemas import TaskCreateResponse
from ..sessions import Session, get_session
from .particle_render import (ParticleRenderRequest, RaytraceCamera, _owned_render, _prepare,
                              _projected_planes, _render_dir, _snapshot_component,
                              start_render_task)

router = APIRouter(tags=["particle-render"])
_auth = Depends(verify_token)

_SAFE_NAME = re.compile(r"^[A-Za-z0-9_.-]+$")


class ParticleMapSpec(BaseModel):
    """One map. ``surface_density``: the projected mass (the particles'
    weight) per area. ``weighted_mean``: the mean of ``field`` along each line
    of sight, weighted by the particles' weight (their mass for a snapshot): a
    mass-weighted temperature or entropy."""
    kind: Literal["surface_density", "weighted_mean"]
    field: str | None = None
    cmap: str | None = None


class ParticleMapsRequest(ParticleRenderRequest):
    """A projected render's request, as the view makes it, and the maps wanted
    from its particles. Its ``colour``, ``colour_by`` and ``mode`` are set per
    map here; the camera is the view's (one), its ``slab`` the depth."""
    maps: list[ParticleMapSpec] = Field(..., min_length=1, max_length=6)
    # A line of text in the figure's title and the FITS headers: what the
    # object is ("snap_148, group 0").
    label: str = Field("", max_length=120)
    cameras: list[RaytraceCamera] = Field(..., min_length=1, max_length=1)
    width: int = Field(1024, ge=16, le=4096)
    height: int = Field(1024, ge=16, le=4096)
    # How the client framed the view ("centred on the potential minimum, box
    # 1000 kpc"): a line of the figure's footer and the FITS headers.
    framing: str = Field("", max_length=400)


class ObjectCentreRequest(BaseModel):
    """Where to centre the maps of an object whose catalogue states only a
    centre of mass (a legacy FoF group): the deepest point of the potential
    within ``radius`` (the table's units) of ``around``."""
    dataset_id: str
    around: list[float] = Field(..., min_length=3, max_length=3)
    radius: float = Field(..., gt=0.0)


class ObjectCentreResponse(BaseModel):
    # None when the table has no potential or no particle with one lies there.
    centre: list[float] | None = None
    method: str = "potential_minimum"
    particles: int = 0
    reason: str = ""


def map_request(req: ParticleMapsRequest, spec: ParticleMapSpec) -> ParticleRenderRequest:
    """The single projected render that makes ``spec``'s map: a surface density
    is coloured by the density, a weighted mean by its column."""
    if spec.kind == "weighted_mean" and not spec.field:
        raise ValueError("A weighted mean needs the column to average.")
    # The weight is the mass as it is: "mass-weighted" must not be a log or a power of it.
    update = {"mode": "projected", "intensity_log10": False, "intensity_power": 1.0,
              "colour_by": "density" if spec.kind == "surface_density" else "colour"}
    if spec.kind == "weighted_mean":
        update["colour"] = req.colour.model_copy(update={"field": spec.field, "points": None})
    return ParticleRenderRequest.model_validate(
        {**req.model_dump(exclude={"maps", "label", "framing"}), **update})


def _file_stem(index: int, spec: ParticleMapSpec) -> str:
    name = "surface_density" if spec.kind == "surface_density" else (spec.field or "map")
    return f"map_{index + 1}_" + re.sub(r"[^A-Za-z0-9_.-]+", "_", name)


def with_smoothing_lengths(req: ParticleMapsRequest, columns) -> ParticleMapsRequest:
    """``req`` sized by the table's smoothing-length column (HSML) when it has
    one and the request names no size: the maps of a snapshot's gas are an SPH
    reconstruction whatever the view that asked had set, not a Gaussian sized
    from the neighbours."""
    from .particle_render import _SPH_LENGTHS, sph_length_column  # noqa: PLC0415
    column = req.radius_field or sph_length_column(columns)
    if not column:
        return req
    update = {"radius_field": column}
    # A smoothing length is the SPH kernel's support radius: read as a Gaussian's
    # width it would blur the map, so these maps never draw it with the Gaussian.
    if column.lower() in _SPH_LENGTHS and req.kernel == "gauss":
        update["kernel"] = "m4"
    return req.model_copy(update=update)


def _run_maps(task_id: str, entry: dict, req: ParticleMapsRequest, stop: threading.Event) -> dict:
    from astropy.io import fits  # noqa: PLC0415

    from ..object_maps import default_cmap, figure_png, panel_title  # noqa: PLC0415
    from ..point_table import open_point_table  # noqa: PLC0415
    from ..projected_units import (fits_unit, physical_planes, pixel_size,  # noqa: PLC0415
                                   projected_fits)
    from .render import point_table_spec  # noqa: PLC0415
    t0 = time.time()
    # The whole component the dataset is, read from its files here: never the
    # sample a window draws. What was used goes on the figure and in the headers.
    spec_text = point_table_spec(entry)
    table = open_point_table(spec_text)
    req = with_smoothing_lengths(req, table.columns)
    # What a derived temperature or entropy is made of (its electron abundance),
    # and a warning when the NE block it reads carries none: stated on the map.
    component = _snapshot_component(spec_text)
    derived_notes = getattr(component, "derived", None) or {}
    hint_of = getattr(component, "electron_abundance_hint", None)
    ne_hint = ""
    hint_cache: str | None = None
    component_rows = int(table.num_rows)
    used = 0
    side = None
    camera = req.cameras[0]
    out = _render_dir(task_id)
    out.mkdir(parents=True, exist_ok=True)
    panels: list[dict] = []
    files: list[dict] = []
    units: dict = {}
    try:
        for index, spec in enumerate(req.maps):
            if stop.is_set():
                raise asyncio.CancelledError
            single = map_request(req, spec)
            particles = _prepare(entry, single)
            units = particles["map_units"]
            used = len(particles["positions"])
            maps = _projected_planes(particles, single, camera, req.width, req.height)
            kpc = units.get("kpc_per_unit")
            cards = {"OBJECT": req.label, "MAPKIND": spec.kind, "NPART": used,
                     "NTABLE": component_rows}
            if kpc:
                side = pixel_size(camera, req.height) * req.height * kpc
                cards["BOXKPC"] = round(side, 3)
            if req.framing:
                cards["FRAMING"] = req.framing
            if spec.field:
                cards["QUANTITY"] = spec.field
            if spec.field in derived_notes and spec.field in ("temperature", "entropy"):
                cards["DERIVED"] = derived_notes[spec.field]
                if hint_cache is None:   # one look at the NE block per component
                    hint_cache = hint_of() if hint_of else ""
                hint = hint_cache
                if hint:
                    cards["NEHINT"] = hint
                    ne_hint = hint
            surface = spec.kind == "surface_density"
            # A map's file opens on the map's own quantity: the temperature
            # or entropy first, its weight (the density) in a SIGMA extension.
            data = projected_fits(maps, units, camera, req.width, req.height, req.slab, cards,
                                  primary="density" if surface else "mean")
            if surface:
                # The mean plane of a density map holds nothing: a map's file
                # is the map.
                with fits.open(BytesIO(data)) as hdul:
                    buf = BytesIO()
                    fits.HDUList([hdul[0].copy()]).writeto(buf)
                    data = buf.getvalue()
            name = _file_stem(index, spec) + ".fits"
            (out / name).write_bytes(data)
            plane = physical_planes(maps, units, camera, req.height)[0 if surface else 1]
            unit = units["density_unit"] if surface else units["value_unit"]
            lit = plane[np.isfinite(plane) & (plane > 0)]
            panels.append({
                "data": plane, "unit": unit, "cmap": spec.cmap or default_cmap(spec.kind, spec.field),
                "title": panel_title(spec.kind, spec.field, units["weighting"]),
                "quantity": "Σ" if surface else (spec.field or "value")})
            files.append({"kind": spec.kind, "field": spec.field, "file": name,
                          "unit": fits_unit(unit),
                          "min": float(lit.min()) if lit.size else None,
                          "max": float(lit.max()) if lit.size else None})
        if stop.is_set():
            raise asyncio.CancelledError
        kpc = units.get("kpc_per_unit")
        pixel_kpc = pixel_size(camera, req.height) * kpc if kpc else None
        depth = (f"depth {req.slab * kpc:.4g} kpc" if kpc else f"depth {req.slab:.4g}") \
            if req.slab else "depth: the whole selection"
        box = f"{side:.4g} kpc across" if side else "box in the table's units"
        particles_used = (f"all {used:,} particles of the component" if used == component_rows
                          else f"{used:,} of {component_rows:,} particles of the component")
        note = (f"snapshot comoving, scale factor {units['scale_factor']:.4g}"
                if units.get("comoving") else "")
        # Two lines: what was mapped and where, then how.
        footer = (f"{particles_used}; {box}{'; ' + req.framing if req.framing else ''}; {depth}\n"
                  f"{units['kernel'].upper()} kernel, {units.get('smoothing') or 'smoothing from the table'}; "
                  f"weighted by {units['weighting']}; {req.width} x {req.height} px"
                  f"{'; physical kpc, ' + note if note else ''}; VisIVO Visual Analytics")
        (out / "figure.png").write_bytes(figure_png(
            panels, title=req.label, redshift=units.get("redshift"), kpc_per_pixel=pixel_kpc,
            footer=footer))
    except BaseException:
        import shutil  # noqa: PLC0415
        shutil.rmtree(out, ignore_errors=True)
        raise
    return {"frames": 0, "width": req.width, "height": req.height, "maps": files,
            "figure": "figure.png", "particles": used, "component_rows": component_rows,
            "box_kpc": side, "notes": [ne_hint] if ne_hint else [],
            "seconds": round(time.time() - t0, 2)}


@router.post("/v1/tasks/particle_maps", response_model=TaskCreateResponse)
async def create_particle_maps_task(request: ParticleMapsRequest, token: str = _auth,
                                    session: Session = Depends(get_session)) -> TaskCreateResponse:
    entry = _require_dataset(session, request.dataset_id)
    from .render import point_table_spec  # noqa: PLC0415
    if point_table_spec(entry) is None:
        raise HTTPException(422, "Projected maps need a table of points.")
    return start_render_task("particle_maps", token,
                             lambda task_id, stop: _run_maps(task_id, entry, request, stop))


#: Rows of the component the centre search reads at a time.
_CENTRE_CHUNK = 4_000_000


def potential_minimum_near(table, around, radius: float) -> tuple[list[float] | None, int, str]:
    """``(centre, particles, reason)``: the position of the particle with the
    deepest potential among the table's particles within ``radius`` of
    ``around`` (the table's units; a periodic box wraps), from the table's
    ``potential`` column. A legacy FoF group lists only its centre of mass,
    which a merging or lopsided cluster has far from its core; the deepest
    potential is the centre a SubFind catalogue states. None, with the
    reason, for a table with no potential or none of it there."""
    from ..point_table import positions_within  # noqa: PLC0415
    from .particle_render import _axis_periods  # noqa: PLC0415
    column = next((n for n in table.columns if str(n).lower() == "potential"), None)
    if column is None:
        return None, 0, "The table has no potential column."
    axes = table.axes
    around = np.asarray(around, dtype=np.float64)
    periods = _axis_periods(table.columns, axes, None)
    # A chunk of rows at a time, keeping only the count and the deepest candidate: no
    # array of the whole component's rows or of every particle near the object.
    total = int(table.num_rows)
    count, best, best_at, highest = 0, np.inf, None, -np.inf
    for start in range(0, total, _CENTRE_CHUNK):
        rows = np.arange(start, min(start + _CENTRE_CHUNK, total), dtype=np.int64)
        found = positions_within(table.columns, axes, rows, around - radius, around + radius,
                                 periods, extra=(column,))
        if not len(found):
            continue
        # Distances across a box face too: the particles are as they are stored.
        offset = found[:, :3] - around
        for i, period in enumerate(periods):
            if period:
                offset[:, i] -= period * np.round(offset[:, i] / period)
        inside = (np.einsum("ij,ij->i", offset, offset) <= radius * radius) \
            & np.isfinite(found[:, 3])
        if not inside.any():
            continue
        potential, offset = found[inside, 3], offset[inside]
        count += len(potential)
        highest = max(highest, float(potential.max()))
        deepest = int(np.argmin(potential))
        if potential[deepest] < best:
            best, best_at = float(potential[deepest]), around + offset[deepest]
    if not count:
        return None, 0, "No particle with a potential lies within the search radius."
    if not highest > best:
        return None, count, "The potential is the same everywhere near it."
    return [float(v) for v in best_at], count, ""


@router.post("/v1/particle_maps/centre", response_model=ObjectCentreResponse)
async def particle_maps_centre(request: ObjectCentreRequest, token: str = _auth,
                               session: Session = Depends(get_session)) -> ObjectCentreResponse:
    """Where the maps of an object are centred when its catalogue has only a
    centre of mass: the deepest potential near it (:func:`potential_minimum_near`).
    A read of one column of the component, a few seconds for tens of millions
    of particles."""
    entry = _require_dataset(session, request.dataset_id)
    from ..point_table import open_point_table  # noqa: PLC0415
    from .render import point_table_spec  # noqa: PLC0415
    spec = point_table_spec(entry)
    if spec is None:
        raise HTTPException(422, "The centre is found in a table of points.")

    def find():
        return potential_minimum_near(open_point_table(spec), request.around, request.radius)

    centre, count, reason = await asyncio.to_thread(find)
    return ObjectCentreResponse(centre=centre, particles=count, reason=reason)


@router.get("/v1/particle_render/{task_id}/maps/{name}")
async def particle_maps_file(task_id: str, name: str, token: str = _auth) -> FileResponse:
    """A file of a finished maps task: ``figure.png`` or one map's FITS."""
    directory = _owned_render(task_id, token)
    if not _SAFE_NAME.match(name) or name.startswith("."):
        raise HTTPException(404, "Unknown file.")
    path = directory / name
    if not path.is_file():
        raise HTTPException(404, f"The task has no file '{name}'.")
    media = "image/png" if name.endswith(".png") else "application/fits"
    return FileResponse(path, media_type=media)
