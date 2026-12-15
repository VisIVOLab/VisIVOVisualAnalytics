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

from ..display_units import PLAUSIBLE_FREQUENCY_HZ
from ..fits_dataset import ScientificFitsDataset, lazy_index, mfimage_subbands  # noqa: F401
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
)


# ── Stokes sources: one file with a STOKES axis, or one file per plane ───────
#
# Two layouts are in the wild and both have to work.
#
#   * One FITS carrying a STOKES axis of length ≥ 2. Everything below reads the
#     planes out of that single array. This is what the original workers
#     assumed, and it is still the fast path.
#
#   * One FITS PER PLANE, each with a degenerate STOKES axis of length 1. This
#     is how MeerKAT (MGCLS), ASKAP/POSSUM and anything produced by Obit
#     MFImage ship full-Stokes data: ``FIELD_I.fits``, ``FIELD_Q.fits``, … The
#     caller names the companion files and says which role each one plays.
#
# Three things measured on real MGCLS cubes shape the rules here:
#
#   1. A companion's own STOKES header may be WRONG. In the MGCLS release the
#     V cube carries CRVAL4 = 1, which decodes as Stokes I. When the file has a
#     single-plane Stokes axis the caller's role is therefore authoritative and
#     the header disagreement is only logged — refusing would reject a real,
#     published dataset over a typo in a keyword we do not need.
#
#   2. λ² must come from the file that supplied Q, never from whichever file
#     the user happened to open. In MGCLS the sub-band keywords of a field's
#     I and Q cubes agree, but their WCS spectral axes do not (CRVAL3 1.3426
#     vs 1.2838 GHz), so the rule costs nothing there and protects against the
#     releases where the planes really do differ. Getting it wrong silently
#     biases every rotation measure.
#
#   3. These cubes are 7500 × 7500 × 16 per plane. Materialising one as float64
#     costs 7 GB, two 14 GB, and RM synthesis needs both in full. Every read
#     below slices the memmap FIRST — channel, then region — and only then
#     converts, so the cost is set by what was asked for and not by the file.


def _stokes_axis_length(dataset: ScientificFitsDataset) -> int | None:
    """Length of the STOKES axis, or None when the dataset has no such axis."""
    for axis in range(1, dataset.naxis + 1):
        ctype = str(dataset.header.get(f"CTYPE{axis}", "")).strip().upper()
        if ctype == "STOKES":
            return int(dataset.axis_sizes[axis - 1])
    return None


def _select_stokes_index(dataset: ScientificFitsDataset, role: str, *, authoritative: bool) -> int | None:
    """0-based index of `role` along the Stokes axis, or None when there is no such axis.

    `authoritative` says the caller knows this file IS that role (it named it as
    the companion for it). That only overrides the header when the Stokes axis
    holds a single plane, so there is no ambiguity about which one is meant.
    """
    planes = dataset.stokes_planes
    if role in planes:
        return planes[role]
    length = _stokes_axis_length(dataset)
    if length is None:
        return None                      # no Stokes axis at all — whole file is the plane
    if authoritative and length == 1:
        logger.warning(
            "[stokes] %s: header declares %s but the file was supplied as Stokes %s; "
            "trusting the caller (single-plane Stokes axis).",
            dataset.path, sorted(planes) or "no known plane", role)
        return 0
    raise ValueError(
        f"Stokes plane '{role}' not present in {dataset.path}. "
        f"Available: {sorted(planes)}.")


def _read_stokes_cube(
    dataset: ScientificFitsDataset,
    role: str,
    *,
    authoritative: bool,
    channel: int | None = None,
    region: tuple[int, int, int, int] | None = None,
    planes: tuple[int, int] | None = None,
) -> np.ndarray:
    """Pixels of one Stokes plane as (n_freq, ny, nx), or (1, ny, nx) for an image.

    `channel` keeps a single spectral channel; `region` is (x0, y0, w, h) in
    pixels. Both are applied to the memmap before the data is read, which is
    what keeps a 7500² × 16 cube affordable.
    """
    hdul, raw = dataset.open_memmap()
    try:
        arr = raw
        stokes_idx = _select_stokes_index(dataset, role, authoritative=authoritative)
        if stokes_idx is not None:
            stokes_numpy_ax = dataset.stokes_numpy_axis()
            if stokes_numpy_ax is None:      # pragma: no cover — detection just said it exists
                raise RuntimeError("Stokes axis disappeared after detection, internal error.")
            slc: list[Any] = [slice(None)] * arr.ndim
            slc[stokes_numpy_ax] = stokes_idx
            arr = lazy_index(arr, tuple(slc))

        # Drop degenerate axes, but only LEADING ones. Squeezing every axis of
        # length 1 also eats a spatial axis: a (16, 1, 100) cube — sixteen
        # channels of a one-row image — became (16, 100), which then reads as a
        # 16-row image and combines frequency with sky. The last two axes are y
        # and x by construction and are never dropped.
        while arr.ndim > 3 and arr.shape[0] == 1:
            arr = lazy_index(arr, 0)
        if arr.ndim == 3 and arr.shape[0] == 1 and arr.shape[1] == 1:
            arr = arr[0]          # (1, 1, nx) → (1, nx): a one-row image
        if arr.ndim == 2:
            arr = lazy_index(arr, np.s_[np.newaxis, :, :])
        if arr.ndim != 3:
            raise ValueError(
                f"Expected a 2-D image or a 3-D (freq, y, x) cube for Stokes {role} "
                f"in {dataset.path}, got shape {tuple(arr.shape)}.")

        if planes is not None:
            start, count = planes
            arr = lazy_index(arr, np.s_[start:start + count])
            if arr.shape[0] != count:
                raise ValueError(
                    f"{dataset.path} has {arr.shape[0]} of the {count} planes expected at "
                    f"offset {start}.")
        if channel is not None:
            ch = max(0, min(int(channel), arr.shape[0] - 1))
            arr = lazy_index(arr, np.s_[ch:ch + 1])
        if region is not None:
            x0, y0, w, h = region
            arr = lazy_index(arr, np.s_[:, y0:y0 + h, x0:x0 + w])
            if arr.shape[1] == 0 or arr.shape[2] == 0:
                raise ValueError(f"Region {region} does not overlap the image.")
        # Read now, while the file is still open: everything above is a view.
        return np.array(arr, dtype=np.float32)
    finally:
        hdul.close()


