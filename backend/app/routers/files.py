from fastapi import APIRouter, Depends, HTTPException, Query
from pydantic import BaseModel, Field
from typing import Any, Literal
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
from ..fits_dataset import ScientificFitsDataset, image_hdu_index
from ..compressed_fits import compression_of, gzip_image_headers
from ..radio_image_dirs import header_hdus, kind_of as image_directory_kind
from .. import bh_details
from ..file_preview import (DEFAULT_MAX_BYTES, DEFAULT_MAX_LINES, clamp_bounds,
                            preview_cards, preview_path)
import asyncio

router = APIRouter(tags=['files'])

logger = logging.getLogger('visivo.backend')
_auth = Depends(verify_token)

def _directory_kind(child: Path) -> str:
    """What a listed directory is as a whole, so the browser opens it like a file: a
    CASA image or MIRIAD dataset (#495), or a run's black-hole logs (#729). "" for a folder."""
    return image_directory_kind(child) or bh_details.folder_kind(child) or ""


def _file_entries(children: list[Path]) -> list[FileEntry]:
    entries: list[FileEntry] = []
    for child in children:
        try:
            st = child.stat()
            size = int(st.st_size)
            mtime = datetime.fromtimestamp(st.st_mtime, tz=timezone.utc).isoformat()
        except OSError:
            size, mtime = 0, ""
        ftype = "directory" if child.is_dir() else "file"
        entries.append(FileEntry(
            dataset=_directory_kind(child) if ftype == "directory" else "",
            name=child.name,
            path=str(child),
            type=ftype,
            size=size,
            modified_time=mtime,
            is_fits=_is_fits(child) if ftype == "file" else False,
        ))
    return entries


@router.get("/v1/files/list", response_model=FilesListResponse, tags=["files"])
async def list_files(
    path: str = Query(""),
    _: None = _auth,
) -> FilesListResponse:
    # A refused path and a missing one answer identically: probing the browser
    # must not reveal which directories exist outside the allowed roots.
    _not_found = FilesListResponse(valid=False, error="Directory not found.",
                                   current_path="", entries=[])
    try:
        directory = _normalize_path(path)
    except Exception:
        return _not_found

    if not directory.exists() or not directory.is_dir():
        return _not_found

    try:
        children = sorted(directory.iterdir(), key=lambda p: (not p.is_dir(), p.name.lower()))
    except OSError as exc:
        return FilesListResponse(valid=False, error=str(exc), current_path=str(directory), entries=[])

    # Rejecting a direct request for ~/.ssh is not enough — listing its parent
    # would still hand out the name. Filter the children too.
    if hide_hidden_entries():
        children = [c for c in children if not c.name.startswith(".")]

    # Off the event loop: a file with no FITS name is read for its first card
    # (issue #501), and a big directory on a network filesystem is slow.
    entries = await asyncio.to_thread(_file_entries, children)

    return FilesListResponse(valid=True, error="", current_path=str(directory), entries=entries)

# The header route and the file browser's preview show the same cards.
_preview_cards = preview_cards


