from __future__ import annotations

import base64
import concurrent.futures as _cf  # noqa: F401
import logging  # noqa: F401
import os as _os  # noqa: F401
import shutil  # noqa: F401
import subprocess  # noqa: F401
import warnings  # noqa: F401
import zlib  # noqa: F401
from pathlib import Path  # noqa: F401
from typing import Any  # noqa: F401

import numpy as np

from ..catalogue_hosts import UnusableReply, query_with_mirrors, simbad_add_fields, simbad_client, simbad_release, vizier_client
from ..fits_dataset import ScientificFitsDataset  # noqa: F401
from ._common import (  # noqa: F401
    logger,
    _qt_zlib_compress,
    _b64f32,
    _b64i32,
    _b64f32_compressed,
    _b64i32_compressed,
    _finite_range,
    _integrated_spacing,
)


def _region_mask(region: dict[str, Any], shape: tuple[int, int]) -> np.ndarray:
    """Build a boolean mask (ny, nx) for a canonical *image-frame* region.

    Pixel coordinates are 0-based (numpy convention). Sizes/radii are in pixels.
    ``angle_deg`` rotates ellipse/box counter-clockwise. The geometry is
    ``app.region_stats.Region``'s, the one the statistics use.
    """
    from ..region_stats import Region  # noqa: PLC0415

    ny, nx = shape
    yy, xx = np.mgrid[0:ny, 0:nx]
    return Region(region).mask(xx, yy)


def worker_region_stats(
    path: str,
    region: dict[str, Any],
    channel: int | None = None,
) -> dict[str, Any]:
    """Pixel statistics inside a 2-D region (image-frame, 0-based pixels), on the
    file at full resolution, read in blocks (``app.region_stats``, issue #95).

    Returns counts and mean/sum/min/max/median/mad_sigma over the finite
    pixels in the region, the standard deviation (``stddev``; ``rms`` is the
    same number under its older name) and the unweighted RMS √⟨x²⟩
    (``rms_unweighted``), the ``peak_pixel`` (0-based ``[x, y]`` of the first
    maximum), plus ``flux_jy`` when the data is Jy/beam and a beam is defined
    (integrated intensity = sum / beam-area-in-pixels).
    """
    from ..brick_pyramid import source_shape  # noqa: PLC0415
    from ..region_stats import Region, region_statistics  # noqa: PLC0415

    if region.get("frame", "image") != "image":
        raise ValueError(
            "Region must be in image (pixel) frame; convert with to_frame='image' first.")
    dataset = ScientificFitsDataset(path)
    nz = source_shape(path, dataset.hdu_index)[0]
    ch = 0 if channel is None else max(0, min(int(channel), nz - 1))
    stats = region_statistics(path, Region(region), dataset.hdu_index, ch)
    if stats["total_count"] == 0:
        raise ValueError("No pixels inside the region.")
    if stats["valid_count"] == 0:
        # All blank: an answer, with nothing to average.
        return {"shape": region["shape"], "total_count": stats["total_count"], "valid_count": 0,
                "blanked_count": stats["blank_count"], "min": None, "max": None, "mean": None,
                "rms": None, "stddev": None, "rms_unweighted": None, "peak_pixel": None,
                "sum": 0.0, "median": None, "mad_sigma": None,
                "bunit": dataset.intensity_unit, "flux_jy": None, "channel": ch}

    result: dict[str, Any] = {
        "shape": region["shape"],
        "total_count": stats["total_count"],
        "valid_count": stats["valid_count"],
        "blanked_count": stats["blank_count"],
        "min": stats["min"],
        "max": stats["max"],
        "mean": stats["mean"],
        "rms": stats["stddev"],
        "stddev": stats["stddev"],
        "rms_unweighted": stats["rms_unweighted"],
        "peak_pixel": stats["peak_pixel"],
        "sum": stats["sum"],
        "median": stats["median"],
        "mad_sigma": stats["mad_sigma"],
        "bunit": dataset.intensity_unit,
        "flux_jy": None,
        "channel": ch,
    }

    # Integrated flux for Jy/beam data when the beam is known. Uses the EXACT
    # pixel solid angle (correct for non-square/skewed pixels), via the shared
    # beam_area_pixels helper. The beam is the SELECTED channel's: a CASA
    # multi-beam cube carries one beam per plane in a BEAMS table, and the
    # primary-header beam (when present at all) is only a representative one, so
    # using it would scale the flux by the ratio of the two beam areas.
    beam_area_px = _beam_area_pixels(dataset, ch)
    if beam_area_px:
        result["flux_jy"] = float(stats["sum"] / beam_area_px)
        result["beam_area_pix"] = float(beam_area_px)
    return result