def _resolve_stokes_sources(
    path: str,
    roles: tuple[str, ...],
    companions: dict[str, str] | None,
) -> dict[str, tuple[ScientificFitsDataset, bool]]:
    """Pick, for each role, the dataset to read it from and whether the role is authoritative.

    A role present in the primary file's own Stokes axis is taken from there;
    otherwise the companion named for it is used. Raises with a message naming
    what is missing, because "no polarisation" is otherwise indistinguishable
    from "you forgot to load the companions".
    """
    primary = ScientificFitsDataset(path)
    companions = companions or {}
    sources: dict[str, tuple[ScientificFitsDataset, bool]] = {}
    missing: list[str] = []
    for role in roles:
        if role in primary.stokes_planes:
            sources[role] = (primary, False)
        elif companions.get(role):
            sources[role] = (ScientificFitsDataset(companions[role]), True)
        else:
            missing.append(role)
    if missing:
        raise ValueError(
            f"Stokes {', '.join(missing)} required but not available: the dataset carries "
            f"{sorted(primary.stokes_planes) or 'no Stokes axis'} and no companion file was "
            f"supplied for {', '.join(missing)}. Load the Stokes companions first.")
    return sources


def _mfimage_subbands(dataset: ScientificFitsDataset) -> tuple[int, np.ndarray] | None:
    """(first sub-band plane, its frequencies in Hz) for an Obit MFImage cube.

    The layout and why the WCS axis must not be used for it are described in
    ``fits_dataset.mfimage_subbands``, which the SODA BAND cut reads too.
    Taking the WCS grid instead would put λ² in the wrong place for every
    channel AND feed the fitted planes, which are not sub-bands at all, into
    the transform — silently, with a plausible-looking RM map coming out the
    other end.

    Returns None when the header does not describe this layout, and the caller
    falls back to the WCS axis.
    """
    if "NSPEC" not in dataset.header:
        return None
    spectral_axis = dataset.cube_numpy_spectral_fits_axis()
    n_planes = int(dataset.axis_sizes[spectral_axis - 1])
    layout = mfimage_subbands(dataset.header, n_planes, source=str(dataset.path))
    return None if layout is None else (layout.offset, layout.freq_hz)


#: How far, in pixels, a point of one Stokes file may land from the same pixel
#: of the other before the two are not one grid. A tenth of a pixel at the
#: corners: a CDELT printed to 7 significant figures (-4.166667E-04 against
#: -4.1667E-04) drifts by 0.03 pixel at the corner of a 7500-pixel MGCLS field.
_SKY_GRID_TOLERANCE_PIXELS = 0.1


def _image_plane_wcs(dataset: ScientificFitsDataset):
    """The WCS of FITS axes 1 and 2 — the pixel grid Q and U are combined on."""
    if dataset.wcs is None:
        raise ValueError(f"{dataset.path} has no usable WCS; it cannot be checked "
                         f"against the other Stokes file.")
    return dataset.wcs.sub([1, 2])