@router.post("/v1/files/header", response_model=FileHeaderResponse, tags=["files"])
async def file_header(request: FileHeaderRequest, _: None = _auth) -> FileHeaderResponse:
    from ..volume_source import field_data_file, field_dataset_path, open_fits  # noqa: PLC0415

    try:
        # A field of a VBT volume (issue #83) or a PLUTO variable (#315): the
        # header it is read with.
        base = field_data_file(request.path)
        path = _normalize_path(base)
        # The data file checked as any path, the field kept (a reference
        # begins with its data file's path).
        ref = field_dataset_path(str(path) + request.path[len(base):], _within_data_roots) \
            if base != request.path else None
        image_kind = image_directory_kind(path) if ref is None else None
        if ref is None and image_kind is None and not _is_fits(path):
            raise ValueError("FITS file not found.")
        # A .fits.gz: the headers off the start of the gzip stream (#57).
        # astropy would decompress the whole stream to skip the image's data,
        # 4.5 s for a 2 GB cube, and the file browser waits for this preview.
        hdus = None
        if image_kind is not None:     # a CASA image / MIRIAD dataset: its header, no pixel
            hdus = await asyncio.to_thread(header_hdus, path, image_kind)
        elif ref is None and compression_of(path) == "gzip":
            hdus = await asyncio.to_thread(gzip_image_headers, path)
        if hdus is not None:
            cards = _preview_cards(hdus)
        else:
            with open_fits(ref or str(path), memmap=True) as hdul:
                cards = _preview_cards(hdul)
    except PermissionError:
        # Same answer as a genuinely absent file: echoing the refusal reason
        # would tell the caller that the path exists but is out of bounds.
        return FileHeaderResponse(valid=False, error="FITS file not found.", cards=[])
    except Exception as exc:
        return FileHeaderResponse(valid=False, error=str(exc), cards=[])
    return FileHeaderResponse(valid=True, error="", cards=cards)


class FilePreviewRequest(BaseModel):
    path: str = Field(min_length=1)
    #: Bytes of the file's content read, and of text returned; capped at 65536.
    max_bytes: int = Field(DEFAULT_MAX_BYTES, ge=1)
    #: Lines of text returned; capped at 400.
    max_lines: int = Field(DEFAULT_MAX_LINES, ge=1)


class FilePreviewResponse(BaseModel):
    path: str
    size_bytes: int
    kind: Literal["fits", "text", "vbt", "hdf5", "compressed", "binary", "directory"]
    #: A short label: "FITS image 700×700×158", "Comma-separated table, 5 columns".
    format: str
    text: str
    #: True when the file holds more than ``text`` shows.
    truncated: bool


def _may_read(path: Path) -> bool:
    try:
        _normalize_path(str(path))
    except PermissionError:
        return False
    return True


@router.post("/v1/files/preview", response_model=FilePreviewResponse, tags=["files"])
async def preview_file(request: FilePreviewRequest, _: None = _auth) -> FilePreviewResponse:
    """What the file browser shows for any file (issue #159): a FITS header,
    the first lines of a text file, a VBT's ``.head``, an HDF5 tree, or a type
    and a hex dump. Only the start of the file is read (``app.file_preview``),
    so it is as quick through a remote backend as on this machine.

    Unlike the header route this answers with HTTP status codes: 403 for a
    path outside the allowed roots (whether or not it exists, so the refusal
    names nothing), 404 for a missing one, 422 for bad bounds.
    """
    if "\x00" in request.path:
        raise HTTPException(status_code=422, detail="The path contains a null byte.")
    try:
        path = _normalize_path(request.path)
    except PermissionError:
        raise HTTPException(status_code=403, detail="This path is not accessible.")
    except ValueError:
        raise HTTPException(status_code=422, detail="This path is not valid.")
    if not path.exists():
        raise HTTPException(status_code=404, detail="File not found.")
    max_bytes, max_lines = clamp_bounds(request.max_bytes, request.max_lines)
    try:
        result = await asyncio.to_thread(
            preview_path, path, max_bytes, max_lines,
            allow=_may_read, hide_hidden=hide_hidden_entries())
    except PermissionError:
        raise HTTPException(status_code=403, detail="The file cannot be read.")
    except FileNotFoundError:
        raise HTTPException(status_code=404, detail="File not found.")
    except OSError as exc:
        logger.warning("[preview] %s: %s", path, exc)
        raise HTTPException(status_code=500, detail=f"The file cannot be read: {exc.strerror or exc}")
    return FilePreviewResponse(path=request.path, **result)


#: Largest text file /v1/files/read_text hands back whole. It is for what a client
#: parses itself (a region file, a catalogue overlay), not for data products.
MAX_READ_TEXT_BYTES = int(os.environ.get("VISIVO_READ_TEXT_MAX_BYTES", str(32 * 1024**2)))


