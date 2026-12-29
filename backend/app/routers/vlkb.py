"""VLKB SODA cutout fetch.

``POST /v1/vlkb/fetch_cutout`` downloads a cutout from a *remote* SODA service
(the VLKB / IA2 SODA endpoint) and stores it on the backend filesystem, then
returns the local path. This is distinct from ``soda_cutout.make_cutout``,
which slices a FITS file the backend already has locally.

Because the URL is supplied by the client, the server would otherwise be a
Server-Side Request Forgery (SSRF) vector — an attacker could make the backend
fetch internal services (cloud metadata endpoints, localhost admin ports, …).
``_assert_safe_fetch_url`` guards against that: it requires http/https and, when
no explicit host allowlist is configured, refuses to connect to private,
loopback, link-local, or otherwise non-public addresses.

Configure a deployment allowlist with ``VISIVO_VLKB_ALLOWED_HOSTS`` (comma-
separated hostnames); allowlisted hosts skip the private-address check.
"""
import hashlib
import logging
import math
import os
import re
import urllib.error as _urllib_error
import urllib.request as _urllib_request
from pathlib import Path
from urllib.parse import parse_qs, urlparse

from fastapi import APIRouter, Depends, HTTPException
from pydantic import BaseModel, Field

from ..auth import verify_token
from ..dependencies import (_run_io, assert_safe_fetch_url, get_exports_dir,
                            make_workspace_path)
from ..safe_fetch import describe_if_not_fits, first_message

router = APIRouter(tags=["vlkb"])
logger = logging.getLogger("visivo.backend")
_auth = Depends(verify_token)

# Cap a single cutout download so a hostile/oversized URL can't fill the disk.
_MAX_CUTOUT_BYTES = int(os.environ.get("VISIVO_VLKB_MAX_BYTES", str(8 * 1024**3)))  # 8 GiB


class VlkbFetchRequest(BaseModel):
    soda_url: str
    vlkb_bearer: str = ""
    #: What the client shows for this dataset ("Hi-GAL 70um", "SEDIGISM 13CO(2-1)").
    #: It only names the saved file; an empty one falls back to the dataset id.
    label: str = ""


_SAFE_NAME_CHARS = re.compile(r"[^A-Za-z0-9._+-]+")


def _file_safe(text: str, limit: int = 48) -> str:
    """Reduce free text to a file-name part: no separators, no spaces, bounded."""
    return _SAFE_NAME_CHARS.sub("_", text.strip()).strip("._-")[:limit].strip("._-")


def _position_tag(pos: str) -> str:
    """``CIRCLE 40.1 0.05 0.3`` / ``RANGE l1 l2 b1 b2`` as ``l040.100_b+00.050``.

    A SODA POS is the region the cutout covers, so its centre is what tells two
    cutouts of the same survey apart. Anything unparsable gives an empty tag
    rather than a failed download.
    """
    parts = pos.split()
    try:
        if len(parts) >= 4 and parts[0].upper() == "CIRCLE":
            lon, lat = float(parts[1]), float(parts[2])
        elif len(parts) >= 5 and parts[0].upper() == "RANGE":
            lon = (float(parts[1]) + float(parts[2])) / 2.0
            lat = (float(parts[3]) + float(parts[4])) / 2.0
        else:
            return ""
    except ValueError:
        return ""
    if not (math.isfinite(lon) and math.isfinite(lat)):
        return ""
    return f"l{lon:07.3f}_b{lat:+07.3f}"


def cutout_file_name(raw_url: str, label: str = "") -> str:
    """``<survey>_<band>_<position>__<hash8>.fits`` for a VLKB cutout.

    The hash of the full URL stays (short) so two requests that differ in
    anything the readable part does not show never overwrite each other, and so
    a repeated request is still a cache hit.
    """
    parsed = urlparse(raw_url)
    query = parse_qs(parsed.query)
    ident = (query.get("ID") or [""])[0]
    # The id tail ("hgal_70um_l040") is the fallback when the client sent no label.
    what = _file_safe(label) or _file_safe(ident.rsplit("/", 1)[-1])
    where = _position_tag((query.get("POS") or [""])[0])
    stem = "_".join(part for part in (what, where) if part)
    if not stem:
        stem = _file_safe(Path(parsed.path).name) or "cutout"
    digest = hashlib.sha256(raw_url.encode("utf-8")).hexdigest()[:8]
    return f"{stem}__{digest}.fits"


