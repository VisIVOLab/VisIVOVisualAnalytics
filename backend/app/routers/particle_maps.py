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
from .particle_render import (ParticleRenderRequest, RaytraceCamera, _owned_render,
                              _prepare, _projected_planes, _render_dir, start_render_task)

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
        {**req.model_dump(exclude={"maps", "label"}), **update})


def _file_stem(index: int, spec: ParticleMapSpec) -> str:
    name = "surface_density" if spec.kind == "surface_density" else (spec.field or "map")
    return f"map_{index + 1}_" + re.sub(r"[^A-Za-z0-9_.-]+", "_", name)


def _run_maps(task_id: str, entry: dict, req: ParticleMapsRequest, stop: threading.Event) -> dict:
    from astropy.io import fits  # noqa: PLC0415

    from ..object_maps import default_cmap, figure_png, panel_title  # noqa: PLC0415
    from ..projected_units import (fits_unit, physical_planes, pixel_size,  # noqa: PLC0415
                                   projected_fits)
    t0 = time.time()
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
            maps = _projected_planes(particles, single, camera, req.width, req.height)
            cards = {"OBJECT": req.label, "MAPKIND": spec.kind}
            if spec.field:
                cards["QUANTITY"] = spec.field
            data = projected_fits(maps, units, camera, req.width, req.height, req.slab, cards)
            surface = spec.kind == "surface_density"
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
        note = (f"snapshot comoving, scale factor {units['scale_factor']:.4g}"
                if units.get("comoving") else "")
        footer = (f"{units['kernel'].upper()} kernel, {units.get('smoothing') or 'smoothing from the table'}; "
                  f"{depth}; weighted by {units['weighting']}; {req.width} x {req.height} px"
                  f"{'; physical kpc, ' + note if note else ''}; VisIVO Visual Analytics")
        (out / "figure.png").write_bytes(figure_png(
            panels, title=req.label, redshift=units.get("redshift"), kpc_per_pixel=pixel_kpc,
            footer=footer))
    except BaseException:
        import shutil  # noqa: PLC0415
        shutil.rmtree(out, ignore_errors=True)
        raise
    return {"frames": 0, "width": req.width, "height": req.height, "maps": files,
            "figure": "figure.png", "seconds": round(time.time() - t0, 2)}


@router.post("/v1/tasks/particle_maps", response_model=TaskCreateResponse)
async def create_particle_maps_task(request: ParticleMapsRequest, token: str = _auth,
                                    session: Session = Depends(get_session)) -> TaskCreateResponse:
    entry = _require_dataset(session, request.dataset_id)
    from .render import point_table_spec  # noqa: PLC0415
    if point_table_spec(entry) is None:
        raise HTTPException(422, "Projected maps need a table of points.")
    return start_render_task("particle_maps", token,
                             lambda task_id, stop: _run_maps(task_id, entry, request, stop))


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
