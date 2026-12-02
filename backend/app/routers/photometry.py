"""Photometry endpoints — aperture photometry and 2-D Gaussian source fitting.

Restored after a router refactor dropped these routes while the desktop client
(BackendClient::requestAperturePhotometry / requestGaussFit) kept POSTing to
them. The compute (``worker_aperture_photometry`` / ``worker_gauss_fit_2d``)
was never removed.
"""
import asyncio
import logging
from typing import Any

from fastapi import APIRouter, Depends, HTTPException
from pydantic import BaseModel

from ..auth import verify_token
from ..compute._common import _b64f32
from ..dependencies import _require_dataset
from ..sessions import Session, get_session

router = APIRouter(tags=["photometry"])
logger = logging.getLogger("visivo.backend")
_auth = Depends(verify_token)


class AperturePhotometryRequest(BaseModel):
    ra_deg: float
    dec_deg: float
    aperture_arcsec: float
    annulus_inner_arcsec: float = 0.0
    annulus_outer_arcsec: float = 0.0
    channel: int | None = None


class GaussFitRequest(BaseModel):
    ra_deg: float
    dec_deg: float
    box_arcsec: float
    channel: int | None = None


class ImageFitRequest(BaseModel):
    """Gaussian components fitted to a region of an image (issue #493)."""
    channel: int | None = None
    #: Canonical image-frame region (0-based pixels); none = the whole image
    #: when it is small enough.
    region: dict[str, Any] | None = None
    #: Starting guesses: x, y (pixels) and optionally peak, major_fwhm_arcsec,
    #: minor_fwhm_arcsec, pa_deg (East of North), each with a ``fix_*`` flag
    #: (fix_x, fix_y, fix_peak, fix_major, fix_minor, fix_pa).
    components: list[dict[str, Any]] | None = None
    #: Without components: how many of the brightest peaks to start from.
    auto_components: int = 0
    #: ``none`` | ``constant`` | ``plane``, or an object ``{kind, c0, cx, cy,
    #: fixed}`` to start from (a refit passes the previous one back).
    background: str | dict[str, Any] | None = None
    #: ``empirical`` measures the errors on the image's own noise;
    #: ``covariance`` takes the fit's, which assumes independent pixels.
    error_method: str = "empirical"
    #: The viewer's pixel of the file's pixel (0, 0): a map cropped out of a
    #: cube is fitted in the cube's pixels.
    pixel_origin: list[int] = [0, 0]


@router.post("/v1/photometry/aperture/{dataset_id}", tags=["photometry"])
async def aperture_photometry(
    dataset_id: str,
    request: AperturePhotometryRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
):
    """Circular-aperture flux with an optional annulus background subtraction.

    Returns ``{valid, flux_jy, flux_err_jy, flux, flux_err, flux_unit,
    beam_area_pix, background_per_pix, background_rms_per_pix, bunit,
    n_pix_aperture, channel, resolved_channel, stokes, pix_x, pix_y,
    pixel_scale_arcsec}``. ``ra_deg``/``dec_deg`` are ICRS and are converted to
    the image's frame. On a cube the requested spectral channel is measured,
    and on a Stokes axis its Stokes I (a single labelled Q/U/V plane is
    measured as that plane; a multi-plane axis without I is refused, 422);
    ``resolved_channel``/``stokes`` say which plane that was. ``flux_jy`` is
    the beam-corrected physical flux (Jy) and is ``null`` unless the data are
    Jy/beam with a known beam; ``flux`` is always the raw summed brightness in
    ``flux_unit``. Requires ``photutils`` (→503) and celestial WCS (→422).
    """
    from ..compute import worker_aperture_photometry  # noqa: PLC0415

    entry = _require_dataset(session, dataset_id)
    try:
        result = await asyncio.to_thread(
            worker_aperture_photometry, entry["path"], request.channel,
            request.ra_deg, request.dec_deg, request.aperture_arcsec,
            request.annulus_inner_arcsec, request.annulus_outer_arcsec)
    except ImportError as exc:
        raise HTTPException(503, str(exc)) from exc
    except ValueError as exc:
        raise HTTPException(422, str(exc)) from exc
    except Exception as exc:  # noqa: BLE001
        logger.warning("[aperture] failed dataset_id=%s error=%s", dataset_id, exc)
        raise HTTPException(500, str(exc)) from exc
    return {"valid": True, "error": "", **result}


@router.post("/v1/photometry/gaussfit/{dataset_id}", tags=["photometry"])
async def gauss_fit(
    dataset_id: str,
    request: GaussFitRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
):
    """Fit a 2-D elliptical Gaussian to a source in a box around (ra, dec).

    Returns peak/integrated flux, fitted + deconvolved FWHM, PA, fit RMS, the
    centre pixel and the plane measured (``resolved_channel``, ``stokes``).
    Position and plane are chosen as for the aperture route. Bad WCS / axes /
    too-small box → 422; a failed fit → 500.
    """
    from ..compute import worker_gauss_fit_2d  # noqa: PLC0415

    entry = _require_dataset(session, dataset_id)
    try:
        result = await asyncio.to_thread(
            worker_gauss_fit_2d, entry["path"], request.channel,
            request.ra_deg, request.dec_deg, request.box_arcsec)
    except ValueError as exc:
        raise HTTPException(422, str(exc)) from exc
    except Exception as exc:  # noqa: BLE001
        logger.warning("[gaussfit] failed dataset_id=%s error=%s", dataset_id, exc)
        raise HTTPException(500, str(exc)) from exc
    return {"valid": True, "error": "", **result}


@router.post("/v1/photometry/image_fit/{dataset_id}", tags=["photometry"])
async def image_fit(
    dataset_id: str,
    request: ImageFitRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
):
    """Fit several elliptical Gaussians, with an optional constant or planar
    background, to a region of an image (or one plane of a cube).

    Each component comes back with its peak, integrated flux (Jy when the data
    are Jy/beam with a known beam), centre in pixels and world coordinates,
    major/minor FWHM and position angle East of North, the sizes deconvolved
    from the beam when it is known (with an upper limit; 0 for an unresolved
    component), all with 1-sigma errors, and the ellipse to draw it with. A
    refit sends these back as ``components`` and ``background``. ``model`` and
    ``residual`` are float32 maps (base64) of the region's bounding box,
    ``window`` its corner and size. Bad region / components / plane -> 422.
    """
    from ..compute import worker_image_fit  # noqa: PLC0415

    entry = _require_dataset(session, dataset_id)
    if len(request.pixel_origin) != 2:
        raise HTTPException(422, "pixel_origin needs two integers.")
    try:
        result = await asyncio.to_thread(
            worker_image_fit, entry["path"], request.channel, request.region,
            request.components, request.auto_components, request.background,
            request.error_method, (request.pixel_origin[0], request.pixel_origin[1]))
    except ValueError as exc:
        raise HTTPException(422, str(exc)) from exc
    except Exception as exc:  # noqa: BLE001
        logger.warning("[image_fit] failed dataset_id=%s error=%s", dataset_id, exc)
        raise HTTPException(500, str(exc)) from exc
    model = result.pop("model")
    residual = result.pop("residual")
    return {"valid": True, "error": "", **result,
            "model_base64": _b64f32(model), "residual_base64": _b64f32(residual)}