def _beam_area_pixels(dataset, ch: int) -> float | None:
    """The selected channel's beam area in pixels for a Jy/beam image with a
    beam, else None."""
    from ._common import beam_area_pixels, is_per_beam_bunit  # noqa: PLC0415

    beam = dataset.beam_for_channel(ch)
    bmaj, bmin = beam.major, beam.minor
    if is_per_beam_bunit(dataset.bunit) and bmaj and bmin:
        area = beam_area_pixels(bmaj, bmin, dataset.spatial_pixel_scale_arcsec(),
                                dataset.spatial_pixel_area_arcsec2())
        if area and area > 0:
            return float(area)
    return None


def worker_image_noise(
    path: str,
    regions: list[dict[str, Any]] | None = None,
    channel: int | None = None,
    clip_sigma: float = 3.0,
) -> dict[str, Any]:
    """The noise of an image (or of one channel of a cube) over its source-free
    pixels, in one action (``app.image_noise``, issue #503): the average over
    the background ``regions`` (image-frame, 0-based pixels) when there are any,
    else sigma-clipped over the whole plane. For a Jy/beam image the noise is
    also given per pixel: Jy/beam divided by the beam area in pixels."""
    from ..brick_pyramid import source_shape  # noqa: PLC0415
    from ..image_noise import auto_noise, region_noise  # noqa: PLC0415

    for r in regions or ():
        if r.get("frame", "image") != "image":
            raise ValueError(
                "Regions must be in image (pixel) frame; convert with to_frame='image' first.")
    dataset = ScientificFitsDataset(path)
    nz = source_shape(path, dataset.hdu_index)[0]
    ch = 0 if channel is None else max(0, min(int(channel), nz - 1))
    if regions:
        result = region_noise(path, regions, dataset.hdu_index, ch)
    else:
        result = auto_noise(path, dataset.hdu_index, ch, clip_sigma)
    if not result.get("valid_count"):
        raise ValueError("The image holds no valid pixel to measure.")
    result.update({"bunit": dataset.intensity_unit, "channel": ch,
                   "beam_area_pix": None, "rms_per_pixel": None, "mad_sigma_per_pixel": None})
    area = _beam_area_pixels(dataset, ch)
    if area:
        result["beam_area_pix"] = area
        result["rms_per_pixel"] = result["rms"] / area
        result["mad_sigma_per_pixel"] = result["mad_sigma"] / area
    return result


def worker_cube_stats(path: str, exact: bool = False) -> dict[str, Any]:
    """Whole-cube pixel statistics in bounded memory (``app.cube_stats``).

    An exact pass, read slab by slab with positional reads, for a cube below
    the full-resolution threshold or when ``exact``; above it (a cube the
    desktop opens as a preview) the extremes and mean of its ready brick
    pyramid with a sample for the rest, or a sample alone, never a pass over
    the whole file. ``source`` says which (``exact``, ``pyramid``,
    ``sampled``) and ``exact_fields`` which numbers are exact.
    """
    from ..cube_stats import cube_statistics  # noqa: PLC0415

    return cube_statistics(path, exact=exact)


# ── A-03: WCS reprojection ────────────────────────────────────────────────────


# Source keys that describe what the pixel values ARE (unit, quantity, beam) and
# where they came from. Reprojection resamples the pixel grid but keeps the
# surface-brightness unit and the beam (BMAJ/BMIN are angles in degrees, BPA is
# measured from north: none of them depends on the projection), so without them
# a Jy/beam image would come out with no unit and no beam, and flux, beam-area
# and SoFiA-style tools downstream would silently refuse or guess.
_REPROJECT_CARRIED_KEYS: tuple[str, ...] = (
    "BUNIT", "BTYPE", "BMAJ", "BMIN", "BPA",
    "OBJECT", "TELESCOP", "INSTRUME", "OBSERVER", "ORIGIN",
)


def _carry_flux_keys(out_header, src_header, beam) -> None:
    """Copy the source's unit/beam/provenance keys onto a reprojected header.

    Only keys the target header does not already define are written, so the
    target WCS (and anything the caller set explicitly) always wins; source WCS
    keywords are never copied. ``beam`` is the beam of the plane that was
    reprojected (the per-channel one when the cube has a BEAMS table, else the
    primary-header one), so the output carries the beam its pixels were
    actually observed with; the BEAMS table itself is not copied, since the
    output has a single plane.
    """
    beam_keys = ("BMAJ", "BMIN", "BPA")
    values: dict[str, Any] = {}
    for key in _REPROJECT_CARRIED_KEYS:
        if key in src_header and key not in beam_keys:
            values[key] = src_header[key]
    # The beam is one object: if the target names any part of it, the target
    # owns the whole beam (mixing its BMAJ with the source's BMIN would invent a
    # beam nobody observed with).
    target_has_beam = any(k in out_header for k in beam_keys)
    if not target_has_beam and beam is not None and beam.major and beam.minor:
        values["BMAJ"] = float(beam.major)
        values["BMIN"] = float(beam.minor)
        values["BPA"] = float(beam.pa) if beam.pa is not None else 0.0
    for key, value in values.items():
        if key in out_header:
            continue
        try:
            out_header[key] = value
        except Exception:  # noqa: BLE001 - an odd card must not fail the reprojection
            pass


