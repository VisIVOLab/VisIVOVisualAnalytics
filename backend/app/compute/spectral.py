from __future__ import annotations

import base64
import concurrent.futures as _cf  # noqa: F401
import logging  # noqa: F401
import re
import textwrap
import os as _os  # noqa: F401
import shutil  # noqa: F401
import subprocess  # noqa: F401
import warnings
import zlib  # noqa: F401
from pathlib import Path  # noqa: F401
from typing import Any  # noqa: F401

import numpy as np

from ..display_units import spectral_unit_spelling
from ..fits_dataset import ScientificFitsDataset  # noqa: F401
from .abort import check_abort
from .imutils import cube_header, drop_surplus_axis_keywords
from ._common import (  # noqa: F401
    clamped_sqrt,
    logger,
    _qt_zlib_compress,
    _b64f32,
    _b64i32,
    _b64f32_compressed,
    _b64i32_compressed,
    _finite_range,
    _integrated_spacing,
    frequency_width_to_kms,
    covariance_propagate,
)


def effective_sample_factor(residuals: np.ndarray, max_lag: int = 5) -> float:
    """Variance inflation for noise correlated along the spectral axis.

    ``curve_fit`` assumes independent samples. When adjacent channels are
    correlated — Hanning smoothing, any spectral taper, or a cube resampled onto a
    finer grid than its true resolution — N points carry only about N/F
    independent ones, with ``F = 1 + 2·Σ_k ρ_k`` over the positive lags. The
    parameter covariance is then too small by that factor, and every error derived
    from it too small by √F.

    ρ_k is measured from the fit RESIDUALS, so no extra input is needed and a cube
    that is genuinely uncorrelated gets F = 1 and is unaffected. Validated by Monte
    Carlo (see tests/test_line_fit_correlated_noise.py): over smoothing kernels
    giving ρ₁ = 0 … 0.96, the uncorrected errors are optimistic by 1.0×, 1.7×,
    2.3× and 3.0×, while √F predicts 1.00, 1.64, 2.25 and 2.72 — and F recovered
    from residuals lands within ~7 % of the true value in √ terms, always on the
    conservative-to-slightly-under side.

    The sum stops at the first negligible or non-positive lag (ρ ≤ 0.02, or
    ``max_lag``) so estimator scatter is not accumulated as if it were signal.
    """
    r = np.asarray(residuals, dtype=np.float64)
    r = r - r.mean()
    denom = float(np.dot(r, r))
    if r.size < 8 or denom <= 0.0:
        return 1.0
    total = 1.0
    for lag in range(1, min(max_lag, r.size - 1) + 1):
        rho = float(np.dot(r[:-lag], r[lag:])) / denom
        if not np.isfinite(rho) or rho <= 0.02:
            break
        total += 2.0 * rho
    return max(total, 1.0)


def _gaussian(x: np.ndarray, amplitude: float, mean: float, sigma: float) -> np.ndarray:
    """1-D Gaussian for scipy curve_fit."""
    return amplitude * np.exp(-0.5 * ((x - mean) / sigma) ** 2)


# The gate and the bounds of the line-width map (issue #998). The rule was
# measured on a synthetic disc of known width and on a real HI cube: a pixel is
# kept when the peak of its 3-channel box-smoothed spectrum is at least 5 times the
# MAD-sigma of that same smoothed spectrum. On the disc that keeps 0-1 noise pixels
# and 99-100 % of a S/N-5 disc, with a median width within 0.3 % of the truth.
LINEWIDTH_SNR_DEFAULT = 5.0
LINEWIDTH_BOX_CHANNELS = 3

#: Why a pixel has no width, in the order they are tried.
LINEWIDTH_REASONS = ("below_snr", "fit_failed", "width_out_of_range")