class FileReadTextRequest(BaseModel):
    path: str = Field(min_length=1)


class FileReadTextResponse(BaseModel):
    path: str
    size_bytes: int
    text: str


@router.post("/v1/files/read_text", response_model=FileReadTextResponse, tags=["files"])
async def read_text_file(request: FileReadTextRequest, _: None = _auth) -> FileReadTextResponse:
    """The whole of a small text file, for the client to parse (a ds9/CRTF region
    file or a catalogue table that lives on this backend's side).

    The same path rules as the preview: 403 outside the allowed roots, 404 for a
    missing file. 413 past the size cap and 415 for a binary file, so a wrong pick
    is refused with a reason rather than answered with megabytes of noise.
    """
    if "\x00" in request.path:
        raise HTTPException(status_code=422, detail="The path contains a null byte.")
    try:
        path = _normalize_path(request.path)
    except PermissionError:
        raise HTTPException(status_code=403, detail="This path is not accessible.")
    except ValueError:
        raise HTTPException(status_code=422, detail="This path is not valid.")
    if not path.is_file():
        raise HTTPException(status_code=404, detail="File not found.")

    def _read() -> tuple[int, bytes]:
        # One more byte than the cap: a file that grows between a size check and the
        # read cannot slip past, and the size reported is what was read.
        with open(path, "rb") as handle:
            raw = handle.read(MAX_READ_TEXT_BYTES + 1)
        return len(raw), raw

    try:
        size, raw = await asyncio.to_thread(_read)
    except PermissionError:
        raise HTTPException(status_code=403, detail="The file cannot be read.")
    except OSError as exc:
        logger.warning("[read_text] %s: %s", path, exc)
        raise HTTPException(status_code=500, detail=f"The file cannot be read: {exc.strerror or exc}")
    if size > MAX_READ_TEXT_BYTES:
        raise HTTPException(
            status_code=413,
            detail=f"The file is larger than {MAX_READ_TEXT_BYTES / 1024**2:.0f} MB, "
                   "the most that is read as text.")
    if b"\x00" in raw[:8192]:
        raise HTTPException(status_code=415, detail="This is a binary file, not text.")
    return FileReadTextResponse(path=request.path, size_bytes=size,
                                text=raw.decode("utf-8", errors="replace"))


