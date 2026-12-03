"""Black-hole histories from the ``blackhole_details`` logs of a Gadget run
(issue #708). The reading, the index and the units are in app/bh_details.py;
these routes only resolve the paths and shape the answers.

* ``POST /v1/tasks/bh_history`` indexes the logs (or brings the index up to
  date: a second call only looks at what changed) and answers with the list of
  black holes, as ``/list`` does. The only route that reads the logs.
* ``POST /v1/simulations/bh_history/list`` and ``/series`` answer from the
  index and say ``needs_index`` when there is none.
* ``POST /v1/simulations/bh_history/discard`` deletes the index of one source.
"""
from __future__ import annotations

import asyncio
import logging

from fastapi import APIRouter, Depends

from .. import bh_details
from ..auth import verify_token
from ..dependencies import _normalize_path, acquire_task_slot, task_slot_busy_error
from ..schemas import (
    BhDiscardResponse, BhListRequest, BhListResponse, BhRunRequest, BhSeriesRequest,
    BhSeriesResponse, TaskCreateResponse,
)
from ..sessions import Session, get_session
from .particle_profiles import _monotonic, _task

router = APIRouter(tags=["simulations"])
logger = logging.getLogger("visivo.backend")
_auth = Depends(verify_token)

_NOT_INDEXED = "These logs are not indexed yet: start /v1/tasks/bh_history."


def _source(request: BhRunRequest) -> str:
    """The logs' path, confined to the data roots like every other path; the
    folder beside the snapshot when none is given."""
    if request.source:
        # One task file of a folder of several is the folder's index (as the classifier says:
        # open_path), not a one-file index of its own; the answer's `source` names the folder
        # (issue #729). The folder is checked against the data roots like the path given.
        path = _normalize_path(request.source)
        return str(_normalize_path(str(bh_details.canonical_source(path))))
    if request.snapshot:
        found = bh_details.guess_logs(_normalize_path(request.snapshot))
        if found is not None:
            return str(_normalize_path(str(found)))
    raise ValueError("Say where the blackhole_details folder is: none was given and none is "
                     "beside the snapshot.")


def _units(request: BhRunRequest, index) -> bh_details.RunUnits:
    table = index.bh_table()
    t_max = float(table["t_last"].max()) if len(table) else 1.0
    snapshot = str(_normalize_path(request.snapshot)) if request.snapshot else None
    return bh_details.resolve_units(
        snapshot, omega0=request.omega0, omega_lambda=request.omega_lambda,
        hubble=request.hubble, comoving=request.comoving, t_max=t_max)


def _list(request: BhListRequest, index, where: str) -> BhListResponse:
    out = bh_details.listing(
        index, _units(request, index), sort=request.sort, descending=request.descending,
        offset=request.offset, limit=request.limit, min_entries=request.min_entries,
        max_separation=request.max_separation, mass_tolerance=request.mass_tolerance)
    return BhListResponse(valid=True, source=where, **out)


def _run_list(request: BhListRequest) -> BhListResponse:
    try:
        where = _source(request)
        index = bh_details.load_index(where)
        if index is None:
            return BhListResponse(valid=False, needs_index=True, error=_NOT_INDEXED, source=where)
        return _list(request, index, where)
    except (ValueError, PermissionError, OSError) as exc:
        return BhListResponse(valid=False, error=str(exc))


def _run_series(request: BhSeriesRequest) -> BhSeriesResponse:
    try:
        where = _source(request)
        index = bh_details.load_index(where)
        if index is None:
            return BhSeriesResponse(valid=False, needs_index=True, error=_NOT_INDEXED,
                                    source=where)
        out = bh_details.series(
            index, _units(request, index), request.ids, columns=request.columns,
            max_points=request.max_points, max_separation=request.max_separation,
            mass_tolerance=request.mass_tolerance)
        return BhSeriesResponse(valid=True, source=where, **out)
    except (ValueError, PermissionError, OSError) as exc:
        return BhSeriesResponse(valid=False, error=str(exc))


#: The share of the bar that reading the logs takes; the rest is the listing (the
#: mergers are worked out from the index, which takes seconds on a full run).
_READ_SHARE = 0.9


def _run_index(request: BhListRequest, progress=None, stop=None) -> BhListResponse:
    try:
        where = _source(request)
        index = bh_details.build_index(
            where, workers=request.workers, stop=stop,
            progress=None if progress is None else
            (lambda fraction, note=None: progress(_READ_SHARE * fraction, note)))
        if progress is not None:
            progress(_READ_SHARE, "Listing the black holes and matching the mergers")
        out = _list(request, index, where)
        if progress is not None:
            progress(1.0, "Done")
        return out
    except bh_details.Cancelled:
        return BhListResponse(valid=False, error="Cancelled.")
    except (ValueError, PermissionError, OSError) as exc:
        return BhListResponse(valid=False, error=str(exc))


@router.post("/v1/simulations/bh_history/list", response_model=BhListResponse)
async def bh_history_list(request: BhListRequest, _: None = _auth) -> BhListResponse:
    """The black holes of an indexed ``blackhole_details`` folder: id, entries,
    time span, final and largest mass, seed and merger; and the mergers (those
    inferred from the logs say so in ``source``)."""
    return await asyncio.to_thread(_run_list, request)


@router.post("/v1/simulations/bh_history/series", response_model=BhSeriesResponse)
async def bh_history_series(request: BhSeriesRequest, _: None = _auth) -> BhSeriesResponse:
    """The history of one or several black holes (by id) from an indexed
    folder: mass, accretion rate, Eddington ratio and the other columns against
    time, redshift and cosmic time."""
    return await asyncio.to_thread(_run_series, request)


@router.post("/v1/simulations/bh_history/discard", response_model=BhDiscardResponse)
async def bh_history_discard(request: BhRunRequest, _: None = _auth) -> BhDiscardResponse:
    """Delete the index of these logs from the backend's cache."""
    try:
        return BhDiscardResponse(valid=True, discarded=bh_details.discard_index(_source(request)))
    except (ValueError, PermissionError, OSError) as exc:
        return BhDiscardResponse(valid=False, error=str(exc))


@router.post("/v1/tasks/bh_history", response_model=TaskCreateResponse, tags=["tasks"])
async def create_bh_history_task(
    request: BhListRequest,
    token: str = _auth,
    session: Session = Depends(get_session),
) -> TaskCreateResponse:
    """Index the logs (reading only what is new) and answer with the list of
    black holes; progress over the bytes read, cancellation between two parts
    of the files (the earlier index is kept)."""
    if not await acquire_task_slot(session):
        raise task_slot_busy_error()
    return _task(session, token, "bh_history",
                 lambda progress, stop: _run_index(request, _monotonic(progress), stop),
                 lambda error: BhListResponse(valid=False, error=error))
