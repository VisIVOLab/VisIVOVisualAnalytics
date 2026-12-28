from fastapi import APIRouter, Depends, HTTPException, Query, Request, Response
from pydantic import BaseModel, Field, model_validator
from typing import Any, Literal
import math
import uuid
import logging
import os
from pathlib import Path
from datetime import datetime, timezone
import base64
import numpy as np
import pandas as pd
from astropy.io import fits
from ..schemas import *
from ..dependencies import *
from ..auth import verify_token
from ..sessions import Session, get_session, REGISTRY
from ..tasks import TASKS
from ..product_cache import PRODUCT_CACHE
from ..fits_dataset import ScientificFitsDataset
import asyncio

router = APIRouter(tags=['cube'])

logger = logging.getLogger('visivo.backend')
_auth = Depends(verify_token)

@router.post("/v1/cube/noise", response_model=CubeNoiseResponse, tags=["cube"])
async def cube_noise(
    request: CubeNoiseRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> CubeNoiseResponse:
    """Estimate per-channel noise (MAD and Gaussian sigma) in an emission-free region."""
    from ..compute import worker_noise_estimate
    try:
        path = _require_cube_path(session, request.dataset_id)
        result = await _run_with_limit(
            session,
            worker_noise_estimate,
            path,
            request.x0, request.x1,
            request.y0, request.y1,
            request.channel_start,
            request.channel_end,
        )
    except HTTPException:
        raise
    except Exception as exc:
        return CubeNoiseResponse(valid=False, error=str(exc))
    return CubeNoiseResponse(valid=True, error="", **result)

@router.post("/v1/cube/preview", response_model=CubePreviewResponse, tags=["cube"])
async def cube_preview(
    request: CubePreviewRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> CubePreviewResponse:
    """The cube every ``downsample`` voxels along each axis: block means from
    its brick pyramid when one is ready (issue #320), else a strided sample."""
    from ..compute import worker_cube_preview
    from ..preview_pyramid import ready_pyramid
    try:
        path = _require_cube_path(session, request.dataset_id)
        # Found here, where the pyramid directory is this backend's own (not
        # in a pool or Dask worker); only looked for, never built.
        pyramid_path = None
        if request.source == "auto" and request.downsample > 1:
            pyramid_path = await asyncio.to_thread(ready_pyramid, path)
        result = await _run_with_limit(session, worker_cube_preview, path,
                                       request.downsample, pyramid_path, request.value_scale,
                                       request.default_mask)
    except HTTPException:
        raise
    except Exception as exc:
        return CubePreviewResponse(valid=False, error=str(exc))
    return CubePreviewResponse(valid=True, error="", **result)

@router.post("/v1/cube/slice", response_model=CubeSliceResponse, tags=["cube"])
async def cube_slice(
    request: CubeSliceRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> CubeSliceResponse:
    from ..compute import worker_cube_slice
    try:
        path = _require_cube_path(session, request.dataset_id)
        if request.axis.lower() not in ("x", "y", "z"):
            raise HTTPException(422, "axis must be 'x', 'y' or 'z'.")
        corners = (request.x0, request.x1, request.y0, request.y1)
        if any(v is None for v in corners) and any(v is not None for v in corners):
            raise HTTPException(422, "A slice region needs all of x0, x1, y0 and y1.")
        region = None if corners[0] is None else corners
        # Channel scrubbing must feel instantaneous (<200 ms). Bypass both
        # Dask (overhead ~100-500 ms + queueing behind in-flight slabs/
        # moments) AND the per-session task slot limit (which would 429
        # rapid scroll bursts). A slice is a single-plane read, bounded by
        # max_longest_side for wide planes (issue #381) — it runs comfortably
        # in the local ProcessPoolExecutor.
        result = await _run_interactive(worker_cube_slice, path, request.index,
                                        request.max_longest_side, region,
                                        request.axis.lower(), request.coordinate,
                                        request.value_scale)
    except HTTPException:
        raise
    except Exception as exc:
        return CubeSliceResponse(valid=False, error=str(exc))
    return CubeSliceResponse(valid=True, error="", **result)

@router.post("/v1/cube/subvolume", response_model=CubeSubvolumeResponse, tags=["cube"])
async def cube_subvolume(
    request: CubeSubvolumeRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> CubeSubvolumeResponse:
    from ..compute import worker_cube_subvolume
    try:
        path = _require_cube_path(session, request.dataset_id)
        result = await _run_with_limit(
            session,
            worker_cube_subvolume,
            path,
            request.x0, request.x1,
            request.y0, request.y1,
            request.z0, request.z1,
            request.value_scale,
        )
    except HTTPException:
        raise
    except Exception as exc:
        return CubeSubvolumeResponse(valid=False, error=str(exc))
    return CubeSubvolumeResponse(valid=True, error="", **result)


# ── Binary-streaming variant ──────────────────────────────────────────────
# Same semantics as /v1/cube/subvolume but the voxel buffer is streamed as
# raw little-endian float32 bytes (Content-Type: application/octet-stream),
# with metadata in custom X-Visivo-* response headers. Eliminates the
# base64 + zlib encoding pipeline that empirically dominates wall-time on
# multi-GB payloads (~80 s on a 1.6 GB SDC2 subcube vs ~5-10 s here).
@router.post("/v1/cube/subvolume_bin", tags=["cube"])
async def cube_subvolume_bin(
    request: CubeSubvolumeRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> Response:
    from ..compute import worker_cube_subvolume_raw
    try:
        path = _require_cube_path(session, request.dataset_id)
        # Bypass the per-session task-slot limit (VISIVO_MAX_CONCURRENT_TASKS,
        # default 3). The binary endpoint is designed to be called as a
        # burst of N parallel POSTs by the desktop client for client-side
        # transport parallelism (4 slabs of one logical ROI in flight at
        # once). Counting each slab against the per-session quota would
        # cause the 4th POST to receive HTTP 429, the client to fall back
        # to the slow legacy JSON path, and the parallelism win to be
        # lost. The slab reads are I/O-bound on BeeGFS, not compute-heavy,
        # so unbounded concurrency here is safe.
        result = await _run(
            worker_cube_subvolume_raw,
            path,
            request.x0, request.x1,
            request.y0, request.y1,
            request.z0, request.z1,
            request.value_scale,
        )
    except HTTPException:
        raise
    except ValueError as exc:
        # Bad user input — a ROI wholly outside the cube, or inverted after
        # clamping — is 422, not a server error. The worker raises ValueError for
        # exactly those, and the other binary cube routes already answer this way;
        # this one was returning 500 for "Invalid subvolume ROI."
        return Response(content=str(exc).encode("utf-8"),
                        media_type="text/plain", status_code=422)
    except Exception as exc:
        return Response(
            content=str(exc).encode("utf-8"),
            media_type="text/plain",
            status_code=500,
        )

    raw_bytes: bytes = result["raw_bytes"]
    headers = {
        "X-Visivo-Width": str(result["width"]),
        "X-Visivo-Height": str(result["height"]),
        "X-Visivo-Depth": str(result["depth"]),
        "X-Visivo-Scalar-Type": str(result["scalar_type"]),
        "X-Visivo-Range-Min": repr(float(result["range_min"])),
        "X-Visivo-Range-Max": repr(float(result["range_max"])),
        "X-Visivo-Spectral-Axis-Type": str(result.get("spectral_axis_type", "")),
        "X-Visivo-Spectral-Axis-Unit": str(result.get("spectral_axis_unit", "")),
        "X-Visivo-Bunit": str(result.get("bunit", "")),
        "X-Visivo-Byte-Order": "little",
        "Content-Length": str(len(raw_bytes)),
    }
    return Response(
        content=raw_bytes,
        media_type="application/octet-stream",
        headers=headers,
    )


# ── Levels of detail of a large cube (issue #321) ───────────────────────────
# The desktop draws a coarse preview of the whole cube and, where the camera
# looks, finer blocks of one level, each a box with a one-sample ghost. The
# rules (pyramid, strided, cube) are in app/region_level.py.


@router.post("/v1/cube/region_level_bin", tags=["cube"],
             responses={409: {"description": "source 'pyramid' and the cube has no "
                                             "complete and current brick pyramid."},
                        413: {"description": "The box, ghosts included, is larger than "
                                             "VISIVO_REGION_LEVEL_MAX_BYTES."}})
async def cube_region_level_bin(
    request: CubeRegionLevelRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> Response:
    """A box of one level of the cube with ``ghost`` samples on every side, as
    raw little-endian float32 (z, y, x), the edge repeated outside the cube and
    blanks NaN. ``X-Visivo-Source`` says where it came from (``cube`` for
    level 0, ``pyramid``, ``strided``), ``X-Visivo-Level-Origin`` the level
    index (x, y, z) of sample 0, and ``X-Visivo-Voxel-Offset`` the cube voxels
    from a level voxel's first cube voxel to its centre. Never starts a
    pyramid build; like subvolume_bin it takes no task slot (the desktop asks
    for several blocks at once)."""
    from ..compute import worker_cube_region_level_raw
    from ..preview_pyramid import ready_pyramid
    from ..region_level import NoPyramid, box_bytes, max_bytes
    path = _require_cube_path(session, request.dataset_id)
    box = (request.x0, request.x1, request.y0, request.y1, request.z0, request.z1)
    size, limit = box_bytes(box, request.ghost), max_bytes()
    if size > limit:
        return Response(content=(f"The box is {size / 1024 ** 2:.0f} MiB with its ghosts, more "
                                 f"than the {limit / 1024 ** 2:.0f} MiB one request may take: "
                                 "ask for it in smaller boxes.").encode("utf-8"),
                        media_type="text/plain", status_code=413)
    # Looked for here, where the pyramid directory is this backend's own (not
    # in a pool or Dask worker); never built.
    pyramid_path = None
    if request.level > 0 and request.source != "strided":
        pyramid_path = await asyncio.to_thread(ready_pyramid, path)
        if pyramid_path is None and request.source == "pyramid":
            return Response(content=b"The cube has no complete and current brick pyramid: "
                                    b"ask /v1/cube/pyramid_status with build true, or use "
                                    b"source 'auto'.",
                            media_type="text/plain", status_code=409)
    try:
        result = await _run(worker_cube_region_level_raw, path, request.level, *box,
                            request.ghost, pyramid_path, request.source, request.value_scale)
    except NoPyramid as exc:
        return Response(content=str(exc).encode("utf-8"), media_type="text/plain",
                        status_code=409)
    except ValueError as exc:
        return Response(content=str(exc).encode("utf-8"), media_type="text/plain",
                        status_code=422)
    except Exception as exc:  # noqa: BLE001 - the binary routes answer text/plain
        return Response(content=str(exc).encode("utf-8"), media_type="text/plain",
                        status_code=500)
    raw_bytes: bytes = result["raw_bytes"]
    ox, oy, oz = result["level_origin"]
    headers = {
        "X-Visivo-Width": str(result["width"]),
        "X-Visivo-Height": str(result["height"]),
        "X-Visivo-Depth": str(result["depth"]),
        "X-Visivo-Scalar-Type": "float32",
        "X-Visivo-Range-Min": repr(float(result["range_min"])),
        "X-Visivo-Range-Max": repr(float(result["range_max"])),
        "X-Visivo-Byte-Order": "little",
        "X-Visivo-Level": str(result["level"]),
        "X-Visivo-Source": str(result["source"]),
        "X-Visivo-Level-Origin": f"{ox},{oy},{oz}",
        "X-Visivo-Voxel-Offset": repr(float(result["voxel_offset"])),
        "Content-Length": str(len(raw_bytes)),
    }
    return Response(content=raw_bytes, media_type="application/octet-stream", headers=headers)


@router.post("/v1/cube/pyramid_status", response_model=PyramidStatusResponse, tags=["cube"],
             responses={202: {"model": PyramidStatusResponse,
                              "description": "The pyramid is being built (state "
                                             "``building``, ``preparing`` true): ask again "
                                             "in a moment."}})
async def cube_pyramid_status(
    request: PyramidStatusRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> Any:
    """The state of the cube's brick pyramid and its levels' shapes, for the
    desktop's levels of detail. Starts a build only with ``build`` true;
    answers 202 while one is running."""
    from fastapi.responses import JSONResponse  # noqa: PLC0415
    from ..region_level import pyramid_status
    path = _require_cube_path(session, request.dataset_id)
    try:
        status = await asyncio.to_thread(pyramid_status, path, request.build)
    except Exception as exc:  # noqa: BLE001 - e.g. a pyramid directory that cannot be written
        raise HTTPException(status_code=500,
                            detail=f"The brick pyramid's state could not be read: {exc}") from exc
    answer = PyramidStatusResponse(preparing=status["state"] == "building", **status)
    if answer.preparing:
        return JSONResponse(status_code=202, content=answer.model_dump())
    return answer


# ── Reduced cube for a headset (issue #167) ─────────────────────────────────
# The WebXR page (app/static/vr) renders a reduced copy of the cube on the
# headset's own GPU, so head and controller motion never wait for the network;
# the analysis stays on the full cube. /reduced_info answers the shape, the
# factors, the default threshold and the world coordinates of the reduced
# voxels (JSON); /reduced_bin streams the reduced cube as an 8- or 16-bit 3-D
# texture. The rules are in app/cube_reduce.py. A large cube's reduced cube
# comes from a level of its brick pyramid instead of a pass over the whole
# cube; while the pyramid is built, both routes answer 202 with the fraction
# done.


def _vr_pyramid_bytes() -> int:
    """Cubes larger than this (as float32) get their reduced cube from their
    brick pyramid by default: ``VISIVO_VR_PYRAMID_BYTES``, else the render
    sessions' in-core limit (the cubes they draw from the pyramid too)."""
    from ..render_session._ooc import OOC_BYTES  # noqa: PLC0415
    return int(os.environ.get("VISIVO_VR_PYRAMID_BYTES", str(OOC_BYTES)))


class CubeReducedRequest(BaseModel):
    dataset_id: str
    #: Integer binning of both spatial axes; 0 picks the smallest factor that
    #: brings both to at most ``max_dim`` reduced voxels.
    #: No useful upper bound on a factor: the reads are bounded by size
    #: (app/cube_reduce.py piece_lengths), whatever the factors, and any factor
    #: reduced_info proposes is accepted here (it is at most an axis' length).
    factor_xy: int = Field(default=0, ge=0, le=1 << 31)
    #: Integer binning of the spectral axis; 0 picks it the same way.
    factor_z: int = Field(default=0, ge=0, le=1 << 31)
    max_dim: int = Field(default=256, ge=16, le=2048)
    #: ``mean`` (over each block's finite voxels) or ``max`` (largest finite value).
    mode: Literal["mean", "max"] = "mean"
    #: ``uint8`` (0 = blank, 1..255 = the range) or ``float16`` (normalised, < 0 = blank).
    encoding: Literal["uint8", "float16"] = "uint8"
    #: Where the reduced cube is read from: ``cube`` (a pass over the whole
    #: cube), ``pyramid`` (a level of the cube's brick pyramid, built first when
    #: missing; mean binning only), or ``auto``: the pyramid for a cube larger
    #: than ``VISIVO_VR_PYRAMID_BYTES`` binned by the mean, else the cube.
    source: Literal["auto", "pyramid", "cube"] = "auto"
    #: The value scale the voxels are quantised on (issue #317): ``linear``,
    #: ``log`` (log10 of the values; a value at or below zero is blank), or
    #: ``auto``: log only for a simulation volume (reduced_info's
    #: ``simulation``) whose values are positive and span more than three
    #: decades (a density), linear for every other cube (radio, masked or
    #: moment-derived ones included). Only reduced_bin uses it.
    scale: Literal["auto", "linear", "log"] = "auto"


def _reduced_source(path: str, request: CubeReducedRequest):
    """``(pyramid path or None, None, note)`` when the reduced cube can be made
    now, ``(None, a 202 response, "")`` while the cube's brick pyramid is being
    built. With ``auto``, a pyramid that cannot be had (a directory that cannot
    be written, a build that failed) falls back to the whole cube, in bounded
    pieces, and ``note`` says why. Runs in a thread: it stats files and may
    start the build's process."""
    from fastapi.responses import JSONResponse  # noqa: PLC0415
    from ..brick_pyramid import default_pyramid_path  # noqa: PLC0415
    from ..pyramid_builds import ensure_pyramid  # noqa: PLC0415
    from ..region_level import cube_shape, pyramid_eligible  # noqa: PLC0415
    from ..volume_source import volume_shape  # noqa: PLC0415

    if request.source == "cube":
        return None, None, ""
    try:
        full, hdu = volume_shape(path, None)
    except Exception as exc:  # noqa: BLE001
        raise HTTPException(422, f"The cube could not be read: {exc}") from exc
    shape = cube_shape(full)
    # A pyramid holds the cube the reduction reads (the same axes) when the
    # file has exactly three axes longer than one.
    fits = pyramid_eligible(full)
    if request.source == "auto":
        if not fits or request.mode != "mean" or \
                int(np.prod(shape)) * 4 <= _vr_pyramid_bytes():
            return None, None, ""
    elif not fits:
        raise HTTPException(422, f"A cube of shape {full} has no brick pyramid of its "
                                 "spectral cube: use source 'cube'.")
    elif request.mode != "mean":
        raise HTTPException(422, "A reduced cube from the brick pyramid is binned by the "
                                 "mean (its levels are means): use source 'cube' for max.")
    try:
        built = ensure_pyramid(path, hdu)
        failure = f"Building the cube's brick pyramid failed: {built.error}" \
            if built.state == "failed" else ""
    except Exception as exc:  # noqa: BLE001 - e.g. a pyramid directory that cannot be written
        built, failure = None, f"The brick pyramid could not be built: {exc}"
    if failure:
        if request.source == "auto":
            logger.warning("[reduced] %s: the whole cube is read instead", failure)
            return None, None, f"{failure} The whole cube was read instead."
        raise HTTPException(500, f"{failure} Choose \"Read from: whole cube\" (source 'cube').")
    if built.state == "ready":
        return str(default_pyramid_path(path, hdu)), None, ""
    return None, JSONResponse(status_code=202, content={
        "valid": False, "preparing": True, "progress": round(built.progress, 3),
        "error": "Building the cube's brick pyramid for the headset's reduced cube."}), ""


_PREPARING = {202: {"description": "The cube's brick pyramid is being built: "
                                   "``{valid: false, preparing: true, progress: 0..1, "
                                   "error}``. Ask again in a moment."}}


@router.post("/v1/cube/reduced_info", tags=["cube"], responses=_PREPARING)
async def cube_reduced_info(
    request: CubeReducedRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> Any:
    """Shape, factors, default threshold and world axes of the reduced cube the
    VR page renders, without reducing it. ``source`` says where it comes from:
    ``cube``, or ``pyramid`` with the level in ``pyramid``."""
    from ..compute import worker_cube_reduced_info
    path = _require_cube_path(session, request.dataset_id)
    pyramid_path, preparing, note = await asyncio.to_thread(_reduced_source, path, request)
    if preparing is not None:
        return preparing
    try:
        info = await _run(worker_cube_reduced_info, path, request.factor_xy,
                          request.factor_z, request.max_dim, request.encoding, True,
                          pyramid_path)
    except ValueError as exc:
        raise HTTPException(status_code=422, detail=str(exc)) from exc
    # Whether a render session draws this cube out of core, from its brick
    # pyramid (render_session/_ooc.py); its stereo frames are then drawn from
    # one pyramid level.
    from ..render_session._ooc import wants_out_of_core
    nx, ny, nz = info["full_shape"]
    info["render_out_of_core"] = bool(wants_out_of_core(int(nx) * int(ny) * int(nz) * 4))
    info["source_note"] = note
    # The other fields of a multi-field source (a VBT volume's fields, a PLUTO
    # output's variables), for the headset's variable picker (issue #317):
    # ``fields`` [{name, path}] and ``field_name``, as /v1/datasets/open gives
    # them; empty for any other cube. Listing them never fails the answer.
    from ..volume_source import field_listing  # noqa: PLC0415
    try:
        fields, field_name = await asyncio.to_thread(field_listing, path)
    except Exception as exc:  # noqa: BLE001
        logger.warning("[reduced] the fields beside %s could not be listed: %s", path, exc)
        fields, field_name = [], ""
    info["fields"] = fields
    info["field_name"] = field_name
    return info


#: reduced_bin requests being computed, by (session, cube, parameters): a second
#: identical request waits for the first one's result.
_REDUCED_IN_FLIGHT: dict[tuple, asyncio.Future] = {}


@router.post("/v1/cube/reduced_bin", tags=["cube"], responses=_PREPARING)
async def cube_reduced_bin(
    request: CubeReducedRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> Response:
    """The reduced cube as raw 8- or 16-bit voxels (x fastest), with its value
    range and its default threshold in headers (mean: the noise rule on the
    reduced cube; max: the full cube's threshold; a simulation volume: the
    structure rule), and its value scale (``X-Visivo-Scale``: on ``log`` the
    codes are of log10 of the values, over ``X-Visivo-Log-Range``). From the cube it reads the
    whole cube, from the pyramid one level; it takes a compute slot."""
    from ..compute import worker_cube_reduced
    path = _require_cube_path(session, request.dataset_id)
    pyramid_path, preparing, note = await asyncio.to_thread(_reduced_source, path, request)
    if preparing is not None:
        return preparing
    try:
        # Heavy: a whole-cube pass, or a level and its border repair, takes
        # seconds; the interactive pool is left to slices and probes. The same
        # request already running for this session (a page resending after a
        # dropped connection) is joined, not computed twice.
        # The file's identity (size, modification time) in the key: a file
        # written again at the same path (an Isolate rerun) is computed anew,
        # not joined to the old file's computation.
        from ..product_cache import file_identity  # noqa: PLC0415
        identity = await asyncio.to_thread(file_identity, path)
        key = (session.session_id, path, identity, request.factor_xy, request.factor_z,
               request.max_dim, request.mode, request.encoding, pyramid_path, request.scale)
        task = _REDUCED_IN_FLIGHT.get(key)
        if task is None:
            task = asyncio.ensure_future(_run_heavy_with_limit(
                session, worker_cube_reduced, path, request.factor_xy, request.factor_z,
                request.max_dim, request.mode, request.encoding, True, pyramid_path,
                request.scale))
            _REDUCED_IN_FLIGHT[key] = task
            task.add_done_callback(lambda _t, k=key: _REDUCED_IN_FLIGHT.pop(k, None))
        result = await asyncio.shield(task)
    except HTTPException:
        raise
    except ValueError as exc:
        return Response(content=str(exc).encode("utf-8"), media_type="text/plain",
                        status_code=422)
    except Exception as exc:  # noqa: BLE001 - the binary routes answer text/plain
        return Response(content=str(exc).encode("utf-8"), media_type="text/plain",
                        status_code=500)
    raw: bytes = result["raw_bytes"]
    fx, fy, fz = result["factors"]
    fw, fh, fd = result["full_shape"]
    plan = result.get("pyramid") or {}
    headers = {
        "X-Visivo-Width": str(result["width"]),
        "X-Visivo-Height": str(result["height"]),
        "X-Visivo-Depth": str(result["depth"]),
        "X-Visivo-Scalar-Type": result["encoding"],
        "X-Visivo-Byte-Order": "little",
        "X-Visivo-Range-Min": repr(float(result["range_min"])),
        "X-Visivo-Range-Max": repr(float(result["range_max"])),
        # Issue #317: on a log scale the codes span log10 of the values over
        # Log-Range; Range-Min/Max stay values (the positive ones').
        "X-Visivo-Scale": str(result.get("scale", "linear")),
        "X-Visivo-Log-Range": (f"{float(result['log_min'])!r},{float(result['log_max'])!r}"
                               if result.get("scale") == "log" else ""),
        "X-Visivo-Nonpositive-Voxels": str(int(result.get("nonpositive_voxels", 0))),
        "X-Visivo-Full-Shape": f"{fw},{fh},{fd}",
        "X-Visivo-Bin-Factors": f"{fx},{fy},{fz}",
        "X-Visivo-Bin-Mode": result["mode"],
        "X-Visivo-Threshold": ("" if result["threshold"] is None
                               else repr(float(result["threshold"]))),
        "X-Visivo-Bunit": str(result.get("bunit", "")),
        "X-Visivo-Source": str(result.get("source", "cube")),
        "X-Visivo-Pyramid-Level": str(plan["level"]) if plan else "",
        "X-Visivo-Border-Voxels": (f"{plan['border']['border']},{plan['border']['repaired']}"
                                   if plan and plan.get("border") else ""),
        # The revision of the file the worker actually read (reduced_info's
        # file_revision): the page refuses a cube of another revision. A
        # request that joined this computation gets the same, true, revision.
        "X-Visivo-File-Revision": str(result.get("file_revision", "")),
        "Content-Length": str(len(raw)),
    }
    return Response(content=raw, media_type="application/octet-stream", headers=headers)


# ── Several fields on one grid, for the headset's overlay (issue #357) ──────
# The VR page overlays two or three fields of one simulation volume (a VBT
# volume's fields, a PLUTO output's variables) in one multi-channel 3-D
# texture. This route reduces them on ONE grid: the first field with the
# request's factors (0: automatic, as reduced_bin plans them, so it matches
# the cube on show), every other field with the first one's factors given
# explicitly. Each field keeps its own source (its own brick pyramid, or the
# whole cube), its own value scale (auto: log for a positive density spanning
# more than three decades, linear for a velocity), range and threshold. The
# answer interleaves the fields' codes, the channel innermost.

#: At most this many fields are overlaid, and channels a voxel may carry.
OVERLAY_MAX_FIELDS = 3
OVERLAY_MAX_CHANNELS = 4
#: The largest answer (all channels): two headset textures' worth (128 MiB),
#: e.g. three 256³ fields in float16, or four channels of them; checked after
#: the first field is reduced, before the others are.
OVERLAY_MAX_BYTES = 2 * 64 * 1024 * 1024


class CubeReducedFieldsRequest(CubeReducedRequest):
    #: The fields to reduce, by their names in reduced_info's ``fields`` (the
    #: siblings of the dataset's field reference), in channel order.
    fields: list[str] = Field(min_length=2, max_length=OVERLAY_MAX_FIELDS)
    #: One value scale per field; empty: the request's ``scale`` for each.
    scales: list[Literal["auto", "linear", "log"]] = Field(default_factory=list,
                                                            max_length=OVERLAY_MAX_FIELDS)
    #: Channels per voxel in the answer: 0 is one per field; more pads each
    #: voxel with zero codes (two fields into a three-channel texture).
    channels: int = Field(default=0, ge=0, le=OVERLAY_MAX_CHANNELS)

    @model_validator(mode="after")
    def _consistent(self) -> "CubeReducedFieldsRequest":
        if len(set(self.fields)) != len(self.fields):
            raise ValueError("A field is named twice in fields.")
        if self.scales and len(self.scales) != len(self.fields):
            raise ValueError(f"scales has {len(self.scales)} entries for "
                             f"{len(self.fields)} fields: give one per field, or none.")
        if self.channels and self.channels < len(self.fields):
            raise ValueError(f"channels {self.channels} cannot hold {len(self.fields)} fields.")
        return self


def _interleave(raws: list[bytes], channels: int, encoding: str) -> bytes:
    """The fields' codes (each x fastest) as one buffer, the channel
    innermost; channels past the fields hold zero codes (blank)."""
    dtype = np.dtype("<u2") if encoding == "float16" else np.dtype("u1")
    first = np.frombuffer(raws[0], dtype=dtype)
    out = np.zeros((first.size, channels), dtype=dtype)
    for c, raw in enumerate(raws):
        out[:, c] = np.frombuffer(raw, dtype=dtype)
    return out.tobytes()


def _json_number(v: Any) -> float | None:
    try:
        f = float(v)
    except (TypeError, ValueError):
        return None
    return f if math.isfinite(f) else None


@router.post("/v1/cube/reduced_fields_bin", tags=["cube"], responses=_PREPARING)
async def cube_reduced_fields_bin(
    request: CubeReducedFieldsRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> Response:
    """Two or three fields of the dataset's source reduced on one grid, as
    one interleaved buffer: voxel index ((z·h + y)·w + x)·C + c, uint8 codes
    or little-endian float16, each channel quantised on its own field's scale
    and range (``X-Visivo-Fields``). 202 while any field's brick pyramid is
    built (every field's build is started)."""
    import json  # noqa: PLC0415
    from fastapi.responses import JSONResponse  # noqa: PLC0415
    from .. import cube_reduce  # noqa: PLC0415
    from ..compute import worker_cube_reduced  # noqa: PLC0415
    from ..volume_source import field_listing  # noqa: PLC0415

    path = _require_cube_path(session, request.dataset_id)
    try:
        listed, _name = await asyncio.to_thread(field_listing, path)
    except Exception as exc:  # noqa: BLE001
        raise HTTPException(422, f"The fields beside this cube could not be listed: {exc}") from exc
    if not listed:
        raise HTTPException(422, "This cube is not a field of a multi-field source (a VBT "
                                 "volume's field, a PLUTO variable): it has no fields to overlay.")
    by_name: dict[str, str] = {}
    for f in listed:
        by_name.setdefault(str(f["name"]), str(f["path"]))
    unknown = [n for n in request.fields if n not in by_name]
    if unknown:
        raise HTTPException(422, f"No field {', '.join(map(repr, unknown))} beside this cube: "
                                 f"its fields are {', '.join(by_name)}.")
    paths = [by_name[n] for n in request.fields]
    scales = list(request.scales) or [request.scale] * len(paths)
    channels = request.channels or len(paths)

    # One grid only: fields of different shapes are refused before any of
    # them is reduced (the shapes come from the headers, nothing is read).
    from ..volume_source import volume_shape  # noqa: PLC0415

    def shapes() -> list[list[int]]:
        return [[int(n) for n in volume_shape(p, None)[0]] for p in paths]
    try:
        full = await asyncio.to_thread(shapes)
    except Exception as exc:  # noqa: BLE001
        raise HTTPException(422, f"A field could not be read: {exc}") from exc
    for name, s in zip(request.fields[1:], full[1:]):
        if s != full[0]:
            raise HTTPException(422, f"The field {name!r} is {s}, not {full[0]} as "
                                     f"{request.fields[0]!r}: fields of one grid only.")

    # Every field's source first (each one's pyramid build started), so a
    # page waiting for a 202 waits once for all of them.
    sources = []
    building = []
    for p in paths:
        pyramid_path, preparing, note = await asyncio.to_thread(_reduced_source, p, request)
        sources.append((pyramid_path, note))
        if preparing is not None:
            building.append(json.loads(preparing.body))
    if building:
        done = len(paths) - len(building)
        progress = (done + sum(float(b.get("progress", 0.0)) for b in building)) / len(paths)
        return JSONResponse(status_code=202, content={
            "valid": False, "preparing": True, "progress": round(progress, 3),
            "error": (f"Building the brick pyramids of {len(building)} of the {len(paths)} "
                      "fields for the headset's overlay.")})

    results = []
    factors = (request.factor_xy, request.factor_xy, request.factor_z)
    try:
        for i, (p, (pyramid_path, _note)) in enumerate(zip(paths, sources)):
            fxy, _fy, fz = factors
            result = await _run_heavy_with_limit(
                session, worker_cube_reduced, p, fxy, fz, request.max_dim, request.mode,
                request.encoding, True, pyramid_path, scales[i])
            if i == 0:
                factors = tuple(int(f) for f in result["factors"])
                if factors[0] != factors[1]:
                    raise ValueError(f"The first field came binned {factors}: the x and y "
                                     "factors differ, so the others cannot follow it.")
                w, h, d = result["width"], result["height"], result["depth"]
                nbytes = w * h * d * channels * cube_reduce.BYTES_PER_VOXEL.get(request.encoding, 2)
                if nbytes > OVERLAY_MAX_BYTES:
                    raise ValueError(f"{channels} channels of {w} x {h} x {d} voxels "
                                     f"({nbytes / 2**20:.0f} MiB in {request.encoding}) are more than "
                                     f"{OVERLAY_MAX_BYTES // 2**20} MiB: use larger factors or uint8.")
            else:
                head = results[0]
                if list(result["full_shape"]) != list(head["full_shape"]):
                    raise ValueError(
                        f"The field {request.fields[i]!r} is {result['full_shape']}, not "
                        f"{head['full_shape']} as {request.fields[0]!r}: fields of one grid only.")
                same = (tuple(result["factors"]) == factors
                        and (result["width"], result["height"], result["depth"])
                        == (head["width"], head["height"], head["depth"]))
                if not same:
                    return Response(content=(
                        f"The field {request.fields[i]!r} came reduced to "
                        f"{result['width']} x {result['height']} x {result['depth']} by "
                        f"{result['factors']}, not {head['width']} x {head['height']} x "
                        f"{head['depth']} by {list(factors)} as {request.fields[0]!r}."
                    ).encode("utf-8"), media_type="text/plain", status_code=500)
            results.append(result)
    except HTTPException:
        raise
    except ValueError as exc:
        return Response(content=str(exc).encode("utf-8"), media_type="text/plain",
                        status_code=422)
    except Exception as exc:  # noqa: BLE001 - the binary routes answer text/plain
        return Response(content=str(exc).encode("utf-8"), media_type="text/plain",
                        status_code=500)

    raw = await asyncio.to_thread(_interleave, [r["raw_bytes"] for r in results],
                                  channels, request.encoding)
    head = results[0]
    described = []
    for name, p, r, (_pyr, note) in zip(request.fields, paths, results, sources):
        plan = r.get("pyramid") or {}
        described.append({
            "name": name, "path": p, "scale": str(r.get("scale", "linear")),
            "range_min": _json_number(r["range_min"]), "range_max": _json_number(r["range_max"]),
            "log_min": _json_number(r.get("log_min")), "log_max": _json_number(r.get("log_max")),
            "threshold": _json_number(r.get("threshold")),
            "nonpositive_voxels": int(r.get("nonpositive_voxels", 0)),
            "bunit": str(r.get("bunit", "")), "source": str(r.get("source", "cube")),
            "pyramid_level": int(plan["level"]) if plan else None,
            "file_revision": str(r.get("file_revision", "")),
            "source_note": note,
        })
    fx, fy, fz = factors
    fw, fh, fd = head["full_shape"]
    headers = {
        "X-Visivo-Width": str(head["width"]),
        "X-Visivo-Height": str(head["height"]),
        "X-Visivo-Depth": str(head["depth"]),
        "X-Visivo-Scalar-Type": head["encoding"],
        "X-Visivo-Byte-Order": "little",
        "X-Visivo-Full-Shape": f"{fw},{fh},{fd}",
        "X-Visivo-Bin-Factors": f"{fx},{fy},{fz}",
        "X-Visivo-Bin-Mode": head["mode"],
        "X-Visivo-Channels": str(channels),
        "X-Visivo-Fields": json.dumps(described, ensure_ascii=True, separators=(",", ":"),
                                      allow_nan=False),
        "Content-Length": str(len(raw)),
    }
    return Response(content=raw, media_type="application/octet-stream", headers=headers)


# ── Tilted-ring kinematic model (F2) ────────────────────────────────────────
# Build a model PPV cube of a regularly rotating disk from a compact tilted-ring
# parameter set and stream it as raw little-endian float32 (same wire format as
# subvolume_bin). The desktop contours it over the data cube so anomalous gas
# (emission outside the model footprint/velocity field) stands out.

class CubeKinematicRing(BaseModel):
    """One ring of a per-ring (warped) tilted-ring model."""
    r_pix: float = Field(gt=0.0, allow_inf_nan=False)             # ring radius, pixels
    pa_deg: float = Field(allow_inf_nan=False)                    # position angle at this ring
    incl_deg: float = Field(ge=0.0, le=90.0, allow_inf_nan=False) # inclination at this ring
    vrot: float = Field(allow_inf_nan=False)                      # rotation velocity at this ring


class CubeKinematicModelRequest(BaseModel):
    dataset_id: str
    # Finite-only floats (reject NaN/inf at the API boundary).
    x0: float = Field(allow_inf_nan=False)            # disk centre, pixels
    y0: float = Field(allow_inf_nan=False)
    vsys: float = Field(allow_inf_nan=False)          # systemic velocity (spectral unit)
    sigma: float = Field(gt=0.0, allow_inf_nan=False)      # line dispersion (spectral unit)
    # Scalar single-ring parameters — REQUIRED when `rings` is empty (enforced by
    # the validator below), optional/ignored for a per-ring request.
    pa_deg: float | None = Field(default=None, allow_inf_nan=False)       # position angle of major axis
    incl_deg: float | None = Field(default=None, ge=0.0, le=90.0, allow_inf_nan=False)  # 0 face-on … 90 edge-on
    vrot: float | None = Field(default=None, allow_inf_nan=False)         # flat rotation velocity
    rmax_pix: float | None = Field(default=None, gt=0.0, allow_inf_nan=False)  # disk radius, pixels
    # Optional per-ring profile (3DBarolo/TiRiFiC-style warp + rotation curve).
    # When given the model varies PA/incl/Vrot with radius and rmax = the
    # outermost ring; the scalar pa/incl/vrot/rmax are ignored.
    rings: list[CubeKinematicRing] = Field(default_factory=list)

    @model_validator(mode="after")
    def _validate_params(self) -> "CubeKinematicModelRequest":
        if not self.rings:
            missing = [n for n in ("pa_deg", "incl_deg", "vrot", "rmax_pix")
                       if getattr(self, n) is None]
            if missing:
                raise ValueError(
                    "scalar kinematic model requires " + ", ".join(missing)
                    + " (or provide a `rings` per-ring profile)")
        else:
            # Ring radii must be distinct: duplicate radii make the piecewise
            # interpolation order-dependent and impossible for a user to reason
            # about.
            radii = [r.r_pix for r in self.rings]
            if len(set(radii)) != len(radii):
                raise ValueError("ring radii (r_pix) must be distinct")
        return self


@router.post("/v1/cube/kinematic_model_bin", tags=["cube"])
async def cube_kinematic_model_bin(
    request: CubeKinematicModelRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> Response:
    from ..kinematic_model import kinematic_model_worker, max_voxels, ModelTooLargeError
    try:
        path = _require_cube_path(session, request.dataset_id)
        # Plain tuples (picklable for the pre-forked worker pool). Empty when the
        # request is a scalar single-ring model.
        rings = [(r.r_pix, r.pa_deg, r.incl_deg, r.vrot) for r in request.rings]
        # Scalar params are validated non-None when rings is empty; when rings is
        # given they are ignored, so coalesce None → 0.0 for the positional call.
        result = await _run_heavy_with_limit(
            session,
            kinematic_model_worker,
            path,
            request.x0, request.y0,
            request.pa_deg or 0.0, request.incl_deg or 0.0,
            request.vsys, request.vrot or 0.0,
            request.rmax_pix or 1.0, request.sigma,
            max_voxels(),
            rings,
        )
    except HTTPException:
        raise
    except ModelTooLargeError as exc:
        return Response(content=str(exc).encode("utf-8"),
                        media_type="text/plain", status_code=413)
    except Exception as exc:
        return Response(content=str(exc).encode("utf-8"),
                        media_type="text/plain", status_code=500)

    raw_bytes: bytes = result["raw_bytes"]
    headers = {
        "X-Visivo-Width": str(result["width"]),
        "X-Visivo-Height": str(result["height"]),
        "X-Visivo-Depth": str(result["depth"]),
        "X-Visivo-Scalar-Type": "float32",
        "X-Visivo-Peak": repr(float(result["peak"])),
        "X-Visivo-Spectral-Axis-Unit": str(result.get("spectral_axis_unit", "")),
        "X-Visivo-Spectral-Mode": str(result.get("spectral_mode", "")),
        "X-Visivo-Byte-Order": "little",
        "Content-Length": str(len(raw_bytes)),
    }
    if "spectral_min" in result:
        headers["X-Visivo-Spectral-Min"] = repr(float(result["spectral_min"]))
        headers["X-Visivo-Spectral-Max"] = repr(float(result["spectral_max"]))
    return Response(content=raw_bytes, media_type="application/octet-stream",
                    headers=headers)

# ── Sub-cube extraction (crop ROI → new FITS dataset) ───────────────────────
# Inputs are inclusive 0-indexed pixel/channel ranges (same convention as
# CubeSubvolumeRequest). The output is written to a tempfile and registered
# as a new dataset in the current session so the client can immediately
# open it without an extra round-trip — same pattern as the Baseline
# Subtraction endpoint.

class CubeSaveSubregionRequest(BaseModel):
    dataset_id: str
    x0: int
    x1: int
    y0: int
    y1: int
    z0: int
    z1: int
    # Persistent Workspace Exports filename (basename only — no slashes).
    # If empty, a default is synthesised from source name + crop range.
    output_basename: str = ""
    # The brightness unit the file is written in (issue #582), one of the
    # file's offers (POST /v1/units/brightness); empty: the file's own.
    display_unit: str = ""


class CubeSaveSubregionResponse(BaseModel):
    valid: bool
    error: str = ""
    new_dataset_id: str = ""
    output_path: str = ""
    workspace_filename: str = ""
    width: int = 0
    height: int = 0
    depth: int = 0
    range_min: float = 0.0
    range_max: float = 0.0


@router.post("/v1/cube/save_subregion",
             response_model=CubeSaveSubregionResponse, tags=["cube"])
async def cube_save_subregion(
    request: CubeSaveSubregionRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> CubeSaveSubregionResponse:
    """Crop the source cube to ``[z0..z1, y0..y1, x0..x1]`` and persist it
    in the **Workspace Exports** dir (default ``~/.visivo/exports/``).

    Filename collisions are resolved by suffixing ``_1``, ``_2``, … so the
    user never silently overwrites a previous export."""
    from ..compute import worker_cube_save_subregion  # noqa: PLC0415
    try:
        entry = _require_dataset(session, request.dataset_id)
        if entry["kind"] != "cube":
            raise HTTPException(422, "Sub-cube export requires a spectral cube dataset.")

        # Default basename: <src_stem>_subcube_x<a>-<b>_y<a>-<b>_z<a>-<b>.fits
        # — encodes the crop in the filename so the user can tell apart
        # exports from the same parent cube at a glance.
        src_stem = Path(entry["path"]).stem
        default_basename = (
            f"{src_stem}_subcube_x{request.x0}-{request.x1}"
            f"_y{request.y0}-{request.y1}_z{request.z0}-{request.z1}.fits"
        )
        basename = request.output_basename.strip() or default_basename
        output_path = str(make_workspace_path(basename))

        result = await _run_with_limit(
            session,
            worker_cube_save_subregion,
            entry["path"],
            output_path,
            request.x0, request.x1,
            request.y0, request.y1,
            request.z0, request.z1,
            request.display_unit or None,
        )
    except HTTPException:
        raise
    except Exception as exc:
        return CubeSaveSubregionResponse(valid=False, error=str(exc))

    new_id = f"ds_{uuid.uuid4().hex[:12]}"
    session.datasets[new_id] = {
        "path":   result["output_path"],
        "kind":   "cube",
        "width":  result["width"],
        "height": result["height"],
        "depth":  result["depth"],
    }
    workspace_filename = Path(result["output_path"]).name
    logger.info(
        "[save_subregion] registered new dataset  new_id=%s  path=%s  "
        "shape=(d=%s, h=%s, w=%s)",
        new_id, result["output_path"],
        result["depth"], result["height"], result["width"],
    )
    return CubeSaveSubregionResponse(
        valid=True, new_dataset_id=new_id,
        workspace_filename=workspace_filename,
        **{k: result[k] for k in
           ("output_path", "width", "height", "depth", "range_min", "range_max")})


# ── Interactive 3-D masking (blank inside / outside a box) ───────────────────
# Blank the voxels inside or outside a 3-D box, keeping full cube dimensions +
# WCS, and register the masked cube as a new session dataset — the SlicerAstro /
# van der Hulst "3-D selection coupled to analysis" use case: isolate a clump of
# anomalous gas (blank outside) or remove an artefact (blank inside), then
# moment-map / profile / noise-estimate on just the selection.

class CubeMaskRequest(BaseModel):
    dataset_id: str
    x0: int
    x1: int
    y0: int
    y1: int
    z0: int
    z1: int
    mode: str = "blank_outside"   # "blank_outside" (isolate box) | "blank_inside" (remove box)
    output_basename: str = ""

    @model_validator(mode="after")
    def _check_mode(self) -> "CubeMaskRequest":
        if self.mode not in ("blank_inside", "blank_outside"):
            raise ValueError("mode must be 'blank_inside' or 'blank_outside'")
        return self


class CubeMaskResponse(BaseModel):
    valid: bool
    error: str = ""
    new_dataset_id: str = ""
    output_path: str = ""
    workspace_filename: str = ""
    width: int = 0
    height: int = 0
    depth: int = 0
    range_min: float = 0.0
    range_max: float = 0.0


@router.post("/v1/cube/mask", response_model=CubeMaskResponse, tags=["cube"])
async def cube_mask(
    request: CubeMaskRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> CubeMaskResponse:
    """Blank inside/outside a 3-D box and persist the masked cube in the
    Workspace Exports dir, registered as a new session dataset."""
    from ..compute import worker_cube_mask  # noqa: PLC0415
    try:
        entry = _require_dataset(session, request.dataset_id)
        if entry["kind"] != "cube":
            raise HTTPException(422, "3-D masking requires a spectral cube dataset.")

        src_stem = Path(entry["path"]).stem
        tag = "inside" if request.mode == "blank_inside" else "outside"
        default_basename = (
            f"{src_stem}_mask-{tag}_x{request.x0}-{request.x1}"
            f"_y{request.y0}-{request.y1}_z{request.z0}-{request.z1}.fits"
        )
        basename = request.output_basename.strip() or default_basename
        output_path = str(make_workspace_path(basename))

        # Heavy throttle: masking rewrites a full-size cube (I/O over every voxel
        # for blank_outside), so it is not an interactive/light task.
        result = await _run_heavy_with_limit(
            session,
            worker_cube_mask,
            entry["path"],
            output_path,
            request.x0, request.x1,
            request.y0, request.y1,
            request.z0, request.z1,
            request.mode,
        )
    except HTTPException:
        raise
    except Exception as exc:
        return CubeMaskResponse(valid=False, error=str(exc))

    new_id = f"ds_{uuid.uuid4().hex[:12]}"
    session.datasets[new_id] = {
        "path":   result["output_path"],
        "kind":   "cube",
        "width":  result["width"],
        "height": result["height"],
        "depth":  result["depth"],
    }
    workspace_filename = Path(result["output_path"]).name
    logger.info("[cube_mask] registered new dataset new_id=%s path=%s mode=%s",
                new_id, result["output_path"], request.mode)
    return CubeMaskResponse(
        valid=True, new_dataset_id=new_id, workspace_filename=workspace_filename,
        **{k: result[k] for k in
           ("output_path", "width", "height", "depth", "range_min", "range_max")})


# ── Kinematic Lasso — geodesic 3-D selection from a clicked seed ──────────────
# Click a source in the volume render → the front end ray-casts a seed voxel →
# this grows a kinematics-aware geodesic region (bright voxels cheap to cross,
# faint/NaN = barriers; velocity steps weighted by lambda_v) and returns a binary
# mask cube the viewer contours as a live isosurface preview. Then apply it
# (isolate / remove) via /v1/cube/mask_selection.

class CubeKinematicSelectRequest(BaseModel):
    dataset_id: str
    seed_z: int
    seed_y: int
    seed_x: int
    # Extra seeds for multi-object selection: ⇧-click ADDs another source (union),
    # ⌜-click CARVEs a region out. Each is [z, y, x].
    add_seeds: list[list[int]] = Field(default_factory=list)
    sub_seeds: list[list[int]] = Field(default_factory=list)
    reach: float = Field(default=8.0, gt=0.0, allow_inf_nan=False)     # cost budget
    lambda_v: float = Field(default=1.0, gt=0.0, allow_inf_nan=False)  # velocity weight
    sigma: float = Field(default=0.0, ge=0.0, allow_inf_nan=False)     # 0 → robust auto
    nsigma: float = Field(default=2.5, gt=0.0, allow_inf_nan=False)    # soft threshold (σ units)
    roi_radius: int = Field(default=0, ge=0, le=256)                   # 0 = object-bounded (grab whole connected source); >0 = hard half-box around the seed
    # Interactive-slider budget: when > 0 the caller wants a LEVEL FIELD valid for
    # every integer budget up to this, not a single mask. Capped at 254, the
    # largest level a uint8 field can carry alongside the unreachable sentinel.
    reach_max: float = Field(default=0.0, ge=0.0, le=254.0, allow_inf_nan=False)
    # Smooth-before-threshold, in sigma voxels per axis (velocity, y, x). 0 = off,
    # which is the default and the behaviour every published number was measured
    # with. It exists for ONE shape of object: a large source whose faint envelope
    # a per-voxel cut cannot see. Measured on WALLABY's NGC 3137 it takes the
    # selection from 16% of the SoFiA mask to ~103%; measured on the compact,
    # crowded sources of HCG 44 it is actively harmful — completeness reaches 1.0
    # but Dice falls from 0.84 to 0.59, because the selection bleeds into the
    # neighbours the lasso exists to keep apart. Per-object knob, never a default.
    smooth_v: float = Field(default=0.0, ge=0.0, le=16.0, allow_inf_nan=False)
    smooth_xy: float = Field(default=0.0, ge=0.0, le=16.0, allow_inf_nan=False)

    @model_validator(mode="after")
    def _check_seeds(self) -> "CubeKinematicSelectRequest":
        for s in (*self.add_seeds, *self.sub_seeds):
            if len(s) != 3:
                raise ValueError("each add/sub seed must be [z, y, x]")
        return self


@router.post("/v1/cube/kinematic_levels_bin", tags=["cube"])
async def cube_kinematic_levels_bin(
    request: CubeKinematicSelectRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> Response:
    """Geodesic LEVEL FIELDS for the interactive Reach slider.

    One grow up to ``reach_max`` instead of one grow per slider step: the body is
    two uint8 fields (add, then sub) over a shared bounding box, and the client
    selects at any integer budget r with ``add <= r`` minus ``sub <= r``. Validation
    showed the useful reach depends on the source's surface brightness and cannot
    be defaulted from the header, so dragging it has to be cheap.
    """
    from ..compute import worker_cube_kinematic_levels  # noqa: PLC0415
    try:
        path = _require_cube_path(session, request.dataset_id)
        budget = request.reach_max if request.reach_max > 0.0 else request.reach
        seeds = [[request.seed_z, request.seed_y, request.seed_x],
                 *[list(s) for s in request.add_seeds]]
        subs = [list(s) for s in request.sub_seeds]
        result = await _run_heavy_with_limit(
            session,
            worker_cube_kinematic_levels,
            path, seeds, subs, budget,
            request.lambda_v, request.sigma, request.roi_radius, request.nsigma,
            # The interactive path honours smoothing too: it is what the panel's
            # Smoothing control drives (the select route already did).
            ((request.smooth_v, request.smooth_xy, request.smooth_xy)
             if (request.smooth_v > 0.0 or request.smooth_xy > 0.0) else None),
        )
    except HTTPException:
        raise
    except ValueError as exc:
        return Response(content=str(exc).encode("utf-8"),
                        media_type="text/plain", status_code=422)
    except Exception as exc:
        return Response(content=str(exc).encode("utf-8"),
                        media_type="text/plain", status_code=500)

    return Response(
        content=result["raw_bytes"],
        media_type="application/octet-stream",
        headers={
            # ROI dims + origin: the payload is TWO fields of this size, add then sub.
            "X-Visivo-Width": str(result["roi_width"]),
            "X-Visivo-Height": str(result["roi_height"]),
            "X-Visivo-Depth": str(result["roi_depth"]),
            "X-Visivo-Origin": f"{result['origin_x']},{result['origin_y']},{result['origin_z']}",
            "X-Visivo-Full-Shape":
                f"{result['full_width']},{result['full_height']},{result['full_depth']}",
            "X-Visivo-Scalar-Type": "uint8",
            "X-Visivo-Components": "2",          # add levels, then sub levels
            "X-Visivo-Range-Max": str(result["reach_max"]),      # highest usable budget
            "X-Visivo-Peak": str(result["unreachable"]),         # sentinel level
            # >0: the domain was cut to a seed-centred box of this half-width
            # (node cap); the field is exact for that box, not the whole source.
            "X-Visivo-Trim-Box": str(result["trim_box"]),
        },
    )


@router.post("/v1/cube/kinematic_select_bin", tags=["cube"])
async def cube_kinematic_select_bin(
    request: CubeKinematicSelectRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> Response:
    from ..compute import worker_cube_kinematic_select  # noqa: PLC0415
    try:
        path = _require_cube_path(session, request.dataset_id)
        seeds = [[request.seed_z, request.seed_y, request.seed_x], *[list(s) for s in request.add_seeds]]
        subs = [list(s) for s in request.sub_seeds]
        result = await _run_heavy_with_limit(
            session,
            worker_cube_kinematic_select,
            path,
            seeds, subs,
            request.reach, request.lambda_v, request.sigma,
            request.roi_radius, request.nsigma,
            request.reach_max if request.reach_max > 0.0 else None,
            ((request.smooth_v, request.smooth_xy, request.smooth_xy)
             if (request.smooth_v > 0.0 or request.smooth_xy > 0.0) else None),
        )
    except HTTPException:
        raise
    except ValueError as exc:
        # Bad user input (seed outside cube / on blank emission, empty seed set) →
        # 422, not a server error.
        return Response(content=str(exc).encode("utf-8"),
                        media_type="text/plain", status_code=422)
    except Exception as exc:
        return Response(content=str(exc).encode("utf-8"),
                        media_type="text/plain", status_code=500)

    raw_bytes: bytes = result["raw_bytes"]
    bbox = result["bbox"]
    headers = {
        # ROI dimensions + its origin in cube voxels (the payload is the bounding
        # box of the selection, not the full cube) + the full cube dims.
        "X-Visivo-Width": str(result["roi_width"]),
        "X-Visivo-Height": str(result["roi_height"]),
        "X-Visivo-Depth": str(result["roi_depth"]),
        "X-Visivo-Origin": f"{result['origin_x']},{result['origin_y']},{result['origin_z']}",
        "X-Visivo-Full-Shape": f"{result['full_width']},{result['full_height']},{result['full_depth']}",
        "X-Visivo-Scalar-Type": "float32",
        "X-Visivo-Selected-Count": str(result["count"]),
        "X-Visivo-Bbox": ",".join(str(v) for v in bbox),   # x0,x1,y0,y1,z0,z1
        "X-Visivo-Trim-Box": str(result["trim_box"]),     # >0: domain cut to ±box (node cap)
        "X-Visivo-Byte-Order": "little",
        "Content-Length": str(len(raw_bytes)),
    }
    return Response(content=raw_bytes, media_type="application/octet-stream",
                    headers=headers)


class CubeMaskSelectionRequest(CubeKinematicSelectRequest):
    """Apply a Kinematic Lasso selection to the cube (isolate / remove)."""
    mode: str = "blank_outside"   # "blank_outside" (isolate) | "blank_inside" (remove)
    output_basename: str = ""

    @model_validator(mode="after")
    def _check_mode2(self) -> "CubeMaskSelectionRequest":
        if self.mode not in ("blank_inside", "blank_outside"):
            raise ValueError("mode must be 'blank_inside' or 'blank_outside'")
        return self


@router.post("/v1/cube/mask_selection", response_model=CubeMaskResponse, tags=["cube"])
async def cube_mask_selection(
    request: CubeMaskSelectionRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> CubeMaskResponse:
    """Blank inside/outside a Kinematic Lasso selection and register the masked
    cube as a new session dataset (persisted in Workspace Exports)."""
    from ..compute import worker_cube_mask_selection  # noqa: PLC0415
    try:
        entry = _require_dataset(session, request.dataset_id)
        if entry["kind"] != "cube":
            raise HTTPException(422, "3-D masking requires a spectral cube dataset.")
        src_stem = Path(entry["path"]).stem
        tag = "inside" if request.mode == "blank_inside" else "outside"
        basename = request.output_basename.strip() or f"{src_stem}_lasso-{tag}.fits"
        output_path = str(make_workspace_path(basename))

        seeds = [[request.seed_z, request.seed_y, request.seed_x], *[list(s) for s in request.add_seeds]]
        subs = [list(s) for s in request.sub_seeds]
        result = await _run_heavy_with_limit(
            session,
            worker_cube_mask_selection,
            entry["path"], output_path,
            seeds, subs,
            request.reach, request.lambda_v, request.sigma,
            request.roi_radius, request.nsigma, request.mode,
            request.reach_max if request.reach_max > 0.0 else None,
            ((request.smooth_v, request.smooth_xy, request.smooth_xy)
             if (request.smooth_v > 0.0 or request.smooth_xy > 0.0) else None),
        )
    except HTTPException:
        raise
    except Exception as exc:
        return CubeMaskResponse(valid=False, error=str(exc))

    new_id = f"ds_{uuid.uuid4().hex[:12]}"
    session.datasets[new_id] = {
        "path":   result["output_path"],
        "kind":   "cube",
        "width":  result["width"],
        "height": result["height"],
        "depth":  result["depth"],
    }
    workspace_filename = Path(result["output_path"]).name
    logger.info("[cube_mask_selection] new dataset new_id=%s mode=%s", new_id, request.mode)
    return CubeMaskResponse(
        valid=True, new_dataset_id=new_id, workspace_filename=workspace_filename,
        **{k: result[k] for k in
           ("output_path", "width", "height", "depth", "range_min", "range_max")})


@router.post("/v1/cube/mask_apply_bin", response_model=CubeMaskResponse, tags=["cube"])
async def cube_mask_apply_bin(
    request: Request,
    dataset_id: str = Query(...),
    origin_x: int = Query(...), origin_y: int = Query(...), origin_z: int = Query(...),
    width: int = Query(..., ge=1), height: int = Query(..., ge=1), depth: int = Query(..., ge=1),
    mode: str = Query("blank_outside"),
    output_basename: str = Query(""),
    # "key=value; key=value" — how the mask was made, written to HISTORY.
    # Room for a selection's seed lists ("(z,y,x)|…"): a count could not be
    # replayed, coordinates can, and a hundred of them is a long session. Kept
    # under the 8 KB request line most servers accept.
    recipe: str = Query("", max_length=4000),
    _: None = _auth,
    session: Session = Depends(get_session),
) -> CubeMaskResponse:
    """Apply an EXPLICIT selection mask (raw little-endian float32 ROI mask in the
    request body, + its origin/dims as query params — the same wire the select
    preview returns) and register the masked cube as a new dataset. Unlike
    /v1/cube/mask_selection this does NOT re-grow from seeds, so a hand-refined mask
    is applied exactly as shown."""
    from ..compute import worker_cube_mask_apply  # noqa: PLC0415
    if mode not in ("blank_inside", "blank_outside"):
        raise HTTPException(422, "mode must be 'blank_inside' or 'blank_outside'")
    mask_bytes = await request.body()
    expected = int(width) * int(height) * int(depth) * 4
    if len(mask_bytes) != expected:
        raise HTTPException(
            422, f"mask body is {len(mask_bytes)} bytes; expected {expected}")
    try:
        entry = _require_dataset(session, dataset_id)
        if entry["kind"] != "cube":
            raise HTTPException(422, "3-D masking requires a spectral cube dataset.")
        src_stem = Path(entry["path"]).stem
        tag = "inside" if mode == "blank_inside" else "outside"
        basename = output_basename.strip() or f"{src_stem}_lasso-{tag}.fits"
        output_path = str(make_workspace_path(basename))
        result = await _run_heavy_with_limit(
            session,
            worker_cube_mask_apply,
            entry["path"], output_path, mask_bytes,
            origin_x, origin_y, origin_z, width, height, depth, mode, recipe,
        )
    except HTTPException:
        raise
    except Exception as exc:
        return CubeMaskResponse(valid=False, error=str(exc))

    new_id = f"ds_{uuid.uuid4().hex[:12]}"
    session.datasets[new_id] = {
        "path":   result["output_path"],
        "kind":   "cube",
        "width":  result["width"],
        "height": result["height"],
        "depth":  result["depth"],
    }
    workspace_filename = Path(result["output_path"]).name
    logger.info("[cube_mask_apply_bin] new dataset new_id=%s mode=%s", new_id, mode)
    return CubeMaskResponse(
        valid=True, new_dataset_id=new_id, workspace_filename=workspace_filename,
        **{k: result[k] for k in
           ("output_path", "width", "height", "depth", "range_min", "range_max")})


@router.post("/v1/cube/mask_stats_bin", tags=["cube"])
async def cube_mask_stats_bin(
    request: Request,
    dataset_id: str = Query(...),
    origin_x: int = Query(..., ge=0), origin_y: int = Query(..., ge=0),
    origin_z: int = Query(..., ge=0),
    width: int = Query(..., ge=1), height: int = Query(..., ge=1), depth: int = Query(..., ge=1),
    # true: no mask, every voxel of the box (the headset's box region).
    box: bool = Query(False),
    # The session's noise per voxel (BUNIT), as the lasso takes it; 0 = measured
    # around the selection (SoFiA-2's local rule).
    sigma: float = Query(0.0, ge=0.0, allow_inf_nan=False),
    _: None = _auth,
    session: Session = Depends(get_session),
) -> dict:
    """Statistics of an EXPLICIT selection (the mask in the body, as for
    mask_apply_bin), or with ``box=true`` and an empty body of the whole box:
    voxels, sum/mean/rms/min/max, integrated flux in Jy km/s, channel and
    velocity range, the integrated spectrum, and the standard HI measurements
    under ``hi`` (flux uncertainty, peak S/N, W20/W50, systemic velocity,
    flux-weighted centroid, moment-0 size; issue #280). Reads only the box (and
    the frame of the local noise), one channel at a time (issue #171: the
    headset's lasso and box panels)."""
    from ..compute import worker_cube_mask_stats  # noqa: PLC0415
    from ..compute.mask_stats import check_box  # noqa: PLC0415
    try:
        check_box(int(width), int(height), int(depth))
    except ValueError as exc:
        raise HTTPException(422, str(exc)) from exc
    # The dataset is checked before any body is buffered.
    entry = _require_dataset(session, dataset_id)
    if entry["kind"] != "cube":
        raise HTTPException(422, "Selection statistics require a spectral cube dataset.")
    expected = 0 if box else int(width) * int(height) * int(depth) * 4
    # A wrong size is refused from the declared length, before the body is read,
    # and the body is never read past the expected size.
    declared = request.headers.get("content-length")
    if declared is not None and declared.isdigit() and int(declared) != expected:
        raise HTTPException(422, f"mask body is {declared} bytes; expected {expected}")
    chunks, got = [], 0
    async for chunk in request.stream():
        got += len(chunk)
        if got > expected:
            raise HTTPException(422, f"mask body exceeds the expected {expected} bytes")
        chunks.append(chunk)
    if got != expected:
        raise HTTPException(422, f"mask body is {got} bytes; expected {expected}")
    mask_bytes = None if box else b"".join(chunks)
    try:
        result = await _run_heavy_with_limit(
            session, worker_cube_mask_stats, entry["path"], mask_bytes,
            origin_x, origin_y, origin_z, width, height, depth, float(sigma))
    except HTTPException:
        raise
    except ValueError as exc:
        raise HTTPException(422, str(exc)) from exc
    return {"valid": True, "error": "", **result}


# ── Kinematic fit of a selection ─────────────────────────────────────────────

@router.post("/v1/cube/kinematic_fit_bin", tags=["cube"])
async def cube_kinematic_fit_bin(
    request: Request,
    dataset_id: str = Query(...),
    origin_x: int = Query(...), origin_y: int = Query(...), origin_z: int = Query(...),
    width: int = Query(..., ge=1), height: int = Query(..., ge=1), depth: int = Query(..., ge=1),
    # The session's noise estimate; 0 = the cube's own 1.4826·MAD.
    sigma: float = Query(0.0, ge=0.0, allow_inf_nan=False),
    min_ring_pix: int = Query(150, ge=10),
    _: None = _auth,
    session: Session = Depends(get_session),
) -> dict:
    """Measure and fit a SELECTION (the lasso's explicit mask in the body, as for
    mask_apply_bin) on the raw cube: moment maps, flux and widths, geometry from
    moment 0, a flat and a per-ring tilted-ring fit, model velocity fields and
    residuals — the comparator's input, so it can be checked, edited and drawn."""
    from ..compute.kinematic_fit import worker_kinematic_fit  # noqa: PLC0415
    from ..kinematic_model import ModelTooLargeError, max_voxels  # noqa: PLC0415
    mask_bytes = await request.body()
    expected = int(width) * int(height) * int(depth) * 4
    if len(mask_bytes) != expected:
        raise HTTPException(422, f"mask body is {len(mask_bytes)} bytes; expected {expected}")
    entry = _require_dataset(session, dataset_id)
    if entry["kind"] != "cube":
        raise HTTPException(422, "A kinematic fit requires a spectral cube dataset.")
    try:
        return await _run_heavy_with_limit(
            session, worker_kinematic_fit, entry["path"], mask_bytes,
            origin_x, origin_y, origin_z, width, height, depth,
            float(sigma), int(min_ring_pix), max_voxels())
    except ModelTooLargeError as exc:
        raise HTTPException(413, str(exc)) from exc
    except ValueError as exc:
        raise HTTPException(422, str(exc)) from exc


@router.post("/v1/cube/kinematic_residual_bin", tags=["cube"])
async def cube_kinematic_residual_bin(
    request: Request,
    dataset_id: str = Query(...),
    origin_x: int = Query(...), origin_y: int = Query(...), origin_z: int = Query(...),
    width: int = Query(..., ge=1), height: int = Query(..., ge=1), depth: int = Query(..., ge=1),
    x0: float = Query(..., allow_inf_nan=False), y0: float = Query(..., allow_inf_nan=False),
    vsys: float = Query(..., allow_inf_nan=False),
    line_sigma: float = Query(..., gt=0.0, allow_inf_nan=False),
    pa: float | None = Query(None, allow_inf_nan=False),
    incl: float | None = Query(None, ge=0.0, le=90.0, allow_inf_nan=False),
    vrot: float | None = Query(None, allow_inf_nan=False),
    rmax: float | None = Query(None, gt=0.0, allow_inf_nan=False),
    # "r:pa:incl:vrot,r:pa:incl:vrot,…" — the ring table as it stands.
    rings: str = Query("", max_length=4000),
    sigma: float = Query(0.0, ge=0.0, allow_inf_nan=False),
    _: None = _auth,
    session: Session = Depends(get_session),
) -> dict:
    """Residual of the model GIVEN by these parameters (fitted or edited) against
    the selection's velocity field — what the comparator reports for the model on
    screen. Same selection wire and noise rule as kinematic_fit_bin."""
    from ..compute.kinematic_fit import worker_kinematic_residual  # noqa: PLC0415
    from ..kinematic_model import ModelTooLargeError, max_voxels  # noqa: PLC0415
    mask_bytes = await request.body()
    expected = int(width) * int(height) * int(depth) * 4
    if len(mask_bytes) != expected:
        raise HTTPException(422, f"mask body is {len(mask_bytes)} bytes; expected {expected}")
    ring_list: list[tuple[float, float, float, float]] = []
    if rings.strip():
        try:
            for item in rings.split(","):
                r, p_, i_, v_ = (float(x) for x in item.split(":"))
                if not all(math.isfinite(x) for x in (r, p_, i_, v_)) or r <= 0 or not 0 <= i_ <= 90:
                    raise ValueError(item)
                ring_list.append((r, p_, i_, v_))
        except ValueError as exc:
            raise HTTPException(422, f"rings must be 'r:pa:incl:vrot,…' (bad item {exc})") from exc
        if len({r[0] for r in ring_list}) != len(ring_list):
            raise HTTPException(422, "ring radii must be distinct")
    elif None in (pa, incl, vrot, rmax):
        raise HTTPException(422, "a single-disc model needs pa, incl, vrot and rmax (or rings)")
    entry = _require_dataset(session, dataset_id)
    if entry["kind"] != "cube":
        raise HTTPException(422, "A kinematic residual requires a spectral cube dataset.")
    try:
        return await _run_heavy_with_limit(
            session, worker_kinematic_residual, entry["path"], mask_bytes,
            origin_x, origin_y, origin_z, width, height, depth, float(sigma),
            x0, y0, vsys, line_sigma, pa, incl, vrot, rmax, ring_list or None, max_voxels())
    except ModelTooLargeError as exc:
        raise HTTPException(413, str(exc)) from exc
    except ValueError as exc:
        raise HTTPException(422, str(exc)) from exc


# ── Single-channel 2-D FITS export ───────────────────────────────────────────

class CubeSaveChannel2dRequest(BaseModel):
    dataset_id: str
    channel: int  # 0-indexed
    output_basename: str = ""
    #: The plane's axis: "z" (a channel); "x" or "y" on a simulation volume.
    axis: Literal["x", "y", "z"] = "z"
    #: A simulation volume in physical units (issue #524): the values are
    #: multiplied by the variable's factor, BUNIT and the axes' unit are the
    #: physical ones, and the header records the factors.
    physical: bool = False
    #: The brightness unit the file is written in (issue #582), one of the
    #: file's offers (POST /v1/units/brightness); empty: the file's own.
    display_unit: str = ""


class CubeSaveChannel2dResponse(BaseModel):
    valid: bool
    error: str = ""
    new_dataset_id: str = ""
    output_path: str = ""
    workspace_filename: str = ""
    width: int = 0
    height: int = 0
    channel: int = 0
    range_min: float = 0.0
    range_max: float = 0.0


@router.post("/v1/cube/save_channel_2d",
             response_model=CubeSaveChannel2dResponse, tags=["cube"])
async def cube_save_channel_2d(
    request: CubeSaveChannel2dRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> CubeSaveChannel2dResponse:
    """Extract a single channel of a cube as a **standalone 2-D FITS image**.

    Unlike ``/v1/cube/save_subregion`` with a 1-channel z-range — which writes
    a degenerate 3-D cube (NAXIS=3 with depth=1) — this endpoint writes a
    proper 2-D file (NAXIS=2) so the image viewer opens it directly without
    the spectral axis stub. Used by the Stokes / spectral-index workflow:
    extract single-channel Q, U, I, V at the same frequency, then compute
    the derived maps client-side."""
    from ..compute import worker_cube_save_channel_2d  # noqa: PLC0415
    try:
        entry = _require_dataset(session, request.dataset_id)
        if entry["kind"] != "cube":
            raise HTTPException(422, "Channel export requires a spectral cube dataset.")

        src_stem = Path(entry["path"]).stem
        default_basename = f"{src_stem}_ch{request.channel:04d}.fits"
        basename = request.output_basename.strip() or default_basename
        output_path = str(make_workspace_path(basename))

        result = await _run_with_limit(
            session,
            worker_cube_save_channel_2d,
            entry["path"],
            output_path,
            request.channel,
            request.axis,
            request.physical,
            request.display_unit or None,
        )
    except HTTPException:
        raise
    except Exception as exc:
        return CubeSaveChannel2dResponse(valid=False, error=str(exc))

    new_id = f"ds_{uuid.uuid4().hex[:12]}"
    session.datasets[new_id] = {
        "path":   result["output_path"],
        "kind":   "image",
        "width":  result["width"],
        "height": result["height"],
        "depth":  1,
    }
    workspace_filename = Path(result["output_path"]).name
    logger.info(
        "[save_channel_2d] registered new dataset  new_id=%s  path=%s  "
        "shape=(h=%s, w=%s)  channel=%s",
        new_id, result["output_path"],
        result["height"], result["width"], result["channel"],
    )
    return CubeSaveChannel2dResponse(
        valid=True, new_dataset_id=new_id,
        workspace_filename=workspace_filename,
        **{k: result[k] for k in
           ("output_path", "width", "height", "channel", "range_min", "range_max")})


@router.post("/v1/cube/pv", response_model=CubePvResponse, tags=["cube"])
async def cube_pv(
    request: CubePvRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> CubePvResponse:
    try:
        entry = _require_dataset(session, request.dataset_id)
        if entry["kind"] != "cube":
            raise HTTPException(422, "This endpoint requires a spectral cube dataset.")
        result, _ = await _pv_product_payload(entry, request)
    except HTTPException:
        raise
    except Exception as exc:
        logger.warning("[pv] failed dataset_id=%s error=%s", request.dataset_id, exc)
        return CubePvResponse(valid=False, error=str(exc))
    return CubePvResponse(valid=True, error="", **result)
