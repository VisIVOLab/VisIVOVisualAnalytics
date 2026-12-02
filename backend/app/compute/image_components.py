"""Several elliptical Gaussian components, plus an optional background, fitted
to a region of an image (issue #493).

This is the many-component form of ``worker_gauss_fit_2d`` (photometry.py),
which fits ONE source in a box around a sky position. Everything that makes
that fit trustworthy is reused here, not rewritten: the plane selection
(``_select_image_plane``, now able to read a window of a large image), the
PA-aware beam deconvolution (``_deconvolve_gaussian_beam``), the beam position
angle in the image's pixel frame (``_sky_axes_in_pixel_frame``), the beam
area, the correlated-noise error measurement (``empirical_fit_errors``) and the
full-covariance propagation of the integrated flux.

Each component is ``amp * exp(-r^2/2)`` with ``r`` measured along an ellipse of
sigmas ``sig_a`` (along the angle ``theta``, counter-clockwise from +x in
pixels) and ``sig_b`` (across it). Parameters are fitted in pixels of the
window, relative to its corner, and in units of the strongest component's
amplitude (a Jy/beam of 1e-3 against pixels of 100 would otherwise leave the
optimiser blind), and reported in arcsec, degrees East of North and the
image's own unit.

A region is a canonical image-frame region (``app.region_stats.Region``): the
pixels whose centre is inside it are fitted, the rest of its bounding box is
only drawn in the model and residual products.
"""
from __future__ import annotations

import re
import warnings
from typing import Any

import numpy as np

from ..fits_dataset import ScientificFitsDataset
from ._common import beam_area_pixels, covariance_propagate, is_per_beam_bunit
from .photometry import (
    _deconvolve_gaussian_beam,
    _select_image_plane,
    _sky_axes_in_pixel_frame,
    empirical_fit_errors,
)

MAX_COMPONENTS = 8
BACKGROUNDS = ("none", "constant", "plane")
ERROR_METHODS = ("empirical", "covariance")
#: A region larger than this has to be narrowed: the fit would not finish in
#: a useful time and its products would be as large as the image.
MAX_FIT_PIXELS = 4_000_000
#: Without a region the whole image is fitted when it is no larger than this.
MAX_WHOLE_IMAGE_PIXELS = 1_000_000
#: Largest margin read around the region for the noise measurement.
_MAX_NOISE_MARGIN = 1500
_FWHM_PER_SIGMA = 2.0 * np.sqrt(2.0 * np.log(2.0))
_MIN_SIGMA_PX = 0.3
_MC_DRAWS = 300
#: A width within this fraction of its bound counts as stuck on it.
_LIMIT_TOLERANCE = 1e-4
_SHAPE = 6                       # parameters per component
_COMPONENT_KEYS = ("x", "y", "peak", "major_fwhm_arcsec", "minor_fwhm_arcsec", "pa_deg")
_FIX_KEYS = {"x": "fix_x", "y": "fix_y", "peak": "fix_peak", "major_fwhm_arcsec": "fix_major",
             "minor_fwhm_arcsec": "fix_minor", "pa_deg": "fix_pa"}


# ── Request validation ───────────────────────────────────────────────────────

def _finite(raw: dict[str, Any], key: str, index: int) -> float | None:
    value = raw.get(key)
    if value is None:
        return None
    value = float(value)
    if not np.isfinite(value):
        raise ValueError(f"Component {index + 1}: {key} must be a finite number.")
    return value


class _Spec:
    """One validated component request: starting values (any may be absent)
    and which of them are held fixed."""

    def __init__(self, raw: dict[str, Any], index: int):
        self.values = {k: _finite(raw, k, index) for k in _COMPONENT_KEYS}
        if self.values["x"] is None or self.values["y"] is None:
            raise ValueError(f"Component {index + 1}: x and y (pixels) are needed.")
        for k in ("major_fwhm_arcsec", "minor_fwhm_arcsec"):
            if self.values[k] is not None and self.values[k] <= 0:
                raise ValueError(f"Component {index + 1}: {k} must be positive.")
        self.fixed = {k: bool(raw.get(flag, False)) for k, flag in _FIX_KEYS.items()}
        for k, is_fixed in self.fixed.items():
            if is_fixed and self.values[k] is None:
                raise ValueError(f"Component {index + 1}: {k} is fixed but has no value.")


def _parse_background(raw: Any) -> tuple[str, dict[str, float | None], bool]:
    if raw is None:
        return "none", {}, False
    if isinstance(raw, str):
        raw = {"kind": raw}
    kind = str(raw.get("kind", "none")).lower()
    if kind not in BACKGROUNDS:
        raise ValueError(f"background must be one of {', '.join(BACKGROUNDS)}.")
    values = {}
    for key in ("c0", "cx", "cy"):
        v = raw.get(key)
        if v is not None and not np.isfinite(float(v)):
            raise ValueError(f"background {key} must be a finite number.")
        values[key] = None if v is None else float(v)
    return kind, values, bool(raw.get("fixed", False))


