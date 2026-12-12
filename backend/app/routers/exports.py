"""Workspace Exports — persistent FITS artefacts produced by VisIVO.

The "Workspace" is a single per-host directory (``VISIVO_EXPORTS_DIR``,
default ``~/.visivo/exports/``) where the cube export workers
(`save_subregion`, `moment_fits`) deposit their products. Unlike the
old tempfile-based outputs, files here survive across sessions and are
browsable from the client.

This router exposes the three lifecycle operations the client needs:

  * ``GET    /v1/exports/list``     — enumerate the workspace
  * ``GET    /v1/exports/download`` — stream one artefact for local save
  * ``DELETE /v1/exports/{name}``   — remove an artefact (irreversible)

Path safety: every operation uses :func:`resolve_workspace_path`, which
refuses any input that tries to escape the workspace via traversal
sequences (``../``) or absolute paths.
"""
from __future__ import annotations

import asyncio
import logging
from contextlib import suppress
import uuid
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

from fastapi import APIRouter, Depends, HTTPException, Query
from fastapi.responses import FileResponse
from pydantic import BaseModel

from ..auth import require_operator, verify_token
from ..sessions import Session, get_session
from ..dependencies import (
    _normalize_path,
    _require_dataset,
    _within_data_roots,
    acquire_task_slot,
    get_exports_dir,
    make_workspace_path,
    resolve_workspace_path,
    task_slot_busy_error,
)
from ..schemas import SnapshotCropRequest, SnapshotCropResponse, TaskCreateResponse

router = APIRouter(tags=["exports"])
logger = logging.getLogger("visivo.backend")
_auth = Depends(verify_token)
# The Workspace Exports directory is one shared folder on the server; with
# per-user tokens configured only the operator may list/fetch/delete it.
_operator = Depends(require_operator)


class WorkspaceExportEntry(BaseModel):
    """One entry in the workspace listing.

    Fields:
        filename: basename relative to the workspace dir.
        size: file size in bytes.
        modified_time: ISO-8601 UTC timestamp.
        absolute_path: on-disk absolute path (mostly diagnostic).
    """

    filename: str
    size: int
    modified_time: str
    absolute_path: str


class ExportsListResponse(BaseModel):
    valid: bool
    error: str = ""
    workspace_dir: str = ""
    entries: list[WorkspaceExportEntry] = []


class ExportsDeleteResponse(BaseModel):
    valid: bool
    error: str = ""
    deleted_filename: str = ""


@router.get("/v1/exports/list",
            response_model=ExportsListResponse, tags=["exports"])
async def exports_list(_: str = _operator) -> ExportsListResponse:
    """Enumerate every regular file currently in the Workspace Exports
    directory, sorted by mtime (most-recent first)."""
    try:
        workspace = get_exports_dir()
        entries: list[WorkspaceExportEntry] = []
        for child in workspace.iterdir():
            try:
                if not child.is_file():
                    continue
                st = child.stat()
                entries.append(WorkspaceExportEntry(
                    filename=child.name,
                    size=int(st.st_size),
                    modified_time=datetime.fromtimestamp(
                        st.st_mtime, tz=timezone.utc).isoformat(),
                    absolute_path=str(child),
                ))
            except OSError as exc:
                logger.warning("[exports] stat() failed for %s: %s", child, exc)
                continue
        entries.sort(key=lambda e: e.modified_time, reverse=True)
        return ExportsListResponse(
            valid=True, workspace_dir=str(workspace), entries=entries,
        )
    except Exception as exc:
        return ExportsListResponse(valid=False, error=str(exc))


@router.get("/v1/exports/download", tags=["exports"])
async def exports_download(
    filename: str = Query(..., description="Workspace-relative filename"),
    _: str = _operator,
) -> FileResponse:
    """Stream one workspace artefact back to the client so the user can
    persist it anywhere on their local filesystem."""
    try:
        target = resolve_workspace_path(filename)
    except ValueError as exc:
        raise HTTPException(400, str(exc))
    if not target.exists() or not target.is_file():
        raise HTTPException(404, f"File not found in workspace: {filename}")
    # A snapshot crop (issue #601) is HDF5, a phase-diagram table (#594) CSV;
    # everything else here is FITS.
    suffix = target.suffix.lower()
    media = ("application/x-hdf5" if suffix in (".hdf5", ".h5")
             else "text/csv" if suffix == ".csv" else "application/fits")
    return FileResponse(
        path=str(target),
        media_type=media,
        filename=target.name,
    )