class McutoutItem(BaseModel):
    """One dataset of a batch: what to cut, and where."""

    id: str
    #: "CIRCLE l b r" or "RANGE l1 l2 b1 b2" — the same string the single
    #: cutout path sends, so a batch means exactly the same region.
    pos: str
    possys: str = "GALACTIC"
    src_id: str = Field("", alias="src-id")


class McutoutSubmitRequest(BaseModel):
    items: list[McutoutItem]
    service_url: str = ""
    vlkb_bearer: str = ""


class McutoutJobRequest(BaseModel):
    #: A job id is interpolated into a URL *and* into the directory the results
    #: are unpacked into, so it is constrained here as well as in the service
    #: module — "x/../../escaped" is a plain string until something refuses it.
    job_id: str = Field(pattern=r"^[A-Za-z0-9._:-]{1,128}$")
    service_url: str = ""
    vlkb_bearer: str = ""


@router.post("/v1/vlkb/fetch_cutout", tags=["vlkb"])
async def vlkb_fetch_cutout(request: VlkbFetchRequest, _: None = _auth):
    """Download a SODA cutout to the backend workspace; return its local path.

    The SODA URL comes from the client, so it is validated against SSRF: VLKB
    fetches external services, so private/loopback targets are blocked unless
    ``VISIVO_VLKB_ALLOWED_HOSTS`` explicitly trusts the host.
    """
    raw_url = (request.soda_url or "").strip()
    try:
        assert_safe_fetch_url(raw_url, allowlist_env="VISIVO_VLKB_ALLOWED_HOSTS", block_private=True)
    except ValueError as exc:
        return {"valid": False, "error": str(exc), "path": ""}

    out_dir = get_exports_dir() / "vlkb_cutouts"
    out_dir.mkdir(parents=True, exist_ok=True)
    out_path = out_dir / cutout_file_name(raw_url, request.label)

    if out_path.exists():
        # Validate the cache too: a bad response saved before this check would
        # otherwise be handed back for ever, and re-requesting the same URL is
        # exactly what a user does after a failure.
        stale = _describe_if_not_fits(out_path, "")
        if stale:
            logger.info("[vlkb] discarding a cached non-FITS response for %s", raw_url)
            _unlink_quiet(out_path)
        else:
            logger.info("[vlkb] cache hit url=%s -> %s", raw_url, out_path)
            return {"valid": True, "error": "", "path": str(out_path)}

    logger.info("[vlkb] downloading url=%s -> %s", raw_url, out_path)
    try:
        req = _urllib_request.Request(raw_url, method="GET")
        if request.vlkb_bearer:
            req.add_header("Authorization", f"Bearer {request.vlkb_bearer}")
        total = 0
        content_type = ""
        with _urllib_request.urlopen(req, timeout=600) as resp, open(out_path, "wb") as out:
            content_type = (resp.headers.get("Content-Type") or "").split(";")[0].strip().lower()
            while True:
                chunk = resp.read(8 * 1024 * 1024)  # 8 MiB
                if not chunk:
                    break
                total += len(chunk)
                if total > _MAX_CUTOUT_BYTES:
                    raise ValueError(
                        f"Cutout exceeds the {_MAX_CUTOUT_BYTES} byte download limit."
                    )
                out.write(chunk)
    except _urllib_error.HTTPError as exc:
        _unlink_quiet(out_path)
        return {"valid": False, "error": f"Remote returned HTTP {exc.code}: {exc.reason}", "path": ""}
    except Exception as exc:  # noqa: BLE001
        _unlink_quiet(out_path)
        logger.warning("[vlkb] download failed url=%s error=%s", raw_url, exc)
        return {"valid": False, "error": f"Download failed: {exc}", "path": ""}

    # A SODA service answers an error with HTTP 200 and a VOTable or an HTML
    # page. Saving that as `.fits` and handing the path back moved the failure
    # to the FITS reader, which could only say "No SIMPLE card found" about a
    # file whose real content was the explanation the user needed.
    problem = _describe_if_not_fits(out_path, content_type)
    if problem:
        _unlink_quiet(out_path)
        logger.warning("[vlkb] not a FITS response url=%s: %s", raw_url, problem)
        return {"valid": False, "error": problem, "path": ""}

    return {"valid": True, "error": "", "path": str(out_path)}