# ── Model ────────────────────────────────────────────────────────────────────

_PER_BEAM_SUFFIX = re.compile(r"\s*/\s*beam(?:-1)?|\s+beam-1", re.IGNORECASE)


def _flux_unit_of_per_beam(bunit: str) -> str:
    """The unit of an integral of a per-beam brightness once divided by the beam
    area: "Jy/beam" (in any case or spelling) gives "Jy", "Jy/beam m/s" gives "Jy m/s"."""
    stripped = _PER_BEAM_SUFFIX.sub("", bunit).strip()
    return "Jy" if not stripped or stripped.lower() == "jy" else stripped


def _gaussian(x, y, amp, x0, y0, sig_a, sig_b, theta):
    c, s = np.cos(theta), np.sin(theta)
    dx, dy = x - x0, y - y0
    u = dx * c + dy * s
    v = -dx * s + dy * c
    return amp * np.exp(-0.5 * ((u / sig_a) ** 2 + (v / sig_b) ** 2))


def _background(kind: str, x, y, coeffs, x_ref: float, y_ref: float):
    if kind == "none":
        return 0.0
    if kind == "constant":
        return coeffs[0]
    return coeffs[0] + coeffs[1] * (x - x_ref) + coeffs[2] * (y - y_ref)


class _Problem:
    """The fit on the masked pixels of the window: model, free parameters,
    bounds. Pixel coordinates are relative to the window's corner."""

    def __init__(self, x, y, data, n_comp, kind, x_ref, y_ref, y_scale, window_size):
        self.x, self.y, self.data = x, y, data
        self.n_comp, self.kind = n_comp, kind
        self.x_ref, self.y_ref = x_ref, y_ref
        self.y_scale = y_scale
        self.n_bg = {"none": 0, "constant": 1, "plane": 3}[kind]
        self.size = n_comp * _SHAPE + self.n_bg
        w, h = window_size
        reach = float(max(w, h))
        lo, hi = [], []
        for _ in range(n_comp):
            lo += [-np.inf, -0.5 * reach, -0.5 * reach, _MIN_SIGMA_PX, _MIN_SIGMA_PX, -np.inf]
            hi += [np.inf, w + 0.5 * reach, h + 0.5 * reach, reach, reach, np.inf]
        lo += [-np.inf] * self.n_bg
        hi += [np.inf] * self.n_bg
        self.lo, self.hi = np.array(lo), np.array(hi)

    def with_data(self, data: np.ndarray) -> "_Problem":
        """The same problem on other values of the same pixels (a refit of
        the model injected into noise)."""
        other = object.__new__(_Problem)
        other.__dict__.update(self.__dict__)
        other.data = data
        return other

    def model(self, p: np.ndarray, x=None, y=None) -> np.ndarray:
        x = self.x if x is None else x
        y = self.y if y is None else y
        out = np.zeros(np.shape(x), dtype=np.float64)
        for k in range(self.n_comp):
            out = out + _gaussian(x, y, *p[k * _SHAPE:(k + 1) * _SHAPE])
        bg = p[self.n_comp * _SHAPE:]
        if self.kind != "none":
            # The plane's slope is per pixel in data units, scaled with the data.
            out = out + _background(self.kind, x, y, bg, self.x_ref, self.y_ref)
        return out


def _fit(problem: _Problem, p_init: np.ndarray, free: np.ndarray,
         max_nfev: int = 300) -> tuple[np.ndarray, np.ndarray | None, bool, int]:
    """Least squares on the free parameters. Returns the full parameter vector,
    its covariance in the same (scaled) units (None when it cannot be formed),
    whether the optimiser converged, and the number of evaluations."""
    from scipy.optimize import least_squares  # noqa: PLC0415

    p_full = np.array(p_init, dtype=np.float64)
    idx = np.flatnonzero(free)

    def residual(q):
        p = p_full.copy()
        p[idx] = q
        return problem.model(p) - problem.data

    q0 = np.clip(p_full[idx], problem.lo[idx] + 1e-9, problem.hi[idx] - 1e-9)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        sol = least_squares(residual, q0, bounds=(problem.lo[idx], problem.hi[idx]),
                            method="trf", x_scale="jac", max_nfev=max_nfev)
    p_full[idx] = sol.x
    n, k = problem.data.size, idx.size
    cov = None
    if n > k:
        jac = sol.jac
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            try:
                inv = np.linalg.inv(jac.T @ jac)
            except np.linalg.LinAlgError:
                inv = np.linalg.pinv(jac.T @ jac)
        s2 = float(np.sum(sol.fun ** 2) / (n - k))
        cov_free = inv * s2
        if np.all(np.isfinite(cov_free)):
            cov = np.zeros((problem.size, problem.size))
            cov[np.ix_(idx, idx)] = cov_free
    return p_full, cov, bool(sol.success), int(sol.nfev)


