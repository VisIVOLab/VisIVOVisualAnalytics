"""Plain-text run logs of a Gadget simulation, read for plotting (issue #595).

``POST /v1/simulations/run_log/read`` answers with the lines of a log (the
star-formation log, the black-hole logs ...) after a byte offset, as columns in
physical units. The reading, the layouts and the units are in app/run_log.py;
this only resolves the paths. Without an offset it is the whole file; with the
offset the last answer gave it is what the run has written since, which is how
the desktop follows a run that is still going.
"""
from __future__ import annotations

import asyncio
import logging
from pathlib import Path

from fastapi import APIRouter, Depends

from .. import run_log
from ..auth import verify_token
from ..dependencies import _normalize_path
from ..schemas import RunLogRequest, RunLogResponse

router = APIRouter(tags=["simulations"])
logger = logging.getLogger("visivo.backend")
_auth = Depends(verify_token)


def _parameters(request: RunLogRequest, path: Path) -> Path | None:
    """The parameter file asked for (confined to the data roots like every path), else the
    one Gadget writes beside the log or a folder up."""
    if request.parameter_file:
        found = _normalize_path(request.parameter_file)
        if not found.is_file():
            raise ValueError("The parameter file is not there.")
        return found
    from .. import gadget_snapshot as gs  # noqa: PLC0415

    return gs.parameter_file(path)


def _run(request: RunLogRequest) -> RunLogResponse:
    try:
        path = _normalize_path(request.path)
        if not path.is_file():
            raise ValueError("The log is not there (a file is expected).")
        given = [run_log.Col(c.name, c.kind, c.name, c.unit) for c in request.columns]
        layout = run_log.head_layout(path, given or None)
        chunk = run_log.read_chunk(path, layout, request.offset, request.fingerprint or None,
                                   request.max_rows,
                                   accept_unterminated=request.accept_unterminated)
        answer = run_log.build_answer(
            path, chunk, layout, parameters=_parameters(request, path),
            cosmology=(request.omega0, request.omega_lambda, request.hubble),
            time_kind=request.time_kind, physical=request.physical)
    except (ValueError, PermissionError, OSError) as exc:
        return RunLogResponse(valid=False, error=str(exc))
    notes = list(answer.notes)
    if chunk.skipped:
        notes.append(f"{chunk.skipped} lines were not numbers or did not have {layout.ncols} "
                     f"columns and were skipped.")
    if chunk.stride > 1:
        notes.append(f"A long log: every {chunk.stride}th line is drawn (and the last).")
    return RunLogResponse(
        valid=True, path=str(path), rows=answer.data,
        n_rows=len(next(iter(answer.data.values()), [])), columns=answer.columns,
        layout_source=layout.source, preset=layout.preset or "", next_offset=chunk.next_offset,
        size=chunk.size, mtime=chunk.mtime, fingerprint=chunk.fingerprint, reset=chunk.reset,
        more=chunk.more, skipped=chunk.skipped, waiting_bytes=chunk.waiting_bytes,
        stride=chunk.stride, time_kind=answer.time_kind, units=answer.units, notes=notes,
        suggested=answer.suggested)


@router.post("/v1/simulations/run_log/read", response_model=RunLogResponse)
async def run_log_read(request: RunLogRequest, _: None = _auth) -> RunLogResponse:
    """The lines of a run's text log after ``offset`` bytes: the columns (named by the user,
    the file's header, the code's documented layout or col1 ...), in physical units, with
    redshift and cosmic time added for a cosmological run. A line the code is still writing
    is not read; a file that was replaced is read again (``reset``)."""
    return await asyncio.to_thread(_run, request)
