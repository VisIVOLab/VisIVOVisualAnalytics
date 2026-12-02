"""The ALMA Science Archive: search it, list what an observation holds, open a
product on this backend without going through the desktop.

Thin over :mod:`app.alma_archive`, which holds the ADQL, the DataLink reading
and the fetch; the TAP query itself is :func:`app.vlkb_tap.run_query`, the
DataLink reading :func:`app.soda_datalink.read_links`, and the download goes
through the same SSRF-guarded opener as every other archive
(:mod:`app.safe_fetch`). The fetch is a task (``/v1/tasks/alma_fetch``) because
a cube is gigabytes: progress is the fraction of the archive's bytes read, and
cancelling removes the partial file.

The product lands in a hidden cache of the workspace and the desktop opens the
path it is given with the ordinary dataset open, so it is a dataset like any
other for every viewer, locally or on a remote backend.
"""
from __future__ import annotations

import asyncio
import logging
import uuid
from pathlib import Path

from fastapi import APIRouter, Depends, HTTPException, Response
from pydantic import BaseModel, Field

from .. import alma_archive as alma
from ..auth import verify_token
from .. import dependencies
from ..dependencies import _resolve_target_sync, _run_io, acquire_task_slot, task_slot_busy_error
from ..schemas import TaskCreateResponse
from ..sessions import REGISTRY, Session, get_session

router = APIRouter(tags=["alma"])
logger = logging.getLogger("visivo.backend")
_auth = Depends(verify_token)

# The cache lives in the workspace (hidden, like .decompressed), and a file an
# open dataset reads is never evicted from it.
alma.cache_dir_provider = lambda: dependencies.get_exports_dir() / ".archive"
alma.in_use_provider = REGISTRY.dataset_paths


class AlmaSearchRequest(BaseModel):
    #: A source name: resolved to a position (Sesame, as the target resolver
    #: does) and searched as a cone; when it cannot be resolved it is matched
    #: against ALMA's own target names instead.
    target: str = ""
    #: A position, ICRS degrees; takes precedence over the name.
    ra: float | None = None
    dec: float | None = None
    radius_deg: float = Field(0.01, gt=0.0)
    #: A receiver band, "1" to "10", or empty for any.
    band: str = ""
    freq_min_ghz: float | None = None
    freq_max_ghz: float | None = None
    kinds: list[str] = Field(default_factory=lambda: ["image", "cube"])
    #: Only the reprocessed ARI-L images and cubes.
    ari_l: bool = False
    public_only: bool = False
    max_rows: int = Field(500, ge=1)
    #: The archive root; default ``VISIVO_ALMA_URL``, else ALMA's.
    service_url: str = ""


class AlmaObservation(BaseModel):
    id: str = ""
    member: str = ""
    target: str = ""
    project: str = ""
    collection: str = ""
    ari_l: bool = False
    bands: list[str] = Field(default_factory=list)
    kinds: list[str] = Field(default_factory=list)
    ra: float | None = None
    dec: float | None = None
    fov_deg: float | None = None
    freq_min_ghz: float | None = None
    freq_max_ghz: float | None = None
    resolution_arcsec: float | None = None
    #: Spectral windows folded into this observation.
    windows: int = 0
    released: str = ""
    public: bool = False
    datalink_url: str = ""
    #: The archive's own estimate (ObsCore ``access_estsize``), when it gives one.
    estimated_bytes: int = 0


class AlmaSearchResponse(BaseModel):
    valid: bool
    error: str = ""
    #: What a name was resolved to, when one was searched as a position.
    resolved_name: str = ""
    resolved_ra: float | None = None
    resolved_dec: float | None = None
    url: str = ""
    query: str = ""
    observations: list[AlmaObservation] = Field(default_factory=list)
    total_rows: int = 0
    hit_row_limit: bool = False