def _require_same_sky_grid(a: ScientificFitsDataset, b: ScientificFitsDataset) -> None:
    """Refuse two files that are the same SHAPE but not the same place on the sky.

    Equal pixel dimensions prove nothing: two cutouts of the same survey are
    routinely 7500 × 7500 and centred hundreds of pixels apart. Combining them
    per-pixel would give a polarisation map of two different patches of sky,
    with nothing in the numbers to show for it.

    The comparison is of the pixel → sky MAPPING, not of keywords. The four
    corners and the centre of `a` are taken to the sky through a's WCS and back
    to pixels through b's, and must land on the same pixels. Comparing CDELT,
    CRVAL and CRPIX alone accepted a pair rotated by 90° through PC or CD (the
    reference point is the same, every other pixel is not), and refused the same
    grid written as a CD matrix in one file and CDELT in the other. Going
    through the sky also accepts the same grid labelled in two frames (FK5 and
    ICRS). The tolerance is in pixels so that CDELT printed to different
    precision by sibling files does not reject a co-registered pair.
    """
    if a.path == b.path:
        return
    for axis in (1, 2):
        ctype_a = str(a.header.get(f"CTYPE{axis}", "")).strip().upper()
        ctype_b = str(b.header.get(f"CTYPE{axis}", "")).strip().upper()
        if ctype_a != ctype_b:
            raise ValueError(
                f"The Stokes files use different projections on axis {axis} "
                f"({ctype_a or 'none'} vs {ctype_b or 'none'}); they cannot be combined "
                f"pixel by pixel.")
        # astropy builds an identity WCS for a header with no coordinates at
        # all, so "has a WCS" proves nothing: the file must state its scale.
        for ds in (a, b):
            if not any(key in ds.header for key in
                       (f"CDELT{axis}", f"CD{axis}_1", f"CD{axis}_2")):
                raise ValueError(f"The Stokes files have no pixel scale on axis {axis}.")
    wcs_a, wcs_b = _image_plane_wcs(a), _image_plane_wcs(b)
    nx, ny = (a.axis_sizes + [1, 1])[:2]
    # A 5 x 5 lattice, corners and centre included. Corners alone are not
    # enough: on an all-sky projection they lie off the sky and only the centre
    # survives, which cannot see a rotation about it.
    gx, gy = np.meshgrid(np.linspace(0.0, nx - 1.0, 5), np.linspace(0.0, ny - 1.0, 5))
    xs, ys = gx.ravel(), gy.ravel()
    try:
        if wcs_a.has_celestial and wcs_b.has_celestial:
            from astropy.wcs.utils import pixel_to_skycoord, skycoord_to_pixel  # noqa: PLC0415
            try:
                sky = pixel_to_skycoord(xs, ys, wcs_a, origin=0, mode="all")
                bx, by = skycoord_to_pixel(sky, wcs_b, origin=0, mode="all")
            except ValueError:
                # A celestial pair astropy cannot name a frame for: compare the
                # world values directly, the CTYPEs having been checked equal.
                bx, by = wcs_b.all_world2pix(*wcs_a.all_pix2world(xs, ys, 0), 0)
        else:
            bx, by = wcs_b.all_world2pix(*wcs_a.all_pix2world(xs, ys, 0), 0)
    except Exception as exc:  # noqa: BLE001 – astropy raises several kinds here
        raise ValueError(
            f"The Stokes files have WCS that cannot be compared ({a.path} vs {b.path}): "
            f"{exc}") from exc
    bx, by = np.asarray(bx, dtype=np.float64), np.asarray(by, dtype=np.float64)
    # A sample off the projection's valid sky in `a` (an all-sky corner) says
    # nothing; one that is valid in `a` but not in `b` is a mismatch.
    world_ok = np.isfinite(np.asarray(wcs_a.all_pix2world(xs, ys, 0), dtype=np.float64)).all(axis=0)
    # Agreement needs three valid samples that are not on one line (an image
    # one pixel wide or tall has no other kind, and is checked along its line).
    design = np.column_stack([xs[world_ok], ys[world_ok], np.ones(int(world_ok.sum()))])
    needed = min(3, int(np.linalg.matrix_rank(np.column_stack([xs, ys, np.ones(xs.size)]))))
    if not world_ok.any() or np.linalg.matrix_rank(design) < needed:
        raise ValueError(
            f"Too few pixels of {a.path} map to the sky to check its grid against "
            f"{b.path}.")
    offset = np.hypot(bx - xs, by - ys)
    offset = np.where(np.isfinite(offset), offset, np.inf)[world_ok]
    worst = int(np.argmax(offset))
    if offset[worst] > _SKY_GRID_TOLERANCE_PIXELS:
        px, py = xs[world_ok][worst], ys[world_ok][worst]
        raise ValueError(
            f"The Stokes files are not on the same sky grid: pixel ({px:g}, {py:g}) of "
            f"{a.path} falls {offset[worst]:.3g} pixels away from the same pixel of "
            f"{b.path}. Combining them per pixel would mix different positions on the sky.")

def _frequencies_hz(dataset: ScientificFitsDataset, n_freq: int) -> np.ndarray:
    """Spectral axis of `dataset` in Hz, or a ValueError explaining why it cannot be.

    The unit is taken from CUNIT when it is there and inferred from the
    magnitude when it is not: MGCLS cubes carry CTYPE3 = 'SPECLNMF' with no
    CUNIT at all, and silently treating GHz as Hz would scale λ² by 10^18.
    """
    spectral = dataset.spectral_axis_metadata(0, n_freq - 1)
    coords = np.asarray(spectral["coordinates"], dtype=np.float64)
    axis_type = str(spectral.get("axis_type", "")).strip().upper()
    unit = str(spectral.get("axis_unit", "")).strip().lower()

    if axis_type.startswith(("VELO", "VRAD", "VOPT", "FELO", "ZOPT")):
        raise ValueError(
            f"RM synthesis needs a frequency axis; {dataset.path} has a velocity axis "
            f"({axis_type}). Convert the cube to frequency first.")

    scale = {"hz": 1.0, "khz": 1e3, "mhz": 1e6, "ghz": 1e9}.get(unit)
    if scale is None:
        if unit:
            raise ValueError(
                f"Unsupported spectral unit '{unit}' on {dataset.path}; expected Hz, kHz, MHz or GHz.")
        # No CUNIT. Infer from the magnitude, but only for an axis that CLAIMS
        # to be a frequency: an axis of some other kind that happens to hold
        # values in the radio range would otherwise be read as frequencies.
        if not axis_type.startswith(("FREQ", "SPECLNMF")):
            raise ValueError(
                f"{dataset.path} has no CUNIT on its spectral axis and its CTYPE "
                f"('{axis_type or 'none'}') does not name a frequency, so the unit cannot "
                f"be established.")
        # Radio frequencies land in Hz between 10 MHz and 1 THz; a value far
        # outside that says the header is in some other unit, and guessing
        # would be worse than stopping.
        median = float(np.nanmedian(np.abs(coords)))
        low, high = PLAUSIBLE_FREQUENCY_HZ
        scale = 1.0 if low <= median <= high else 0.0
        if scale == 0.0:
            raise ValueError(
                f"{dataset.path} has no CUNIT on its spectral axis and its values "
                f"(median {median:g}) are not plausible frequencies in Hz.")
    freq = coords * scale
    if not np.all(np.isfinite(freq)) or np.any(freq <= 0.0):
        raise ValueError(f"{dataset.path} has non-positive or non-finite frequencies.")
    return freq