@router.post("/v1/files/classify", response_model=FileClassifyResponse, tags=["files"])
async def classify_file(request: FileClassifyRequest, _: None = _auth) -> FileClassifyResponse:
    """What is this file? — so the client can offer one *Open…* instead of three.

    The answer is derived from the file itself (magic bytes, extension, at most
    one FITS header); nothing is opened, converted or registered. ``opener``
    names the route that should receive the path, and ``confident`` is False
    when the client should ask the user rather than pick.
    """
    from ..classify import classify_path  # noqa: PLC0415
    from ..pluto_source import is_pluto_ref  # noqa: PLC0415
    from ..raw_descriptor import is_grid_ref  # noqa: PLC0415
    from ..hdf5_source import is_volume_ref  # noqa: PLC0415
    from ..vtk_source import is_volume_ref as is_vtk_ref  # noqa: PLC0415
    from ..volume_source import (field_data_file, field_dataset_path,  # noqa: PLC0415
                                 is_field_ref, volume_shape)
    from ..point_table import (particle_components, particle_dataset_path,  # noqa: PLC0415
                               split_component)
    from ..hdf5_source import canonical_ref, is_ref, ref_base  # noqa: PLC0415
    from ..gadget_snapshot import SnapshotBeingWritten  # noqa: PLC0415

    # A table or dataset of a generic HDF5 file (issue #552), by a reference:
    # checked against the file and given the separator of what it names.
    if is_ref(request.path):
        base = ref_base(request.path)
        try:
            canon = await asyncio.to_thread(
                canonical_ref, str(_normalize_path(base)) + request.path[len(base):])
        except ValueError as exc:
            return FileClassifyResponse(valid=False, error=str(exc))
        except Exception:   # noqa: BLE001 - refused and missing answer alike
            return FileClassifyResponse(valid=False, error="File not found.")
        request = request.model_copy(update={"path": canon})

    # A particle type of a snapshot (issue #31; a Recent entry, a Session Data
    # row) opens as the table of points it was.
    base, suffix = split_component(request.path)
    if suffix:
        try:
            local = _normalize_path(base)
        except Exception:
            # As for any path: refused and missing answer alike.
            return FileClassifyResponse(valid=False, error="File not found.")
        if not local.exists():
            return FileClassifyResponse(valid=False, error="File not found.")
        def _snapshot():
            found = particle_dataset_path(str(local) + suffix, _within_data_roots)
            return found, (particle_components(found[0]) if found else [])
        try:
            # Off the event loop: a mesh read through yt imports yt and parses the output.
            found, components = await asyncio.to_thread(_snapshot)
        except PermissionError:
            # A file of the snapshot outside the roots: as a refused path.
            return FileClassifyResponse(valid=False, error="File not found.")
        except SnapshotBeingWritten:
            raise       # 409 (main.py): a running simulation is still writing it
        except (OSError, ValueError) as exc:
            return FileClassifyResponse(
                valid=True, error="", path=request.path, kind="particles",
                opener="unsupported", confident=True,
                detail=f"Snapshot that cannot be read: {exc}")
        if found is None:
            return FileClassifyResponse(valid=False, error="File not found.")
        return FileClassifyResponse(
            valid=True, error="", path=request.path, kind="particles", opener="catalogue",
            confident=True, open_path=found[0], components=components,
            detail=("A file of a raw-points descriptor." if found[1] == "rawpoints"
                    else "A table of an HDF5 file." if found[1] == "hdf5"
                    else "The points of a VTK file." if found[1] == "vtk"
                    else "A species of an importer XML table." if found[1] == "xmltable"
                    else "A family of a Tipsy file." if found[1] == "tipsy"
                    else "A family of a Hecuba store." if found[1] == "hecuba"
                    else "A particle type of a simulation snapshot."))

    # A field of a VBT volume (issue #83) or a PLUTO variable (#315) (a Recent
    # entry, a Session Data row) opens as the cube, or image, it was.
    if is_field_ref(request.path):
        base = field_data_file(request.path)
        try:
            ref = field_dataset_path(str(_normalize_path(base)) + request.path[len(base):],
                                     _within_data_roots)
            shape = volume_shape(ref)[0] if ref is not None else ()
        except Exception:
            ref, shape = None, ()
        if ref is None:
            return FileClassifyResponse(valid=False, error="File not found.")
        pluto = is_pluto_ref(ref)
        raw = is_grid_ref(ref)
        h5 = is_volume_ref(ref)
        vtk = is_vtk_ref(ref)
        # A PLUTO run, a raw grid, an HDF5 dataset or a VTK array may be 2-D: an
        # image. A VBT volume is a cube, as it was.
        kind = ("image" if (pluto or raw or h5 or vtk) and sum(1 for n in shape if n > 1) < 3
                else "cube")
        return FileClassifyResponse(
            valid=True, error="", path=request.path, kind=kind, opener="dataset",
            confident=True, detail=("A variable of a PLUTO output." if pluto
                                    else "A raw grid of a descriptor." if raw
                                    else "A dataset of an HDF5 file." if h5
                                    else "An array of a VTK file." if vtk
                                    else "A field of a VisIVO Binary Table volume."))
    try:
        path = _normalize_path(request.path)
    except Exception:
        # Same answer for refused and missing: the classifier must not become a
        # way to enumerate what lies outside the allowed roots.
        return FileClassifyResponse(valid=False, error="File not found.")
    if not path.exists():
        return FileClassifyResponse(valid=False, error="File not found.")

    if request.pluto_companions is not None:
        # The files of a PLUTO run chosen elsewhere (issue #585): checked and
        # kept for the run folder before the verdict, which then finds them.
        from ..pluto_source import looks_pluto, remember_companions  # noqa: PLC0415
        if looks_pluto(path):
            choice = request.pluto_companions
            try:
                await asyncio.to_thread(
                    remember_companions, path, choice.model_dump(exclude={"forget"}),
                    choice.forget, _within_data_roots, "classify")
            except ValueError as exc:
                return FileClassifyResponse(valid=False, error=str(exc))
    try:
        # Off the event loop: a mesh of another code imports yt and loads the output.
        verdict = await asyncio.to_thread(classify_path, path, _within_data_roots)
    except PermissionError:
        # As for _normalize_path above: classification must not reveal which
        # snapshot member a symlink placed outside the data roots reaches.
        return FileClassifyResponse(valid=False, error="File not found.")
    except OSError as exc:
        return FileClassifyResponse(valid=False, error=str(exc))

    logger.info("[classify] %s → %s (%s)", path, verdict["kind"], verdict["opener"])
    return FileClassifyResponse(valid=True, error="", path=str(path), **verdict)