# The check on a response's bytes lives with the fetch policy it belongs to
# (app/safe_fetch.py), shared with every archive that downloads a FITS; the old
# names stay for the callers and tests that import them from here.
_describe_if_not_fits = describe_if_not_fits
_first_message = first_message


def _unlink_quiet(path: Path) -> None:
    try:
        path.unlink()
    except FileNotFoundError:
        pass


# ── multi-cutout (UWS batch) ──────────────────────────────────────────────────
#
# One dataset at a time is what /fetch_cutout does. Twenty datasets is what the
# archive's asynchronous job API is for, and what the legacy client's
# MCutoutSummary drove: submit the list, poll a phase, collect one archive.
# See app/vlkb_mcutout.py for the protocol.


def _mcutout_service(explicit: str) -> str:
    """The archive base URL, checked against SSRF before anything is sent."""
    from ..vlkb_mcutout import resolve_service_url  # noqa: PLC0415

    # Always a URL: the request's, VISIVO_VLKB_URL, or the public VLKB, exactly
    # as for the TAP queries (app/vlkb_service.py).
    base = resolve_service_url(explicit)
    try:
        assert_safe_fetch_url(base, allowlist_env="VISIVO_VLKB_ALLOWED_HOSTS",
                              block_private=True)
    except ValueError as exc:
        raise HTTPException(400, str(exc)) from exc
    return base


def _mcutout_failure(exc: Exception) -> HTTPException:
    """The archive's own words, or ours, with the status that fits."""
    import urllib.error as _err  # noqa: PLC0415

    from ..vlkb_mcutout import McutoutError  # noqa: PLC0415

    if isinstance(exc, McutoutError):
        return HTTPException(422, str(exc))
    if isinstance(exc, _err.HTTPError):
        return HTTPException(502, f"The archive returned HTTP {exc.code}: {exc.reason}")
    return HTTPException(502, f"The archive could not be reached: {exc}")


@router.post("/v1/vlkb/mcutout/submit", tags=["vlkb"])
async def vlkb_mcutout_submit(request: McutoutSubmitRequest, _: None = _auth):
    """Submit a batch of cutouts as one asynchronous job.

    Body: ``{items: [{id, pos, possys, src-id}], service_url?, vlkb_bearer?}`` — ``pos``
    is the POS string the single-cutout path uses, so a batch covers exactly the
    region the user was shown.

    Returns ``{valid, error, job_id, phase, count}``. The job outlives the
    request (and the client): poll ``/phase``, then collect with ``/fetch``.
    """

    import asyncio  # noqa: PLC0415

    from ..vlkb_mcutout import job_phase, submit_job  # noqa: PLC0415

    base = _mcutout_service(request.service_url)
    items = [
        {"id": item.id, "pos": item.pos, "possys": item.possys, "src-id": item.src_id}
        for item in request.items
    ]
    try:
        job = await asyncio.to_thread(submit_job, base, items, request.vlkb_bearer)
    except Exception as exc:  # noqa: BLE001
        logger.warning("[mcutout] submit failed: %s", exc)
        raise _mcutout_failure(exc) from exc

    # The job exists from here on. A phase read that fails must not lose it:
    # reporting an error without the id would leave the batch running on the
    # archive with nobody able to collect it, and a retry would submit a second.
    try:
        phase = await asyncio.to_thread(job_phase, base, job, request.vlkb_bearer)
    except Exception as exc:  # noqa: BLE001
        logger.warning("[mcutout] submitted job=%s but its phase is unknown: %s", job, exc)
        phase = "UNKNOWN"
    logger.info("[mcutout] submitted job=%s items=%d phase=%s", job, len(items), phase)
    return {"valid": True, "error": "", "job_id": job, "phase": phase, "count": len(items)}