# ── Starting values ──────────────────────────────────────────────────────────

def find_peaks(data: np.ndarray, valid: np.ndarray, count: int, smooth_sigma: float,
               separation: float) -> list[tuple[float, float, float]]:
    """The ``count`` brightest local maxima of ``data`` (where ``valid``) as
    ``(x, y, smoothed value)``, at least ``separation`` pixels apart. The image
    is smoothed by ``smooth_sigma`` first so noise spikes do not win."""
    from scipy import ndimage  # noqa: PLC0415

    filled = np.where(valid, data, np.nan)
    med = float(np.nanmedian(filled)) if np.any(valid) else 0.0
    smooth = ndimage.gaussian_filter(np.where(valid, data, med), max(smooth_sigma, 0.5),
                                     mode="nearest")
    size = int(max(3, 2 * round(separation / 2) + 1))
    is_max = (ndimage.maximum_filter(smooth, size=size, mode="nearest") == smooth) & valid
    ys, xs = np.nonzero(is_max)
    order = np.argsort(smooth[ys, xs])[::-1]
    picked: list[tuple[float, float, float]] = []
    for i in order:
        x, y = float(xs[i]), float(ys[i])
        if all(np.hypot(x - px, y - py) >= separation for px, py, _ in picked):
            picked.append((x, y, float(smooth[ys[i], xs[i]])))
        if len(picked) >= count:
            break
    return picked


def _params_at_limit(problem: _Problem, p: np.ndarray, free: np.ndarray, k: int,
                     window: tuple[int, int]) -> list[str]:
    """Which of component ``k``'s fitted parameters ended on a fit limit: a
    width on the smallest or largest the fit allows, a position on the edge
    of the window (or past it). Such a fit did not find a source, and a
    spread measured from refits that all stop on the same limit is zero, so
    the caller reports no error for these."""
    base = k * _SHAPE
    found: list[str] = []
    for name, j, size in (("x", 1, window[0]), ("y", 2, window[1])):
        if not free[base + j]:
            continue
        edge = min(1.0, 0.25 * size)
        if p[base + j] <= edge or p[base + j] >= size - 1 - edge:
            found.append(name)
    # The two widths are named by their slot: which is the major axis is
    # only known once the fit is sorted (see the results loop).
    for name, j in (("width_a", 3), ("width_b", 4)):
        i = base + j
        if not free[i]:
            continue
        width = abs(p[i])
        if width - problem.lo[i] <= _LIMIT_TOLERANCE * problem.lo[i] \
                or problem.hi[i] - width <= _LIMIT_TOLERANCE * problem.hi[i]:
            found.append(name)
    return found


def _at_limit_sentence(index: int, names: list[str]) -> str:
    """One warning for a component that sits on fit limits."""
    parts = []
    widths = [n for n in names if n in ("major", "minor")]
    if len(widths) == 2:
        parts.append("major and minor width at the fit limit")
    elif widths:
        parts.append(f"{widths[0]} width at the fit limit")
    where = [n for n in names if n in ("x", "y")]
    if where:
        parts.append(f"{' and '.join(where)} position at the image edge")
    text = f"component {index + 1}: {'; '.join(parts)}"
    if widths:
        return f"{text} — the fit did not converge on a source, so it has no errors."
    return f"{text} — that position has no error."


def _sky_to_pixel_angle(pa_sky_deg: float, north: float, hand: float) -> float:
    return north + hand * np.radians(pa_sky_deg)


def _pixel_to_sky_angle(theta: float, north: float, hand: float) -> float:
    """Position angle East of North, degrees in [0, 180), of an axis at ``theta``."""
    return float(np.degrees(hand * (theta - north)) % 180.0)


# ── Geometry of the sky ──────────────────────────────────────────────────────

class _Sky:
    """The image's celestial WCS at the fitted region, for sizes, angles and
    positions."""

    def __init__(self, dataset: ScientificFitsDataset, x_ref: float, y_ref: float):
        from astropy.coordinates import SkyCoord  # noqa: PLC0415

        from app.regions import celestial_frame, native_frame_name  # noqa: PLC0415

        wcs = dataset.wcs
        if wcs is None or not wcs.has_celestial:
            raise ValueError("The image has no celestial coordinates: sizes and angles "
                             "cannot be given on the sky.")
        self.celestial = wcs.celestial
        self.scale = dataset.spatial_pixel_scale_arcsec()
        if not self.scale > 0:
            raise ValueError("Pixel scale is zero or negative.")
        try:
            frame = celestial_frame(self.celestial)
        except ValueError:
            frame = None
        self.frame = frame
        try:
            self.frame_name = native_frame_name(self.celestial) if frame is not None else ""
        except ValueError:
            self.frame_name = ""
        lon, lat = self.celestial.all_pix2world([[x_ref, y_ref]], 0)[0]
        self.position = SkyCoord(lon, lat, unit="deg", frame=frame if frame is not None else "icrs")
        self.north, self.hand = _sky_axes_in_pixel_frame(self.celestial, self.position)

    def world(self, x: float, y: float) -> dict[str, Any]:
        from astropy.coordinates import SkyCoord  # noqa: PLC0415

        lon, lat = (float(v) for v in self.celestial.all_pix2world([[x, y]], 0)[0])
        out: dict[str, Any] = {"lon_deg": lon, "lat_deg": lat, "frame": self.frame_name}
        try:
            icrs = SkyCoord(lon, lat, unit="deg",
                            frame=self.frame if self.frame is not None else "icrs").icrs
            out["ra_deg"], out["dec_deg"] = float(icrs.ra.deg), float(icrs.dec.deg)
        except Exception:  # noqa: BLE001 - a frame astropy cannot take to ICRS
            out["ra_deg"] = out["dec_deg"] = None
        return out