@router.post("/v1/alma/search", response_model=AlmaSearchResponse, tags=["alma"])
async def alma_search(request: AlmaSearchRequest, _: None = _auth) -> AlmaSearchResponse:
    """Search the archive's ObsCore table for images and cubes.

    Returns the observations (spectral windows folded in), the ADQL that was
    sent (so a search can be repeated outside the app) and whether the row
    limit was reached.
    """
    resolved = {"valid": False}
    ra, dec = request.ra, request.dec
    target = request.target.strip()
    if (ra is None or dec is None) and target:
        resolved = await _run_io(_resolve_target_sync, target)
        if resolved.get("valid"):
            ra, dec = float(resolved["ra_deg"]), float(resolved["dec_deg"])
    if ra is None or dec is None:
        ra = dec = None
        if not target and request.freq_min_ghz is None and request.freq_max_ghz is None \
                and not request.band.strip() and not request.ari_l:
            return AlmaSearchResponse(
                valid=False, error="Give a target name, a position, a band or a frequency range.")

    scratch = alma.cache_dir() / ".search"
    scratch.mkdir(parents=True, exist_ok=True)
    scratch_file = scratch / f"{uuid.uuid4().hex}.csv"
    try:
        result = await _run_io(lambda: alma.search(
            request.service_url, ra=ra, dec=dec, radius_deg=request.radius_deg, target=target,
            band=request.band, freq_min_ghz=request.freq_min_ghz,
            freq_max_ghz=request.freq_max_ghz, kinds=tuple(request.kinds), ari_l=request.ari_l,
            public_only=request.public_only, max_rows=request.max_rows,
            output_path=str(scratch_file)))
    except alma.AlmaError as exc:
        return AlmaSearchResponse(valid=False, error=str(exc))
    except Exception:  # noqa: BLE001 — reported, with the detail in the log
        logger.exception("[alma] search failed")
        return AlmaSearchResponse(
            valid=False, error="The search could not be completed. See the backend log.")
    finally:
        scratch_file.unlink(missing_ok=True)
    return AlmaSearchResponse(
        valid=True, resolved_name=str(resolved.get("resolved_name", "")),
        resolved_ra=ra if resolved.get("valid") else None,
        resolved_dec=dec if resolved.get("valid") else None,
        url=result["url"], query=result["query"],
        observations=[AlmaObservation(**o) for o in result["observations"]],
        total_rows=result["total_rows"], hit_row_limit=result["hit_row_limit"])


class AlmaProductsRequest(BaseModel):
    datalink_url: str


class AlmaProduct(BaseModel):
    name: str
    url: str
    kind: str                       # "image" | "cube"
    #: The source field in the file name: the science target, or a calibrator.
    field: str = ""
    role: str = ""                  # "primary-beam corrected", "mask", ...
    container: str = ""             # "fits" | "fits.gz" | "fits.tgz"
    spw: str = ""
    frequency_ghz: float | None = None
    #: The archive's size for the file (the .tgz, for an ARI-L product); None
    #: when it does not say.
    size_bytes: int | None = None
    #: A SODA cutout service for this file, when the archive offers one.
    soda_url: str = ""
    content_type: str = ""


class AlmaProductsResponse(BaseModel):
    valid: bool
    error: str = ""
    products: list[AlmaProduct] = Field(default_factory=list)
    #: Files in the observation that are not images or cubes (README, tars, weblog).
    other: int = 0
    #: Free bytes on the disk the products are fetched to (this backend's).
    free_bytes: int = 0
    #: Whether a preview can be made for products of this size.
    preview_max_bytes: int = alma.PREVIEW_MAX_BYTES


@router.post("/v1/alma/products", response_model=AlmaProductsResponse, tags=["alma"])
async def alma_products(request: AlmaProductsRequest, _: None = _auth) -> AlmaProductsResponse:
    """The image and cube files of one observation: kind, size, cutout service."""
    try:
        listed = await _run_io(alma.list_products, request.datalink_url)
    except alma.AlmaError as exc:
        return AlmaProductsResponse(valid=False, error=str(exc))
    except Exception:  # noqa: BLE001
        logger.exception("[alma] product list failed")
        return AlmaProductsResponse(
            valid=False, error="The product list could not be read. See the backend log.")
    return AlmaProductsResponse(
        valid=True, products=[AlmaProduct(**p) for p in listed["products"]],
        other=listed["other"], free_bytes=alma.free_bytes())


class AlmaCutoutRequest(BaseModel):
    ra: float
    dec: float
    radius_deg: float = Field(gt=0.0)
    #: A wavelength interval in metres (SODA BAND), for a cube.
    band_min_m: float | None = None
    band_max_m: float | None = None

    def to_cutout(self) -> alma.Cutout:
        band = None
        if self.band_min_m is not None and self.band_max_m is not None:
            band = (min(self.band_min_m, self.band_max_m), max(self.band_min_m, self.band_max_m))
        return alma.Cutout(self.ra, self.dec, self.radius_deg, band)