class ExportsCopyRequest(BaseModel):
    """Copy an opened dataset FITS file into the Workspace Exports."""

    dataset_id: str
    output_basename: str = ""
    #: A brightness unit the file offers (issue #582): the copy is written in it,
    #: BUNIT saying so. Empty: the file's own.
    display_unit: str = ""
    #: True: write the unit only if the file offers it, else leave the copy in its own
    #: unit instead of refusing (a layer of a window whose unit was chosen for another
    #: image). The response says which unit the copy ended up in.
    display_unit_if_offered: bool = False


class ExportsCopyResponse(BaseModel):
    valid: bool
    error: str = ""
    workspace_filename: str = ""
    output_path: str = ""
    #: BUNIT of the copy ("" when the file has none).
    written_unit: str = ""


@router.post("/v1/exports/copy_dataset",
             response_model=ExportsCopyResponse, tags=["exports"])
async def exports_copy_dataset(
    request: ExportsCopyRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> ExportsCopyResponse:
    """Copy the source FITS file of an opened dataset into the Workspace
    Exports directory (useful for 2-D images that don't have a dedicated
    crop/moment export path)."""
    import shutil

    # Resolve the dataset in the CALLER'S session only — scanning every session
    # would both leak other users' files and depend on a registry API that does
    # not exist (the previous REGISTRY.values() call raised AttributeError).
    entry = session.datasets.get(request.dataset_id)
    src_path = entry.get("path") if entry else None
    if not src_path:
        return ExportsCopyResponse(valid=False,
                                   error=f"Dataset '{request.dataset_id}' not found.")

    src = Path(src_path)
    if not src.exists():
        return ExportsCopyResponse(valid=False,
                                   error=f"Source file not found: {src}")
    try:
        basename = request.output_basename.strip() or src.name
        from ..dependencies import make_workspace_path
        dest = make_workspace_path(basename)
        shutil.copy2(str(src), str(dest))
        logger.info("[exports] copied dataset %s → %s", src, dest)
        # An intensity unit typed for a file without BUNIT is kept with the
        # original path, not in the file: the copy gets it as BUNIT (issue #742).
        from ..fits_dataset import write_typed_intensity_unit  # noqa: PLC0415
        if write_typed_intensity_unit(dest, src):
            logger.info("[exports] typed intensity unit written into %s", dest)
        # The brightness unit the window shows (issue #582): the copy is in it.
        if request.display_unit.strip():
            from ..fits_dataset import write_display_unit  # noqa: PLC0415
            import os  # noqa: PLC0415
            import stat  # noqa: PLC0415
            os.chmod(dest, os.stat(dest).st_mode | stat.S_IWUSR)
            try:
                if write_display_unit(dest, request.display_unit):
                    logger.info("[exports] brightness written in %s into %s",
                                request.display_unit, dest)
            except ValueError:
                # The unit is checked before anything is written, so the copy is still
                # the file as it was. Said, not hidden: written_unit tells the caller.
                if not request.display_unit_if_offered:
                    dest.unlink(missing_ok=True)
                    raise
            except Exception:
                # A failed write: no half-made copy is left behind.
                dest.unlink(missing_ok=True)
                raise
    except Exception as exc:
        return ExportsCopyResponse(valid=False, error=str(exc))
    written_unit = ""
    try:
        from astropy.io import fits as _fits  # noqa: PLC0415
        written_unit = str(_fits.getheader(str(dest)).get("BUNIT", "") or "").strip()
    except Exception:   # noqa: BLE001 - a header that cannot be read is not an export failure
        pass
    return ExportsCopyResponse(
        valid=True,
        workspace_filename=dest.name,
        output_path=str(dest),
        written_unit=written_unit,
    )


class SaveMap2dRequest(BaseModel):
    """A 2-D map computed by the client, to be kept as a FITS in the workspace."""

    #: The dataset the map derives from — the source of its celestial WCS.
    dataset_id: str
    #: Suggested file name; a numeric suffix is added on collision.
    output_basename: str = ""
    width: int
    height: int
    #: Row-major float32 little-endian pixels, base64-encoded.
    pixels_base64: str
    #: Physical unit of the map, which is rarely the source cube's.
    bunit: str = ""
    #: Provenance, written as HISTORY cards: what was computed, from what.
    history: list[str] = []
    #: (x0, y0) pixel origin when the map covers a sub-region of the source.
    region_origin: list[int] | None = None


@router.post("/v1/exports/save_map_2d", tags=["exports"])
async def exports_save_map_2d(
    request: SaveMap2dRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
):
    """Persist a client-computed 2-D map as a standalone FITS in the workspace.

    The generic export path. ``/v1/cube/save_channel_2d`` and the moment
    exporter re-derive their pixels from a recipe, which only works for
    products the service can recompute; everything else the viewer produces —
    polarised intensity, position angle, Faraday depth, line-width — is
    finished pixels, and this is how it leaves the application.

    The header is built here from the source dataset, so every export gets the
    same celestial WCS treatment rather than a client-side reimplementation.
    """
    from ..compute import worker_save_map_2d  # noqa: PLC0415

    entry = _require_dataset(session, request.dataset_id)
    origin = None
    if request.region_origin is not None:
        if len(request.region_origin) != 2:
            raise HTTPException(422, "region_origin must be [x0, y0] in pixels.")
        origin = (int(request.region_origin[0]), int(request.region_origin[1]))

    basename = request.output_basename.strip() or f"{Path(entry['path']).stem}_map.fits"
    if not basename.lower().endswith((".fits", ".fit", ".fts")):
        basename += ".fits"
    # Reserved: two exports started together must not be handed one path.
    output_path = str(make_workspace_path(basename, reserve=True))

    try:
        result = await asyncio.to_thread(
            worker_save_map_2d, entry["path"], output_path, request.pixels_base64,
            request.width, request.height, request.bunit, request.history, origin)
    except Exception as exc:
        # make_workspace_path() reserved the name with an empty file; a failed
        # export must not leave it in the workspace listing.
        with suppress(OSError):
            Path(output_path).unlink()
        if isinstance(exc, HTTPException):
            raise
        if isinstance(exc, ValueError):
            raise HTTPException(422, str(exc)) from exc
        logger.warning("[save_map_2d] failed dataset_id=%s error=%s", request.dataset_id, exc)
        raise HTTPException(500, str(exc)) from exc

    # Registered like any other export, so the map can be reopened in the image
    # viewer without a round trip through the filesystem.
    new_id = f"ds_{uuid.uuid4().hex[:12]}"
    session.datasets[new_id] = {
        "path": result["output_path"], "kind": "image",
        "width": result["width"], "height": result["height"], "depth": 1,
    }
    logger.info("[save_map_2d] registered new dataset  new_id=%s  path=%s",
                new_id, result["output_path"])
    return {
        "valid": True, "error": "",
        "new_dataset_id": new_id,
        "workspace_filename": Path(result["output_path"]).name,
        **{k: result[k] for k in ("output_path", "width", "height", "range_min", "range_max")},
    }


# ── Crop a (remote) Gadget snapshot to a region and bring it home (#601) ──────

def _crop_source(session: Session, request: SnapshotCropRequest) -> Path:
    """The snapshot to crop: the one an open table belongs to, or a path."""
    from ..gadget_snapshot import split_ref  # noqa: PLC0415
    from ..point_table import component_format  # noqa: PLC0415
    if request.dataset_id:
        entry = _require_dataset(session, request.dataset_id)
        path = str(entry.get("path") or "")
        if component_format(path) != "gadget":
            raise ValueError("The dataset is not a Gadget snapshot's particle type.")
        return Path(split_ref(path)[0])
    if request.path:
        return _normalize_path(request.path)
    raise ValueError("Give a dataset_id or the snapshot's path.")


def _crop_catalogue(snapshot, spec) -> "object":
    """The group catalogue a SubFind object comes from: the given path (inside
    the data roots), else the one of the same output beside the snapshot or
    one folder up."""
    from .. import gadget_snapshot as gs  # noqa: PLC0415
    if spec.catalogue:
        return gs.open_snapshot(_normalize_path(spec.catalogue))
    first = Path(snapshot.path)
    for folder in (first.parent, first.parent.parent):
        found = gs.catalogue_in_dir(folder, first, _within_data_roots)
        if found is not None:
            return gs.open_snapshot(found)
    raise ValueError("No group catalogue of this output lies beside the snapshot; give its "
                     "path in object.catalogue.")


def _crop_default_name(snapshot_path: str) -> str:
    import re  # noqa: PLC0415
    stem = re.sub(r"(\.\d+)?(\.hdf5|\.h5)?$", "", Path(snapshot_path).name)
    return f"{stem or 'snapshot'}_crop.hdf5"


def _run_snapshot_crop(session: Session, request: SnapshotCropRequest, output_path: str,
                       progress=None, stop=None) -> SnapshotCropResponse:
    """Plan, then (unless ``plan_only``) write the crop to ``output_path``;
    a refusal is a response with ``valid=false``, never an exception, except
    cancellation."""
    from .. import gadget_snapshot as gs  # noqa: PLC0415
    from .. import snapshot_crop as sc  # noqa: PLC0415
    from ..snapshot_state import BEING_WRITTEN, COMPLETE, snapshot_state  # noqa: PLC0415
    from .catalogue import _diagnostic_selection, _particle_matcher  # noqa: PLC0415
    try:
        source = _crop_source(session, request)
        found = snapshot_state(source, request.settle_seconds)
        if found.state == BEING_WRITTEN:
            return SnapshotCropResponse(
                valid=False, error_code="snapshot_being_written",
                error=f"The snapshot is being written ({found.reason}); crop it when the "
                      "run has finished writing it.")
        if found.state != COMPLETE:
            return SnapshotCropResponse(
                valid=False, error=f"Not a snapshot that can be cropped: {found.reason}")
        snapshot = gs.open_snapshot(source)
        # Every file the copy reads is one this backend may read (a symbolic
        # link out of the data roots in a multi-file snapshot).
        for member in gs.snapshot_files(source):
            if not _within_data_roots(str(member)):
                raise PermissionError(str(member))
        runs, selection = None, _diagnostic_selection(request.filters)
        if request.object is not None:
            spec = request.object
            runs = sc.subfind_runs(_crop_catalogue(snapshot, spec), snapshot, spec.kind,
                                   spec.index)
            selection.insert(0, f"{spec.kind} {spec.index} of the group catalogue "
                                f"(rows {', '.join(f'type {t}: {a}..{a + n}' for t, (a, n) in runs.items())})")

        def matcher_for(component, ptype):
            matching = _particle_matcher(component, request.filters)
            if runs is None:
                return matching, 0, component.num_rows
            start, count = runs.get(ptype, (0, 0))
            return matching, start, start + count

        result = sc.crop_snapshot(
            snapshot, output_path, matcher_for, types=request.types, blocks=request.blocks,
            max_bytes=request.max_bytes, plan_only=request.plan_only, selection=selection,
            progress=progress, stop=stop)
    except gs.SnapshotBeingWritten as exc:
        return SnapshotCropResponse(valid=False, error=str(exc),
                                    error_code="snapshot_being_written")
    except sc.CropTooLarge as exc:
        return SnapshotCropResponse(valid=False, error=str(exc), error_code="too_large",
                                    plan=exc.plan)
    except PermissionError:
        return SnapshotCropResponse(valid=False, error="File not found.")
    except (OSError, ValueError, KeyError) as exc:
        return SnapshotCropResponse(valid=False, error=str(exc))
    written = result["written"]
    provenance = {"schema": sc.SCHEMA, "source": source.name, "selection": selection,
                  "units": snapshot.units.describe(), "time": snapshot.header.time,
                  "redshift": snapshot.header.redshift}
    if written is None:
        return SnapshotCropResponse(valid=True, error="", plan=result["plan"],
                                    provenance=provenance)
    return SnapshotCropResponse(
        valid=True, error="", plan=result["plan"], workspace_filename=Path(output_path).name,
        output_path=output_path, bytes_written=written["bytes"], provenance=provenance)


@router.post("/v1/tasks/snapshot_crop", response_model=TaskCreateResponse, tags=["tasks"])
async def create_snapshot_crop_task(
    request: SnapshotCropRequest,
    token: str = _auth,
    session: Session = Depends(get_session),
) -> TaskCreateResponse:
    """Crop a Gadget snapshot (on this backend: typically next to the run on
    a cluster) to the particles of a box, a sphere, any table filter or a
    SubFind object, as a Gadget HDF5 file in the Workspace Exports with its
    units, header and particle ids (app/snapshot_crop.py). The task counts
    first and reports the plan (rows and bytes per type) in its result;
    ``plan_only`` stops there, and a copy over ``max_bytes`` is refused with
    the plan. The result's ``workspace_filename`` is then fetched with
    ``GET /v1/exports/download`` and opened on the desktop. Progress and
    cancellation as the diagnostics tasks; a refused request still creates
    the task and its result says why (``valid: false``, ``error_code``)."""
    from .particle_profiles import _monotonic, _task  # noqa: PLC0415
    if not await acquire_task_slot(session):
        raise task_slot_busy_error()

    written = {"path": ""}      # the file this task's copy is written to

    def compute(progress, stop):
        # The name is claimed only when something is written, so a refused or
        # plan-only request leaves nothing in the workspace listing.
        path = ""
        if not request.plan_only:
            try:
                name = _crop_default_name(str(_crop_source(session, request)))
            except (OSError, ValueError, PermissionError):
                name = "snapshot_crop.hdf5"     # the run itself will refuse it
            name = request.output_basename.strip() or name
            if not name.lower().endswith((".hdf5", ".h5")):
                name += ".hdf5"     # make_workspace_path would say .fits
            path = str(make_workspace_path(name, reserve=True))
            written["path"] = path
        try:
            result = _run_snapshot_crop(session, request, path, _monotonic(progress), stop)
        except BaseException:
            if path:
                with suppress(OSError):
                    Path(path).unlink()
                written["path"] = ""     # gone: the name may be reserved again
            raise
        # A cancel that lands after the last stop check still lets the copy
        # finish; the task already reads "cancelled", so the file must go too.
        if path and (stop.is_set() or not (result.valid and result.workspace_filename)):
            with suppress(OSError):
                Path(path).unlink()
            # Removed here: discard() must not remove a later crop that took
            # the same name in the meantime.
            written["path"] = ""
        return result

    def discard(result) -> None:
        # The task was cancelled while the copy was finishing: the client
        # will not fetch it, so it does not stay in the workspace.
        if written["path"] and getattr(result, "workspace_filename", ""):
            with suppress(OSError):
                Path(written["path"]).unlink()

    return _task(session, token, "snapshot_crop", compute,
                 lambda error: SnapshotCropResponse(valid=False, error=error),
                 discard=discard)


@router.delete("/v1/exports/{filename}",
               response_model=ExportsDeleteResponse, tags=["exports"])
async def exports_delete(
    filename: str,
    _: str = _operator,
) -> ExportsDeleteResponse:
    """Remove one workspace artefact. Idempotent: returns 200 with
    ``valid=false`` if the file does not exist (no exception)."""
    try:
        target = resolve_workspace_path(filename)
    except ValueError as exc:
        return ExportsDeleteResponse(valid=False, error=str(exc))
    if not target.exists():
        return ExportsDeleteResponse(
            valid=False, error=f"File not found: {filename}",
        )
    try:
        target.unlink()
    except OSError as exc:
        return ExportsDeleteResponse(valid=False, error=str(exc))
    logger.info("[exports] deleted %s", target)
    return ExportsDeleteResponse(valid=True, deleted_filename=target.name)