def _celestial_plane_index(header, ndim: int) -> tuple:
    """NumPy index selecting the first sky plane of an ``ndim`` array.

    The two celestial axes (from the header's WCS) are kept whole and every
    other axis is fixed at 0. Without a celestial pair, the last two NumPy axes
    (FITS axes 1 and 2) are taken as the plane, the FITS convention.
    """
    from astropy.wcs import WCS as _WCS  # noqa: PLC0415

    keep: set[int] = set()
    try:
        w = _WCS(header, relax=True, naxis=ndim)
        lng, lat = int(w.wcs.lng), int(w.wcs.lat)
        if lng >= 0 and lat >= 0:
            # FITS axis k (0-based) is NumPy axis ndim - 1 - k.
            keep = {ndim - 1 - lng, ndim - 1 - lat}
    except Exception:  # noqa: BLE001 - an unreadable WCS falls back to FITS order
        keep = set()
    if len(keep) != 2:
        keep = {ndim - 2, ndim - 1}
    return tuple(slice(None) if ax in keep else 0 for ax in range(ndim))


def reference_celestial_grid(path: str) -> tuple[dict[str, Any], list[int]]:
    """The sky grid of a cube or image, as a 2-D target for :func:`worker_reproject`.

    Returns ``(header, shape)``: the dataset's celestial WCS as a clean 2-D
    header (a cube's spectral and Stokes axes are dropped, so the output file
    does not claim axes it has no data on) and the array shape ``(ny, nx)`` of
    its sky plane. A map reprojected onto it has the cube's pixel (x, y) at its
    own pixel (x, y), which is what lets a viewer lay it over a moment map and
    draw regions on it as on one.

    The WCS is built from the dataset's ``sanitized_header``, the one every
    other reader of this cube uses: a header such as WALLABY's, with
    ``CUNIT1 = 'DEGREE'``, opens as a cube because of that repair, and WCSLIB
    refuses it as written when ``naxis`` is given.

    Raises ``ValueError`` when the dataset has no celestial WCS.
    """
    from astropy.wcs import WCS as _WCS  # noqa: PLC0415

    dataset = ScientificFitsDataset(path)
    header = dataset.header
    ndim = int(header.get("NAXIS", 0))
    if ndim < 2:
        raise ValueError("The reference dataset has no sky plane.")
    wcs = _WCS(dataset.sanitized_header, relax=True, naxis=ndim)
    if not wcs.has_celestial:
        raise ValueError("The reference dataset has no celestial WCS to reproject onto.")
    # FITS axes of the sky pair, in header order: the earlier one is the
    # array's last (x) axis, and the astropy celestial WCS keeps that order.
    first, second = sorted((int(wcs.wcs.lng), int(wcs.wcs.lat)))
    nx = int(header[f"NAXIS{first + 1}"])
    ny = int(header[f"NAXIS{second + 1}"])
    target = {str(k): v for k, v in dict(wcs.celestial.to_header(relax=True)).items()}
    return target, [ny, nx]


# A target pixel is kept when at least this share of its interpolation weight
# comes from valid source pixels: the border of the valid area then stays where
# it is (half the weight is valid on the line between a valid and a blank pixel)
# instead of being eaten, or grown, by the width of the kernel.
_REPROJECT_MIN_VALID_WEIGHT = 0.5


def _reproject_blank_aware(reproject_fn, image, src_wcs, target_wcs, shape_out, **kwargs):
    """Reproject ``image`` without letting its blank pixels spread.

    ``reproject_interp`` and ``reproject_exact`` both give NaN to every target
    pixel whose kernel touches a blank (NaN or infinite) source pixel, so a
    masked map lost every pixel next to its mask and, for a source finer than the
    target, every coarse pixel that held a single blank one: half of a masked
    map's valid pixels in the field that raised this. Instead the blank pixels
    carry no weight: the image (blanks as 0) and its validity mask (1 valid, 0
    blank) are reprojected with the same kernel, and the result is their ratio,
    that is the mean of the VALID source pixels the kernel covers. Pixels with
    less than ``_REPROJECT_MIN_VALID_WEIGHT`` of valid weight stay blank.

    The ratio is a mean of valid pixels only for a kernel with no negative
    weights: biquadratic and bicubic interpolation (orders above 1) have some,
    and the interpolated validity mask then rings, so a source with blanks is
    resampled bilinearly instead. ``reproject_exact`` is non-negative.

    Returns ``(array, blank_fraction, kernel_changed)``; ``blank_fraction`` is
    the share of the source pixels that were blank, ``kernel_changed`` whether
    the requested interpolation order was replaced by bilinear. A source with no
    blanks goes through the plain reprojection, so its result is what it always was.
    """
    valid = np.isfinite(image)
    blank_fraction = float(1.0 - valid.mean()) if valid.size else 0.0
    if valid.all():
        result, _ = reproject_fn((image, src_wcs), target_wcs, shape_out=shape_out, **kwargs)
        return result, 0.0, False
    kernel_changed = int(kwargs.get("order", 0) or 0) > 1
    if kernel_changed:
        kwargs = {**kwargs, "order": 1}
    weighted, _ = reproject_fn(
        (np.where(valid, image, 0.0).astype(np.float32), src_wcs), target_wcs,
        shape_out=shape_out, **kwargs)
    weight, _ = reproject_fn(
        (valid.astype(np.float32), src_wcs), target_wcs, shape_out=shape_out, **kwargs)
    with np.errstate(invalid="ignore", divide="ignore"):
        result = np.where(weight >= _REPROJECT_MIN_VALID_WEIGHT, weighted / weight, np.nan)
    return result, blank_fraction, kernel_changed