# ── Header editing: write a corrected copy into the workspace ────────────────

class HeaderCardEdit(BaseModel):
    key: str
    value: Any = ""
    #: None (omitted) leaves the card's comment alone; "" clears it.
    comment: str | None = None


class FileHeaderPatchRequest(BaseModel):
    path: str
    cards: list[HeaderCardEdit] = []
    remove: list[str] = []
    #: Workspace Exports filename (basename only). Empty → "<stem>_hdr.fits".
    output_basename: str = ""


class FileHeaderPatchResponse(BaseModel):
    valid: bool
    error: str = ""
    output_path: str = ""
    workspace_filename: str = ""
    #: One line per edit, naming the old value as well as the new.
    changes: list[str] = []
    hdu_index: int = 0
    #: "celestial" | "degraded" | "none" | "unknown" — what the edited header
    #: now amounts to, so "did that fix it?" is answered here.
    wcs_status: str = ""
    wcs_message: str = ""
    wcs_celestial: bool = False


@router.post("/v1/files/header/patch", response_model=FileHeaderPatchResponse, tags=["files"])
async def patch_file_header(request: FileHeaderPatchRequest,
                            _: None = _auth) -> FileHeaderPatchResponse:
    """Apply header edits to a COPY of the file, in the Workspace Exports dir.

    The input is never modified. Structural keywords (SIMPLE, BITPIX, NAXISn, …)
    are refused: they describe the bytes on disk, and editing them here would
    make the header disagree with the data that follows it.
    """
    from ..fits_header_edit import HeaderEditError, worker_patch_header  # noqa: PLC0415

    try:
        source = _normalize_path(request.path)
    except Exception:
        return FileHeaderPatchResponse(valid=False, error="File not found.")
    if not source.is_file():
        return FileHeaderPatchResponse(valid=False, error="File not found.")

    basename = request.output_basename.strip() or f"{source.stem}_hdr.fits"
    output_path = str(make_workspace_path(basename))
    try:
        result = await _run(
            worker_patch_header, str(source), output_path,
            [card.model_dump() for card in request.cards], list(request.remove))
    except HeaderEditError as exc:
        return FileHeaderPatchResponse(valid=False, error=str(exc))
    except Exception as exc:
        logger.exception("[header-patch] failed path=%s", request.path)
        return FileHeaderPatchResponse(
            valid=False,
            error="The header could not be written. See the backend log.")

    return FileHeaderPatchResponse(
        valid=True, workspace_filename=Path(result["output_path"]).name, **result)