def worker_stokes_plane(
    path: str,
    plane: str,
    channel: int | None,
    companions: dict[str, str] | None = None,
) -> dict[str, Any]:
    """Extract a single Stokes plane (I, Q, U or V) as a 2-D float32 image.

    The plane comes from `path` when that file has a Stokes axis carrying it,
    and otherwise from ``companions[plane]`` — the one-file-per-plane layout.
    If a spectral axis is present, `channel` selects the plane; None → 0.

    Returns a base64 float32 image plus shape / range metadata.
    """
    plane = plane.upper()
    valid_planes = {"I", "Q", "U", "V"}
    if plane not in valid_planes:
        raise ValueError(f"Invalid Stokes plane '{plane}'. Must be one of {valid_planes}.")

    dataset, authoritative = _resolve_stokes_sources(path, (plane,), companions)[plane]
    cube = _read_stokes_cube(dataset, plane, authoritative=authoritative, channel=channel)
    image = cube[0]

    range_min, range_max = _finite_range(image)
    return {
        "plane": plane,
        "channel": channel,
        "width": int(image.shape[1]),
        "height": int(image.shape[0]),
        "scalar_type": "float32",
        "range_min": range_min,
        "range_max": range_max,
        "data_base64": _b64f32(image),
    }


# ── P-02: Polarised intensity and position-angle maps ────────────────────────


def worker_polarisation_pi_pa(
    path: str,
    channel: int | None,
    line_free_channels: list[int] | None,
    companions: dict[str, str] | None = None,
) -> dict[str, Any]:
    """Compute bias-corrected polarised intensity (PI) and position angle (PA).

    PI_corr = sqrt(max(Q² + U² − σ_QU², 0))
    PA      = 0.5 × atan2(U, Q)  [degrees, range −90..+90]

    σ_QU² is estimated from line-free channels (if provided) as the mean of the
    per-pixel variance of Q and U over those channels; if not provided, or if
    the data is 2-D, σ_QU² = 0 (no bias correction).

    Q and U come from `path` when it carries them, else from `companions`.
    Both output maps are float32, returned as base64 payloads.
    """
    sources = _resolve_stokes_sources(path, ("Q", "U"), companions)
    (q_ds, q_auth), (u_ds, u_auth) = sources["Q"], sources["U"]
    depth = _plane_count(q_ds, "Q", authoritative=q_auth)
    ch = 0 if channel is None else int(channel)
    # Line-free channels beyond Q are dropped as before; they are read only when
    # at least two remain. Every plane that IS read, the map's own included,
    # must exist in U too and be the same channel there.
    wanted = sorted({int(i) for i in (line_free_channels or []) if 0 <= int(i) < depth})
    if not (depth > 1 and len(wanted) >= 2):
        wanted = []
    _require_same_spectral_planes(q_ds, q_auth, u_ds, u_auth, [ch, *wanted])
    Q = _read_stokes_cube(q_ds, "Q", authoritative=q_auth, channel=ch)[0]
    U = _read_stokes_cube(u_ds, "U", authoritative=u_auth, channel=ch)[0]
    if Q.shape != U.shape:
        raise ValueError(
            f"Stokes Q and U have different shapes ({Q.shape} vs {U.shape}); they must be "
            f"on the same grid.")
    _require_same_sky_grid(q_ds, u_ds)
    if not _plane_has_data(Q, U):
        raise ValueError(
            f"Stokes Q and U are blank on plane {ch} (0-based, as the file counts them) — "
            f"likely a flagged sub-band. Choose another channel.")

    # Bias correction: σ²_QU from line-free channels, read one plane at a time
    # and accumulated as (count, Σ, Σ²) per Stokes, so a 7500² × 16 cube never
    # sits in memory for it. Per pixel over its finite samples, as nanvar would.
    sigma_qu2 = 0.0
    line_free_dropped: list[int] = []
    if wanted:
        count = {k: np.zeros(Q.shape, dtype=np.int32) for k in "qu"}
        total = {k: np.zeros(Q.shape, dtype=np.float64) for k in ("q", "qq", "u", "uu")}
        used = 0
        for i in wanted:
            qi = _read_stokes_cube(q_ds, "Q", authoritative=q_auth, channel=i)[0]
            ui = _read_stokes_cube(u_ds, "U", authoritative=u_auth, channel=i)[0]
            # A blank channel is no measurement of the noise: a NaN plane would
            # silently switch the de-bias off (variance over one sample is 0), a
            # zero-filled one would count the fill as signal.
            if not _plane_has_data(qi, ui):
                line_free_dropped.append(i)
                continue
            for k, plane in (("q", qi), ("u", ui)):
                finite = np.isfinite(plane)
                count[k] += finite
                plane = np.where(finite, plane, 0.0)
                total[k] += plane
                total[k + k] += plane * plane
            used += 1
        if used < 2:
            raise ValueError(
                f"Fewer than two of the line-free channels carry data (blank: "
                f"{line_free_dropped}); choose channels with data for the noise estimate.")
        with np.errstate(invalid="ignore", divide="ignore"):   # a pixel with no sample is NaN
            var = [total[k + k] / count[k] - (total[k] / count[k]) ** 2 for k in "qu"]
        sigma_qu2 = float(np.nanmean(var[0]) + np.nanmean(var[1])) / 2.0

    # PA first, then Q² + U² − σ² and the NaN-keeping clamped sqrt, all in place:
    # at 7500² each float64 temporary avoided is 450 MB.
    Qd = Q.astype(np.float64)
    Ud = U.astype(np.float64)
    pa = np.arctan2(Ud, Qd)
    np.degrees(pa, out=pa)
    pa *= 0.5
    pa_deg = pa.astype(np.float32)
    Qd *= Qd
    Ud *= Ud
    Qd += Ud
    Qd -= sigma_qu2
    pi_corr = clamped_sqrt(Qd, out=Qd).astype(np.float32)

    pi_range = _finite_range(pi_corr)
    pa_range = _finite_range(pa_deg)
    ny, nx = pi_corr.shape
    return {
        "line_free_channels_dropped": line_free_dropped,
        "width": nx,
        "height": ny,
        "channel": channel,
        "sigma_qu2": sigma_qu2,
        "scalar_type": "float32",
        "pi_range_min": pi_range[0],
        "pi_range_max": pi_range[1],
        "pa_range_min": pa_range[0],
        "pa_range_max": pa_range[1],
        "pi_base64": _b64f32(pi_corr),
        "pa_base64": _b64f32(pa_deg),
    }