class AlmaFetchRequest(BaseModel):
    url: str
    name: str = ""
    #: The product's SODA service (from the product list); needed for a cutout.
    soda_url: str = ""
    #: The archive's size for the product, to refuse what the disk cannot hold.
    size_bytes: int | None = None
    cutout: AlmaCutoutRequest | None = None


class AlmaFetchResponse(BaseModel):
    valid: bool
    error: str = ""
    #: Where the product is, on this backend: open it as any dataset.
    path: str = ""
    name: str = ""
    bytes: int = 0
    #: Answered from the cache: nothing was downloaded.
    cached: bool = False
    #: The archive cut it (SODA); false for a whole file.
    cutout: bool = False
    seconds: float = 0.0
    #: Bytes that came from the archive (0 when cached).
    source_bytes: int = 0


@router.post("/v1/tasks/alma_fetch", response_model=TaskCreateResponse, tags=["tasks"])
async def create_alma_fetch_task(
    request: AlmaFetchRequest,
    token: str = _auth,
    session: Session = Depends(get_session),
) -> TaskCreateResponse:
    """Fetch one product to this backend, as a task.

    With ``cutout`` and the product's ``soda_url`` the archive cuts it and only
    the cutout is downloaded; without a cutout the whole file is fetched, a
    ``.fits.tgz`` unpacked while it streams. ``progress`` is the fraction of the
    archive's bytes read, and cancelling (``DELETE /v1/tasks/{id}``) stops the
    download within one chunk and removes the partial file. The result is an
    :class:`AlmaFetchResponse`; a refusal (no cutout service, not enough disk,
    the archive's own error) is its ``error`` with ``valid: false``.
    """
    from .particle_profiles import _task  # noqa: PLC0415

    if not await acquire_task_slot(session):
        raise task_slot_busy_error()
    cutout = request.cutout.to_cutout() if request.cutout else None

    def compute(progress, stop) -> AlmaFetchResponse:
        try:
            made = alma.fetch_product(
                request.url, name=request.name, soda_url=request.soda_url, cutout=cutout,
                size_hint=request.size_bytes, progress=progress, stop=stop.is_set)
        except alma.AlmaError as exc:
            return AlmaFetchResponse(valid=False, error=str(exc))
        return AlmaFetchResponse(valid=True, name=Path(made["path"]).name, **made)

    return _task(session, token, "alma_fetch", compute,
                 lambda error: AlmaFetchResponse(valid=False, error=error))


class AlmaPreviewRequest(BaseModel):
    url: str
    name: str = ""
    size_bytes: int | None = None


@router.post("/v1/alma/preview", tags=["alma"],
             responses={200: {"content": {"image/png": {}}}})
async def alma_preview(request: AlmaPreviewRequest, _: None = _auth) -> Response:
    """A grey-scale PNG quick-look of an image product.

    The archive offers no thumbnail, so the product itself is fetched (into the
    cache, where opening it later finds it) and drawn. Only products up to
    ``preview_max_bytes`` are fetched for this: a cube is not, its size is
    shown instead. 413 for a product that is too large, 422 for one that cannot
    be drawn, 502 for an archive that did not answer.
    """
    if alma.classify_product(request.name or request.url).get("kind") == "cube":
        raise HTTPException(413, "A cube is not fetched for a preview.")
    if request.size_bytes is not None and request.size_bytes > alma.PREVIEW_MAX_BYTES:
        raise HTTPException(413, "The product is too large to fetch for a preview.")

    def work() -> bytes:
        made = alma.fetch_product(request.url, name=request.name, size_hint=request.size_bytes,
                                  max_bytes=alma.PREVIEW_MAX_BYTES)
        target = Path(made["path"])
        cached = target.parent / ".preview.png"
        if cached.is_file():
            return cached.read_bytes()
        picture = alma.render_preview(str(target))
        cached.write_bytes(picture)
        return picture

    try:
        png = await _run_io(work)
    except alma.AlmaTooLarge as exc:
        raise HTTPException(413, str(exc)) from exc
    except alma.AlmaError as exc:
        raise HTTPException(422, str(exc)) from exc
    except Exception as exc:  # noqa: BLE001
        logger.warning("[alma] preview failed for %s: %s", request.url, exc)
        raise HTTPException(502, "The preview could not be made.") from exc
    return Response(png, media_type="image/png")