# ── The worker ───────────────────────────────────────────────────────────────

def worker_image_fit(
    path: str,
    channel: int | None,
    region: dict[str, Any] | None,
    components: list[dict[str, Any]] | None,
    auto_components: int = 0,
    background: Any = None,
    error_method: str = "empirical",
    pixel_origin: tuple[int, int] = (0, 0),
) -> dict[str, Any]:
    """Fit Gaussian components to a region of an image or of one plane of a cube.

    ``region`` is image-frame (0-based pixels of the file); ``pixel_origin`` is
    added to the file's pixel indices before they are compared with the region
    and the components' x, y, which is how a viewer whose pixels start
    elsewhere than the file's (a moment cropped out of a cube) asks in its own.
    ``components`` are starting guesses (see ``_Spec``); with none,
    ``auto_components`` of the brightest peaks of the region are used.
    """
    from ..region_stats import Region  # noqa: PLC0415

    specs = [_Spec(c, i) for i, c in enumerate(components or [])]
    n_auto = int(auto_components or 0)
    if not specs and not 1 <= n_auto <= MAX_COMPONENTS:
        raise ValueError(f"Give the components to fit, or between 1 and {MAX_COMPONENTS} "
                         f"to find automatically.")
    if len(specs) > MAX_COMPONENTS:
        raise ValueError(f"At most {MAX_COMPONENTS} components can be fitted at once.")
    kind, bg_start, bg_fixed = _parse_background(background)
    if error_method not in ERROR_METHODS:
        raise ValueError(f"error_method must be one of {', '.join(ERROR_METHODS)}.")

    dataset = ScientificFitsDataset(path)
    ox, oy = int(pixel_origin[0]), int(pixel_origin[1])
    from ..brick_pyramid import source_shape  # noqa: PLC0415

    _nz, ny, nx = (int(v) for v in source_shape(path, dataset.hdu_index))

    # ── The window to read ──────────────────────────────────────────────────
    reg = Region(region) if region else None
    if reg is not None and reg.shape == "image":
        reg = None
    if reg is not None:
        bx0, bx1, by0, by1 = reg.bounds()
    else:
        if nx * ny > MAX_WHOLE_IMAGE_PIXELS:
            raise ValueError("Select a region around the sources first: the image is too "
                             "large to fit whole.")
        bx0, bx1, by0, by1 = ox, ox + nx - 1, oy, oy + ny - 1
    # To the file's own pixels, clipped to the plane.
    fx0, fx1 = max(0, bx0 - ox), min(nx - 1, bx1 - ox)
    fy0, fy1 = max(0, by0 - oy), min(ny - 1, by1 - oy)
    if fx1 < fx0 or fy1 < fy0:
        raise ValueError("The region is outside the image.")
    w, h = fx1 - fx0 + 1, fy1 - fy0 + 1
    if w * h > MAX_FIT_PIXELS:
        raise ValueError(f"The region is {w} x {h} pixels: narrow it to at most "
                         f"{MAX_FIT_PIXELS:,} pixels.")
    margin = int(min(max(6 * max(w, h), 256), _MAX_NOISE_MARGIN)) \
        if error_method == "empirical" else 0
    rx0, rx1 = max(0, fx0 - margin), min(nx, fx1 + 1 + margin)
    ry0, ry1 = max(0, fy0 - margin), min(ny, fy1 + 1 + margin)

    hdul, raw = dataset.open_memmap()
    try:
        padded, resolved_channel, stokes = _select_image_plane(
            dataset, raw, channel, window=(rx0, rx1, ry0, ry1))
    finally:
        hdul.close()
    # The fitted window inside the padded read.
    wx0, wy0 = fx0 - rx0, fy0 - ry0
    data = np.array(padded[wy0:wy0 + h, wx0:wx0 + w], dtype=np.float64)
    yy, xx = np.mgrid[0:h, 0:w]
    in_region = np.ones((h, w), dtype=bool) if reg is None else \
        reg.mask(xx + fx0 + ox, yy + fy0 + oy)
    valid = in_region & np.isfinite(data)
    if int(valid.sum()) < 12:
        raise ValueError("Too few valid pixels in the region to fit.")

    sky = _Sky(dataset, fx0 + 0.5 * (w - 1), fy0 + 0.5 * (h - 1))
    beam = dataset.beam_for_channel(resolved_channel)
    have_beam = bool(beam.major and beam.minor and beam.major > 0 and beam.minor > 0)
    beam_maj_px = beam.major * 3600.0 / sky.scale if have_beam else None
    beam_min_px = beam.minor * 3600.0 / sky.scale if have_beam else None
    beam_theta = sky.north + sky.hand * np.radians(beam.pa or 0.0) if have_beam else 0.0
    fallback_fwhm_px = beam_maj_px if have_beam else 3.0

    # ── Starting values ─────────────────────────────────────────────────────
    values = np.where(valid, data, np.nan)
    bg_guess = float(np.nanmedian(values))
    peak_scale = float(np.nanmax(np.abs(values - bg_guess)))
    if not peak_scale > 0:
        raise ValueError("The region is flat: there is nothing to fit.")
    notes: list[str] = []
    starts: list[dict[str, Any]] = []
    # Component x, y arrive in the viewer's pixels (file pixel + origin).
    if specs:
        for s in specs:
            v = s.values
            x = v["x"] - ox - fx0
            y = v["y"] - oy - fy0
            xi = int(np.clip(round(x), 0, w - 1))
            yi = int(np.clip(round(y), 0, h - 1))
            peak = v["peak"] if v["peak"] is not None else \
                (float(data[yi, xi]) - bg_guess if np.isfinite(data[yi, xi]) else peak_scale)
            major = v["major_fwhm_arcsec"] / sky.scale if v["major_fwhm_arcsec"] else fallback_fwhm_px
            minor = v["minor_fwhm_arcsec"] / sky.scale if v["minor_fwhm_arcsec"] else \
                (min(major, beam_min_px) if (have_beam and not v["major_fwhm_arcsec"]) else major)
            theta = _sky_to_pixel_angle(v["pa_deg"], sky.north, sky.hand) \
                if v["pa_deg"] is not None else (beam_theta if have_beam else 0.0)
            fixed = dict(s.fixed)
            if minor > major:
                # The axes were given the other way round: the ellipse is the
                # same turned a quarter, and a fixed width stays with its axis.
                major, minor = minor, major
                theta += np.pi / 2
                fixed["major_fwhm_arcsec"], fixed["minor_fwhm_arcsec"] = \
                    fixed["minor_fwhm_arcsec"], fixed["major_fwhm_arcsec"]
            starts.append({"x": x, "y": y, "peak": peak, "major": major, "minor": minor,
                           "theta": theta, "fixed": fixed})
    else:
        sep = max(fallback_fwhm_px, 3.0)
        peaks = find_peaks(data, valid, n_auto, smooth_sigma=max(fallback_fwhm_px / 2.355, 1.0),
                           separation=sep)
        if not peaks:
            raise ValueError("No peak found in the region.")
        if len(peaks) < n_auto:
            notes.append(f"Only {len(peaks)} separate peak(s) found in the region; "
                         f"{n_auto} were asked for.")
        for x, y, smoothed in peaks:
            starts.append({"x": x, "y": y, "peak": smoothed - bg_guess,
                           "major": fallback_fwhm_px,
                           "minor": min(beam_min_px, fallback_fwhm_px) if have_beam
                           else fallback_fwhm_px,
                           "theta": beam_theta, "fixed": {}})
    n_comp = len(starts)
    y_scale = max(max(abs(s["peak"]) for s in starts), 1e-30)

    # Scaled parameter vector (amplitudes and background in y_scale units).
    problem = _Problem(xx[valid].astype(np.float64), yy[valid].astype(np.float64),
                       data[valid] / y_scale, n_comp, kind,
                       0.5 * (w - 1), 0.5 * (h - 1), y_scale, (w, h))
    p0 = np.zeros(problem.size)
    free = np.ones(problem.size, dtype=bool)
    for k, s in enumerate(starts):
        b = k * _SHAPE
        p0[b:b + _SHAPE] = [s["peak"] / y_scale, s["x"], s["y"],
                            s["major"] / _FWHM_PER_SIGMA, s["minor"] / _FWHM_PER_SIGMA, s["theta"]]
        fixed = s["fixed"]
        for j, key in enumerate(("peak", "x", "y", "major_fwhm_arcsec", "minor_fwhm_arcsec",
                                 "pa_deg")):
            if fixed.get(key):
                free[b + j] = False
    bg_base = n_comp * _SHAPE
    if kind != "none":
        c0 = bg_start.get("c0")
        p0[bg_base] = (c0 if c0 is not None else bg_guess) / y_scale
        if kind == "plane":
            p0[bg_base + 1] = (bg_start.get("cx") or 0.0) / y_scale
            p0[bg_base + 2] = (bg_start.get("cy") or 0.0) / y_scale
        if bg_fixed and bg_start.get("c0") is not None:
            free[bg_base:] = False
    if int(free.sum()) >= int(valid.sum()):
        raise ValueError("More free parameters than pixels: fix some or use a larger region.")

    popt, cov_s, converged, nfev = _fit(problem, p0, free)
    if cov_s is None:
        notes.append("The covariance of the fit could not be formed; errors are missing.")

    # ── Uncertainties ───────────────────────────────────────────────────────
    scale_vec = np.ones(problem.size)         # scaled -> real units
    for k in range(n_comp):
        scale_vec[k * _SHAPE] = y_scale
    scale_vec[bg_base:] = y_scale
    p_real = popt * scale_vec
    method_used = "covariance"
    cov_real = None if cov_s is None else cov_s * np.outer(scale_vec, scale_vec)
    n_trials = 0
    if error_method == "empirical" and free.any():
        cov_emp, n_trials = _empirical_covariance(
            problem, popt, free, scale_vec, padded, (wx0, wy0), valid, in_region,
            (w, h), starts)
        if cov_emp is not None:
            cov_real, method_used = cov_emp, "empirical"
        else:
            notes.append("No source-free part of the image was found to measure the noise on; "
                         "the errors are the fit's own covariance, which assumes independent "
                         "pixels and is too small for interferometric data.")

    # ── Results ─────────────────────────────────────────────────────────────
    per_beam = is_per_beam_bunit(dataset.bunit)
    beam_area_px = beam_area_pixels(beam.major, beam.minor, sky.scale,
                                    dataset.spatial_pixel_area_arcsec2()) if have_beam else None
    unit = dataset.intensity_unit or ""
    if per_beam and beam_area_px:
        flux_unit = _flux_unit_of_per_beam(unit)
    else:
        flux_unit = f"{unit}*pixel^2" if unit else "amplitude*pixel^2"
    rng = np.random.default_rng(abs(int(valid.sum()) * 2654435761 + n_comp) % (2 ** 32))
    draws = None
    if cov_real is not None:
        try:
            draws = rng.multivariate_normal(p_real, cov_real, size=_MC_DRAWS,
                                            check_valid="ignore")
        except (ValueError, np.linalg.LinAlgError):
            draws = None

    # Parameters on a fit limit have no error; a width on its limit takes the
    # whole component's errors with it (the refits all stop on the same limit).
    limit_slots: list[list[str]] = []
    no_error: set[int] = set()
    for k in range(n_comp):
        names = _params_at_limit(problem, popt, free, k, (w, h))
        limit_slots.append(names)
        b = k * _SHAPE
        if any(n.startswith("width") for n in names):
            no_error.update(range(b, b + _SHAPE))
        else:
            no_error.update(b + 1 if n == "x" else b + 2 for n in names)

    def err(i: int) -> float | None:
        if i in no_error:
            return None
        if cov_real is None or not free[i]:
            return None if cov_real is None else 0.0
        v = cov_real[i, i]
        return float(np.sqrt(v)) if np.isfinite(v) and v >= 0 else None

    results: list[dict[str, Any]] = []
    for k in range(n_comp):
        b = k * _SHAPE
        amp, x, y, sa, sb, theta = p_real[b:b + _SHAPE]
        sa, sb = abs(sa), abs(sb)
        a_idx, sa_idx, sb_idx = b, b + 3, b + 4
        fixed_out = {key: bool(starts[k]["fixed"].get(key, False)) for key in _FIX_KEYS}
        if sa >= sb:
            maj_sig, min_sig, maj_idx, min_idx, pa_theta = sa, sb, sa_idx, sb_idx, theta
        else:
            maj_sig, min_sig, maj_idx, min_idx, pa_theta = sb, sa, sb_idx, sa_idx, theta + np.pi / 2
            # The widths are reported major first: a fixed width goes with its value.
            fixed_out["major_fwhm_arcsec"], fixed_out["minor_fwhm_arcsec"] = \
                fixed_out["minor_fwhm_arcsec"], fixed_out["major_fwhm_arcsec"]
        major_px, minor_px = maj_sig * _FWHM_PER_SIGMA, min_sig * _FWHM_PER_SIGMA
        # The limit flags use the reported names, so a width flagged "minor" is the minor one.
        name_of = {"width_a": "major" if sa >= sb else "minor",
                   "width_b": "minor" if sa >= sb else "major"}
        at_limit = sorted((name_of.get(n, n) for n in limit_slots[k]),
                          key=("x", "y", "major", "minor").index)
        if at_limit:
            notes.append(_at_limit_sentence(k, at_limit))
        raw_integral = float(amp * 2.0 * np.pi * sa * sb)
        raw_err = covariance_propagate(
            cov_real, (a_idx, sa_idx, sb_idx),
            (raw_integral / amp if amp else 0.0, raw_integral / sa, raw_integral / sb)) \
            if cov_real is not None and raw_integral \
            and not {a_idx, sa_idx, sb_idx} & no_error else None
        flux = raw_integral / beam_area_px if per_beam and beam_area_px else raw_integral
        flux_err = None if raw_err is None else (
            raw_err / beam_area_px if per_beam and beam_area_px else raw_err)
        wx, wy = x + fx0, y + fy0                        # the file's own pixels
        world = sky.world(wx, wy)
        xe, ye = err(b + 1), err(b + 2)
        pa_sky = _pixel_to_sky_angle(pa_theta, sky.north, sky.hand)
        theta_err = err(b + 5)
        comp = {
            "x": float(wx + ox), "y": float(wy + oy),
            "x_err": xe, "y_err": ye,
            "peak": float(amp), "peak_err": err(a_idx),
            "integrated_flux": flux, "integrated_flux_err": flux_err,
            "integrated_flux_unit": flux_unit,
            "major_fwhm_arcsec": float(major_px * sky.scale),
            "major_fwhm_err_arcsec": None if err(maj_idx) is None
            else float(err(maj_idx) * _FWHM_PER_SIGMA * sky.scale),
            "minor_fwhm_arcsec": float(minor_px * sky.scale),
            "minor_fwhm_err_arcsec": None if err(min_idx) is None
            else float(err(min_idx) * _FWHM_PER_SIGMA * sky.scale),
            "pa_deg": pa_sky,
            "pa_err_deg": None if theta_err is None else float(np.degrees(theta_err)),
            "position_err_arcsec": None if xe is None or ye is None
            else float(np.hypot(xe, ye) * sky.scale),
            "world": world,
            # What a region needs to draw it: semi-axes in pixels and the
            # angle counter-clockwise from +x, in the viewer's pixels.
            "ellipse": {"center": [float(wx + ox), float(wy + oy)],
                        "semi_axes": [float(major_px / 2.0), float(minor_px / 2.0)],
                        "angle_deg": float(np.degrees(pa_theta) % 180.0)},
            "fixed": fixed_out,
            # Parameters that ended on a fit limit: they have no error.
            "at_limit": at_limit,
        }
        stuck_width = "major" in at_limit or "minor" in at_limit
        comp.update(_deconvolved(
            major_px, minor_px, pa_theta, beam_maj_px, beam_min_px, beam_theta, sky,
            None if stuck_width else draws, b, have_beam))
        results.append(comp)

    bg_out: dict[str, Any] = {"kind": kind}
    if kind != "none":
        bg_out["c0"], bg_out["c0_err"] = float(p_real[bg_base]), err(bg_base)
        if kind == "plane":
            bg_out["cx"], bg_out["cx_err"] = float(p_real[bg_base + 1]), err(bg_base + 1)
            bg_out["cy"], bg_out["cy_err"] = float(p_real[bg_base + 2]), err(bg_base + 2)
        bg_out["fixed"] = bool(not free[bg_base])
        bg_out["note"] = "value at the middle of the fitted window; slopes per pixel"

    # ── Model and residual over the whole bounding box ──────────────────────
    model = problem.model(popt, xx.astype(np.float64), yy.astype(np.float64)) * y_scale
    residual = np.where(np.isfinite(data), data - model, np.nan)
    fitted_res = (data - model)[valid]
    rms = float(np.sqrt(np.mean(fitted_res ** 2)))
    return {
        "components": results,
        "background": bg_out,
        "n_components": n_comp,
        "n_pixels": int(valid.sum()),
        "n_free": int(free.sum()),
        "residual_rms": rms,
        "converged": converged,
        "n_evaluations": nfev,
        "error_method": method_used,
        "error_trials": int(n_trials),
        "notes": notes,
        "bunit": unit,
        "flux_unit": flux_unit,
        "beam": ({"major_arcsec": float(beam.major * 3600.0), "minor_arcsec": float(beam.minor * 3600.0),
                  "pa_deg": float(beam.pa or 0.0), "area_pix": beam_area_px} if have_beam else None),
        "pixel_scale_arcsec": float(sky.scale),
        "frame": sky.frame_name,
        "resolved_channel": resolved_channel,
        "stokes": stokes,
        # The window the products cover, in the viewer's pixels.
        "window": {"x0": int(fx0 + ox), "y0": int(fy0 + oy), "width": int(w), "height": int(h)},
        "model": model.astype(np.float32),
        "residual": residual.astype(np.float32),
    }