# ── P-03: Rotation Measure synthesis ─────────────────────────────────────────

# An FDF cube is n_phi × ny × nx float32. At MGCLS size (7500² pixels) even a
# hundred φ samples is 22 GB, so the full cube cannot be the only answer the
# endpoint knows how to give. `reduce="peak"` returns the two maps that are
# actually looked at — peak |F| and the φ at which it peaks — and a region
# keeps the cube variant usable on a cut-out.
_FDF_CUBE_LIMIT_BYTES = 512 * 1024 * 1024
#: Working-memory budget for one φ block of the complex intermediate.
_FDF_BLOCK_BYTES = 256 * 1024 * 1024


def _plane_has_data(q: np.ndarray, u: np.ndarray) -> bool:
    """Whether a Stokes Q/U plane carries data at all.

    The one definition of a blank sub-band, shared by the workers and the
    figure scripts: a release can flag one out entirely (two of the fourteen of
    the MeerKAT Bulge field G000.0+2.5 are) and fill it with NaN or with exact
    zeros. Blank is: Q or U has no finite pixel (P = Q + iU is NaN throughout),
    or both are exactly zero wherever finite; U = 0 next to a finite Q is a
    measurement, not a gap.
    """
    fq, fu = np.isfinite(q), np.isfinite(u)
    return bool(fq.any() and fu.any() and ((q[fq] != 0.0).any() or (u[fu] != 0.0).any()))


def _plane_count(dataset: ScientificFitsDataset, role: str, *, authoritative: bool) -> int:
    """How many planes `_read_stokes_cube` returns for this Stokes — read through a
    1×1 region, so the answer costs one memmap open and n pixels."""
    return int(_read_stokes_cube(dataset, role, authoritative=authoritative, region=(0, 0, 1, 1)).shape[0])


def _spectral_axis_world(dataset: ScientificFitsDataset, n_planes: int):
    """(CTYPE, unit, coordinates of planes 0..n_planes-1) of the dataset's spectral
    axis, or None when it has none that can be identified.

    The axis is the one whose CTYPE names a spectral coordinate (the prefixes
    ``cube_numpy_spectral_fits_axis`` recognises), looked for over EVERY axis so
    that a single-channel file with a degenerate FREQ axis still states its
    frequency. Without such a CTYPE, the one non-Stokes axis beyond the image
    plane with ``n_planes`` planes is used, as the cube helpers fall back to.
    """
    stokes_numpy = dataset.stokes_numpy_axis()
    stokes_fits = None if stokes_numpy is None else dataset.naxis - stokes_numpy
    extra = [axis for axis in range(3, dataset.naxis + 1) if axis != stokes_fits]
    named = [axis for axis in extra
             if str(dataset.header.get(f"CTYPE{axis}", "")).strip().upper()
             .startswith(ScientificFitsDataset._SPECTRAL_CTYPE_PREFIXES)]
    if named:
        axis = named[0]
    else:
        sized = [a for a in extra if n_planes > 1 and dataset.axis_sizes[a - 1] == n_planes]
        if len(sized) != 1:
            return None
        axis = sized[0]
    if dataset.wcs is None:
        return None
    sub = dataset.wcs.sub([axis])
    coords = np.asarray(sub.all_pix2world(np.arange(n_planes, dtype=np.float64), 0)[0],
                        dtype=np.float64)
    return (str(sub.wcs.ctype[0]).strip().upper()[:4], str(sub.world_axis_units[0] or ""),
            coords)