@router.post("/v1/vlkb/mcutout/phase", tags=["vlkb"])
async def vlkb_mcutout_phase(request: McutoutJobRequest, _: None = _auth):
    """Where the job has got to.

    Returns ``{valid, error, phase, terminal}``. A job the archive left ``HELD``
    is started here rather than reported as stuck — that is what HELD means, and
    the client should not have to know it.
    """
    import asyncio  # noqa: PLC0415

    from ..vlkb_mcutout import TERMINAL_PHASES, job_phase, run_job  # noqa: PLC0415

    base = _mcutout_service(request.service_url)
    try:
        phase = await asyncio.to_thread(job_phase, base, request.job_id, request.vlkb_bearer)
        if phase == "HELD":
            phase = await asyncio.to_thread(run_job, base, request.job_id, request.vlkb_bearer)
    except Exception as exc:  # noqa: BLE001
        raise _mcutout_failure(exc) from exc
    return {"valid": True, "error": "", "phase": phase, "terminal": phase in TERMINAL_PHASES}


@router.post("/v1/vlkb/mcutout/abort", tags=["vlkb"])
async def vlkb_mcutout_abort(request: McutoutJobRequest, _: None = _auth):
    """Stop a running job on the archive (UWS ``PHASE=ABORT``).

    Returns ``{valid, error, phase, terminal}`` with the phase the archive
    reports afterwards; a job that had already finished keeps its phase.
    """
    import asyncio  # noqa: PLC0415

    from ..vlkb_mcutout import TERMINAL_PHASES, abort_job  # noqa: PLC0415

    base = _mcutout_service(request.service_url)
    try:
        phase = await asyncio.to_thread(abort_job, base, request.job_id, request.vlkb_bearer)
    except Exception as exc:  # noqa: BLE001
        raise _mcutout_failure(exc) from exc
    logger.info("[mcutout] abort job=%s phase=%s", request.job_id, phase)
    return {"valid": True, "error": "", "phase": phase, "terminal": phase in TERMINAL_PHASES}


@router.post("/v1/vlkb/mcutout/report", tags=["vlkb"])
async def vlkb_mcutout_report(request: McutoutJobRequest, _: None = _auth):
    """Per-dataset outcome of a finished job, in submission order.

    Returns ``{valid, error, results: [{index, ok, filename, detail}]}``.
    ``detail`` carries whatever the archive said about a failure — the only
    clue to why one dataset of twenty came back empty.
    """
    import asyncio  # noqa: PLC0415

    from ..vlkb_mcutout import job_report  # noqa: PLC0415

    base = _mcutout_service(request.service_url)
    try:
        results = await asyncio.to_thread(job_report, base, request.job_id, request.vlkb_bearer)
    except Exception as exc:  # noqa: BLE001
        raise _mcutout_failure(exc) from exc
    return {"valid": True, "error": "", "results": results}