def _box_smooth_channels(a: np.ndarray, width: int = LINEWIDTH_BOX_CHANNELS) -> np.ndarray:
    """Running mean of ``width`` channels along axis 0, ignoring NaN, in the dtype
    of ``a``.

    The edges average the channels they have. A pixel with no finite channel in
    a window comes back NaN."""
    valid = np.isfinite(a)
    num = np.where(valid, a, a.dtype.type(0))
    cnt = np.zeros(a.shape, dtype=a.dtype)
    out = np.zeros_like(num)
    n = a.shape[0]
    half = max(0, width // 2)
    for off in range(-half, half + 1):
        lo, hi = max(0, -off), min(n, n - off)
        if hi <= lo:
            continue
        out[lo:hi] += num[lo + off : hi + off]
        cnt[lo:hi] += valid[lo + off : hi + off]
    has = cnt > 0
    np.divide(out, cnt, out=out, where=has)
    out[~has] = np.nan
    return out


# Voxels of a row block the gate reads at once: float32, with a few temporaries.
_GATE_BLOCK_VOXELS = 4_000_000


def _linewidth_gate(data: np.ndarray, z0: int, z1: int, row_lo: int, row_hi: int,
                    snr_cutoff: float) -> np.ndarray:
    """True where a pixel's spectrum carries a line at ``snr_cutoff`` or more.

    The noise is the MAD-sigma of the smoothed spectrum of the UNMASKED cube,
    over ALL its channels, and the peak is taken inside ``[z0, z1]``. Taking the
    noise after a threshold mask had clipped the spectrum made it far too small
    for a bright source and rejected the galaxy itself (2.3 % of an S/N-25 disc
    survived); taking it from a narrow range around the line makes the line
    itself the "noise" and rejects it the other way. Read in row blocks, so a
    deep cube is not held whole."""
    nz, _, nx = data.shape
    out = np.zeros((row_hi - row_lo, nx), dtype=bool)
    step = max(1, _GATE_BLOCK_VOXELS // max(1, nz * nx))
    for r0 in range(row_lo, row_hi, step):
        r1 = min(row_hi, r0 + step)
        block = np.asarray(data[:, r0:r1, :], dtype=np.float32)
        if snr_cutoff <= 0.0:
            out[r0 - row_lo : r1 - row_lo] = np.isfinite(block[z0 : z1 + 1]).any(axis=0)
            continue
        smooth = _box_smooth_channels(block)
        del block
        with warnings.catch_warnings():
            warnings.simplefilter("ignore", RuntimeWarning)
            peak = np.nanmax(smooth[z0 : z1 + 1], axis=0)
            med = np.nanmedian(smooth, axis=0)
            smooth -= med[None, :, :]              # in place: |s - median|
            np.abs(smooth, out=smooth)
            sigma = 1.4826 * np.nanmedian(smooth, axis=0)
        with np.errstate(invalid="ignore", divide="ignore"):
            out[r0 - row_lo : r1 - row_lo] = (np.isfinite(peak) & np.isfinite(sigma)
                                              & (sigma > 0) & (peak / sigma >= snr_cutoff))
    return out


def _width_axis_kms(dataset, path: str, spectral: dict[str, Any], z0: int, z1: int,
                    rest_freq_hz: float | None) -> tuple[np.ndarray, str, str]:
    """The channel coordinates a width is measured in, their unit, and a note.

    Widths are reported in km/s whenever the axis allows it. A velocity axis is
    rescaled from its own unit (m/s on most HI cubes). A frequency axis with a
    rest frequency takes the app's own velocity axis (optical convention, the
    one the spectral axis shows), not c*dnu/nu0 (radio), which differs from it by
    (1+z)^2. Without a rest frequency the axis stays in its unit and the note says
    so, rather than a velocity being invented."""
    from .hi import _velocity_unit_to_kms  # noqa: PLC0415 (hi imports this package)

    values = np.asarray(spectral["coordinates"], dtype=np.float64)
    unit = str(spectral["axis_unit"])
    axis_type = str(spectral.get("axis_type", ""))
    rf = rest_freq_hz if rest_freq_hz and rest_freq_hz > 0 else dataset._rest_freq_hz()
    factor, kms_unit = frequency_width_to_kms(axis_type, unit, rf)
    if factor != 1.0:
        # A frequency axis with a rest frequency.
        try:
            from ..spectral_axis import spectral_axis  # noqa: PLC0415

            axis = spectral_axis(path, "vopt", "native", rf)
            return np.asarray(axis["values"][z0 : z1 + 1], dtype=np.float64), "km/s", ""
        except Exception as exc:  # noqa: BLE001 - fall back to the radio width
            logger.warning("[linewidth] optical velocity axis unavailable (%s); radio width", exc)
            return values * factor, kms_unit, (
                "widths use the radio velocity convention (the optical axis could not be built)")
    to_kms = _velocity_unit_to_kms(unit)
    at = axis_type.upper()
    if to_kms is not None and (at.startswith(("VELO", "VRAD", "VOPT", "FELO", "ZOPT"))
                               or unit.strip().lower() in ("m/s", "km/s")):
        return values * to_kms, "km/s", ""
    return values, unit, f"widths are in {unit or 'the axis unit'} (no rest frequency to make them km/s)"


def linewidth_notes(blanked: dict[str, dict[str, int]], *, fast: bool, mask_enabled: bool,
                    snr_cutoff: float, axis_note: str = "") -> list[str]:
    """The sentences that say what the map is and why pixels have no width.

    One line per map (FWHM, EW) with each reason counted separately, then the
    caveats of the method. Plain ASCII: the line also travels in an HTTP header."""
    out: list[str] = []
    for key, name in (("fwhm", "FWHM"), ("ew", "EW")):
        counts = blanked.get(key)
        if not counts:
            continue
        n_total = sum(counts.get(r, 0) for r in LINEWIDTH_REASONS)
        out.append(
            f"{name}: {n_total} pixels blanked: {counts.get('below_snr', 0)} below S/N "
            f"{snr_cutoff:g}; {counts.get('fit_failed', 0)}: fit failed; "
            f"{counts.get('width_out_of_range', 0)}: width out of range (1 channel to the "
            "selected range).")
    if fast and not mask_enabled:
        out.append("The fast (moment-2) width is biased without a threshold mask: noise outside "
                   "the line inflates it. Use the Gaussian fit or enable the mask.")
    if axis_note:
        out.append(axis_note[0].upper() + axis_note[1:] + ".")
    return out


# Pixels fitted between two looks at the stop file: a fit takes about a millisecond, so a
# cancelled task ends within a tenth of a second.
_LINEWIDTH_ABORT_EVERY = 64


def worker_linewidth(
    path: str,
    channel_start: int,
    channel_end: int,
    mask_enabled: bool,
    threshold_value: float,
    snr_threshold: float = LINEWIDTH_SNR_DEFAULT,
    iy_start: int | None = None,
    iy_end: int | None = None,
    rest_freq_hz: float | None = None,
    fast: bool = False,
    stop_file: str | None = None,
) -> dict[str, Any]:
    """Compute per-pixel FWHM (Gaussian fit) and equivalent-width maps.

    FWHM  = 2.3548 x sigma_gaussian
    EW    = M0 / peak_brightness

    Widths are in km/s (``fwhm_unit``/``ew_unit``): a velocity axis is rescaled
    from its unit, a frequency axis with a rest frequency uses the app's optical
    velocity axis. Without a rest frequency they stay in the axis unit and are
    labelled as such, never silently called km/s.

    A pixel has a width only when its spectrum holds a line (``snr_threshold``,
    see ``_linewidth_gate``) and the width is between one channel and the selected
    range; the other pixels are NaN, and ``blanked`` counts each reason apart.
    The same rule applies to the fast path and to the equivalent width. The noise
    of the gate always comes from the unmasked cube; the threshold mask only
    decides which samples the fit and the sums see.

    Both maps are returned as float32 arrays encoded in base64.

    - ``snr_threshold``: set to 0 to disable the gate.
    - ``stop_file`` (app/compute/abort.py): checked before the cube is read and
      every few pixels of the fit, so a cancelled task ends within a moment and
      the partial maps are dropped.
    - ``iy_start``/``iy_end``: process only rows in ``[iy_start, iy_end)``;
      used by the parallel orchestrator to spread work across the worker
      pool. When both are None the entire image is processed. The returned
      maps are still full-image shaped (ny x nx) with NaN outside the chunk
      so chunks can be combined by simple nan-aware merge.
    """
    from scipy.optimize import curve_fit  # noqa: PLC0415 (lazy - not in every worker)

    from .abort import check_abort  # noqa: PLC0415

    check_abort(stop_file)          # a task cancelled while it waited never reads the cube
    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 3:
            raise ValueError("Line-width maps require a 3D spectral cube.")
        nz, ny, nx = data.shape
        z0 = max(0, min(int(channel_start), nz - 1))
        z1 = max(0, min(int(channel_end), nz - 1))
        if z0 > z1:
            raise ValueError("Invalid channel range.")
        spectral = dataset.spectral_axis_metadata(z0, z1)
        bunit = dataset.intensity_unit
        # Subset only the rows we need to keep memory pressure down when the
        # chunk is small. Spectral axis is always loaded in full.
        row_lo = 0 if iy_start is None else max(0, min(int(iy_start), ny))
        row_hi = ny if iy_end is None else max(row_lo, min(int(iy_end), ny))
        subset = np.asarray(data[z0 : z1 + 1, row_lo:row_hi, :], dtype=np.float64)
        # Which pixels hold a line is decided on the unmasked, full-depth spectra.
        snr_cutoff = max(0.0, float(snr_threshold))
        gate = _linewidth_gate(data, z0, z1, row_lo, row_hi, snr_cutoff)
    finally:
        hdul.close()

    spectral_values, width_unit, axis_note = _width_axis_kms(
        dataset, path, spectral, z0, z1, rest_freq_hz)
    spectral_delta = _integrated_spacing(spectral_values)
    weights = spectral_delta[:, None, None]
    # One channel and the whole selected range, in the width unit: the bounds of
    # a width that means something.
    channel_width = float(np.median(spectral_delta)) if spectral_delta.size else 0.0
    range_width = float(spectral_delta.sum())

    has_data = np.isfinite(subset).any(axis=0)

    valid_mask = np.isfinite(subset)
    if mask_enabled:
        valid_mask = valid_mask & (subset >= float(threshold_value))
    safe = np.where(valid_mask, subset, np.nan)

    with warnings.catch_warnings():
        warnings.simplefilter("ignore", RuntimeWarning)
        m0_chunk = np.nansum(safe * weights, axis=0)
        peak_chunk = np.nanmax(safe, axis=0)

    cy = row_hi - row_lo                        # chunk height
    fwhm_chunk = np.full((cy, nx), np.nan, dtype=np.float64)
    fit_failed = np.zeros((cy, nx), dtype=bool)

    if fast:
        # R-07: SKA-scale vectorised FWHM - the intensity-weighted velocity
        # dispersion (moment 2), FWHM = 2.3548*sigma, computed over the whole chunk
        # at once instead of one scipy curve_fit per pixel (O(cube) vs O(npix)
        # fits). Less exact than the Gaussian fit for a non-Gaussian profile, but
        # orders of magnitude faster on dense bright cubes.
        sv3 = spectral_values[:, None, None]
        with np.errstate(invalid="ignore", divide="ignore"):
            positive = m0_chunk > 0.0   # M0 <= 0: the dispersion is undefined
            m1 = np.where(positive, np.nansum(safe * weights * sv3, axis=0) / m0_chunk, np.nan)
            diff = sv3 - m1[None, :, :]
            m2 = np.where(positive,
                          np.nansum(safe * weights * diff * diff, axis=0) / m0_chunk, np.nan)
            fwhm_chunk = 2.3548 * np.sqrt(np.where(m2 >= 0.0, m2, np.nan))
        fit_failed = ~np.isfinite(fwhm_chunk)
    else:
        for n_fitted, (iy_local, ix) in enumerate(zip(*np.nonzero(gate))):
            if n_fitted % _LINEWIDTH_ABORT_EVERY == 0:
                check_abort(stop_file)
            spectrum = safe[:, iy_local, ix]
            finite_mask = np.isfinite(spectrum)
            if finite_mask.sum() < 4:
                fit_failed[iy_local, ix] = True
                continue
            sv = spectral_values[finite_mask]
            sp = spectrum[finite_mask]
            amp0 = float(np.nanmax(sp))
            if amp0 <= 0.0:
                fit_failed[iy_local, ix] = True
                continue
            mean0 = float(np.average(sv, weights=np.abs(sp)))
            sigma0 = float(np.sqrt(np.average((sv - mean0) ** 2, weights=np.abs(sp))))
            if sigma0 == 0.0:
                sigma0 = abs(sv[-1] - sv[0]) / 4.0   # an axis may run downwards
            try:
                popt, _ = curve_fit(
                    _gaussian,
                    sv,
                    sp,
                    p0=[amp0, mean0, sigma0],
                    maxfev=1000,
                    bounds=([0, sv.min(), 0], [np.inf, sv.max(), np.inf]),
                )
                fwhm_chunk[iy_local, ix] = float(2.3548 * abs(popt[2]))
            except Exception:  # noqa: BLE001 - a failed fit is a blanked pixel, counted
                fit_failed[iy_local, ix] = True

    with np.errstate(invalid="ignore", divide="ignore"):
        ew_chunk = np.where(np.isfinite(m0_chunk) & (peak_chunk > 0.0),
                            m0_chunk / peak_chunk, np.nan)
    ew_failed = ~np.isfinite(ew_chunk)

    blanked: dict[str, dict[str, int]] = {}
    maps: dict[str, np.ndarray] = {}
    for key, values, failed in (("fwhm", fwhm_chunk, fit_failed), ("ew", ew_chunk, ew_failed)):
        failed = failed & gate
        values = np.where(gate & ~failed, values, np.nan)
        in_range = (values > channel_width) & (values <= range_width)
        out_of_range = gate & ~failed & ~in_range
        blanked[key] = {
            "below_snr": int(np.count_nonzero(has_data & ~gate)),
            "fit_failed": int(np.count_nonzero(failed)),
            "width_out_of_range": int(np.count_nonzero(out_of_range)),
        }
        maps[key] = np.where(in_range, values, np.nan)

    # Allocate FULL-image arrays so chunks can be merged with simple combine.
    fwhm_map = np.full((ny, nx), np.nan, dtype=np.float32)
    ew_map = np.full((ny, nx), np.nan, dtype=np.float32)
    fwhm_map[row_lo:row_hi, :] = maps["fwhm"].astype(np.float32)
    ew_map[row_lo:row_hi, :] = maps["ew"].astype(np.float32)

    fwhm_range = _finite_range(fwhm_map)
    ew_range = _finite_range(ew_map)
    return {
        "width": nx,
        "height": ny,
        "scalar_type": "float32",
        "fwhm_unit": width_unit,
        "ew_unit": width_unit,
        "bunit": bunit,
        "fwhm_range_min": fwhm_range[0],
        "fwhm_range_max": fwhm_range[1],
        "ew_range_min": ew_range[0],
        "ew_range_max": ew_range[1],
        "fwhm_base64": _b64f32(fwhm_map),
        "ew_base64": _b64f32(ew_map),
        "blanked": blanked,
        "snr_threshold": snr_cutoff,
        "axis_note": axis_note,
        "warnings": linewidth_notes(blanked, fast=fast, mask_enabled=mask_enabled,
                                    snr_cutoff=snr_cutoff, axis_note=axis_note),
    }


# ── S-03: Polynomial baseline subtraction ─────────────────────────────────────


def _expand_channel_ranges(
    line_free_channels: list[int] | list[list[int]] | None,
    nchans: int,
) -> np.ndarray:
    """Expand line-free channel specification to a flat index array.

    Accepts either:
    - A flat list of channel indices: [5, 6, 7, 20, 21]
    - A list of [start, end] pairs:   [[5, 7], [20, 21]]

    Raises ValueError if ``line_free_channels`` is None or empty, and if the
    resulting index array is empty after bounds-filtering.  The fallback to
    all channels has been removed — fitting on all channels silently absorbs
    real spectral-line signal, which is scientifically incorrect.
    """
    if not line_free_channels:
        raise ValueError(
            "line_free_channels is required for baseline subtraction. "
            "Provide at least one line-free spectral range so the fit does not "
            "absorb real emission-line signal."
        )
    # Detect format: if first element is a list/tuple use range expansion
    indices: list[int] = []
    for item in line_free_channels:
        if isinstance(item, (list, tuple)):
            start, end = int(item[0]), int(item[1])
            if start > end:
                raise ValueError(
                    f"Invalid line-free range [{start}, {end}]: start must be ≤ end."
                )
            indices.extend(range(start, end + 1))
        else:
            indices.append(int(item))
    fit_idx = np.array([i for i in indices if 0 <= i < nchans], dtype=int)
    if len(fit_idx) == 0:
        raise ValueError(
            f"No valid line-free channels after bounds-checking against cube depth {nchans}. "
            "All provided indices were out of range [0, nchans-1]."
        )
    return fit_idx


def _fit_poly_baseline(
    x_fit: "np.ndarray",
    x_all: "np.ndarray",
    block: "np.ndarray",
    deg: int,
) -> "np.ndarray":
    """Per-pixel polynomial baseline, evaluated on every channel. NaN-safe.

    ``block`` is (n_fit_channels, npix) — the line-free channels of the flattened
    cube; the return is (len(x_all), npix).

    ``np.linalg.lstsq`` cannot be used directly on cube data: it has no notion of
    a masked sample, so ANY column carrying a non-finite value comes back with
    NaN coefficients. One fully flagged channel — routine in real
    interferometric data — therefore puts a NaN in every column and blanks the
    entire cube, which was reported to the user as an ill-conditioned fit. (The
    columns do not contaminate each other; each is independently ruined.)

    So the samples are masked per pixel instead, and columns sharing a mask are
    fitted together. Cheapest path first, with pixels that have no finite sample
    at all set aside as blank before the choice is made:

    * all samples finite → one shared-SVD ``lstsq``, exactly as before;
    * flagging is per-CHANNEL (whole channels flagged, so every surviving pixel
      has the same gaps — the common real case, once the blanked footprint is
      excluded) → drop those channels, one reduced shared-SVD ``lstsq``;
    * otherwise (per-pixel flagging, e.g. a mask cube) → group the columns by
      identical finite-sample pattern and take one shared-SVD ``lstsq`` per
      group. The loop runs over PATTERNS, not pixels, and each iteration is
      vectorised across that pattern's columns.

    Every path therefore solves the least-squares problem through an SVD of the
    masked design matrix. Forming the normal equations (VᵀWV)c = VᵀWy instead
    would vectorise across all pixels at once, but it squares the condition
    number: at degree 10 a fully finite pixel came out with a 3e-2 baseline
    error against 2e-8 from the direct solve, and — because a pseudo-inverse
    silently truncates the lost rank — its answer depended on whether some OTHER
    pixel happened to be flagged.

    Columns left with fewer than ``deg + 2`` finite samples cannot over-determine
    the polynomial, so they come out NaN — blank, rather than fitted against a
    fabricated baseline.
    """
    # Map the channel indices onto [-1, 1] before building the Vandermonde. In
    # absolute channel index a degree-10 term on a 1000-channel cube spans ~1e30,
    # which is unconditioned before any of the algebra below starts; the fitted
    # polynomial SPACE is identical either way, and the coefficients themselves
    # are never returned (only V_all @ coeffs).
    #
    # The scale comes from the FIT range, not the full axis: line-free channels
    # often occupy one end of the cube, and normalising by the whole axis left
    # the fitted interval as a sub-interval of [-1, 1] — half of it in the case
    # above — which is exactly the conditioning the normalisation is here to fix.
    lo, hi = float(np.min(x_fit)), float(np.max(x_fit))
    half = (hi - lo) / 2.0 or 1.0
    mid = (hi + lo) / 2.0
    v_fit = np.vander((x_fit - mid) / half, N=deg + 1, increasing=True)
    v_all = np.vander((x_all - mid) / half, N=deg + 1, increasing=True)

    finite = np.isfinite(block)
    if finite.all():
        coeffs, *_ = np.linalg.lstsq(v_fit, block, rcond=None)
        return v_all @ coeffs

    # Allocated only now: on the all-finite path above it would be a second
    # full-size cube held alive while `v_all @ coeffs` allocates the real one —
    # 2 GB of nothing for 1000 channels x 250k pixels.
    baseline = np.full((len(x_all), block.shape[1]), np.nan)

    # Pixels with NO finite sample at all — the blanked footprint outside an
    # interferometric primary beam — are starved whatever happens, so they are
    # set aside FIRST and left NaN. Doing that before classifying the flagging
    # pattern is what makes the cheap path below reachable on real data: those
    # dead pixels put a NaN in every row, so without this step a cube with a
    # blanked edge (i.e. most of them) never looks per-channel and every pixel
    # goes through the grouped path.
    live = finite.any(axis=0)
    if not live.any():
        return baseline
    live_cols = np.flatnonzero(live)
    finite_live = finite[:, live_cols]

    # Per-channel flagging: among the live pixels a row of the fit block is
    # either wholly good or wholly bad, so ONE reduced system serves them all.
    good_rows = finite_live.all(axis=1)
    if bool((good_rows | ~finite_live.any(axis=1)).all()):
        if int(good_rows.sum()) < deg + 2:
            return baseline
        coeffs, *_ = np.linalg.lstsq(
            v_fit[good_rows], block[np.ix_(good_rows, live_cols)], rcond=None)
        baseline[:, live_cols] = v_all @ coeffs
        return baseline

    # General per-pixel flagging. Columns are bucketed by their finite-sample
    # pattern (packed to bytes so the comparison is one row per 8 channels), then
    # visited in sorted order so each bucket is a contiguous run — O(npix log
    # npix) once, rather than a scan of every column per bucket.
    groups = np.unique(np.packbits(finite_live, axis=0), axis=1,
                       return_inverse=True)[1].ravel()
    order = np.argsort(groups, kind="stable")
    bounds = np.concatenate(([0], np.flatnonzero(np.diff(groups[order])) + 1,
                             [len(order)]))
    logger.info("[BASELINE] per-pixel flagging: %d distinct patterns over %d pixels",
                len(bounds) - 1, len(live_cols))
    for begin, stop in zip(bounds[:-1], bounds[1:], strict=True):
        cols = live_cols[order[begin:stop]]
        mask = finite[:, cols[0]]
        if int(mask.sum()) < deg + 2:
            continue          # starved: those columns stay NaN
        coeffs, *_ = np.linalg.lstsq(
            v_fit[mask], block[np.ix_(mask, cols)], rcond=None)
        baseline[:, cols] = v_all @ coeffs
    return baseline


# How many times noisier the fitted baseline may be, at the worst channel, than
# it is where it was actually fitted, before the user is told. Calibrated against
# measured residuals: a one-sided selection over half a 1000-channel cube gives
# 84x at degree 3 (residual RMS ~= the input noise, fine) and 436x at degree 4
# (residual 5x the noise), so the boundary sits between them.
_BASELINE_NOISE_INFLATION_LIMIT = 100.0


def _repair_celestial_units(dataset, header) -> None:
    """Write back the celestial-unit repair the reader already does in memory.

    ScientificFitsDataset overrides a celestial CUNITn that is not an angular
    unit so it can build a WCS at all (wcs_status='sanitized'), but that repair
    lived only in the loaded object: products copied the ORIGINAL header, so a
    cube whose CUNIT1/2 say 'km/s' on the RA/Dec axes produced an output that
    astropy refuses outright, with InvalidTransformError "In CUNIT1: Mismatched
    units type 'plane angle': have 'km/s', want 'deg'". A derived
    product no WCS library can read is not a product.
    """
    for axis in (1, 2):
        key = f"CUNIT{axis}"
        if key not in header:
            continue
        ctype = str(header.get(f"CTYPE{axis}", "")).strip()
        unit = str(header.get(key, "")).strip()
        if dataset._is_celestial_ctype(ctype) and not dataset._is_angular_unit(unit):
            header[key] = "deg"
            header.add_history(
                f"VisIVO: CUNIT{axis} was {unit!r} on a celestial axis; corrected to 'deg'.")


def _baseline_conditioning_warning(
    x_fit: "np.ndarray", x_all: "np.ndarray", deg: int
) -> str:
    """Warn when the fitted baseline is poorly constrained where it is SUBTRACTED.

    The fit is pinned only where the line-free channels are. Subtracting it
    everywhere else is extrapolation, and a polynomial's prediction error grows
    without bound outside the fitted interval — nothing in the algebra can
    prevent that, because it is the model the caller asked for. Fitting degree
    10 over channels 0-99 of a 1000-channel cube injected a false signal of ~4
    into a cube whose noise is 0.0026, silently.

    The measure is the LEVERAGE of the fit, h(x) = v(x)ᵀ(VᵀV)⁻¹v(x), which is
    how much the fit amplifies noise at channel x; the reported figure is
    sqrt(max h over the subtracted channels / mean h over the fitted ones), i.e.
    how many times noisier the baseline is at its worst channel than where it
    was fitted. That is the quantity the user is exposed to, and unlike a
    monomial-growth proxy it is degree-aware for the right reason: on the same
    geometry it separates a harmless degree-3 fit (84x) from a degree-4 one that
    measurably degrades the cube (436x), which ``reach ** deg`` did not.
    """
    if deg < 1 or len(x_fit) < deg + 2 or len(x_all) == 0:
        return ""
    lo, hi = float(np.min(x_fit)), float(np.max(x_fit))
    half = (hi - lo) / 2.0
    if half <= 0.0:
        return ""
    mid = (hi + lo) / 2.0
    v_fit = np.vander((x_fit - mid) / half, N=deg + 1, increasing=True)
    v_all = np.vander((x_all - mid) / half, N=deg + 1, increasing=True)
    gram_inv = np.linalg.pinv(v_fit.T @ v_fit)
    h_all = np.einsum("ik,kl,il->i", v_all, gram_inv, v_all, optimize=True)
    h_fit = np.einsum("ik,kl,il->i", v_fit, gram_inv, v_fit, optimize=True)
    mean_fit = float(np.mean(h_fit))
    if not (mean_fit > 0) or not np.isfinite(h_all).any():
        return ""
    inflation = float(np.sqrt(np.max(h_all) / mean_fit))
    if not np.isfinite(inflation) or inflation < _BASELINE_NOISE_INFLATION_LIMIT:
        return ""
    worst = int(x_all[int(np.argmax(h_all))])
    return (
        f"The degree-{deg} baseline is only constrained by channels "
        f"{int(lo)}-{int(hi)}; where it is subtracted furthest from those it is "
        f"~{inflation:.3g}x more uncertain than where it was fitted (worst at "
        f"channel {worst}), so those channels can carry a large false signal. "
        "Put line-free ranges at BOTH ends of the range you subtract over, or "
        "lower the polynomial order."
    )


def worker_baseline(
    path: str,
    output_path: str,
    channel_start: int,
    channel_end: int,
    poly_order: int,
    line_free_channels: list[int] | list[list[int]] | None,
    method: str = "polynomial",
    run_key: str | None = None,
) -> dict[str, Any]:
    """Fit and subtract a per-pixel baseline from a spectral cube.

    ``run_key`` is written to the output header (``VSBLKEY``): the identity of the
    run, so a repeated identical run can find and replace its own file.

    ``method`` is ``"polynomial"`` (default) or ``"median"``.
    ``line_free_channels`` accepts a flat list of indices OR a list of
    [start, end] pairs.

    Returns metadata including rms_before and rms_after.
    """
    from astropy.io import fits as _fits  # noqa: PLC0415

    method = (method or "polynomial").lower()
    if method not in {"polynomial", "median"}:
        raise ValueError(f"Unknown baseline method '{method}'. Choose polynomial or median.")

    # ── Validate line-free channels upfront ──────────────────────────────────────
    # This check is intentionally done before any FITS I/O so the error is fast
    # and unambiguous.  Fitting on all channels silently absorbs real line signal.
    if not line_free_channels:
        raise ValueError(
            "Line-free channels are required for baseline subtraction. "
            "Specify at least one spectral range that contains no emission or "
            "absorption signal so the baseline fit is not contaminated."
        )

    logger.info(
        "[BASELINE] start  path=%s  channel_start=%s  channel_end=%s  "
        "method=%s  poly_order=%s  line_free_channels=%s",
        path, channel_start, channel_end, method, poly_order, line_free_channels,
    )

    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        logger.info("[BASELINE] raw FITS shape (memmap): %s  dtype=%s", raw.shape, raw.dtype)
        data = dataset.squeeze_to_3d(raw)
        logger.info("[BASELINE] after squeeze_to_3d: shape=%s  ndim=%s", data.shape, data.ndim)
        if data.ndim != 3:
            raise ValueError("Baseline subtraction requires a 3D spectral cube.")
        nz, ny, nx = data.shape
        logger.info("[BASELINE] cube dims  nz=%s  ny=%s  nx=%s", nz, ny, nx)

        # Resolve channel range.
        # channel_end == 0 is the sentinel meaning "through the last channel"
        # (this is how the Qt client signals "use the full spectral axis").
        z0 = max(0, int(channel_start))
        z1 = int(channel_end) if int(channel_end) > 0 else nz - 1
        z0 = min(z0, nz - 1)
        z1 = min(z1, nz - 1)
        logger.info("[BASELINE] resolved channel range  z0=%s  z1=%s  (nchans=%s)", z0, z1, z1 - z0 + 1)
        if z0 > z1:
            raise ValueError(
                f"Invalid channel range: start={z0} > end={z1} (cube depth={nz})."
            )

        subset = np.asarray(data[z0 : z1 + 1, :, :], dtype=np.float32)
        logger.info("[BASELINE] subset shape after slice: %s", subset.shape)
        # The cube's own axes, renumbered 1..3 (a 4-D source with a STOKES axis of
        # length 1 first or last), so NAXIS3/CRPIX3 below are the spectral axis.
        header = cube_header(dataset.header, dataset.axis_sizes)
    finally:
        hdul.close()

    nchans = subset.shape[0]
    # Hard invariant: the extracted subset must span the requested depth.
    if subset.shape != (nchans, ny, nx):
        raise RuntimeError(
            f"[BASELINE] Unexpected subset shape {subset.shape}; expected ({nchans}, {ny}, {nx})."
        )

    # Expand line-free ranges to a sorted index array and validate.
    # _expand_channel_ranges raises ValueError if the result is empty.
    fit_idx = _expand_channel_ranges(line_free_channels, nchans)

    # For polynomial fitting, require enough channels to constrain the fit.
    # A degree-d polynomial needs at least d+2 points to be over-determined.
    if method == "polynomial":
        deg = max(0, min(int(poly_order), 10))
        min_required = deg + 2
        if len(fit_idx) < min_required:
            raise ValueError(
                f"Not enough line-free channels for a degree-{deg} polynomial fit. "
                f"Need at least {min_required} points, but only {len(fit_idx)} "
                f"line-free channel(s) were selected. "
                "Either lower the polynomial order or widen the line-free ranges."
            )
    else:
        deg = 0  # unused for median but kept for symmetry

    logger.info(
        "[BASELINE] fit_idx: %d of %d channels selected  first=%s  last=%s",
        len(fit_idx), nchans,
        int(fit_idx[0]) if len(fit_idx) else "n/a",
        int(fit_idx[-1]) if len(fit_idx) else "n/a",
    )

    all_chan_idx = np.arange(nchans)
    flat = subset.reshape(nchans, ny * nx).astype(np.float64)  # (nchans, npix)

    # RMS before subtraction (finite values only)
    finite_before = np.isfinite(flat)
    rms_before = float(np.sqrt(np.mean(flat[finite_before] ** 2))) if finite_before.any() else float("nan")

    if method == "median":
        # Median of line-free channels per pixel → constant baseline.
        # nanmedian ignores NaN but KEEPS infinities, so a single +inf sample
        # subtracted an infinite baseline from otherwise good channels and
        # silently blanked them. Mask every non-finite sample.
        fit_block = flat[fit_idx, :]
        fit_block = np.where(np.isfinite(fit_block), fit_block, np.nan)
        baseline_1d = np.nanmedian(fit_block, axis=0)  # (npix,)
        baseline = np.broadcast_to(baseline_1d, (nchans, ny * nx)).copy()
    else:
        # Polynomial least-squares fit constrained to line-free channels only.
        # The fitted model is then evaluated on ALL channels for subtraction.
        baseline = _fit_poly_baseline(fit_idx.astype(float),
                                      all_chan_idx.astype(float),
                                      flat[fit_idx, :], deg)   # (nchans, npix)

    subtracted = (flat - baseline).astype(np.float32).reshape(nchans, ny, nx)
    logger.info("[BASELINE] subtracted shape: %s", subtracted.shape)

    # Hard invariants before FITS write — any shape mismatch raises immediately.
    if subtracted.ndim != 3:
        raise RuntimeError(
            f"[BASELINE] subtracted cube is not 3D: ndim={subtracted.ndim}  shape={subtracted.shape}"
        )
    if subtracted.shape != (nchans, ny, nx):
        raise RuntimeError(
            f"[BASELINE] shape mismatch after subtraction: {subtracted.shape} != ({nchans}, {ny}, {nx})."
        )

    # RMS after subtraction — finite values only, guard against degenerate output.
    finite_after = np.isfinite(subtracted)
    logger.info(
        "[BASELINE] corrected finite voxels: %d / %d",
        int(finite_after.sum()), int(finite_after.size),
    )
    if not finite_after.any():
        raise RuntimeError(
            "Baseline subtraction produced no finite voxels: no pixel had at "
            f"least {deg + 2} unflagged channel(s) inside the line-free "
            "selection. Widen the line-free ranges, exclude flagged channels, "
            "or lower the polynomial order."
        )
    # float64 BEFORE squaring: subtracted is float32, so a 1e20 voxel squared
    # overflowed to inf and the reported rms_after was inf — not representable
    # in JSON, so the endpoint answered 500.
    rms_after = float(np.sqrt(np.mean(
        subtracted[finite_after].astype(np.float64) ** 2)))
    logger.info(
        "[BASELINE] corrected range: min=%s  max=%s  rms_after=%s",
        float(np.min(subtracted[finite_after])),
        float(np.max(subtracted[finite_after])),
        rms_after,
    )

    # Caveats worth telling the user about a fit that SUCCEEDED. Extrapolation is
    # the cause worth naming; a residual larger than the input is the symptom,
    # and it is reported whatever the cause, because subtracting a baseline that
    # made the cube noisier is never what the user wanted.
    warnings_out = []
    if method == "polynomial":
        # The EFFECTIVE fit channels, not the requested ones: a sideband that is
        # entirely flagged constrains nothing, so a selection that looks
        # two-sided can be a one-sided fit in practice — which is exactly the
        # case worth warning about, and it went unreported.
        effective = fit_idx[finite_before[fit_idx, :].any(axis=1)]
        conditioning = _baseline_conditioning_warning(
            effective.astype(float), all_chan_idx.astype(float), deg)
        if conditioning:
            warnings_out.append(conditioning)
    if np.isfinite(rms_before) and rms_before > 0 and rms_after > rms_before:
        # Stated as an observation, not a diagnosis: a CORRECT continuum
        # subtraction on a cube with broad absorption raises the RMS (10 with
        # absorption to zero over 80 % of channels goes 4.47 -> 8.94), so
        # "this added signal" would misdiagnose it.
        warnings_out.append(
            f"The residual RMS ({rms_after:.4g}) came out HIGHER than the "
            f"input's ({rms_before:.4g}). That is expected when the subtracted "
            "continuum was large compared with the line, but it is also what a "
            "badly conditioned or over-fitted baseline looks like. Worth a "
            "look at the output before you build on it."
        )
    warning = " ".join(warnings_out)
    if warning:
        logger.warning("[BASELINE] %s", warning)

    # Write output FITS, preserving spatial and spectral WCS from the input.
    # Only NAXIS3 and CRPIX3 are updated to reflect the channel sub-range;
    # all other spectral keywords (CTYPE3, CUNIT3, CRVAL3, CDELT3) are kept
    # so that the output cube is correctly located in velocity/frequency space.
    header["NAXIS3"] = nchans
    header["CRPIX3"] = float(header.get("CRPIX3", 1.0)) - z0
    # Miriad writes its own description of the spectral axis alongside the FITS
    # one (LTYPE/LSTART/LSTEP/LWIDTH), and cropping the channel range left it
    # describing the UNCROPPED cube: a crop from channel 10 shifted CRPIX3 and
    # left LSTART at the original value. LSTEP is in LSTART's own units,
    # so the correction needs no unit conversion.
    _repair_celestial_units(dataset, header)
    if z0 and "LSTART" in header and "LSTEP" in header:
        try:
            header["LSTART"] = float(header["LSTART"]) + z0 * float(header["LSTEP"])
        except (TypeError, ValueError):
            del header["LSTART"]
    # BLANK and the stale DATAMIN/DATAMAX of the input go too.
    header["BITPIX"] = -32
    drop_surplus_axis_keywords(header, 3)
    if run_key:
        header["VSBLKEY"] = (str(run_key), "VisIVO baseline run identity")
    logger.info(
        "[BASELINE] writing FITS  output_path=%s  data.shape=%s  NAXIS3=%s",
        output_path, subtracted.shape, nchans,
    )
    primary_hdu = _fits.PrimaryHDU(data=subtracted, header=header)
    _fits.HDUList([primary_hdu]).writeto(output_path, overwrite=True)
    logger.info("[BASELINE] FITS written successfully")

    range_min, range_max = _finite_range(subtracted)
    return {
        "width": nx,
        "height": ny,
        "depth": nchans,
        "scalar_type": "float32",
        "range_min": float(range_min),
        "range_max": float(range_max),
        "poly_order": int(poly_order) if method == "polynomial" else 0,
        "method": method,
        "fit_channels": len(fit_idx),
        "rms_before": rms_before,
        "rms_after": rms_after,
        "output_path": output_path,
        # Non-fatal caveats about the fit the caller asked for; the client folds
        # these into the summary it shows and records in the product's Provenance.
        "warning": warning,
    }


# ── S-04: Spectral stacking ────────────────────────────────────────────────────


def _weighted_channel_mean(stack: np.ndarray, weights: np.ndarray) -> np.ndarray:
    """Weighted mean of ``stack`` (N spectra, n_chan) over its spectra,
    channel by channel, normalised by the weights of the samples that are
    finite in THAT channel. Normalising once over all spectra and then
    dropping the blanks pulls a channel some cubes do not cover towards zero
    (equal weights, samples [1, NaN]: 0.5, not 1); a channel no cube covers,
    or whose finite samples all weigh zero, is NaN, not an artificial 0.
    The weights are first scaled to a maximum of 1: only their ratios count,
    and a weight of 1e308 (or 1e-300) must not overflow (or flush) a sample."""
    finite = np.isfinite(stack)
    weights = np.asarray(weights, dtype=np.float64)
    if weights.size and weights.max() > 0:
        weights = weights / weights.max()
    w = np.broadcast_to(weights[:, None], stack.shape)
    w_sum = np.where(finite, w, 0.0).sum(axis=0)
    num = (np.where(finite, stack, 0.0) * w).sum(axis=0)
    out = np.full(stack.shape[1], np.nan, dtype=np.float64)
    np.divide(num, w_sum, out=out, where=w_sum > 0)
    return out


# The cubes a stack reads are walked in slabs of channels, so a cube larger than memory
# is read a few channels at a time (the file is memory-mapped, never loaded whole).
_STACK_SLAB_BYTES = int(_os.environ.get("VISIVO_STACK_SLAB_MB", "192")) * 1024 * 1024


def _stack_channels_per_slab(n_cubes: int, ny: int, nx: int, copies: int = 4) -> int:
    """How many channels of ``n_cubes`` cubes fit one slab: float32 samples, and a few
    temporary copies (the median sorts a copy, the mean masks one)."""
    per_channel = max(1, n_cubes) * max(1, ny) * max(1, nx) * 4 * copies
    return max(1, _STACK_SLAB_BYTES // per_channel)


def _cube_mean_spectrum(cube) -> np.ndarray:
    """Mean over the pixels of each channel (NaN-aware), walking the cube slab by slab."""
    nz = cube.shape[0]
    step = _stack_channels_per_slab(1, cube.shape[1], cube.shape[2], copies=2)
    out = np.empty(nz, dtype=np.float64)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore", RuntimeWarning)   # a blank channel is NaN, not an error
        for z0 in range(0, nz, step):
            slab = np.asarray(cube[z0:z0 + step], dtype=np.float64)
            out[z0:z0 + slab.shape[0]] = np.nanmean(slab.reshape(slab.shape[0], -1), axis=1)
    return out


def _stack_weights(
    spectra: list[np.ndarray] | None, n: int, weights: list[float] | None, weight_by: str,
) -> np.ndarray:
    """One weight per cube for a weighted mean: the explicit ``weights`` when given, else
    from ``weight_by`` ("uniform", "rms" ~ 1/RMS^2, "peak" ~ peak brightness), computed
    from the cubes' mean spectra. ``spectra`` may be None for "uniform"."""
    # A list of the wrong length is an error, not a silent switch to automatic weights the
    # caller did not ask for.
    if weights and len(weights) != n:
        raise ValueError(
            f"Got {len(weights)} stacking weights for {n} cubes; "
            "give one per cube, or none for automatic weights.")
    if weights:
        w = np.array(weights, dtype=np.float64)
    elif weight_by == "rms":
        # Weight ~ 1/RMS^2 (higher-SNR cubes get more weight)
        rms = np.array([float(np.sqrt(np.nanmean(s ** 2))) for s in spectra])
        rms = np.where(rms > 0, rms, 1.0)
        w = 1.0 / rms ** 2
    elif weight_by == "peak":
        peak = np.array([float(np.nanmax(np.abs(s))) for s in spectra])
        peak = np.where(peak > 0, peak, 1.0)
        w = peak
    else:  # "uniform"
        w = np.ones(n, dtype=np.float64)
    if not np.all(np.isfinite(w)) or np.any(w < 0) or not w.sum() > 0:
        raise ValueError("Stacking weights must be finite, non-negative and not all zero.")
    return w


def _check_stack_method(method: str, weight_by: str) -> tuple[str, str]:
    method = (method or "mean").lower()
    weight_by = (weight_by or "uniform").lower()
    valid_methods = {"mean", "median", "weighted_mean"}
    if method not in valid_methods:
        raise ValueError(f"Unknown stacking method '{method}'. Choose from {valid_methods}.")
    return method, weight_by


def worker_stack(
    paths: list[str],
    method: str,
    weights: list[float] | None,
    weight_by: str = "uniform",
) -> dict[str, Any]:
    """Stack N spectral cubes (same spatial footprint) along the spectral axis.

    ``method``:    "mean" | "median" | "weighted_mean"
    ``weight_by``: "uniform" | "rms" | "peak" — auto-computes per-cube weights
                   when method="weighted_mean" and no explicit weights given.

    Returns rows=1, cols=n_chan binary-compatible result, with the spectral axis and
    brightness unit of the first cube (the reference) so the caller can label it.
    """
    if not paths:
        raise ValueError("No input paths supplied for stacking.")
    method, weight_by = _check_stack_method(method, weight_by)

    spectra: list[np.ndarray] = []
    spatial_shapes: list[tuple] = []
    axis_info: dict[str, Any] = {}
    headers: list = []
    raw_headers: list = []
    units: list[str] = []
    for p in paths:
        ds = ScientificFitsDataset(p)
        hdul, raw = ds.open_memmap()
        try:
            cube = ds.squeeze_to_3d(raw)
            if cube.ndim != 3:
                raise ValueError(f"Stack input '{p}' is not a 3-D cube.")
            spatial_shapes.append((cube.shape[1], cube.shape[2]))
            # Collapse spatial dimensions → mean spectrum (nchans,)
            spectra.append(_cube_mean_spectrum(cube))
            if not axis_info:
                axis_info = _reference_axis_of(p, ds, cube.shape[0])
            headers.append(cube_header(ds.sanitized_header, ds.axis_sizes))
            raw_headers.append(ds.header)
            units.append(_bunit_of(ds))
        finally:
            hdul.close()
    names = [Path(p).name for p in paths]
    # A stack of different quantities is not a stack: refused, with the reason.
    stack_unit_check(units, names)

    # Validate all cubes share the same spatial shape (422 on mismatch)
    if len(set(spatial_shapes)) > 1:
        raise ValueError(
            f"All input cubes must share the same spatial shape. "
            f"Got: {spatial_shapes}."
        )

    # Verify all spectra have the same length
    n_chan = spectra[0].shape[0]
    if any(s.shape[0] != n_chan for s in spectra):
        raise ValueError("All input cubes must have the same number of spectral channels.")

    # Stacking by channel index is legitimate whatever the axes are; but the spectrum is then
    # not on the first cube's axis, and the result says so.
    notes = stack_beam_notes(raw_headers, names)
    off_axis = stack_grid_mismatch(headers, names, axes=(3,))
    if off_axis:
        axis_info = {"spectral_axis": _json_safe([float(i) for i in range(n_chan)]),
                     "spectral_unit": "", "spectral_type": "CHANNEL",
                     "bunit": axis_info.get("bunit", "")}
        notes.append(f"The cubes are not on the same spectral axis. {off_axis} They were "
                     "stacked channel by channel, and the spectrum is drawn against the "
                     "channel number.")

    stack = np.stack(spectra, axis=0)  # (N, n_chan)

    with warnings.catch_warnings():
        warnings.simplefilter("ignore", RuntimeWarning)   # a channel blank in every cube
        if method == "median":
            result_1d = np.nanmedian(stack, axis=0)
        elif method == "weighted_mean":
            w = _stack_weights(spectra, len(paths), weights, weight_by)
            result_1d = _weighted_channel_mean(stack, w)
        else:  # "mean"
            result_1d = np.nanmean(stack, axis=0)

    result_f32 = result_1d.astype(np.float32)
    range_min, range_max = _finite_range(result_f32.reshape(1, -1))
    return {
        "rows": 1,
        "cols": int(n_chan),
        "scalar_type": "float32",
        "method": method,
        "n_cubes": len(paths),
        "range_min": float(range_min),
        "range_max": float(range_max),
        "data_base64": _b64f32(result_f32.reshape(1, n_chan)),
        "note": " ".join(notes),
        **axis_info,
    }


def _reference_axis_of(path: str, dataset, n_chan: int) -> dict[str, Any]:
    """The spectral axis (values, unit, CTYPE) and brightness unit of one cube, as the probe
    of that cube reports them (``_cube_and_spectral_axis``): the stacked spectrum is labelled
    with these. A cube with no usable spectral WCS gives the channel index."""
    from astropy.wcs import WCS  # noqa: PLC0415
    import astropy.units as u    # noqa: PLC0415

    try:
        wcs = WCS(dataset.header)
        if wcs.has_spectral and wcs.spectral.naxis == 1:
            world = u.Quantity(wcs.spectral.pixel_to_world(np.arange(n_chan)))
            # wcslib states a velocity in m/s whatever the file says; the file's own unit
            # (km/s) is the one the user reads and the probe spectra are shown in.
            written = str(cube_header(dataset.header, dataset.axis_sizes).get("CUNIT3", "")).strip()
            if written:
                try:
                    world = world.to(u.Unit(written))
                except (u.UnitConversionError, ValueError):
                    pass
            axis = [float(v) for v in np.asarray(world.value)]
            unit = spectral_unit_spelling(str(world.unit))
            ctype = str(wcs.spectral.wcs.ctype[0] or "").strip()
        else:
            axis, unit, ctype = [float(i) for i in range(n_chan)], "", "CHANNEL"
    except Exception:  # noqa: BLE001 - WCS may be absent or odd
        axis, unit, ctype = [float(i) for i in range(n_chan)], "", "CHANNEL"
    bunit = _bunit_of(dataset)
    return {"spectral_axis": _json_safe(axis), "spectral_unit": unit,
            "spectral_type": ctype, "bunit": bunit}


# ── Stack to a cube ───────────────────────────────────────────────────────────

# Grid agreement of the cubes of a stack: the reference pixel (pixels), the reference
# value (as a fraction of a pixel of its own axis) and the increments (relative).
_GRID_TOL_CRPIX = 1e-3
_GRID_TOL_CRVAL_PIX = 1e-3
_GRID_TOL_DELT = 1e-6


def _bunit_of(dataset) -> str:
    try:
        return str(dataset.intensity_unit or "")
    except Exception:  # noqa: BLE001
        return ""


def _axis_matrix(header, n: int = 3) -> list[list[float]]:
    """The n x n pixel-to-intermediate matrix of a header: CDi_j when it has any, else
    CDELTi x PCi_j (PC defaulting to the identity)."""
    has_cd = any(f"CD{i}_{j}" in header for i in range(1, n + 1) for j in range(1, n + 1))
    rows = []
    for i in range(1, n + 1):
        row = []
        for j in range(1, n + 1):
            if has_cd:
                row.append(float(header.get(f"CD{i}_{j}", 0.0)))
            else:
                pc = float(header.get(f"PC{i}_{j}", 1.0 if i == j else 0.0))
                row.append(float(header.get(f"CDELT{i}", 1.0)) * pc)
        rows.append(row)
    return rows


def stack_grid_mismatch(headers: list, names: list[str],
                        axes: tuple[int, ...] = (1, 2, 3)) -> str:
    """Why the cubes of ``headers`` (3-D cube headers, axes 1-3 the cube's own) are not on one
    grid, or "" when they are: the same axis types and units, and the same reference pixels,
    reference values and increments, within a thousandth of a pixel (the increments within
    1e-6 of themselves). The first cube is the reference."""
    if len(headers) < 2:
        return ""
    ref = headers[0]
    ref_m = _axis_matrix(ref)
    for k in range(1, len(headers)):
        h, name = headers[k], names[k]
        h_m = _axis_matrix(h)
        for axis in axes:
            label = {1: "first spatial axis", 2: "second spatial axis", 3: "spectral axis"}[axis]
            ct_a = str(ref.get(f"CTYPE{axis}", "")).strip().upper()
            ct_b = str(h.get(f"CTYPE{axis}", "")).strip().upper()
            if ct_a != ct_b:
                return (f"{name} is not on the grid of {names[0]}: the {label} is "
                        f"{ct_b or 'untyped'}, not {ct_a or 'untyped'}.")
            un_a = str(ref.get(f"CUNIT{axis}", "")).strip()
            un_b = str(h.get(f"CUNIT{axis}", "")).strip()
            # The same unit under another spelling is the same grid, its numbers in the
            # first cube's unit (m/s against km/s, deg against degree).
            factor, _ = _axis_unit_factor(ct_a, un_a, un_b)
            if factor is None:
                return (f"{name} is not on the grid of {names[0]}: the {label} is in "
                        f"'{un_b or 'no unit'}', not '{un_a or 'no unit'}'.")
            pix = max((abs(v) for v in ref_m[axis - 1]), default=0.0) or 1.0
            d_crpix = abs(float(h.get(f"CRPIX{axis}", 0.0)) - float(ref.get(f"CRPIX{axis}", 0.0)))
            if d_crpix > _GRID_TOL_CRPIX:
                return (f"{name} is not on the grid of {names[0]}: the reference pixel of the "
                        f"{label} is {float(h.get(f'CRPIX{axis}', 0.0)):g}, not "
                        f"{float(ref.get(f'CRPIX{axis}', 0.0)):g}.")
            crval_b = float(h.get(f"CRVAL{axis}", 0.0)) * factor
            d_crval = abs(crval_b - float(ref.get(f"CRVAL{axis}", 0.0)))
            if d_crval > _GRID_TOL_CRVAL_PIX * pix:
                return (f"{name} is not on the grid of {names[0]}: the reference value of the "
                        f"{label} is {crval_b:.10g}, not "
                        f"{float(ref.get(f'CRVAL{axis}', 0.0)):.10g}.")
            for j in range(3):
                a, b = ref_m[axis - 1][j], h_m[axis - 1][j] * factor
                if abs(a - b) > _GRID_TOL_DELT * max(abs(a), abs(b), 1e-300):
                    return (f"{name} is not on the grid of {names[0]}: the increment of the "
                            f"{label} is {b:.10g}, not {a:.10g}.")
        # A velocity axis is only the same axis with the same rest frequency.
        for key in ("RESTFRQ", "RESTFREQ"):
            if key in ref and key in h:
                a, b = float(ref[key]), float(h[key])
                if abs(a - b) > 1e-6 * max(abs(a), abs(b), 1e-300):
                    return (f"{name} is not on the grid of {names[0]}: the rest frequency is "
                            f"{b:.10g}, not {a:.10g}.")
    return ""


class StackRefused(ValueError):
    """A stack the data cannot answer (cubes in different brightness units): a 422 with the
    reason, not a failed computation."""


def _parse_unit(text: str, lenient: bool = False):
    """An astropy unit for a FITS unit string, or None when astropy cannot read it. ``lenient``
    also tries the lower-cased text, for the unit of an axis (FITS writers say DEGREE, M/S)."""
    raw = (text or "").strip()
    if not raw:
        return None
    import astropy.units as u  # noqa: PLC0415
    for candidate in ((raw, raw.lower()) if lenient else (raw,)):
        try:
            unit = u.Unit(candidate, parse_strict="silent")
        except Exception:  # noqa: BLE001
            continue
        if not isinstance(unit, u.UnrecognizedUnit):
            return unit
    return None


def _unit_key(text: str) -> str:
    """A brightness unit in a form two spellings of one unit share ("Jy/beam" = "Jy / beam")."""
    raw = (text or "").strip()
    unit = _parse_unit(raw)
    return unit.to_string() if unit is not None else raw.lower().replace(" ", "")


_CELESTIAL_PREFIXES = ("RA--", "DEC-", "GLON", "GLAT", "ELON", "ELAT", "HLON", "HLAT",
                       "SLON", "SLAT", "TLON", "TLAT")


def _axis_unit_factor(ctype: str, unit_a: str, unit_b: str) -> tuple[float | None, str]:
    """How many units of ``unit_a`` one unit of ``unit_b`` is, on an axis of type ``ctype``,
    or (None, reason) when they are not the same quantity. The spellings are read as astropy
    reads units, case aside (deg, degree, DEGREE; m/s, M/S, km/s), and an empty unit on a
    celestial axis is degrees, as FITS says. Units astropy cannot read are the same only when
    they are the same text."""
    import astropy.units as u  # noqa: PLC0415
    celestial = ctype.strip().upper().startswith(_CELESTIAL_PREFIXES)

    def read(raw: str):
        unit = _parse_unit(raw, lenient=True)
        return u.deg if unit is None and celestial and not raw.strip() else unit

    ua, ub = read(unit_a), read(unit_b)
    if ua is None or ub is None:
        same = unit_a.strip().lower() == unit_b.strip().lower()
        return (1.0, "") if same else (None, "")
    try:
        return float(ub.to(ua, 1.0)), ""
    except u.UnitConversionError:
        return None, ""


def stack_unit_check(units: list[str], names: list[str]) -> None:
    """Refuse cubes whose BUNIT differ (a Jy/beam cube and a K cube would be stacked and
    labelled with the first one's unit). A cube with no BUNIT is not compared: nothing says
    what it is in. Raises StackRefused."""
    ref = next((i for i, un in enumerate(units) if un.strip()), None)
    if ref is None:
        return
    for k, un in enumerate(units):
        if k == ref or not un.strip():
            continue
        if _unit_key(un) != _unit_key(units[ref]):
            raise StackRefused(
                f"{names[k]} is in '{un.strip()}', {names[ref]} in '{units[ref].strip()}': "
                "cubes in different brightness units cannot be stacked.")


def stack_beam_notes(headers: list, names: list[str]) -> list[str]:
    """A note per cube whose beam (BMAJ, BMIN, BPA) differs from the first with a beam: the
    stack still runs, the notes go to the provenance."""
    ref = None
    notes: list[str] = []
    for h, name in zip(headers, names):
        if "BMAJ" not in h or "BMIN" not in h:
            continue
        beam = (float(h["BMAJ"]), float(h["BMIN"]), float(h.get("BPA", 0.0)))
        if ref is None:
            ref = (name, beam)
            continue
        a, b = ref[1], beam
        if (abs(a[0] - b[0]) > 0.01 * a[0] or abs(a[1] - b[1]) > 0.01 * a[1]
                or abs(a[2] - b[2]) > 1.0):
            notes.append(f"{name} has another beam than {ref[0]} "
                         f"({b[0] * 3600:.3g} x {b[1] * 3600:.3g} arcsec, not "
                         f"{a[0] * 3600:.3g} x {a[1] * 3600:.3g}): the stack mixes resolutions.")
    return notes


def stack_run_cube_info(path: str) -> dict[str, Any]:
    """What a cube stack needs to know of one cube before it runs: its 3-D header (axes
    renumbered 1-3) and shape."""
    ds = ScientificFitsDataset(path)
    hdul, raw = ds.open_memmap()
    try:
        shape = tuple(int(v) for v in ds.squeeze_to_3d(raw).shape)
    finally:
        hdul.close()
    # The sanitized header: celestial axes already in degrees (a cube that writes DEGREE or
    # arcsec is the same grid as one that writes deg).
    return {"header": cube_header(ds.sanitized_header, ds.axis_sizes), "shape": shape,
            "dataset": ds}


def check_stack_cubes(paths: list[str]) -> list[str]:
    """Refuse a cube stack of cubes that do not share their shape, their grid and their
    brightness unit, with the reason (ValueError). Returns the notes of a stack that can run
    (cubes of another beam)."""
    if len(paths) < 2:
        raise ValueError("Check two or more cubes to stack.")
    infos = [stack_run_cube_info(p) for p in paths]
    names = [Path(p).name for p in paths]
    shapes = [i["shape"] for i in infos]
    for k in range(1, len(paths)):
        if shapes[k] != shapes[0]:
            raise ValueError(
                f"{names[k]} is {shapes[k][2]} x {shapes[k][1]} x {shapes[k][0]} "
                f"(width x height x channels), not {shapes[0][2]} x {shapes[0][1]} x "
                f"{shapes[0][0]} like {names[0]}: cubes of another shape cannot be combined "
                "voxel by voxel.")
    reason = stack_grid_mismatch([i["header"] for i in infos], names)
    if reason:
        raise ValueError(reason)
    stack_unit_check([_bunit_of(i["dataset"]) for i in infos], names)
    return stack_beam_notes([i["dataset"].header for i in infos], names)


def worker_stack_cube(
    paths: list[str],
    output_path: str,
    method: str,
    weights: list[float] | None,
    weight_by: str = "uniform",
    run_key: str | None = None,
    stop_file: str | None = None,
) -> dict[str, Any]:
    """Combine N cubes of one grid voxel by voxel into one cube, written to ``output_path``.

    ``method`` is "mean", "median" or "weighted_mean" (``weights`` per cube, else from
    ``weight_by`` as for the stacked spectrum), blanks (NaN) ignored per voxel: a voxel
    no cube covers is blank. The cubes are read a slab of channels at a time (memory-mapped)
    and the result is written the same way, so a cube larger than memory stacks; the stop
    file is read between slabs. The cubes must share shape and grid (``check_stack_cubes``).
    ``run_key`` goes to the header (``VSSTKKEY``), the identity of the run."""
    from astropy.io import fits as _fits  # noqa: PLC0415

    if not paths:
        raise ValueError("No input paths supplied for stacking.")
    method, weight_by = _check_stack_method(method, weight_by)
    check_abort(stop_file)
    notes = check_stack_cubes(paths)

    datasets = [ScientificFitsDataset(p) for p in paths]
    handles = []
    try:
        cubes = []
        for ds in datasets:
            hdul, raw = ds.open_memmap()
            handles.append(hdul)
            cubes.append(ds.squeeze_to_3d(raw))
        nz, ny, nx = (int(v) for v in cubes[0].shape)
        n = len(cubes)

        w = None
        if method == "weighted_mean":
            spectra = None
            if not weights and weight_by in ("rms", "peak"):
                spectra = []
                for cube in cubes:
                    check_abort(stop_file)
                    spectra.append(_cube_mean_spectrum(cube))
            w = _stack_weights(spectra, n, weights, weight_by)

        header = cube_header(datasets[0].header, datasets[0].axis_sizes)
        _repair_celestial_units(datasets[0], header)
        header["BITPIX"] = -32
        drop_surplus_axis_keywords(header, 3)
        for key in ("BSCALE", "BZERO", "BLANK", "DATAMIN", "DATAMAX"):
            header.remove(key, ignore_missing=True)
        if run_key:
            header["VSSTKKEY"] = (str(run_key), "VisIVO cube stack run identity")
        names = ", ".join(Path(p).name for p in paths)
        # HISTORY cards hold 72 characters: a longer text goes over several cards.
        for text in [f"VisIVO cube stack ({method}) of {n} cubes: {names}"] + notes + (
                ["weights: " + ", ".join(f"{float(v):.6g}" for v in w)] if w is not None else []):
            for chunk in textwrap.wrap(text, 72, break_long_words=True) or [""]:
                header.add_history(chunk)
        shape = (nz, ny, nx)
        # The header of the output, written first; the data follow as slabs in a sparse file.
        # (astropy builds the NAXIS cards from the shape; the broadcast array is never read.)
        hdu = _fits.PrimaryHDU(data=np.broadcast_to(np.float32(0), shape), header=header)
        head = hdu.header.tostring(sep="", endcard=True, padding=True).encode("ascii")
        nbytes = nz * ny * nx * 4
        with open(output_path, "wb") as fh:
            fh.write(head)
            fh.truncate(len(head) + nbytes + (-nbytes) % 2880)

        out = np.memmap(output_path, dtype=">f4", mode="r+", offset=len(head), shape=shape)
        # The weighted mean holds more temporaries per slab (the weights broadcast, the masked
        # products) than the mean or the median.
        step = _stack_channels_per_slab(n, ny, nx, copies=8 if method == "weighted_mean" else 4)
        lo, hi, n_finite = np.inf, -np.inf, 0
        try:
            with warnings.catch_warnings():
                warnings.simplefilter("ignore", RuntimeWarning)   # a voxel blank in every cube
                for z0 in range(0, nz, step):
                    check_abort(stop_file)
                    z1 = min(nz, z0 + step)
                    slab = np.stack([np.asarray(c[z0:z1], dtype=np.float32) for c in cubes], axis=0)
                    if method == "median":
                        res = np.nanmedian(slab, axis=0)
                    elif method == "weighted_mean":
                        res = _weighted_channel_mean(slab.reshape(n, -1), w).reshape(slab.shape[1:])
                    else:
                        res = np.nanmean(slab, axis=0)
                    res = res.astype(np.float32)
                    out[z0:z1] = res
                    finite = res[np.isfinite(res)]
                    if finite.size:
                        lo, hi = min(lo, float(finite.min())), max(hi, float(finite.max()))
                        n_finite += int(finite.size)
            out.flush()
        finally:
            del out
    finally:
        for hdul in handles:
            hdul.close()
    if not n_finite:
        raise RuntimeError("The stack has no finite voxel: the cubes share no valid data.")
    return {
        "width": nx, "height": ny, "depth": nz,
        "scalar_type": "float32",
        "method": method,
        "n_cubes": n,
        "range_min": lo, "range_max": hi,
        "weights": [float(v) for v in w] if w is not None else [],
        "output_path": output_path,
        "note": " ".join(notes),
    }


# ── A-01: Aperture photometry ─────────────────────────────────────────────────


def _cube_and_spectral_axis(path: str):
    """Return (cube[spec,y,x] float view, hdul, spectral_axis_values, unit, ctype).

    Assumes NAXIS3 is the spectral axis (numpy axis 0 after squeeze) — the
    standard radio-cube layout.
    """
    from astropy.wcs import WCS  # noqa: PLC0415
    import astropy.units as u    # noqa: PLC0415

    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    cube = np.squeeze(raw)   # a view of the map; a ScaledArray stays lazy
    if cube.ndim != 3:
        hdul.close()
        raise ValueError("Spectral probe requires a 3-D cube.")
    nspec = cube.shape[0]
    try:
        wcs = WCS(dataset.header)
        if wcs.has_spectral and wcs.spectral.naxis == 1:
            world = u.Quantity(wcs.spectral.pixel_to_world(np.arange(nspec)))
            axis_vals = [float(v) for v in np.asarray(world.value)]
            unit = spectral_unit_spelling(str(world.unit))   # 'm / s' -> 'm/s' (#742)
            ctype = str(wcs.spectral.wcs.ctype[0] or "").strip()
        else:
            axis_vals, unit, ctype = list(range(nspec)), "pix", "CHANNEL"
    except Exception:  # noqa: BLE001 — WCS may be absent/odd
        axis_vals, unit, ctype = list(range(nspec)), "pix", "CHANNEL"
    return cube, hdul, axis_vals, unit, ctype


def _json_safe(values) -> list:
    return [None if not np.isfinite(v) else float(v) for v in values]


def worker_spectral_probe(path: str, x: float, y: float) -> dict[str, Any]:
    cube, hdul, axis_vals, unit, ctype = _cube_and_spectral_axis(path)
    try:
        xi, yi = int(round(x)), int(round(y))
        ny, nx = cube.shape[1], cube.shape[2]
        if not (0 <= yi < ny and 0 <= xi < nx):
            raise ValueError(f"pixel ({xi},{yi}) out of range ({nx}x{ny})")
        values = np.asarray(cube[:, yi, xi], dtype=float)
        return {
            "valid": True, "error": "", "x": xi, "y": yi,
            "spectral_axis": axis_vals, "spectral_unit": unit, "spectral_type": ctype,
            "values": _json_safe(values),
        }
    finally:
        hdul.close()


def worker_spectral_aperture(path: str, x: float, y: float, radius: float) -> dict[str, Any]:
    cube, hdul, axis_vals, unit, ctype = _cube_and_spectral_axis(path)
    try:
        ny, nx = cube.shape[1], cube.shape[2]
        yy, xx = np.ogrid[:ny, :nx]
        mask = (xx - x) ** 2 + (yy - y) ** 2 <= float(radius) ** 2
        npix = int(mask.sum())
        if npix == 0:
            raise ValueError("aperture covers no pixels")
        region = cube[:, mask]  # (nspec, npix)
        with warnings.catch_warnings():
            warnings.simplefilter("ignore", RuntimeWarning)
            values = np.nanmean(region, axis=1)
        return {
            "valid": True, "error": "", "x": float(x), "y": float(y),
            "radius": float(radius), "n_pix": npix,
            "spectral_axis": axis_vals, "spectral_unit": unit, "spectral_type": ctype,
            "values": _json_safe(values),
        }
    finally:
        hdul.close()


def _spectral_axis_of(dataset: ScientificFitsDataset, nspec: int):
    """(values, unit, ctype) of the spectral axis, channel numbers without one."""
    from astropy.wcs import WCS  # noqa: PLC0415
    import astropy.units as u    # noqa: PLC0415
    try:
        wcs = WCS(dataset.header)
        if wcs.has_spectral and wcs.spectral.naxis == 1:
            world = u.Quantity(wcs.spectral.pixel_to_world(np.arange(nspec)))
            return ([float(v) for v in np.asarray(world.value)], str(world.unit),
                    str(wcs.spectral.wcs.ctype[0] or "").strip())
    except Exception:  # noqa: BLE001 — WCS may be absent/odd
        pass
    return list(range(nspec)), "pix", "CHANNEL"


def worker_spectral_region(path: str, region: dict[str, Any], stop=None,
                           progress=None) -> dict[str, Any]:
    """Mean spectrum over every pixel of a 2-D region (image frame, 0-based
    full-resolution pixels) of a cube, read in bounded blocks (issue #499)."""
    from ..region_stats import Region, region_spectrum  # noqa: PLC0415

    if region.get("frame", "image") != "image":
        raise ValueError("Region must be in image (pixel) frame; convert it first.")
    dataset = ScientificFitsDataset(path)
    result = region_spectrum(path, Region(region), dataset.hdu_index, stop=stop,
                             progress=progress)
    if result["total_count"] == 0:
        raise ValueError("No pixels of the region are inside the cube.")
    axis, unit, ctype = _spectral_axis_of(dataset, result["nz"])
    return {
        "valid": True, "error": "", "shape": region.get("shape", ""),
        "n_pix": result["total_count"], "counts": result["counts"],
        "spectral_axis": axis, "spectral_unit": unit, "spectral_type": ctype,
        "bunit": dataset.intensity_unit, "values": result["values"],
    }


def _table_label(text: str) -> str:
    """A column label or comment value on one line, without the CSV separator."""
    return re.sub(r"[\x00-\x1f\x7f]+", " ", str(text)).replace(",", ";").strip()


def worker_spectrum_table(path: str, output_path: str, x: float, y: float,
                          radius: float = 0.0, fmt: str = "csv") -> dict[str, Any]:
    """The spectrum the headset shows, saved where the desktop can open it
    (issue #236): the one ``/v1/spectral/probe`` answers at pixel (x, y)
    (``radius`` 0), or ``/v1/spectral/aperture``'s mean over a circle of
    ``radius`` pixels, computed again here from the cube rather than taken
    from the page (as moment_fits and pv_fits do), so the file holds the
    backend's numbers.

    ``csv``: the desktop's own spectrum CSV (ProfileWidget::saveSpectrumCsv):
    a ``#`` preamble (dataset, pixel, samples), then ``<spectral label>,
    <intensity label>`` and one row per channel, blank channels as ``nan``.
    ``fits``: a binary table (CHANNEL, SPECTRAL, VALUE, with TUNITs) and the
    pixel, aperture and spectral type in its header. ``output_path`` is the
    route's reserved name (an empty placeholder file it made atomically),
    which this writes over."""
    from astropy.io import fits  # noqa: PLC0415

    if radius > 0:
        spec = worker_spectral_aperture(path, x, y, radius)
    else:
        spec = worker_spectral_probe(path, x, y)
    axis = np.asarray(spec["spectral_axis"], dtype=np.float64)
    values = np.asarray([np.nan if v is None else v for v in spec["values"]], dtype=np.float64)
    unit, ctype = str(spec.get("spectral_unit", "")), str(spec.get("spectral_type", ""))
    bunit = ScientificFitsDataset(path).intensity_unit
    name = Path(path).name
    xs, ys = spec["x"], spec["y"]
    n_pix = int(spec.get("n_pix", 1))
    if fmt == "csv":
        x_label = _table_label(f"{ctype} ({unit})" if ctype and unit else (ctype or unit or "Channel"))
        y_name = "Mean intensity" if radius > 0 else "Intensity"
        y_label = _table_label(f"{y_name} ({bunit})" if bunit else y_name)
        lines = ["# VisIVO spectrum export", f"# dataset: {_table_label(name)}",
                 f"# pixel:   ({xs}, {ys})"]
        if radius > 0:
            lines.append(f"# aperture: radius {float(radius):g} px, {n_pix} pixels (mean)")
        lines += [f"# samples: {len(values)}", f"{x_label},{y_label}"]
        lines += [f"{a:.12g},{v:.12g}" for a, v in zip(axis, values)]
        with open(output_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write("\n".join(lines) + "\n")
    elif fmt == "fits":
        cols = [fits.Column(name="CHANNEL", format="J", array=np.arange(len(values), dtype=np.int32)),
                fits.Column(name="SPECTRAL", format="D", unit=unit or None, array=axis),
                fits.Column(name="VALUE", format="D", unit=bunit or None, array=values)]
        hdu = fits.BinTableHDU.from_columns(cols, name="SPECTRUM")
        hdr = hdu.header
        hdr["SPECTYPE"] = (ctype[:68], "spectral axis type of the cube")
        hdr["XPIX"] = (float(xs), "0-based pixel x of the spectrum")
        hdr["YPIX"] = (float(ys), "0-based pixel y of the spectrum")
        hdr["RADIUS"] = (float(radius), "aperture radius (pixels); 0 = one pixel")
        hdr["NPIX"] = (n_pix, "pixels averaged")
        hdr["HISTORY"] = f"VisIVO spectrum of {name}"[:72]
        fits.HDUList([fits.PrimaryHDU(), hdu]).writeto(output_path, overwrite=True)
    else:
        raise ValueError(f"unknown table format {fmt!r}")
    finite = values[np.isfinite(values)]
    return {
        "output_path": output_path, "n_channels": int(len(values)),
        "spectral_unit": unit, "spectral_type": ctype, "bunit": bunit,
        "x": float(xs), "y": float(ys), "radius": float(radius), "n_pix": n_pix,
        "range_min": float(finite.min()) if finite.size else 0.0,
        "range_max": float(finite.max()) if finite.size else 0.0,
    }


def _half_max_sigma(x: np.ndarray, resid: np.ndarray, i_peak: int, dx: float) -> float:
    """Gaussian sigma implied by the half-maximum width of the feature at
    ``i_peak`` (``x`` sorted ascending), never narrower than one channel.

    Starting the width from the data rather than from the axis span keeps a
    narrow line on a wide spectrum from settling into a broad shallow minimum
    (issue #416: a 1.9 km/s C18O line on a 200 km/s window fitted as a negative
    8 km/s dip when started at span/6)."""
    half = 0.5 * abs(float(resid[i_peak]))
    sign = 1.0 if resid[i_peak] >= 0 else -1.0
    lo = hi = i_peak
    while lo > 0 and sign * resid[lo - 1] >= half:
        lo -= 1
    while hi < resid.size - 1 and sign * resid[hi + 1] >= half:
        hi += 1
    width = max(float(x[hi] - x[lo]) + dx, dx)
    return width / (2.0 * np.sqrt(2.0 * np.log(2.0)))


#: Evaluations allowed to each start of the line fit; the chosen start is then
#: refined with the full budget, so a dozen starts do not cost a dozen full fits.
_START_MAXFEV = 3000


def _channel_width(x: np.ndarray) -> float:
    """Median channel spacing of an ascending axis (1 when it has none)."""
    steps = np.diff(x)
    steps = steps[steps > 0]
    return float(np.median(steps)) if steps.size else 1.0


def _starting_centres(resid: np.ndarray) -> list[tuple[int, float]]:
    """``(index, amplitude)`` starts for the line centre: the strongest
    channel of the residual and of its boxcar smoothings over 3, 9 and 27
    channels. A single spike outshines a broad line channel by channel but
    not once both are smoothed, so the broad line also gets a start."""
    out: list[tuple[int, float]] = []
    for k in (1, 3, 9, 27):
        if k > resid.size:
            break
        sm = resid if k == 1 else np.convolve(resid, np.ones(k) / k, mode="same")
        i = int(np.argmax(np.abs(sm)))
        if all(abs(i - j) > max(1, k // 2) for j, _ in out):
            out.append((i, float(sm[i])))
    return out


def _starting_sigmas(x: np.ndarray, resid: np.ndarray, i_peak: int) -> list[float]:
    """Starting widths tried by the line fit: the half-maximum estimate, a few
    channels and span/6. Which local minimum a single start finds can flip
    with a one-pixel shift of the region, so the lowest chi-square wins."""
    dx = _channel_width(x)
    span = float(x[-1] - x[0]) or 1.0
    out: list[float] = []
    for s in (_half_max_sigma(x, resid, i_peak, dx), 3.0 * dx, span / 6.0):
        if s > 0 and np.isfinite(s) and all(abs(s - t) > 0.05 * t for t in out):
            out.append(float(s))
    return out


def worker_line_fit(
    values: list[float],
    axis: list[float],
    with_baseline: bool = True,
    x_min: float | None = None,
    x_max: float | None = None,
    components: list[dict[str, Any]] | None = None,
    baseline: str | None = None,
    noise: float | None = None,
) -> dict[str, Any]:
    """Fit a single Gaussian (+ optional linear baseline) to a 1-D spectrum.

    With ``components`` (1 to 8 Gaussian or Lorentzian lines, see
    :func:`line_components.fit_components`) and a ``baseline`` (``none``,
    ``constant`` or ``linear``) this is the many-component fit of issue #492
    instead, and ``with_baseline`` is ignored; the answer then has the shape
    that function documents. ``noise`` is its per-channel sigma for chi2.

    Returns the fitted peak, line centre, σ and FWHM (in the supplied axis
    units), the integrated line flux (amp·σ·√(2π)), the baseline coefficients,
    the continuum level under the line, an equivalent width when a continuum is
    present, and the residual RMS. Works for emission (positive amp) and
    absorption (negative amp) lines.

    Every start (strongest channel of the residual and of its 3/9/27-channel
    smoothings, times the starting widths of :func:`_starting_sigmas`) is
    fitted; the lowest-chi-square solution that is resolved (sigma at least
    half a channel) and centred inside the data wins, the lowest overall
    with ``fit_warning`` set when none is.

    ``x_min``/``x_max`` (axis units, either may be omitted, order free) restrict
    the fit to a window, e.g. the range shown in the profiler, so an edge spike
    or a second line outside it cannot capture the fit.
    """
    try:
        from scipy.optimize import curve_fit  # noqa: PLC0415
    except ImportError as exc:  # pragma: no cover
        raise ImportError("scipy is required for spectral line fitting.") from exc
    from .line_components import fit_components, select_window  # noqa: PLC0415

    if components is not None:
        return fit_components(values, axis, components, baseline or "linear",
                              x_min, x_max, noise)
    x, y = select_window(axis, values, x_min, x_max)
    # Without a baseline only the 3 Gaussian parameters are free. Keeping the
    # two baseline terms in the model while ignoring them (as this used to) left
    # two zero Jacobian columns: 4 samples could not be fitted at all and any
    # larger fit had a singular covariance, so no uncertainty was available.
    n_params = 5 if with_baseline else 3
    # One more sample than parameters: with zero degrees of freedom the fit
    # interpolates the data, the residual variance is undefined and every
    # uncertainty comes back unavailable (5 samples with a baseline did that).
    min_samples = n_params + 1
    if x.size < min_samples:
        raise ValueError(
            f"Need at least {min_samples} finite samples to fit a Gaussian line"
            + (" with a linear baseline" if with_baseline else "")
            + (" inside the fit window." if (x_min is not None or x_max is not None)
               else "."))

    base0 = float(np.median(y)) if with_baseline else 0.0
    resid0 = y - base0
    dx = _channel_width(x)

    def gaussian(xx, amp, mu, sigma):
        return amp * np.exp(-((xx - mu) ** 2) / (2.0 * sigma * sigma))

    def model(xx, amp, mu, sigma, a, b):
        return a + b * xx + gaussian(xx, amp, mu, sigma)

    fit_model = model if with_baseline else gaussian
    best = None
    best_resolved = None
    last_exc: Exception | None = None
    for i_peak, amp0 in _starting_centres(resid0):
        for sigma0 in _starting_sigmas(x, resid0, i_peak):
            p0 = [amp0 or float(resid0[i_peak]), float(x[i_peak]), sigma0, base0, 0.0][:n_params]
            try:
                popt_i, pcov_i = curve_fit(fit_model, x, y, p0=p0, maxfev=_START_MAXFEV)
            except Exception as exc:  # noqa: BLE001
                last_exc = exc
                continue
            chi2 = float(np.sum((y - fit_model(x, *popt_i)) ** 2))
            if not np.isfinite(chi2):
                continue
            if best is None or chi2 < best[0]:
                best = (chi2, popt_i, pcov_i)
            resolved = (abs(float(popt_i[2])) >= 0.5 * dx
                        and x[0] <= float(popt_i[1]) <= x[-1])
            if resolved and (best_resolved is None or chi2 < best_resolved[0]):
                best_resolved = (chi2, popt_i, pcov_i)
    if best is None:
        raise ValueError(
            f"Gaussian line fit did not converge: {last_exc}") from last_exc
    fit_warning = ""
    if best_resolved is None:
        fit_warning = (
            "No start converged to a resolved line inside the fitted range: the "
            "best solution is narrower than half a channel or centred outside the "
            "data, so its peak, width and integral are unreliable (a spike or "
            "noise). Restrict the fit window to the line.")
    _, popt, pcov = best_resolved or best
    try:
        popt, pcov = curve_fit(fit_model, x, y, p0=list(popt), maxfev=20000)
    except Exception:  # noqa: BLE001
        pass

    if with_baseline:
        amp, mu, sigma, a, b = (float(v) for v in popt)
    else:
        # The baseline is fixed at zero, not fitted: report it as 0 so the
        # response shape is unchanged (there is no baseline error field).
        amp, mu, sigma = (float(v) for v in popt)
        a, b = 0.0, 0.0
    if sigma < 0:
        # The model depends on sigma² only, so the fit may land on -sigma. The
        # reported width is |sigma|; reparametrise the covariance to match
        # (J·C·J with J = diag(1, 1, -1, 1, 1)), otherwise every covariance
        # with sigma, the amplitude-width term of the flux error included, has
        # the wrong sign.
        pcov = np.array(pcov, dtype=np.float64, copy=True)
        pcov[2, :] *= -1.0
        pcov[:, 2] *= -1.0
    sigma = abs(sigma)
    fwhm_factor = 2.0 * np.sqrt(2.0 * np.log(2.0))
    fwhm = fwhm_factor * sigma
    integrated = amp * sigma * np.sqrt(2.0 * np.pi)
    continuum = (a + b * mu) if with_baseline else 0.0
    ew = float(integrated / continuum) if (with_baseline and continuum) else None
    resid = y - fit_model(x, *popt)
    rms = float(np.std(resid))

    # R-23: curve_fit's covariance assumes independent channels. Inflate it by the
    # measured effective-sample factor so EVERY error below — the diagonal ones and
    # the propagated integrated flux alike — carries the same correction. F = 1 on
    # an uncorrelated spectrum, so this is a no-op there.
    corr_factor = effective_sample_factor(resid)
    pcov = np.asarray(pcov, dtype=np.float64) * corr_factor
    # A large factor has two very different causes and this estimator cannot tell
    # them apart: genuinely correlated channels, or a model that does not fit —
    # an unresolved second component, broad wings, a standing-wave baseline, a
    # window that clips the line. In the second case wider error bars are not the
    # honest answer, a better model is. Say so rather than letting an inflated
    # error read as a considered result.
    corr_note = (
        "Residual autocorrelation is high (F = %.1f), so the reported errors are "
        "inflated by %.1fx. That is correct for spectrally smoothed data, but the "
        "same signature is produced by a model that does not fit - an unresolved "
        "component, broad wings, a curved baseline, or a window that clips the "
        "line. Inspect the residuals before trusting the widened errors."
        % (corr_factor, np.sqrt(corr_factor))
        # F = 2.25 is a 1.5x inflation — already material, and comfortably clear of
        # finite-sample noise: over 500 white-noise fits of this length the measured
        # F peaked at 1.91 and never reached the threshold.
        if corr_factor >= 2.25 else ""
    )

    # R-08: 1-sigma parameter uncertainties from the fit covariance. Undefined
    # (inf) for a perfect fit → reported as None. p order: [amp, mu, sigma(, a, b)].
    with np.errstate(invalid="ignore"):
        perr = np.sqrt(np.diag(pcov))
    perr = [float(e) if np.isfinite(e) else None for e in perr]
    amp_err, mu_err, sigma_err = perr[:3]
    fwhm_err = float(sigma_err * fwhm_factor) if sigma_err is not None else None
    # I = amp·σ·√(2π): full-covariance propagation over params [amp, mu, sigma,
    # a, b]. dI/dA = I/amp, dI/dσ = I/σ. Keeps the amp–σ covariance.
    integrated_err = (
        covariance_propagate(
            pcov, (0, 2),
            (integrated / amp if amp else 0.0,
             integrated / sigma if sigma else 0.0),
        )
        if integrated else None
    )

    return {
        "peak": amp,
        "peak_err": amp_err,
        "center": mu,
        "center_err": mu_err,
        "sigma": sigma,
        "sigma_err": sigma_err,
        "fwhm": float(fwhm),
        "fwhm_err": fwhm_err,
        "integrated_flux": float(integrated),
        "integrated_flux_err": integrated_err,
        "continuum": float(continuum),
        "equivalent_width": ew,
        "baseline": [a, b],
        "rms": rms,
        "n_points": int(x.size),
        # Surfaced so a user can see WHY the errors are what they are, and audit
        # them: 1.0 means the channels looked independent.
        "spectral_correlation_factor": float(corr_factor),
        "spectral_correlation_note": corr_note,
        "fit_warning": fit_warning,
    }