def _require_same_spectral_planes(
    q: ScientificFitsDataset, q_auth: bool, u: ScientificFitsDataset, u_auth: bool,
    planes: list[int],
) -> None:
    """Refuse a Q/U pair whose `planes` are not the same spectral channels.

    PI and PA combine Q[i] with U[i]. Reading U used to CLAMP i to U's last
    plane, so a 3-plane Q against a 1-plane U paired Q[2] with U[0] and
    returned a valid-looking map; and two files with the same plane count on
    different frequency grids were paired with no check at all. Each plane
    used must exist in both files and sit at the same spectral coordinate.

    An Obit MFImage cube states its sub-band frequencies in its own keywords,
    which are compared instead of the WCS axis (see ``_mfimage_subbands``). A
    file with no identifiable spectral axis — a plain 2-D map — has nothing to
    compare; only the plane count is checked then.
    """
    depth = {"Q": _plane_count(q, "Q", authoritative=q_auth),
             "U": _plane_count(u, "U", authoritative=u_auth)}
    for role in ("Q", "U"):
        outside = [p for p in planes if not 0 <= p < depth[role]]
        if outside:
            raise ValueError(
                f"Channel {outside[0]} is outside the {depth[role]} plane(s) of the "
                f"Stokes {role} data.")
    if q.path == u.path:
        return
    q_layout, u_layout = _mfimage_subbands(q), _mfimage_subbands(u)
    if (q_layout is None) != (u_layout is None):
        raise ValueError(
            "One of the Stokes Q and U files is an MFImage cube (NSPEC sub-bands) and "
            "the other is not; their planes do not correspond.")
    if q_layout is not None and u_layout is not None:
        # Only the planes used are compared: sub-band k is file plane offset + k,
        # and the fitted planes before it carry no frequency of their own.
        if q_layout[0] != u_layout[0]:
            raise ValueError(
                "Stokes Q and U have their sub-bands at different file planes; their "
                "planes are not the same spectral channels.")
        offset = q_layout[0]
        for p in planes:
            k = p - offset
            if k < 0:
                continue
            if k >= len(q_layout[1]) or k >= len(u_layout[1]) or not np.isclose(
                    q_layout[1][k], u_layout[1][k], rtol=1e-6, atol=0.0):
                raise ValueError(
                    f"Stokes Q and U declare different sub-band frequencies for plane "
                    f"{p}; PI and PA would combine channels that were not measured "
                    f"together.")
        return
    q_axis = _spectral_axis_world(q, depth["Q"])
    u_axis = _spectral_axis_world(u, depth["U"])
    if q_axis is None or u_axis is None:
        return
    (q_type, q_unit, q_coord), (u_type, u_unit, u_coord) = q_axis, u_axis
    if q_type != u_type:
        raise ValueError(
            f"Stokes Q and U have different spectral axes ({q_type} vs {u_type}); "
            f"their planes cannot be paired.")
    if q_unit != u_unit:
        try:
            import astropy.units as au  # noqa: PLC0415
            u_coord = (u_coord * au.Unit(u_unit)).to_value(au.Unit(q_unit))
        except Exception as exc:  # noqa: BLE001 – unknown or incompatible unit strings
            raise ValueError(
                f"Stokes Q and U give their spectral axes in units that cannot be "
                f"compared ({q_unit or 'none'} vs {u_unit or 'none'}).") from exc
    # Same channel = within a hundredth of a channel width, with a floor at
    # float precision. A part per million of the coordinate (the RM check's
    # rtol) is a whole channel of a 1 kHz-wide cube at 1.4 GHz, so it is only
    # the fallback for a single plane, which has no width to measure.
    step = float(np.median(np.abs(np.diff(q_coord)))) if len(q_coord) > 1 else 0.0
    for p in planes:
        a, b = float(q_coord[p]), float(u_coord[p])
        scale = max(abs(a), abs(b))
        tolerance = (max(1e-2 * step, 1e-12 * scale) if step > 0.0 else 1e-6 * scale)
        if abs(a - b) > tolerance:
            raise ValueError(
                f"Stokes Q and U are at different spectral coordinates on plane {p} "
                f"({a:.9g} vs {b:.9g} {q_unit}); PI and PA would combine channels "
                f"that were not measured together.")

def _planes_with_data(q_cube: np.ndarray, u_cube: np.ndarray) -> np.ndarray:
    """`_plane_has_data` per plane, one plane at a time: the temporaries are a plane, not a cube."""
    return np.array([_plane_has_data(q, u) for q, u in zip(q_cube, u_cube)], dtype=bool)


def stokes_plane_coverage(
    path: str,
    companions: dict[str, str] | None = None,
    region: tuple[int, int, int, int] | None = None,
) -> list[dict[str, Any]]:
    """Per sub-band of a Q/U pair: file plane, frequency, and whether it carries data.

    The RM worker applies the same rule to the region it transforms; this is
    the way to ask beforehand — a figure choosing the plane to show, a channel
    picker greying out blank sub-bands — on a `region` small enough to be cheap.
    Planes are counted as the file counts them, 0-based, fitted planes included.
    """
    sources = _resolve_stokes_sources(path, ("Q", "U"), companions)
    (q_dataset, q_auth), (u_dataset, u_auth) = sources["Q"], sources["U"]
    layout = _mfimage_subbands(q_dataset)
    offset, planes = (layout[0], (layout[0], len(layout[1]))) if layout else (0, None)
    q = _read_stokes_cube(q_dataset, "Q", authoritative=q_auth, region=region, planes=planes)
    u = _read_stokes_cube(u_dataset, "U", authoritative=u_auth, region=region, planes=planes)
    freq_hz = layout[1] if layout else _frequencies_hz(q_dataset, q.shape[0])
    has_data = _planes_with_data(q, u)
    return [{"plane": offset + i, "freq_hz": float(freq_hz[i]), "has_data": bool(has_data[i])}
            for i in range(q.shape[0])]


def phi_sample_count(phi_min: float, phi_max: float, d_phi: float) -> int:
    """Samples in φ_min, φ_min + dφ, …, up to and including φ_max when it is reached.

    The tolerance covers the rounding of (φ_max − φ_min)/dφ, which grows with the
    endpoints' magnitude: 99999.99..100000 at 0.001 is 10.000 steps, not 9.99999.
    """
    if not (d_phi > 0) or not (phi_max >= phi_min):
        return 0
    if phi_max == phi_min:
        return 1
    scale = max(abs(phi_min), abs(phi_max))
    if d_phi <= 64 * np.finfo(np.float64).eps * scale:
        raise ValueError(f"dφ = {d_phi:g} is below the resolution of φ around {scale:g}.")
    steps = (phi_max - phi_min) / d_phi
    # Never more than half a step, so the count cannot run past φ max.
    tol = min(1e-9 + 8 * np.finfo(np.float64).eps * max(scale, d_phi) / d_phi, 0.5)
    return int(np.floor(steps + tol)) + 1