@router.post("/v1/vlkb/mcutout/fetch", tags=["vlkb"])
async def vlkb_mcutout_fetch(request: McutoutJobRequest, _: None = _auth):
    """Download the job's archive and unpack it on the backend.

    Returns ``{valid, error, archive, directory, files, other, bytes}`` —
    ``files`` are the extracted cutouts (FITS only), ready for the ordinary
    dataset-open route; ``other`` the archive's remaining members (the
    service's bookkeeping), never to be opened; ``directory`` where they are. The legacy
    stopped at the `.tar.gz`, which left the cutouts one manual step away from
    the viewer that had just asked for them.

    Archive members that would write outside the job's own directory are
    refused, symlinks and devices skipped.
    """
    import asyncio  # noqa: PLC0415

    from ..vlkb_mcutout import fetch_results  # noqa: PLC0415

    base = _mcutout_service(request.service_url)
    out_dir = get_exports_dir() / "vlkb_cutouts"
    try:
        result = await asyncio.to_thread(fetch_results, base, request.job_id,
                                         str(out_dir), request.vlkb_bearer)
    except Exception as exc:  # noqa: BLE001
        logger.warning("[mcutout] fetch failed job=%s: %s", request.job_id, exc)
        raise _mcutout_failure(exc) from exc
    logger.info("[mcutout] fetched job=%s files=%d", request.job_id, len(result["files"]))
    return {"valid": True, "error": "", **result}


# ── TAP: the catalogue query composer ────────────────────────────────────────

class VlkbTapRequest(BaseModel):
    """Either a preset over a Galactic box, or an ADQL statement of your own."""
    #: "" = use `query`; otherwise one of app.vlkb_tap.PRESETS.
    preset: str = ""
    query: str = ""
    glon_min: float = 0.0
    glon_max: float = 0.0
    glat_min: float = 0.0
    glat_max: float = 0.0
    band: str = ""
    #: "" = the backend's configured VLKB.
    service_url: str = ""
    max_rows: int = 0
    output_basename: str = ""


class VlkbTapResponse(BaseModel):
    valid: bool
    error: str = ""
    url: str = ""
    query: str = ""
    columns: list[str] = []
    rows: list[list[str]] = []
    total_rows: int = 0
    truncated: bool = False
    output_path: str = ""
    workspace_filename: str = ""
    hit_row_limit: bool = False


class VlkbTapPresetsResponse(BaseModel):
    presets: list[dict[str, str]]
    bands: list[str]
    service_url: str


@router.get("/v1/vlkb/tap/presets", response_model=VlkbTapPresetsResponse, tags=["vlkb"])
async def vlkb_tap_presets(_: None = _auth) -> VlkbTapPresetsResponse:
    """The named queries, so the client does not carry the VLKB schema in it."""
    from .. import vlkb_tap  # noqa: PLC0415
    return VlkbTapPresetsResponse(
        presets=[dict(p) for p in vlkb_tap.PRESETS],
        bands=list(vlkb_tap.BANDS),
        service_url=vlkb_tap.tap_base(""),
    )


@router.post("/v1/vlkb/tap", response_model=VlkbTapResponse, tags=["vlkb"])
async def vlkb_tap_query(request: VlkbTapRequest, _: None = _auth) -> VlkbTapResponse:
    """Run an ADQL query against the VLKB and save the result as a catalogue."""
    from .. import vlkb_tap  # noqa: PLC0415

    try:
        adql = (vlkb_tap.build_query(request.preset, request.glon_min, request.glon_max,
                                     request.glat_min, request.glat_max, request.band)
                if request.preset else request.query)
    except vlkb_tap.VlkbQueryError as exc:
        return VlkbTapResponse(valid=False, error=str(exc))

    basename = request.output_basename.strip() or f"vlkb_{request.preset or 'query'}.csv"
    output_path = str(make_workspace_path(basename))
    try:
        # A network fetch: a thread, not a compute worker (see _run_io).
        result = await _run_io(vlkb_tap.run_query, request.service_url, adql, output_path,
                               int(request.max_rows))
    except vlkb_tap.VlkbQueryError as exc:
        return VlkbTapResponse(valid=False, error=str(exc))
    except Exception as exc:
        logger.exception("[vlkb-tap] failed preset=%s", request.preset)
        return VlkbTapResponse(
            valid=False, error="The query could not be completed. See the backend log.")

    workspace_filename = Path(result["output_path"]).name if result["output_path"] else ""
    return VlkbTapResponse(valid=True, workspace_filename=workspace_filename, **result)
