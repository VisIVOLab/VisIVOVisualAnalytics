"""The outputs of a simulation's volume as a series (issue #586): what the cube
window's snapshot timeline steps through (docs/technical/backend-api/datasets.md)."""
from __future__ import annotations

import asyncio

from fastapi import APIRouter, Depends, HTTPException
from pydantic import BaseModel

from ..auth import verify_token
from ..dependencies import _normalize_path, _require_dataset
from ..sessions import Session, get_session

router = APIRouter(tags=["datasets"])
_auth = Depends(verify_token)


class VolumeSeriesRequest(BaseModel):
    dataset_id: str


@router.post("/v1/volumes/series", tags=["datasets"])
async def volumes_series(request: VolumeSeriesRequest, _: None = _auth,
                         session: Session = Depends(get_session)) -> dict:
    """The outputs the open volume belongs to: ``paths`` (references that
    ``/v1/datasets/open`` takes), ``numbers``, ``times`` (a PLUTO run's
    simulation time in code units, from ``dbl.out``; null elsewhere),
    ``time_unit`` (``code`` or empty), ``index`` of the open one and ``count``.
    A series of one when the volume has no neighbour. Only names and the run's
    ``.out`` file are read."""
    from ..volume_series import volume_series   # noqa: PLC0415
    entry = _require_dataset(session, request.dataset_id)
    path = entry.get("path")
    if not path:
        raise HTTPException(422, "The dataset has no file to step from.")

    def allowed(member: str) -> bool:
        # A member is opened by path later: one the data roots refuse (a
        # symbolic link resolving outside them, a hidden name) is not listed.
        try:
            _normalize_path(member)
        except (PermissionError, OSError, ValueError):
            return False
        return True

    series = await asyncio.to_thread(volume_series, str(path), allowed)
    return {"valid": True, **series}