def blank_pixel_note(blank_fraction: float, kernel_changed: bool = False) -> str:
    """What the reprojection did with the source's blank pixels, in words."""
    if not blank_fraction > 0.0:
        return "The source has no blank pixels."
    note = (
        f"{blank_fraction * 100:.1f}% of the source pixels are blank: they carry no weight "
        f"(each output pixel is the mean of the valid pixels it covers), and an output pixel "
        f"stays blank when less than {int(_REPROJECT_MIN_VALID_WEIGHT * 100)}% of its weight "
        "is valid."
    )
    if kernel_changed:
        note += " The map is resampled bilinearly, as the requested kernel has negative weights."
    return note


def worker_reproject(
    path: str,
    output_path: str,
    target_header_dict: dict[str, Any],
    target_shape: list[int],
    order: int,
) -> dict[str, Any]:
    """Reproject a 2-D FITS image to a new WCS using the ``reproject`` package.

    ``order`` = 1 → bilinear interpolation (reproject_interp)
    ``order`` = 3 → exact flux-conserving reproject (reproject_exact)

    Blank (NaN) source pixels carry no weight and do not spread to their
    neighbours (:func:`_reproject_blank_aware`); the result says what share of
    the source was blank (``blank_fraction``, ``blank_note``).

    The reprojected array is written to ``output_path`` as a new FITS file and
    registered back in the session registry by the caller.
    """
    try:
        from reproject import reproject_interp, reproject_exact  # noqa: PLC0415
    except ImportError as exc:
        raise ImportError(
            "reproject is required for WCS reprojection. "
            "Install with: pip install reproject"
        ) from exc

    from astropy.io import fits as _fits  # noqa: PLC0415
    from astropy.wcs import WCS as _WCS   # noqa: PLC0415

    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        # Always ONE 2-D plane: the first channel (first Stokes plane of a 4-D
        # cube). reproject would otherwise treat leading axes as a stack of
        # images, and the single beam written below would then be wrong for
        # every plane but the first. Index 0 is taken on the non-celestial axes
        # only (never squeezed), so a single-row or single-column image keeps
        # its two spatial axes and a cube whose spectral axis is not the
        # slowest one (FREQ as FITS axis 1) still yields its sky plane. The
        # celestial axes keep their header order, which is the order of the
        # `.celestial` WCS handed to reproject below.
        image = raw[_celestial_plane_index(dataset.sanitized_header, raw.ndim)]
        if image.ndim != 2:
            raise ValueError(f"Reprojection needs a 2-D plane, got shape {image.shape}.")
        image = np.array(image, dtype=np.float32)
        # How many sky planes the file holds; only the first is reprojected, and
        # the caller is told so (a cube is not a map).
        source_planes = int(raw.size // image.size) if image.size else 1
        src_header = dataset.header.copy()
        # What the source's WCS is built from: the repaired header (a unit
        # spelled 'DEGREE' would fail as written), while ``src_header`` stays the
        # file's own for the unit/beam keys carried to the output.
        src_wcs_header = dataset.sanitized_header.copy()
    finally:
        hdul.close()

    target_header = _fits.Header()
    for k, v in target_header_dict.items():
        try:
            target_header[k] = v
        except Exception:
            pass
    target_wcs = _WCS(target_header, relax=True)
    target_shape_tuple = (int(target_shape[0]), int(target_shape[1]))

    src_celestial = _WCS(src_wcs_header, relax=True).celestial
    if order == 3:
        result_arr, blank_fraction, kernel_changed = _reproject_blank_aware(
            reproject_exact, image, src_celestial, target_wcs.celestial, target_shape_tuple)
    else:
        result_arr, blank_fraction, kernel_changed = _reproject_blank_aware(
            reproject_interp, image, src_celestial, target_wcs.celestial, target_shape_tuple,
            order=order)
    blank_note = blank_pixel_note(blank_fraction, kernel_changed)
    logger.info("[reproject] %s order=%s source_planes=%s: %s",
                _os.path.basename(path), order, source_planes, blank_note)

    result_arr = result_arr.astype(np.float32)
    out_header = target_header.copy()
    out_header["NAXIS"] = 2
    out_header["NAXIS1"] = target_shape_tuple[1]
    out_header["NAXIS2"] = target_shape_tuple[0]
    # Channel 0 is the plane reprojected; a 2-D image's BEAMS table (if any)
    # also indexes its single plane as CHAN 0.
    _carry_flux_keys(out_header, src_header, dataset.beam_for_channel(0))
    out_hdu = _fits.PrimaryHDU(data=result_arr, header=out_header)
    out_hdu.writeto(output_path, overwrite=True)

    range_min, range_max = _finite_range(result_arr)
    finite_fraction = float(np.isfinite(result_arr).mean()) if result_arr.size else 0.0
    return {
        "width": int(target_shape_tuple[1]),
        "height": int(target_shape_tuple[0]),
        "scalar_type": "float32",
        "range_min": float(range_min),
        "range_max": float(range_max),
        # Share of the target grid the source covers: 0 means the two images
        # share no sky, which the caller words as such instead of showing blank.
        "finite_fraction": finite_fraction,
        "bunit": str(out_header.get("BUNIT", "")),
        "output_path": output_path,
        "order": order,
        # Blank source pixels do not spread (see _reproject_blank_aware).
        "blank_fraction": blank_fraction,
        "blank_note": blank_note,
        # 1 for an image; N > 1: the file is a cube and plane 0 was used.
        "source_planes": source_planes,
    }


# ── A-04: External catalogue cross-match ─────────────────────────────────────


# The position and name columns of each service's answer: the ones _sources_from_table reads
# and _attach_extra leaves out of the extra columns, one tuple of each so they cannot drift.
SIMBAD_COLUMNS = (("ra_d", "ra", "raj2000"), ("dec_d", "dec", "dej2000"), ("main_id",))
VIZIER_COLUMNS = (("raj2000", "_raj2000", "ra"), ("dej2000", "_dej2000", "de", "dec"),
                  ("_2mass", "2mass", "nvss", "first", "name"))


def _cell_text(value) -> str:
    """One table cell as the text the Catalogue table shows: masked or NaN is empty."""
    if value is None or (hasattr(value, "mask") and bool(np.any(getattr(value, "mask")))):
        return ""
    if isinstance(value, bytes):
        return value.decode("utf-8", "replace")
    try:
        if isinstance(value, (float, np.floating)):
            return "" if not np.isfinite(value) else f"{float(value):.8g}"
        return str(value)
    except Exception:  # noqa: BLE001 — a cell that cannot be written is left blank
        return ""


def _sources_from_table(table, centre_coord, ra_cands, dec_cands, name_cands, catalogue_id):
    """Extract source dicts from an astroquery result table robustly.

    Each source carries ``_row``, its row of ``table``, so that
    :func:`_attach_extra` can add the catalogue's other columns to the sources that
    are kept after the footprint crop and the sub-sample (not to every row the
    service returned).

    Column names drift between astroquery/astropy versions (e.g. SIMBAD went
    from ``RA``/``RA_d`` to lowercase ``ra``/``dec`` in degrees around 0.4.9).
    Resolve columns case-insensitively, accept both decimal-degree and
    sexagesimal string values, and skip any row that fails to parse instead of
    aborting the whole query.
    """
    from astropy.coordinates import SkyCoord  # noqa: PLC0415
    import astropy.units as _u                # noqa: PLC0415

    if table is None or len(table) == 0:
        return []

    colmap = {str(c).lower(): c for c in table.colnames}

    def _pick(cands):
        for cand in cands:
            hit = colmap.get(cand.lower())
            if hit is not None:
                return hit
        return None

    ra_col = _pick(ra_cands)
    dec_col = _pick(dec_cands)
    if ra_col is None or dec_col is None:
        raise ValueError(
            f"{catalogue_id} result missing RA/Dec columns (got {list(table.colnames)})."
        )
    name_col = _pick(name_cands)

    out: list[dict[str, Any]] = []
    for row_index, row in enumerate(table):
        try:
            ra_v, dec_v = row[ra_col], row[dec_col]
            try:
                ra_s, dec_s = float(ra_v), float(dec_v)
            except (TypeError, ValueError):
                # Sexagesimal strings (RA in hours, Dec in degrees).
                sc = SkyCoord(str(ra_v), str(dec_v), unit=(_u.hourangle, _u.deg))
                ra_s, dec_s = float(sc.ra.deg), float(sc.dec.deg)
            if not (np.isfinite(ra_s) and np.isfinite(dec_s)):
                continue
            sep = float(
                centre_coord.separation(SkyCoord(ra_s, dec_s, unit="deg")).arcsec
            )
            name = ""
            if name_col is not None:
                name_val = row[name_col]
                if name_val is not None and not (
                    hasattr(name_val, "mask") and bool(getattr(name_val, "mask"))
                ):
                    name = str(name_val)
            out.append({
                "ra_deg": ra_s,
                "dec_deg": dec_s,
                "name": name,
                "catalogue_id": catalogue_id,
                "separation_arcsec": sep,
                "_row": row_index,
            })
        except Exception:  # noqa: BLE001 — one bad row must not sink the query
            continue
    return out


def _attach_extra(sources, table, ra_cands, dec_cands, name_cands) -> list[str]:
    """Give each source its ``extra``: the text of every column of ``table`` other than the
    position and the name, in the order of the labels returned ("Jmag [mag]" when the
    column has a unit). Removes ``_row``. Only the rows of ``sources`` are written."""
    colmap = {str(c).lower(): c for c in table.colnames}
    name_col = next((colmap[c.lower()] for c in name_cands if c.lower() in colmap), None)
    position_names = {str(c).lower() for c in (*ra_cands, *dec_cands)}
    labels: list[str] = []
    columns = []
    for c in table.colnames:
        if str(c).lower() in position_names or c == name_col:
            continue
        col = table[c]
        # A multi-dimensional column has no cell that fits a table row.
        if getattr(col, "ndim", 1) > 1:
            continue
        unit = getattr(col, "unit", None)
        unit_text = str(unit).strip() if unit is not None else ""
        labels.append(f"{c} [{unit_text}]" if unit_text else str(c))
        columns.append(col)
    for src in sources:
        row = src.pop("_row", None)
        src["extra"] = [] if row is None else [_cell_text(col[row]) for col in columns]
    return labels


def simbad_extra_fields() -> tuple[str, ...]:
    """What SIMBAD is asked for besides the position: object type, spectral type, parallax,
    redshift and the V, B and K magnitudes. astroquery 0.4.8 renamed the magnitudes from
    ``flux(V)`` to the filter name ``V``; the old notation is deprecated there. A field this
    astroquery does not know is skipped by simbad_add_fields."""
    flux = ("flux(V)", "flux(B)", "flux(K)")
    try:
        import astroquery  # noqa: PLC0415
        import re  # noqa: PLC0415
        version = tuple(int(n) for n in re.findall(r"\d+", astroquery.__version__)[:3])
        if version >= (0, 4, 8):
            flux = ("V", "B", "K")
    except Exception:  # noqa: BLE001 — keep the notation the older versions know
        pass
    return ("otype", "sp_type", "plx_value", "rvz_redshift", *flux)


def worker_crossmatch(
    path: str,
    radius_arcsec: float,
    catalogue: str,
    max_sources: int = 500,
) -> dict[str, Any]:
    """Query an external astronomical catalogue using astroquery.

    Returns sources within the bounding box of the FITS image footprint,
    sorted by angular separation from the image centre.

    Supported catalogue identifiers:
      "simbad"  → astroquery.simbad.Simbad
      "2MASS"   → Vizier II/246 (2MASS PSC)
      "NVSS"    → Vizier VIII/65 (NVSS)
      "FIRST"   → Vizier VIII/92 (FIRST)
    """
    VIZIER_CATALOG_IDS = {
        "2MASS": "II/246",
        "NVSS":  "VIII/65",
        "FIRST": "VIII/92",
    }

    dataset = ScientificFitsDataset(path)
    if dataset.wcs is None:
        raise ValueError("WCS not available, cannot compute image footprint.")
    celestial = dataset.wcs.celestial
    if celestial is None:
        raise ValueError("No celestial WCS axes in this dataset.")

    from astropy.coordinates import SkyCoord  # noqa: PLC0415
    from app.regions import celestial_frame  # noqa: PLC0415

    # The catalogue services take and return ICRS, so the image's own frame
    # has to be crossed both ways. A Galactic image (Hi-GAL cutouts are
    # GLON-CAR/GLAT-CAR) gives (l, b) from its WCS; sending those as (RA, Dec)
    # queried an unrelated part of the sky, and the answers were then
    # projected as if they were (l, b) (issue #379). A WCS astropy cannot name
    # a frame for is taken to be ICRS, as photometry does.
    try:
        image_frame = celestial_frame(celestial)
    except ValueError:
        image_frame = None

    ny = int(dataset.header.get("NAXIS2", dataset.header.get("NAXIS1", 1)))
    nx = int(dataset.header.get("NAXIS1", 1))
    # wcs.lng / wcs.lat: a header may put latitude on the first axis.
    lng_axis, lat_axis = celestial.wcs.lng, celestial.wcs.lat
    centre_world = celestial.all_pix2world([[(nx - 1) / 2.0, (ny - 1) / 2.0]], 0)[0]
    centre_lon, centre_lat = centre_world[lng_axis], centre_world[lat_axis]
    if image_frame is None:
        ra_cen, dec_cen = float(centre_lon), float(centre_lat)
    else:
        centre_icrs = SkyCoord(centre_lon, centre_lat, unit="deg", frame=image_frame).icrs
        ra_cen, dec_cen = float(centre_icrs.ra.deg), float(centre_icrs.dec.deg)
    if not (np.isfinite(ra_cen) and np.isfinite(dec_cen)):
        raise ValueError("The image centre is off the WCS projection; cannot query a catalogue.")

    # Search radius = half-diagonal of image (degrees) + extra margin
    pixel_scale_deg = dataset.spatial_pixel_scale_arcsec() / 3600.0
    search_radius_deg = max(
        float(radius_arcsec) / 3600.0,
        0.5 * pixel_scale_deg * np.sqrt(nx ** 2 + ny ** 2),
    )

    cat_lower = catalogue.lower()
    sources: list[dict[str, Any]] = []
    answered_by = ""
    truncated = False
    # Labels of the catalogue's own columns, in the order each source's "extra" lists them.
    extra_fields: list[str] = []
    # The answer table and the names of its position and name columns, for _attach_extra.
    answer_table = None
    answer_cands: tuple = ((), (), ())

    # Upstream row cap: query far more rows than the final display cap so the
    # spread-preserving sub-sample below has the full footprint population to draw
    # from. Both SIMBAD and Vizier return rows sorted by distance from the centre,
    # so a tight upstream limit (e.g. max_sources+1) would itself bias the result
    # to the image centre and defeat the uniform sub-sampling. Bounded so ultra-dense
    # fields don't trigger an unbounded download.
    upstream_row_cap = min(max(20 * max_sources, 20000), 50000)

    if cat_lower == "simbad":
        try:
            import astroquery.simbad  # noqa: PLC0415, F401
        except ImportError as exc:
            raise ImportError(
                "astroquery is required for SIMBAD cross-matching. "
                "Install with: pip install astroquery"
            ) from exc
        import astropy.units as _u                # noqa: PLC0415

        def _ask_simbad(host: str):
            simbad = simbad_client(host, upstream_row_cap)
            try:
                # ra/dec (decimal degrees) are default outputs in recent astroquery;
                # older versions need them requested explicitly. A field the library
                # does not know is skipped; a host that does not answer is not
                # (issue #922), so the next host is tried.
                simbad_add_fields(simbad, ("ra", "dec", "ra(d)", "dec(d)", *simbad_extra_fields()))
                return simbad.query_region(
                    SkyCoord(ra_cen, dec_cen, unit="deg"),
                    radius=search_radius_deg * _u.deg,
                )
            finally:
                simbad_release(simbad)

        result_table, answered_by = query_with_mirrors("simbad", _ask_simbad)
        centre_coord = SkyCoord(ra_cen, dec_cen, unit="deg")
        sources = _sources_from_table(
            result_table,
            centre_coord,
            ra_cands=SIMBAD_COLUMNS[0],
            dec_cands=SIMBAD_COLUMNS[1],
            name_cands=SIMBAD_COLUMNS[2],
            catalogue_id="SIMBAD",
        )
        answer_table = result_table
        answer_cands = SIMBAD_COLUMNS
    else:
        # Vizier
        vizier_cat = VIZIER_CATALOG_IDS.get(catalogue.upper())
        if vizier_cat is None:
            raise ValueError(
                f"Unknown catalogue '{catalogue}'. "
                f"Supported: simbad, 2MASS, NVSS, FIRST."
            )
        try:
            import astroquery.vizier  # noqa: PLC0415, F401
        except ImportError as exc:
            raise ImportError(
                "astroquery is required for Vizier cross-matching. "
                "Install with: pip install astroquery"
            ) from exc
        import astropy.units as _u                # noqa: PLC0415

        def _ask_vizier(host: str):
            # cache=False: astroquery would keep a maintenance page answered with
            # 200 for a week and serve it again after the host is back.
            result = vizier_client(host, upstream_row_cap).query_region(
                SkyCoord(ra_cen, dec_cen, unit="deg"),
                radius=search_radius_deg * _u.deg,
                catalog=vizier_cat,
                cache=False,
            )
            # An empty answer is an empty TableList; None is a reply that was not a
            # VOTable (astroquery looks at its first bytes).
            if result is None:
                raise UnusableReply("an answer that is not a VOTable")
            return result

        result_list, answered_by = query_with_mirrors("vizier", _ask_vizier)
        if result_list and len(result_list) > 0:
            table = result_list[0]
            centre_coord = SkyCoord(ra_cen, dec_cen, unit="deg")
            sources = _sources_from_table(
                table,
                centre_coord,
                ra_cands=VIZIER_COLUMNS[0],
                dec_cands=VIZIER_COLUMNS[1],
                name_cands=VIZIER_COLUMNS[2],
                catalogue_id=catalogue.upper(),
            )
            answer_table = table
            answer_cands = VIZIER_COLUMNS

    # Crop to the *valid* image footprint. The cone query radius is the image
    # half-diagonal (the circle circumscribing the rectangular grid), so it returns
    # sources outside the rectangle AND sources in the blank/NaN border of a
    # non-rectangular footprint (e.g. a rounded radio mosaic). Project each source to
    # pixel coordinates with the image WCS, drop those outside the grid, then drop
    # those landing on a non-finite (unobserved) pixel so the overlay only shows
    # sources on real data. Done before sub-sampling so the retained max_sources all
    # land on the image.
    if sources:
        hdul = None
        try:
            # The sources are ICRS: into the image's own frame (Galactic,
            # FK5, ...) first, then through its projection.
            lon = np.array([s["ra_deg"] for s in sources], dtype=float)
            lat = np.array([s["dec_deg"] for s in sources], dtype=float)
            if image_frame is not None:
                native = SkyCoord(lon, lat, unit="deg", frame="icrs").transform_to(image_frame)
                native = native.represent_as("unitspherical")
                lon = np.asarray(native.lon.deg, dtype=float)
                lat = np.asarray(native.lat.deg, dtype=float)
            world = np.empty((len(sources), 2), dtype=float)
            world[:, lng_axis] = lon
            world[:, lat_axis] = lat
            pix = np.asarray(celestial.all_world2pix(world, 0), dtype=float)
            px, py = pix[:, 0], pix[:, 1]
            finite = np.isfinite(px) & np.isfinite(py)
            # Off-projection sources come back NaN: park them at -1 (outside).
            xi = np.round(np.where(finite, px, -1.0)).astype(int)
            yi = np.round(np.where(finite, py, -1.0)).astype(int)
            in_box = finite & (xi >= 0) & (xi <= nx - 1) & (yi >= 0) & (yi <= ny - 1)
            keep = in_box.copy()
            # Refine the bbox crop to the *valid* (finite) pixels. If reading the
            # image data fails, fall back to the bbox crop rather than dropping the
            # crop entirely.
            try:
                if in_box.any():
                    hdul, data = dataset.open_memmap()
                    img2d = ScientificFitsDataset.squeeze_to_3d(data)
                    while img2d.ndim > 2:
                        img2d = img2d[0]
                    vals = np.asarray(img2d[yi[in_box], xi[in_box]], dtype=float)
                    keep[in_box] = np.isfinite(vals)
            except Exception as exc:  # noqa: BLE001 — keep the bbox crop on data-read failure
                logger.warning("[crossmatch] valid-pixel refine skipped, using bbox: %s", exc)
                keep = in_box
            sources = [s for s, k in zip(sources, keep) if k]
        except Exception as exc:  # noqa: BLE001 — a projection failure must not sink the query
            logger.warning("[crossmatch] footprint crop skipped (projection failed): %s", exc)
        finally:
            if hdul is not None:
                hdul.close()

    # Sort by separation (nearest first, useful for the table / "closest match").
    sources.sort(key=lambda s: s["separation_arcsec"])
    if len(sources) > max_sources:
        # Do NOT keep only the nearest-to-centre sources: in a dense field that
        # collapses the overlay into a tiny central disk instead of covering the
        # image footprint. Uniformly sub-sample across the separation-sorted list
        # so the retained sources preserve the spatial (radial) distribution and
        # spread across the whole field. The nearest source is always kept.
        step = len(sources) / max_sources
        sources = [sources[int(i * step)] for i in range(max_sources)]
        truncated = True

    # The catalogue's other columns, for the sources that are left.
    if answer_table is not None and sources:
        try:
            extra_fields = _attach_extra(sources, answer_table, *answer_cands)
        except Exception as exc:  # noqa: BLE001 — the columns are a bonus; positions still go out
            logger.debug("[crossmatch] extra columns skipped: %s", exc, exc_info=True)
            extra_fields = []
            for src in sources:
                src["extra"] = []
    for src in sources:
        src.pop("_row", None)

    return {
        "n_sources": len(sources),
        "truncated": truncated,
        "centre_ra_deg": ra_cen,
        "centre_dec_deg": dec_cen,
        "search_radius_deg": search_radius_deg,
        # The host that answered (a mirror when CDS was down): shown, and logged,
        # so a result can be traced to its source.
        "catalogue_host": answered_by,
        # The catalogue's own columns (each source's "extra" lists their values in this order).
        "extra_fields": extra_fields,
        "sources": sources,
    }


# ── P-01: Stokes plane extraction ────────────────────────────────────────────