def _empirical_covariance(problem, popt, free, scale_vec, padded, offset, valid, in_region,
                          size, starts):
    """Covariance of the free parameters (real units) measured by refitting the
    fitted model injected into source-free parts of the same image
    (``empirical_fit_errors``), as the single-source fit does."""
    w, h = size
    wx0, wy0 = offset
    model_window = problem.model(popt, *np.mgrid[0:h, 0:w][::-1].astype(np.float64)) \
        * problem.y_scale
    idx = np.flatnonzero(free)
    p_start = popt.copy()
    amp_ref = float(np.max(np.abs(popt[[k * _SHAPE for k in range(problem.n_comp)]]))) or 1.0
    sig_ref = [(abs(popt[k * _SHAPE + 3]), abs(popt[k * _SHAPE + 4]))
               for k in range(problem.n_comp)]
    xs, ys = problem.x, problem.y
    full = np.zeros((h, w), dtype=bool)
    full[ys.astype(int), xs.astype(int)] = True

    def refit(window: np.ndarray):
        sub = problem.with_data(window[full] / problem.y_scale)
        try:
            p, _cov, _ok, _n = _fit(sub, p_start, free, max_nfev=120)
        except Exception:  # noqa: BLE001 - a failed refit is not a sample
            return None
        for k in range(problem.n_comp):
            b = k * _SHAPE
            if abs(p[b]) > 5.0 * amp_ref:
                return None
            for j in (0, 1):
                if not (0.1 * sig_ref[k][j] < abs(p[b + 3 + j]) < 10.0 * sig_ref[k][j]):
                    return None
            if abs(p[b + 1] - popt[b + 1]) > 0.5 * w + 1 or abs(p[b + 2] - popt[b + 2]) > 0.5 * h + 1:
                return None
        return list((p * scale_vec)[idx])

    # The image the noise comes from, with the fitted window blanked to its own
    # data so the search never injects into the sources being measured.
    centre = (wx0 + float(np.mean([popt[k * _SHAPE + 1] for k in range(problem.n_comp)])),
              wy0 + float(np.mean([popt[k * _SHAPE + 2] for k in range(problem.n_comp)])))
    rng = np.random.default_rng(12345 + problem.size)
    n_trials = max(60, 3 * len(idx))
    cov, n = empirical_fit_errors(
        padded.astype(np.float32), model_window, list(popt * scale_vec), refit, rng,
        source_sigma_px=max(max(s) for s in sig_ref), centre_xy=centre, n_trials=n_trials,
        min_trials=max(20, len(idx) + 5))
    if cov is None:
        return None, n
    out = np.zeros((problem.size, problem.size))
    out[np.ix_(idx, idx)] = cov
    return out, n


