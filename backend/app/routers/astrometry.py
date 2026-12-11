"""Astrometry endpoints — catalogue cross-match against the image footprint.

Restored after a router refactor accidentally dropped these routes while the
desktop client (BackendClient::requestCrossmatch) kept calling them. The
compute (``app.compute.worker_crossmatch``) was never removed.
"""
import asyncio
import http.client
import logging
import re
import socket
import ssl
import urllib.error
import uuid
from pathlib import Path

from fastapi import APIRouter, Depends, HTTPException, Query, Response
from pydantic import BaseModel

from ..auth import verify_token
from ..dependencies import _require_dataset, make_workspace_path
from ..sessions import Session, get_session

router = APIRouter(tags=["astrometry"])
logger = logging.getLogger("visivo.backend")
_auth = Depends(verify_token)

# Exceptions that mean the external service did not answer, or answered with a
# server error: a down CDS node, a dropped connection, a timeout, an HTTP 5xx or
# 429. A 4xx (our request was refused), a plain OSError (a missing dataset file)
# and a malformed URL are NOT here: those are ours, and "try again later" would
# be false.
_SERVICE_ERRORS = (
    ConnectionError, TimeoutError, socket.timeout, socket.gaierror, ssl.SSLError,
    http.client.HTTPException,
)
# The client libraries between us and the service, matched by package and class
# name so that a library that is not installed costs nothing.
_SERVICE_ERROR_NAMES = {
    "requests": {"ConnectionError", "Timeout", "ChunkedEncodingError", "JSONDecodeError",
                 "ContentDecodingError"},
    "urllib3": {"ProtocolError", "MaxRetryError", "TimeoutError", "NewConnectionError"},
    "httpx": {"TransportError"},
    "pyvo": {"DALServiceError", "DALFormatError"},
    "astroquery": {"TimeoutError", "RemoteServiceError", "TableParseError"},
}
# Of those, the ones that mean no answer at all.
_UNREACHABLE_NAMES = {
    "requests": {"ConnectionError", "Timeout"},
    "urllib3": {"MaxRetryError", "TimeoutError", "NewConnectionError"},
    "httpx": {"ConnectError", "TimeoutException"},
    "astroquery": {"TimeoutError"},
}


def _cause(exc: BaseException) -> BaseException | None:
    """What ``exc`` was explicitly raised from: ``raise ... from``, or the ``cause``
    a pyvo DALServiceError carries (it wraps the requests error that way)."""
    if exc.__cause__ is not None:
        return exc.__cause__
    cause = getattr(exc, "cause", None)
    return cause if isinstance(cause, BaseException) else None


def _chain(exc: BaseException):
    """The exception and what it was explicitly raised from. The implicit context
    is not followed: a bug of ours raised while handling a network error must not
    pass as the service being down."""
    seen: set[int] = set()
    cur: BaseException | None = exc
    while cur is not None and id(cur) not in seen:
        seen.add(id(cur))
        yield cur
        cur = _cause(cur)


def _named(exc: BaseException, table: dict[str, set[str]]) -> bool:
    return any(cls.__name__ in table.get(cls.__module__.split(".")[0], ())
               for cls in type(exc).__mro__)


def _http_status(exc: BaseException) -> int | None:
    """The HTTP status an HTTPError carries (urllib: code, requests: response)."""
    code = getattr(exc, "code", None)
    if code is None:
        code = getattr(getattr(exc, "response", None), "status_code", None)
    return code if isinstance(code, int) else None


def _is_service_error(exc: BaseException) -> bool:
    # pyvo wraps HTTP errors of any status in a DALServiceError: a 4xx is our
    # request being refused, not an outage.
    code = getattr(exc, "code", None)
    if (_named(exc, {"pyvo": {"DALServiceError"}}) and isinstance(code, int)
            and 400 <= code < 500 and code != 429):
        return False
    if isinstance(exc, _SERVICE_ERRORS) or _named(exc, _SERVICE_ERROR_NAMES):
        return True
    if isinstance(exc, urllib.error.HTTPError) or _named(exc, {"requests": {"HTTPError"}, "httpx": {"HTTPStatusError"}}):
        status = _http_status(exc)
        return status is not None and (status >= 500 or status == 429)
    return isinstance(exc, urllib.error.URLError)


# What a service error says when the connection itself failed.
_CONNECTION_TEXT = re.compile(
    r"connection|timed? ?out|refused|unreachable|name or service|resolve|no route",
    re.IGNORECASE)


def _is_unreachable(exc: BaseException) -> bool:
    """No answer at all (refused, DNS, timeout), as against an answer that is an error."""
    if isinstance(exc, (ConnectionError, TimeoutError, socket.timeout, socket.gaierror)):
        return True
    if isinstance(exc, urllib.error.URLError) and not isinstance(exc, urllib.error.HTTPError):
        return True
    if _named(exc, _UNREACHABLE_NAMES):
        return True
    # pyvo raises a DALServiceError of its own for a capabilities or query endpoint
    # it could not reach ("Unable to access the capabilities endpoint ... Connection
    # failed"), sometimes without the requests error that caused it: no HTTP status
    # and the text of a connection failure.
    return (_named(exc, {"pyvo": {"DALServiceError"}})
            and not getattr(exc, "code", None)
            and bool(_CONNECTION_TEXT.search(str(exc))))


def external_service_status(exc: BaseException) -> int | None:
    """The HTTP status for a failure of the external catalogue service, or None
    when ``exc`` is not one (then it is a bug of ours and stays a 500).

    503 when the service did not answer at all, 502 when it answered with an
    error (an HTTP 5xx, a reply that is not the table asked for)."""
    chain = list(_chain(exc))
    if not any(_is_service_error(e) for e in chain):
        return None
    return 503 if any(_is_unreachable(e) for e in chain) else 502