def worker_rm_synthesis(
    path: str,
    phi_min: float,
    phi_max: float,
    d_phi: float,
    companions: dict[str, str] | None = None,
    reduce: str = "cube",
    region: tuple[int, int, int, int] | None = None,
) -> dict[str, Any]:
    """Rotation Measure synthesis (Brentjens & de Bruyn 2005).

    Computes the Faraday Dispersion Function (FDF):
      F(φ) = (1/N) Σ_i  P(λ²_i) × exp(−2i φ λ²_i)

    where P = Q + iU and λ² comes from the frequency axis of the file that
    supplied Q — not from `path`, whose grid may differ (it does in MGCLS).

    Q and U come from `path` when it carries them, else from `companions`.
    `region` is (x0, y0, w, h) in pixels. `reduce` is "cube" for the whole FDF
    or "peak" for the peak-|F| and peak-φ maps.

    Returns |F(φ)| (or the two peak maps) as base64 float32, the φ grid and the
    RMSF.
    """
    C_LIGHT = 2.99792458e8  # m/s

    if reduce not in ("cube", "peak"):
        raise ValueError(f"reduce must be 'cube' or 'peak', got '{reduce}'.")

    sources = _resolve_stokes_sources(path, ("Q", "U"), companions)
    q_dataset, q_auth = sources["Q"]
    u_dataset, u_auth = sources["U"]
    _require_same_sky_grid(q_dataset, u_dataset)

    # Which planes carry the sub-bands, and at what frequencies. An Obit
    # MFImage cube answers both from its own keywords; anything else from the
    # WCS axis, over every plane.
    q_layout = _mfimage_subbands(q_dataset)
    planes: tuple[int, int] | None = None
    offset = 0                       # file plane of the first sub-band
    if q_layout is not None:
        offset, freq_hz = q_layout
        planes = (offset, len(freq_hz))
        if u_dataset.path != q_dataset.path:
            u_layout = _mfimage_subbands(u_dataset)
            if u_layout is None:
                raise ValueError(
                    f"{q_dataset.path} is an MFImage cube (NSPEC sub-bands) but "
                    f"{u_dataset.path} is not; their planes do not correspond.")
            if u_layout[0] != offset or not np.allclose(u_layout[1], freq_hz, rtol=1e-6):
                raise ValueError(
                    "Stokes Q and U declare different sub-band frequencies; RM synthesis "
                    "would combine them at frequencies they were not measured at.")

    Q_cube = _read_stokes_cube(q_dataset, "Q", authoritative=q_auth, region=region,
                               planes=planes)
    U_cube = _read_stokes_cube(u_dataset, "U", authoritative=u_auth, region=region,
                               planes=planes)
    if Q_cube.shape != U_cube.shape:
        raise ValueError(
            f"Stokes Q and U have different shapes ({Q_cube.shape} vs {U_cube.shape}); "
            f"they must be on the same grid.")

    n_read, ny, nx = Q_cube.shape

    if q_layout is None:
        # λ² from the Q file's own spectral axis — never the primary's, whose
        # grid may differ. When U came from a different file its grid has to
        # agree, or the two are being combined at frequencies they were not
        # measured at.
        freq_hz = _frequencies_hz(q_dataset, n_read)
        if u_dataset.path != q_dataset.path:
            u_freq = _frequencies_hz(u_dataset, n_read)
            if not np.allclose(freq_hz, u_freq, rtol=1e-6):
                raise ValueError(
                    "Stokes Q and U are on different frequency grids "
                    f"({freq_hz[0]:.6g}…{freq_hz[-1]:.6g} Hz vs "
                    f"{u_freq[0]:.6g}…{u_freq[-1]:.6g} Hz); RM synthesis would combine "
                    "them at frequencies they were not measured at.")
    if len(freq_hz) != n_read:                      # pragma: no cover — guarded above
        raise ValueError(
            f"{n_read} planes were read but {len(freq_hz)} frequencies are known.")
    if n_read < 3:
        raise ValueError(
            f"This cube has {n_read} spectral plane(s); RM synthesis needs at least three.")
    # A blank plane must leave the transform: one NaN plane makes every F(φ)
    # NaN, and a zero-filled one biases the 1/N normalisation and the RMSF. A
    # pixel that is NaN in only some planes deliberately stays NaN: its
    # coverage is incomplete, and a renormalised value would hide that.
    # Dropped planes are named as the file counts them (0-based, fitted planes
    # included) and by frequency; the GUI records them by frequency.
    carries_data = _planes_with_data(Q_cube, U_cube)
    kept, dropped = np.flatnonzero(carries_data), np.flatnonzero(~carries_data)
    dropped_planes = (offset + dropped).tolist()
    dropped_freq_hz = freq_hz[dropped].tolist()
    if len(kept) < 3:
        raise ValueError(
            f"Only {len(kept)} of {n_read} sub-bands carry data in this region "
            f"(blank planes {dropped_planes}); RM synthesis needs at least three.")
    freq_hz = freq_hz[kept]
    n_freq = len(kept)
    lambda2 = (C_LIGHT / freq_hz) ** 2   # (n_freq,)

    # φ grid, both ends included: −80..80 must sample +80 too (np.arange stopped
    # one step short, an asymmetric grid that never reached φ max). A range that is
    # not a whole number of steps ends at the last sample not past φ max.
    n_phi = phi_sample_count(phi_min, phi_max, d_phi)
    phi_grid = phi_min + d_phi * np.arange(n_phi, dtype=np.float64)
    if n_phi == 0:
        raise ValueError("Empty φ grid - check phi_min, phi_max, d_phi.")

    if reduce == "cube":
        needed = n_phi * ny * nx * 4
        if needed > _FDF_CUBE_LIMIT_BYTES:
            raise ValueError(
                f"The requested FDF cube is {needed / (1 << 20):.0f} MiB "
                f"({n_phi} φ × {ny} × {nx}), over the {_FDF_CUBE_LIMIT_BYTES >> 20} MiB limit. "
                f"Ask for reduce='peak', a smaller region, or a coarser φ grid.")

    # Complex polarisation cube, assembled plane by plane from the kept
    # sub-bands: no float64 copies of Q and U, which at 7500² are 5.4 GB each.
    P_cube = np.empty((n_freq, ny, nx), dtype=np.complex128)
    for j, i in enumerate(kept):
        P_cube.real[j] = Q_cube[i]
        P_cube.imag[j] = U_cube[i]
    del Q_cube, U_cube

    # FDF: F[phi, y, x] = (1/N) Σ_f P[f,y,x] * exp(-2i*phi*lambda2[f])
    #
    # Evaluated in blocks of φ, and in peak mode never assembled: holding the
    # whole thing would make "peak" cost exactly what the cube costs — the
    # complex intermediate alone is 16 bytes a sample — and the size guard
    # above, which peak mode deliberately skips, would protect nothing. The
    # running maximum is all the peak maps need.
    block = max(1, int(_FDF_BLOCK_BYTES // max(1, ny * nx * 16)))

    def kernel_for(lo: int, hi: int) -> np.ndarray:
        return np.exp(-2j * np.outer(phi_grid[lo:hi], lambda2)) / float(n_freq)   # (hi-lo, n_freq), 1/N in
    P_flat = P_cube.reshape(n_freq, -1)                              # a view: P_cube is C-contiguous

    FDF: np.ndarray | None = None
    peak_value: np.ndarray | None = None
    peak_index: np.ndarray | None = None
    if reduce == "cube":
        FDF = np.empty((n_phi, ny, nx), dtype=np.float32)
    for lo in range(0, n_phi, block):
        hi = min(lo + block, n_phi)
        # a BLAS matmul: the same contraction as the einsum, ~20× faster at the
        # Figure 6 scale (900² cutout: 0.7 s instead of 14 s per FDF)
        chunk = np.abs(kernel_for(lo, hi) @ P_flat).astype(np.float32).reshape(hi - lo, ny, nx)
        if FDF is not None:
            FDF[lo:hi] = chunk
            continue
        if hi - lo == 1:                     # one φ per block at full field: no argmax needed
            local_value, local_index = chunk[0], 0
        else:
            local_index = np.argmax(chunk, axis=0)
            local_value = np.take_along_axis(chunk, local_index[np.newaxis], axis=0)[0]
        if peak_value is None:
            peak_value = np.array(local_value, copy=True)
            peak_index = np.full((ny, nx), lo, dtype=np.intp) + local_index
        else:
            better = local_value > peak_value
            np.putmask(peak_index, better, local_index + lo)
            np.maximum(peak_value, local_value, out=peak_value)

    # RMSF: theoretical RM spread function as a 1-D array in the same φ space
    # R(φ) = (1/N) Σ_f exp(-2i*φ*λ²_f)
    rmsf = np.abs(np.concatenate([kernel_for(lo, min(lo + block, n_phi)).sum(axis=1)
                                  for lo in range(0, n_phi, block)])).tolist()

    result: dict[str, Any] = {
        "n_phi": n_phi,
        "n_freq": n_freq,
        "dropped_planes": dropped_planes,
        "dropped_freq_hz": dropped_freq_hz,
        "width": nx,
        "height": ny,
        "scalar_type": "float32",
        "phi_min": float(phi_min),
        "phi_max": float(phi_max),
        "d_phi": float(d_phi),
        "phi_grid": phi_grid.tolist(),
        "rmsf": rmsf,
        "reduce": reduce,
    }
    if reduce == "peak":
        assert peak_value is not None and peak_index is not None
        peak_phi = phi_grid[peak_index].astype(np.float32)
        # A pixel whose F(φ) is NaN everywhere — one NaN channel is enough to
        # poison it — has no peak. argmax still answers 0, which would publish
        # φ_min as that pixel's rotation measure: a finite, plausible, entirely
        # invented number. NaN says "no measurement", which is what it is.
        undefined = ~np.isfinite(peak_value)
        peak_phi[undefined] = np.nan
        peak_value = np.where(undefined, np.nan, peak_value)
        result["range_min"], result["range_max"] = _finite_range(peak_value)
        result["phi_peak_min"], result["phi_peak_max"] = _finite_range(peak_phi)
        # The noise of the peak map, 1.4826·MAD over the pixels that have one (an
        # exact 0 is a pixel with no data, not a measurement): what a "peak above
        # N σ" significance cut on the Faraday depth is counted in.
        measured = peak_value[np.isfinite(peak_value) & (peak_value != 0.0)]
        result["peak_sigma"] = (float(1.4826 * np.median(np.abs(measured - np.median(measured))))
                                if measured.size else None)   # JSON has no NaN
        result["data_base64"] = _b64f32(np.asarray(peak_value, dtype=np.float32))
        result["phi_peak_base64"] = _b64f32(peak_phi)
        return result
    assert FDF is not None

    range_min, range_max = _finite_range(FDF)
    result["range_min"] = float(range_min)
    result["range_max"] = float(range_max)
    result["data_base64"] = _b64f32(FDF)
    return result


# ── C-01: Angular power spectrum ──────────────────────────────────────────────