def _deconvolved(major_px, minor_px, pa_theta, beam_maj_px, beam_min_px, beam_theta, sky,
                 draws, base, have_beam) -> dict[str, Any]:
    """The component with the beam taken out, with an uncertainty and an upper
    limit measured on draws from the fit's covariance. An unresolved component
    has a deconvolved size of 0 (its upper limit is what the data allow)."""
    if not have_beam:
        return {"deconvolved": None}

    def one(maj, mnr, th):
        dm, dn, dpa = _deconvolve_gaussian_beam(maj, mnr, th, beam_maj_px, beam_min_px, beam_theta)
        return (0.0, 0.0, None) if dm is None else (dm, dn, dpa)

    dm, dn, dpa = one(major_px, minor_px, pa_theta)
    out: dict[str, Any] = {
        "deconvolved": {
            "major_arcsec": float(dm * sky.scale), "minor_arcsec": float(dn * sky.scale),
            "pa_deg": None if dpa is None else _pixel_to_sky_angle(dpa, sky.north, sky.hand),
            "resolved": dpa is not None,
        }}
    if draws is None:
        return out
    majs, mins, pas, n_res = [], [], [], 0
    for row in draws:
        sa, sb, th = abs(row[base + 3]), abs(row[base + 4]), row[base + 5]
        if sa >= sb:
            maj, mnr, t = sa, sb, th
        else:
            maj, mnr, t = sb, sa, th + np.pi / 2
        m, n, p = one(maj * _FWHM_PER_SIGMA, mnr * _FWHM_PER_SIGMA, t)
        majs.append(m)
        mins.append(n)
        if p is not None:
            n_res += 1
            pas.append(_pixel_to_sky_angle(p, sky.north, sky.hand))
    d = out["deconvolved"]
    d["major_err_arcsec"] = float(np.std(majs) * sky.scale)
    d["minor_err_arcsec"] = float(np.std(mins) * sky.scale)
    d["major_upper_arcsec"] = float(np.percentile(majs, 95) * sky.scale)
    d["resolved_fraction"] = float(n_res / len(draws))
    if pas:
        ang = np.radians(2.0 * np.asarray(pas))      # PA is modulo 180 degrees
        r = float(np.hypot(np.mean(np.cos(ang)), np.mean(np.sin(ang))))
        d["pa_err_deg"] = float(np.degrees(np.sqrt(max(-2.0 * np.log(max(r, 1e-12)), 0.0))) / 2.0)
    return out