def _service_name(catalogue: str) -> str:
    return "SIMBAD (CDS)" if catalogue.lower() == "simbad" else "VizieR (CDS)"


class ReprojectRequest(BaseModel):
    """Either the target grid itself (``target_wcs`` + ``target_shape``), or the
    id of a dataset to reproject onto: its celestial grid is read from the file,
    so a client that only knows "the cube" need not rebuild its header."""
    target_wcs: dict = {}
    target_shape: list[int] = []
    reference_dataset_id: str = ""
    order: int = 1


@router.get("/v1/astrometry/crossmatch/{dataset_id}", tags=["astrometry"])
async def crossmatch(
    response: Response,
    dataset_id: str,
    catalogue: str = Query(default="simbad"),
    radius_arcsec: float = Query(default=60.0, ge=0.0),
    max_sources: int = Query(default=500, ge=1, le=5000),
    _: None = _auth,
    session: Session = Depends(get_session),
):
    """Cross-match the image footprint against an external catalogue.

    Catalogues: ``simbad`` (astroquery.simbad) and Vizier ids ``2MASS`` /
    ``NVSS`` / ``FIRST``. Returns ``{valid, n_sources, sources, truncated,
    centre_ra_deg, centre_dec_deg}``.

    Maps the worker's failure modes to HTTP: a missing astroquery install →
    503; an unknown catalogue identifier → 422; the catalogue service (SIMBAD
    TAP, VizieR) not answering → 503 (unreachable, timeout) or 502 (it answered with an
    error or a reply that is not a table) with a readable ``detail``. Anything else stays a 500.
    """
    from ..compute import worker_crossmatch  # noqa: PLC0415

    entry = _require_dataset(session, dataset_id)
    try:
        result = await asyncio.to_thread(
            worker_crossmatch, entry["path"], radius_arcsec, catalogue, max_sources)
        # The worker returns the raw payload; the route adds the standard
        # {valid,error} envelope the desktop client expects, and signals
        # result truncation via the X-Truncated header.
        response.headers["X-Truncated"] = "true" if result.get("truncated") else "false"
        return {"valid": True, "error": "", **result}
    except ImportError as exc:
        raise HTTPException(503, str(exc)) from exc
    except Exception as exc:  # noqa: BLE001
        # The service first: a maintenance page that does not parse is a
        # ValueError in requests and in astropy, yet it is not our request's fault.
        status = external_service_status(exc)
        if status is None and isinstance(exc, ValueError):
            raise HTTPException(422, str(exc)) from exc
        logger.warning("[crossmatch] failed dataset_id=%s error=%s", dataset_id, exc, exc_info=True)
        if status == 503:
            raise HTTPException(
                503, f"{_service_name(catalogue)} is not reachable right now; "
                     "try again later.") from exc
        if status is not None:
            raise HTTPException(
                status, f"{_service_name(catalogue)} answered with an error; "
                        "try again later.") from exc
        raise HTTPException(500, str(exc)) from exc


@router.post("/v1/astrometry/reproject/{dataset_id}", tags=["astrometry"])
async def reproject(
    dataset_id: str,
    request: ReprojectRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
):
    """Reproject an image plane onto a target WCS/grid, registering the result.

    Writes a new FITS to the session workspace and registers it as a new
    dataset; returns ``{valid, new_dataset_id, width, height, range_min,
    range_max, finite_fraction, bunit, output_path, order}``. A missing
    ``reproject`` package → 503; a reference without a sky grid → 422.
    """
    from ..compute import reference_celestial_grid, worker_reproject  # noqa: PLC0415

    entry = _require_dataset(session, dataset_id)
    target_wcs, target_shape = request.target_wcs, request.target_shape
    if request.reference_dataset_id:
        reference = _require_dataset(session, request.reference_dataset_id)
        try:
            target_wcs, target_shape = await asyncio.to_thread(
                reference_celestial_grid, reference["path"])
        except ValueError as exc:
            raise HTTPException(422, str(exc)) from exc
        except Exception as exc:  # noqa: BLE001
            logger.warning("[reproject] reference unreadable dataset_id=%s error=%s",
                           request.reference_dataset_id, exc)
            raise HTTPException(500, str(exc)) from exc
    elif not target_wcs or len(target_shape) != 2:
        raise HTTPException(
            422, "Give target_wcs and target_shape, or a reference_dataset_id.")
    output_path = str(make_workspace_path(f"{uuid.uuid4().hex[:12]}_reproject.fits"))
    try:
        result = await asyncio.to_thread(
            worker_reproject, entry["path"], output_path,
            target_wcs, target_shape, request.order)
    except ImportError as exc:
        raise HTTPException(503, str(exc)) from exc
    except ValueError as exc:
        raise HTTPException(422, str(exc)) from exc
    except Exception as exc:  # noqa: BLE001
        logger.warning("[reproject] failed dataset_id=%s error=%s", dataset_id, exc)
        raise HTTPException(500, str(exc)) from exc

    new_id = f"ds_{uuid.uuid4().hex[:12]}"
    session.datasets[new_id] = {
        "path":   result["output_path"],
        "kind":   "image",
        "width":  result["width"],
        "height": result["height"],
    }
    logger.info("[reproject] registered new dataset new_id=%s path=%s", new_id, result["output_path"])
    return {"valid": True, "error": "", "new_dataset_id": new_id, **result}
