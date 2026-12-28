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
from typing import Any, Sequence  # noqa: F401

import numpy as np

from ..fits_dataset import (  # noqa: F401
    USER_BEAM_NOTE, ScientificFitsDataset, copy_intensity_provenance,
)
from .abort import check_abort
from ._common import (  # noqa: F401
    logger,
    _qt_zlib_compress,
    _b64f32,
    _b64i32,
    _b64f32_compressed,
    _b64i32_compressed,
    _b64u8_compressed,
    _finite_range,
    _integrated_spacing,
    scaled_f32,
)


#: The grid an isosurface is extracted from: at most this many voxels, the cube
#: sampled with a stride when larger. A surface finer than the viewer's own
#: copy of the cube shows nothing more, and at full resolution a 512³ density
#: field at a low threshold gave 176 M triangles (583 MB, 200 s).
ISO_MAX_VOXELS = 256 ** 3

#: The surface sent to the viewer: at most this many triangles, the stride
#: doubled until it fits (8.7 M triangles of a 512³ cube are 34 MB on the wire).
ISO_MAX_POLYS = 4_000_000

#: Below this many samples along the shortest axis the surface no longer
#: follows the cube; the request fails rather than coarsen further.
_ISO_MIN_SAMPLES = 32


def _samples(shape: tuple[int, ...], strides: tuple[int, ...]) -> list[int]:
    return [-(-n // s) for n, s in zip(shape, strides)]


def _iso_stride(shape: tuple[int, ...], max_voxels: int | None = None) -> tuple[int, ...]:
    """Per-axis strides whose sampled grid holds at most ``max_voxels``
    (ISO_MAX_VOXELS by default). The axis with the most samples is coarsened
    first, so a short axis (a radio cube's 40 channels) keeps its resolution
    while the long ones are sampled."""
    max_voxels = ISO_MAX_VOXELS if max_voxels is None else max_voxels
    strides = [1] * len(shape)
    while np.prod(_samples(shape, strides), dtype=np.float64) > max_voxels:
        counts = _samples(shape, strides)
        strides[counts.index(max(counts))] += 1
    return tuple(strides)


def _coarser(shape: tuple[int, ...], strides: tuple[int, ...]) -> tuple[int, ...] | None:
    """The strides doubled on every axis that keeps _ISO_MIN_SAMPLES samples
    doubled; None when no axis can be coarsened."""
    out = tuple(s * 2 if -(-n // (2 * s)) >= _ISO_MIN_SAMPLES else s
                for n, s in zip(shape, strides))
    return None if out == tuple(strides) else out


def _decode_mask(mask: dict[str, Any], shape: tuple[int, ...]):
    """The request's mask (:class:`app.schemas.IsosurfaceMask`) over a cube of
    ``shape``, as a :class:`app.line_mask.StridedMask`."""
    from ..line_mask import StridedMask  # noqa: PLC0415

    grid = tuple(int(n) for n in mask["shape"])
    # A preview is never larger than its cube: that also bounds the inflation.
    if len(grid) != 3 or any(not 0 < g <= n for g, n in zip(grid, shape)):
        raise ValueError(f"A mask of shape {grid} does not fit a cube of {tuple(shape)}.")
    size = grid[0] * grid[1] * grid[2]
    packed = base64.b64decode(mask["data_base64"])[4:]   # qCompress: length, zlib
    inflater = zlib.decompressobj()
    raw = inflater.decompress(packed, size + 1)
    if len(raw) != size:
        raise ValueError(f"The mask does not hold the {size} bytes of its shape.")
    keep = np.frombuffer(raw, dtype=np.uint8).reshape(grid) != 0
    return StridedMask(keep, mask.get("stride", 1.0), shape, mask.get("offset", 0.0))


def _as_drawn(cube: np.ndarray, stride: tuple[int, ...], mask) -> None:
    """Give the blanks, and the voxels outside ``mask``, the minimum of ``cube``
    in place: what the render session contours. A NaN left in the array makes
    the vertices next to it NaN."""
    finite = np.isfinite(cube)
    if mask is not None:
        finite &= mask.at(*(np.arange(cube.shape[i]) * stride[i] for i in range(3)))
    if finite.all():
        return
    values = cube[np.isfinite(cube)]
    np.copyto(cube, values.min() if values.size else 0.0, where=~finite)


def worker_isosurface(path: str, width: int, height: int, depth: int,
                      threshold: float | Sequence[float],
                      mask: dict[str, Any] | None = None) -> dict[str, Any]:
    """
    Compute VTK isosurfaces (vtkFlyingEdges3D) from a FITS cube, at one level
    (``threshold``) or at several (a list of levels, issue #526).

    The cube is loaded with memmap=True and materialised only in the worker
    process; the main FastAPI process never touches the large array. A large
    cube is sampled with per-axis strides (ISO_MAX_VOXELS), coarsened while the
    surfaces together exceed ISO_MAX_POLYS; the points stay in the full cube's
    voxel coordinates. A level that cuts no voxels has no surface and is listed
    in ``skipped_levels``; none having one is an error. ``sampled_for`` says why
    ``stride`` is above 1: ``"size"`` (the cube), ``"triangles"`` (the surfaces),
    or both; only the second is helped by a higher level.

    The result's first-surface keys (``points_base64``…) are those of the lowest
    level with a surface, as when there was one level; ``levels`` holds each.

    Blanks, and with ``mask`` the voxels outside it, count as the cube's
    minimum, so the surface is of what the viewer's volume shows.
    """
    try:
        import vtk  # noqa: PLC0415
        from vtk.util.numpy_support import vtk_to_numpy  # noqa: PLC0415
    except ImportError as exc:
        raise RuntimeError(f"VTK Python bindings are required: {exc}") from exc

    values = sorted({float(v) for v in np.atleast_1d(threshold)})
    several = len(values) > 1
    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 3:
            raise ValueError("Isosurface endpoint requires a 3D cube.")
        actual_depth, actual_height, actual_width = data.shape
        if (width, height, depth) != (actual_width, actual_height, actual_depth):
            logger.info(
                "[isosurface] geometry override path=%s requested=(%s,%s,%s) actual=(%s,%s,%s)",
                dataset.path,
                width,
                height,
                depth,
                actual_width,
                actual_height,
                actual_depth,
            )
        drawn = None if mask is None else _decode_mask(mask, data.shape)
        stride = _iso_stride(data.shape)
        size_stride = stride
        while True:
            sz, sy, sx = stride
            cube = np.array(data[::sz, ::sy, ::sx], dtype=np.float32, order="C")   # a copy
            _as_drawn(cube, stride, drawn)
            meshes: list[tuple[float, Any]] = []
            total = 0
            for value in values:
                mesh = _flying_edges(vtk, cube, stride, value)
                if mesh.GetNumberOfPolys() > 0:
                    meshes.append((value, mesh))
                    total += int(mesh.GetNumberOfPolys())
                if total > ISO_MAX_POLYS:
                    break   # over budget already: the next stride, not the rest
            if total <= ISO_MAX_POLYS:
                break
            coarser = _coarser(data.shape, stride)
            if coarser is None:
                listed = ", ".join(f"{v:g}" for v in values)
                subject = (f"The surfaces at levels {listed} have" if several
                           else f"The surface at threshold {listed} has")
                raise ValueError(
                    f"{subject} too many triangles to draw "
                    f"({total:,} on a grid sampled every {stride} voxels (z, y, x)): "
                    f"raise the {'lowest level' if several else 'threshold'}.")
            stride = coarser
    finally:
        hdul.close()
    if stride != (1, 1, 1):
        logger.info("[isosurface] path=%s levels=%s sampled every %s voxels (z, y, x): %d triangles",
                    dataset.path, values, stride, total)

    if not meshes:
        raise ValueError("Empty isosurface mesh for " + (
            f"levels {', '.join(f'{v:g}' for v in values)}." if several
            else f"threshold {values[0]}."))

    encoded: list[dict[str, Any]] = []
    for value, mesh in meshes:
        pts = vtk_to_numpy(mesh.GetPoints().GetData()).astype(np.float32).reshape(-1)
        polys = vtk_to_numpy(mesh.GetPolys().GetData()).astype(np.int32)
        # One signed byte per component: a direction for the shading needs no
        # more, and floats (which hardly compress) would be most of the answer.
        normals = np.rint(vtk_to_numpy(mesh.GetPointData().GetNormals()) * 127.0).astype(np.int8)
        pts_compression, pts_b64 = _b64f32_compressed(pts)
        _polys_compression, polys_b64 = _b64i32_compressed(polys)
        _normals_compression, normals_b64 = _b64u8_compressed(normals.view(np.uint8), level=1)
        encoded.append({
            "value": value,
            "compression": pts_compression,
            "points_base64": pts_b64,
            "polys_base64": polys_b64,
            "normals_base64": normals_b64,
            "num_points": int(mesh.GetNumberOfPoints()),
            "num_polys": int(mesh.GetNumberOfPolys()),
        })
    first = encoded[0]
    # A level absent from a sampled grid may be a small peak the sampling lost.
    return {
        "compression": first["compression"],
        "points_base64": first["points_base64"],
        "polys_base64": first["polys_base64"],
        "normals_base64": first["normals_base64"],
        "num_points": first["num_points"],
        "num_polys": first["num_polys"],
        "levels": encoded,
        "skipped_levels": [v for v in values if v not in {m[0] for m in meshes}],
        "stride": [int(s) for s in stride],
        "sampled_for": [reason for reason, applies in (
            ("size", size_stride != (1, 1, 1)), ("triangles", stride != size_stride)) if applies],
        "num_polys_total": int(total),
    }


def _flying_edges(vtk, cube: np.ndarray, stride: tuple[int, int, int], threshold: float):
    """The isosurface of ``cube``, a (z, y, x) float32 grid sampled every
    ``stride`` (z, y, x) voxels, in the full cube's voxel coordinates."""
    depth, height, width = cube.shape
    cube_bytes = cube.tobytes()
    image_import = vtk.vtkImageImport()
    image_import.CopyImportVoidPointer(cube_bytes, len(cube_bytes))
    image_import.SetDataScalarTypeToFloat()
    image_import.SetNumberOfScalarComponents(1)
    image_import.SetDataExtent(0, width - 1, 0, height - 1, 0, depth - 1)
    image_import.SetWholeExtent(0, width - 1, 0, height - 1, 0, depth - 1)
    image_import.SetDataSpacing(float(stride[2]), float(stride[1]), float(stride[0]))
    image_import.SetDataOrigin(0.0, 0.0, 0.0)
    image_import.Update()

    contour = vtk.vtkFlyingEdges3D()
    contour.SetInputConnection(image_import.GetOutputPort())
    contour.SetValue(0, threshold)
    # Point normals from the data's gradient, as the render session's surface
    # has them: the desktop lights this mesh as Remote and VR light theirs (#1113).
    contour.ComputeNormalsOn()
    contour.ComputeGradientsOff()
    contour.Update()
    mesh = vtk.vtkPolyData()
    mesh.DeepCopy(contour.GetOutput())   # outlives the filter and the buffer
    return mesh


# ── Worker: Position-Velocity diagram ────────────────────────────────────────
#
# The cut is sampled at a uniform step of one pixel ALONG the path (arc length),
# not at the integer pixels a line rasteriser visits: the offset axis is then
# linear, so the diagram has an exact FITS WCS (CDELT1 = step), and diagonal or
# curved paths are not stretched. Values are bilinear (
# NaN-aware: a blank neighbour is dropped and the weights renormalised, so a
# sample next to a masked pixel keeps its value) at sub-pixel positions, averaged over ``width_pixels`` samples one
# pixel apart along the local normal. Vertices may be fractional: an edited
# path is not snapped to the pixel grid.

PV_STEP_PIXELS = 1.0


def canonical_pv_vertices(vertices: list[list[float]]) -> list[list[float]]:
    """Vertices rounded to 1/1000 pixel. The product cache keys on them and the
    worker computes on them, so both must see the SAME values: a key built from
    rounded vertices while the cut used the raw ones could serve a diagram of a
    different length."""
    return [[round(float(c), 3) for c in v[:2]] for v in vertices if len(v) >= 2]


def _clean_vertices(vertices: list[list[float]]) -> np.ndarray:
    cleaned: list[tuple[float, float]] = []
    for v in canonical_pv_vertices(vertices):
        if len(v) < 2:
            continue
        pt = (float(v[0]), float(v[1]))
        if not (np.isfinite(pt[0]) and np.isfinite(pt[1])):
            continue
        if cleaned and np.hypot(pt[0] - cleaned[-1][0], pt[1] - cleaned[-1][1]) < 1e-6:
            continue
        cleaned.append(pt)
    if len(cleaned) < 2:
        raise ValueError("At least two distinct vertices required for a PV cut.")
    return np.asarray(cleaned, dtype=np.float64)


def _sample_polyline(vertices: np.ndarray, step: float = PV_STEP_PIXELS) -> tuple[np.ndarray, np.ndarray, float]:
    """Points every ``step`` (in the vertices' units) along the polyline, and the
    unit normal at each.

    Returns ``(points (n,2) x/y, normals (n,2), total_length)``. The samples sit at
    arc lengths ``0, step, 2·step, …`` up to the path length; a remainder shorter
    than one step at the end is dropped, which keeps the offset axis exactly
    linear. The normal of a sample is that of the segment it lies on.
    """
    seg = np.diff(vertices, axis=0)
    seg_len = np.hypot(seg[:, 0], seg[:, 1])
    keep = seg_len > 0
    seg, seg_len, starts = seg[keep], seg_len[keep], vertices[:-1][keep]
    total = float(seg_len.sum())
    cum = np.concatenate([[0.0], np.cumsum(seg_len)])
    n = int(np.floor(total / step + 1e-9)) + 1
    s = np.arange(n, dtype=np.float64) * step
    idx = np.clip(np.searchsorted(cum, s, side="right") - 1, 0, len(seg_len) - 1)
    t = (s - cum[idx]) / seg_len[idx]
    points = starts[idx] + seg[idx] * t[:, None]
    tangents = seg[idx] / seg_len[idx][:, None]
    normals = np.stack([-tangents[:, 1], tangents[:, 0]], axis=1)
    return points, normals, total


# Gathered values per block of channels in _bilinear_mean (memory bound).
_PV_GATHER_BUDGET = 4_000_000


def _bilinear_mean(cube: np.ndarray, cx: np.ndarray, cy: np.ndarray, n_samples: int,
                   width_pixels: int, x_limit: int, y_limit: int,
                   stop_file: str | None = None) -> np.ndarray:
    """(depth, n_samples): per channel, the NaN-aware bilinear value at each
    (cx, cy) (slab coordinates, ``n_samples × width_pixels`` of them), averaged
    over the width. Samples outside the cube (``x_limit``/``y_limit`` = cube
    extent in slab coordinates) are blank. ``stop_file`` (app/compute/abort.py)
    is checked before every block of channels."""
    depth, sh, sw = cube.shape
    inside = (cx >= -1e-9) & (cy >= -1e-9) & (cx <= x_limit - 1 + 1e-9) & (cy <= y_limit - 1 + 1e-9)
    ix0 = np.clip(np.floor(cx).astype(np.int64), 0, sw - 1)
    iy0 = np.clip(np.floor(cy).astype(np.int64), 0, sh - 1)
    fx = np.clip(cx - ix0, 0.0, 1.0)
    fy = np.clip(cy - iy0, 0.0, 1.0)
    ix1 = np.minimum(ix0 + 1, sw - 1)
    iy1 = np.minimum(iy0 + 1, sh - 1)
    corners = (
        (iy0, ix0, (1 - fx) * (1 - fy)),
        (iy0, ix1, fx * (1 - fy)),
        (iy1, ix0, (1 - fx) * fy),
        (iy1, ix1, fx * fy),
    )
    n = cx.size
    out = np.full((depth, n_samples), np.nan, dtype=np.float32)
    # ~4 M gathered values per block. ``cube`` stays a lazy memmap slab: the fancy
    # indexing below reads only the neighbour pixels, never whole planes.
    chunk = max(1, _PV_GATHER_BUDGET // max(1, n))
    for z0 in range(0, depth, chunk):
        check_abort(stop_file)
        c = cube[z0 : z0 + chunk]
        nz = min(chunk, depth - z0)
        acc = np.zeros((nz, n), dtype=np.float64)
        wsum = np.zeros((nz, n), dtype=np.float64)
        for iy, ix, w in corners:
            v = np.asarray(c[:, iy, ix], dtype=np.float64)
            ok = np.isfinite(v) & (w > 0)
            acc += np.where(ok, v, 0.0) * w
            wsum += ok * w
        with np.errstate(invalid="ignore", divide="ignore"):
            vals = np.where((wsum > 0) & inside, acc / wsum, np.nan)
        vals = vals.reshape(nz, n_samples, width_pixels)
        with warnings.catch_warnings():
            warnings.simplefilter("ignore", category=RuntimeWarning)   # all-NaN mean
            out[z0 : z0 + chunk] = np.nanmean(vals, axis=2)
    return out


def _pixel_to_plane_arcsec(dataset: ScientificFitsDataset) -> np.ndarray:
    """2×2 matrix taking a pixel offset (dx, dy) to an offset on the projection
    plane in arcsec (the celestial PC/CD matrix × CDELT). Pixels need not be
    square nor the axes orthogonal: distances and normals measured with this
    matrix are angular, which per-axis scales alone are not on a skewed grid."""
    if dataset.wcs is not None:
        try:
            celestial = dataset.wcs.celestial
            if celestial is not None and celestial.pixel_n_dim >= 2:
                m = np.asarray(celestial.pixel_scale_matrix, dtype=np.float64)[:2, :2] * 3600.0
                if np.all(np.isfinite(m)) and abs(np.linalg.det(m)) > 0:
                    return m
        except Exception:  # noqa: BLE001 — fall back to the dataset's mean scale
            pass
    mean = float(dataset.spatial_pixel_scale_arcsec())
    return np.diag([mean, mean])


def _require_spectral_last(dataset: ScientificFitsDataset) -> None:
    # squeeze_to_3d keeps the FIRST three active FITS axes (a 4th, e.g. a full
    # STOKES axis, is dropped as numpy's leading axis, plane 0 kept) and yields
    # (spectral, y, x) only when the spectral axis is the third of them. A
    # transposed cube would be cut along a spatial axis while being labelled with
    # the spectral one, so refuse it.
    kept = dataset.active_axes[:3]
    if len(kept) == 3 and dataset.cube_numpy_spectral_fits_axis() != kept[2]:
        raise ValueError(
            "PV extraction needs the spectral axis to be the cube's last axis "
            "(e.g. NAXIS3); this cube's spectral axis is elsewhere."
        )


def resolve_channel_range(values: np.ndarray, channel_start: int | None, channel_end: int | None,
                          value_min: float | None, value_max: float | None) -> tuple[int, int]:
    """First and last channel (0-based, inclusive) a PV request keeps.

    ``channel_start``/``channel_end`` bound the channels, either may be absent;
    ``value_min``/``value_max`` bound the spectral coordinate (``values``, one
    per channel, in the axis the product is computed on: a velocity or a
    frequency, in either order whatever the sign of CDELT). Both given: the
    channels that satisfy both. The kept channels are the span from the first to
    the last that qualify, so the output axis stays contiguous."""
    n = int(values.size)
    c0 = 0 if channel_start is None else int(channel_start)
    c1 = n - 1 if channel_end is None else int(channel_end)
    if channel_start is not None and channel_end is not None and c0 > c1:
        c0, c1 = c1, c0
    if c0 > n - 1 or c1 < 0 or c0 > c1:
        raise ValueError(f"The channel range lies outside the cube's {n} channels.")
    c0, c1 = max(0, c0), min(n - 1, c1)
    if value_min is not None or value_max is not None:
        lo = -np.inf if value_min is None else float(value_min)
        hi = np.inf if value_max is None else float(value_max)
        if lo > hi:
            lo, hi = hi, lo
        inside = np.flatnonzero((values >= lo) & (values <= hi))
        inside = inside[(inside >= c0) & (inside <= c1)]
        if inside.size == 0:
            raise ValueError("No channel lies in the requested spectral range.")
        c0, c1 = int(inside[0]), int(inside[-1])
    return c0, c1


def compute_pv(path: str, vertices: list[list[float]], width_pixels: int,
               stop_file: str | None = None,
               spectral_choice: dict[str, Any] | None = None,
               spectral_range: dict[str, Any] | None = None,
               display_unit: str | None = None) -> dict[str, Any]:
    """The PV diagram as arrays: ``pv`` (depth, n_samples), sample geometry, and
    the spectral axis (coordinates + linear WCS) and cube metadata. With a
    ``stop_file`` (app/compute/abort.py) an aborted task ends within one block
    of channels, raising ``ComputationAborted``. ``spectral_choice``
    (``spectral_axis.normalize_choice``, issue #496) gives the spectral
    coordinates in another quantity and frame; the diagram itself, one row
    per channel, is the same. ``spectral_range`` (``channel_start``,
    ``channel_end``, ``value_min``, ``value_max``, all optional; see
    ``resolve_channel_range``) keeps only those channels, so the diagram, its
    spectral axis and the work cover the line and not the whole band.
    ``display_unit`` (issue #582) is a brightness unit of the file's offers: the
    diagram is multiplied into it and ``bunit`` is that unit's."""
    check_abort(stop_file)
    verts = _clean_vertices(vertices)
    width_pixels = max(1, int(width_pixels))
    dataset = ScientificFitsDataset(path)
    _require_spectral_last(dataset)
    # Sample in ANGULAR space (arcsec along x and y, locally linear), one step =
    # the finer pixel size: the offset axis is then linear in arcsec whatever the
    # path direction, also when pixels are not square. Square pixels → one pixel.
    m = _pixel_to_plane_arcsec(dataset)
    m_inv = np.linalg.inv(m)
    step_arcsec = float(np.min(np.hypot(m[0], m[1])))   # the shorter pixel side
    points_sky, normals_sky, _ = _sample_polyline(verts @ m.T, step=step_arcsec)
    total_length = float(np.hypot(*np.diff(verts, axis=0).T).sum())   # pixels, informative
    half = 0.5 * float(width_pixels - 1)
    offsets = (np.arange(width_pixels, dtype=np.float64) - half) * step_arcsec
    # (n_samples, width, 2) sample positions on the plane, back to pixels.
    sky = points_sky[:, None, :] + offsets[None, :, None] * normals_sky[:, None, :]
    pix = sky @ m_inv.T
    sx, sy = pix[..., 0], pix[..., 1]
    points = points_sky @ m_inv.T

    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 3:
            raise ValueError("PV extraction requires a 3D cube.")
        depth, height, width = data.shape
        # Read only the spatial bounding box of the samples (+1 for the bilinear
        # neighbour), across all channels.
        x0 = max(0, int(np.floor(sx.min())) - 1)
        x1 = min(width - 1, int(np.ceil(sx.max())) + 1)
        y0 = max(0, int(np.floor(sy.min())) - 1)
        y1 = min(height - 1, int(np.ceil(sy.max())) + 1)
        if x0 > x1 or y0 > y1:
            raise ValueError("The PV path lies outside the cube.")
        n_samples = points.shape[0]
        from ..spectral_axis import axis_provenance, spectral_axis  # noqa: PLC0415
        spectral = dataset.spectral_axis_metadata(0, depth - 1)
        if spectral_choice:
            axis = spectral_axis(dataset.path, spectral_choice["quantity"], spectral_choice["frame"],
                                 spectral_choice["rest_freq_hz"], spectral_choice.get("unit"))
            spectral = {**spectral, "coordinates": np.asarray(axis["values"], dtype=np.float64),
                        "axis_unit": axis["unit"], "axis_type": axis["ctype"]}
            axis_note = axis_provenance(dataset, spectral_choice, axis, axis["ctype"])
        else:
            axis_note = axis_provenance(dataset, None, None, str(spectral["axis_type"]))
        full_coordinates = np.asarray(spectral["coordinates"], dtype=np.float64)
        rng = spectral_range or {}
        c0, c1 = resolve_channel_range(full_coordinates, rng.get("channel_start"), rng.get("channel_end"),
                                       rng.get("value_min"), rng.get("value_max"))
        # The slab view stays lazy (memmap): _bilinear_mean reads it a block of
        # channels at a time, so a long diagonal never materialises the cube.
        pv = _bilinear_mean(data[c0 : c1 + 1, y0 : y1 + 1, x0 : x1 + 1], (sx - x0).ravel(), (sy - y0).ravel(),
                            n_samples, width_pixels, width - x0, height - y0, stop_file)
    finally:
        hdul.close()
    valid_samples = int(np.isfinite(pv).sum())
    if valid_samples <= 0:
        raise ValueError("No valid data found along the PV cut.")
    from ..display_units import brightness_conversion  # noqa: PLC0415
    bunit = dataset.intensity_unit
    shown = brightness_conversion(bunit, display_unit)
    if shown is not None:
        pv = scaled_f32(pv, shown[0])
        bunit = shown[1]

    coordinates = full_coordinates[c0 : c1 + 1]
    if coordinates.size >= 2:
        crval, cdelt = float(coordinates[0]), float(coordinates[1] - coordinates[0])
    else:
        crval, cdelt = (float(coordinates[0]) if coordinates.size else 0.0), 1.0
    logger.info(
        "[pv] path=%s samples=%s width=%s slab_x=%s..%s slab_y=%s..%s spectral=%s[%s]",
        dataset.path, n_samples, width_pixels, x0, x1, y0, y1,
        spectral["axis_type"], spectral["axis_unit"] or "-",
    )
    return {
        "pv": pv,
        # Offsets in steps (one step = the finer pixel) and the step's angular size.
        "positions": np.arange(n_samples, dtype=np.float64),
        "step_pixels": PV_STEP_PIXELS,
        "pixel_scale_arcsec": float(step_arcsec),
        "sky_matrix_arcsec": m,
        # Where each vertex lies on the offset axis (arcsec from the first).
        "vertex_offsets_arcsec": np.concatenate(
            [[0.0], np.cumsum(np.hypot(*np.diff(verts @ m.T, axis=0).T))]),
        "channel_start": c0,
        "channel_end": c1,
        "vertices": verts,
        "width_pixels": width_pixels,
        "total_length": total_length,
        "valid_samples": valid_samples,
        "spectral_coordinates": coordinates,
        "spectral_crval": crval,
        "spectral_cdelt": cdelt,
        "spectral_ctype": str(spectral["axis_type"]),
        "spectral_cunit": str(spectral["axis_unit"]),
        "spectral_choice": spectral_choice,
        "axis_note": axis_note,
        "bunit": bunit,
        "dataset": dataset,
    }


def worker_pv(path: str, vertices: list[list[float]], width_pixels: int,
              stop_file: str | None = None,
              spectral_choice: dict[str, Any] | None = None,
              spectral_range: dict[str, Any] | None = None,
              display_unit: str | None = None) -> dict[str, Any]:
    r = compute_pv(path, vertices, width_pixels, stop_file, spectral_choice, spectral_range,
                   display_unit)
    pv = r["pv"]
    dataset = r["dataset"]
    positions = r["positions"].astype(np.float32)
    positions_arcsec = positions * r["pixel_scale_arcsec"]
    pos_compression, pos_b64 = _b64f32_compressed(positions)
    _, pos_arcsec_b64 = _b64f32_compressed(positions_arcsec)
    _, data_b64 = _b64f32_compressed(pv.reshape(-1))
    return {
        "num_samples": int(pv.shape[1]),
        "depth": int(pv.shape[0]),
        "scalar_type": "float32",
        "compression": pos_compression,
        "positions_base64": pos_b64,
        "positions_arcsec_base64": pos_arcsec_b64,
        "pixel_scale_arcsec_per_pixel": r["pixel_scale_arcsec"],
        "spatial_unit": "arcsec",
        "data_base64": data_b64,
        "computed_on": "spatial_slab",
        "width_pixels": r["width_pixels"],
        # The band is width_pixels steps wide, a step being the finer pixel.
        "width_arcsec": float(r["width_pixels"] * r["pixel_scale_arcsec"]),
        "vertex_offsets_arcsec": [float(v) for v in r["vertex_offsets_arcsec"]],
        "channel_start": r["channel_start"],
        "channel_end": r["channel_end"],
        "vertex_count": int(r["vertices"].shape[0]),
        "total_length": float(r["total_length"]),
        "valid_samples": r["valid_samples"],
        "step_pixels": r["step_pixels"],
        # Pixel offset → projection-plane arcsec, row-major [[a, b], [c, d]]: the
        # geometry the cut was sampled in, so a client can draw the same band.
        "sky_matrix_arcsec": [float(v) for v in np.asarray(r["sky_matrix_arcsec"]).ravel()],
        "spectral_axis_type": r["spectral_ctype"],
        "spectral_axis_unit": r["spectral_cunit"],
        # Channel coordinates in the axis unit, channel 0 first: the plot's y
        # values. float64 — a float32 frequency in Hz loses the channel width.
        "spectral_coordinates_base64": base64.b64encode(
            np.ascontiguousarray(r["spectral_coordinates"], dtype="<f8").tobytes()).decode("ascii"),
        "spectral_crval": r["spectral_crval"],
        "spectral_cdelt": r["spectral_cdelt"],
        **r["axis_note"],
        "bunit": r["bunit"],
        "beam_major": dataset.beam.major,
        "beam_minor": dataset.beam.minor,
        "beam_pa": dataset.beam.pa,
    }


def _copy_spectral_axis(dataset: ScientificFitsDataset, hdr, out_axis: int,
                        first_channel: int = 0) -> None:
    """The cube's own spectral-axis WCS, renumbered to ``out_axis``. The channels
    are kept in order, from ``first_channel``, so CRPIX only moves by that many
    channels (0 for the whole band); copying the
    algorithm (e.g. ``VOPT-F2W``), its parameters and the PC/CD scale keeps a
    non-linear axis exact, which a CRVAL/CDELT pair taken from two channels
    would not."""
    n = dataset.cube_numpy_spectral_fits_axis()
    src, raw = dataset.sanitized_header, dataset.header

    def get(key, default=None):
        return src.get(key, raw.get(key, default))

    hdr[f"CTYPE{out_axis}"] = str(get(f"CTYPE{n}", "SPECTRAL"))
    if get(f"CUNIT{n}") is not None:
        hdr[f"CUNIT{out_axis}"] = str(get(f"CUNIT{n}"))
    hdr[f"CRPIX{out_axis}"] = float(get(f"CRPIX{n}", 1.0)) - int(first_channel)
    hdr[f"CRVAL{out_axis}"] = float(get(f"CRVAL{n}", 0.0))
    if get(f"CD{n}_{n}") is not None:
        cdelt = float(get(f"CD{n}_{n}"))
    else:
        cdelt = float(get(f"CDELT{n}", 1.0)) * float(get(f"PC{n}_{n}", 1.0))
    hdr[f"CDELT{out_axis}"] = cdelt
    for kind in ("PV", "PS"):
        for m in range(0, 100):
            if get(f"{kind}{n}_{m}") is not None:
                hdr[f"{kind}{out_axis}_{m}"] = get(f"{kind}{n}_{m}")
    if get(f"CNAME{n}") is not None:
        hdr[f"CNAME{out_axis}"] = get(f"CNAME{n}")


#: A spectral axis is written as a linear FITS axis when no channel is further
#: than this fraction of a channel width from the straight line through the
#: first and last ones.
_LINEAR_AXIS_TOLERANCE = 1e-3


def _linear_spectral_rows(pv: np.ndarray, values: np.ndarray
                          ) -> tuple[np.ndarray, float, float, float, bool]:
    """``pv`` (one row per channel) on a linear axis, for a FITS header.

    ``values`` are the channel values in the chosen quantity and frame. A
    radio velocity or a frequency, also in another frame, is linear in the
    channel number (a frame change multiplies every frequency by one factor),
    so the rows are returned as they are, with CRVAL = ``values[0]`` and CDELT
    the channel step. An optical velocity is not (v = c(ν0/ν − 1)); its rows
    are then interpolated linearly, per column, onto ``len(values)`` evenly
    spaced values from the first to the last channel. Returns
    ``(rows, crval, cdelt, worst, resampled)``; ``worst`` is the largest
    distance of a channel from the linear axis, in channel widths (what the
    interpolation moves a feature by at most, for a smooth line)."""
    n = int(values.size)
    if n < 2:
        return pv, float(values[0]) if n else 0.0, 1.0, 0.0, False
    cdelt = float(values[-1] - values[0]) / (n - 1)
    line = float(values[0]) + cdelt * np.arange(n)
    worst = float(np.max(np.abs(values - line)) / abs(cdelt)) if cdelt else 0.0
    if worst <= _LINEAR_AXIS_TOLERANCE:
        return pv, float(values[0]), cdelt, worst, False
    if not (np.all(np.diff(values) > 0) or np.all(np.diff(values) < 0)):
        raise ValueError("The spectral axis is not monotonic: it cannot be written as a PV axis.")
    # Fractional channel of each evenly spaced value (np.interp wants increasing x).
    order = slice(None) if values[-1] > values[0] else slice(None, None, -1)
    where = np.interp(line, values[order], np.arange(n, dtype=np.float64)[order])
    lo = np.minimum(np.floor(where).astype(np.intp), n - 2)
    t = (where - lo)[:, None]
    with np.errstate(invalid="ignore"):
        rows = np.where(t == 0.0, pv[lo],
                        np.where(t == 1.0, pv[lo + 1], pv[lo] * (1.0 - t) + pv[lo + 1] * t))
    return rows.astype(pv.dtype, copy=False), float(values[0]), cdelt, worst, True


def worker_pv_save_fits(path: str, output_path: str, vertices: list[list[float]],
                        width_pixels: int, stop_file: str | None = None,
                        spectral_choice: dict[str, Any] | None = None,
                        spectral_range: dict[str, Any] | None = None,
                        display_unit: str | None = None) -> dict[str, Any]:
    """Compute the PV diagram and write it as a 2-D FITS image with WCS.

    Axis 1 is the offset along the path (CTYPE1 ``OFFSET``, arcsec, 0 at the first
    vertex), axis 2 the cube's own spectral axis WCS (see _copy_spectral_axis). BUNIT, beam, rest frequency and SPECSYS
    come from the cube; the path is written as HISTORY in pixel and sky coordinates.
    """
    from astropy.io import fits  # noqa: PLC0415

    r = compute_pv(path, vertices, width_pixels, stop_file, spectral_choice, spectral_range,
                   display_unit)
    check_abort(stop_file)   # not a byte of an aborted job's product is written
    dataset = r["dataset"]
    src = dataset.header
    hdr = fits.Header()
    hdr["CTYPE1"] = ("OFFSET", "Offset along the PV path")
    hdr["CUNIT1"] = "arcsec"
    hdr["CRPIX1"] = 1.0
    hdr["CRVAL1"] = 0.0
    hdr["CDELT1"] = r["step_pixels"] * r["pixel_scale_arcsec"]
    pv_rows = r["pv"]
    resampled = None
    if spectral_choice:
        # The chosen axis (issue #496): a linear axis in that quantity and frame.
        pv_rows, crval, cdelt, worst, was_resampled = _linear_spectral_rows(
            r["pv"], r["spectral_coordinates"])
        hdr["CTYPE2"] = r["spectral_ctype"]
        hdr["CUNIT2"] = r["spectral_cunit"]
        hdr["CRPIX2"] = 1.0
        hdr["CRVAL2"] = crval
        hdr["CDELT2"] = cdelt
        resampled = (worst, cdelt) if was_resampled else None
    else:
        _copy_spectral_axis(dataset, hdr, out_axis=2, first_channel=r["channel_start"])
    for key in ("RESTFRQ", "RESTFREQ", "RESTWAV", "RESTWAVE", "SPECSYS", "SSYSOBS", "VELOSYS",
                "VELREF", "ZSOURCE", "OBJECT", "TELESCOP", "EQUINOX", "RADESYS", "MJD-OBS", "DATE-OBS"):
        if key in src:
            hdr[key] = src[key]
    if spectral_choice:
        note = r["axis_note"]
        hdr["SPECQNT"] = (note["spectral_quantity"], "Spectral quantity of axis 2")
        for key in ("SPECSYS", "RESTFRQ"):
            hdr.remove(key, ignore_missing=True)
        if note["spectral_frame"]:
            hdr["SPECSYS"] = (note["spectral_frame"], "Reference frame of axis 2")
        if note["rest_freq_hz"]:
            hdr["RESTFRQ"] = (float(note["rest_freq_hz"]), "[Hz] Rest frequency of the velocities")
        if resampled:
            hdr["HISTORY"] = ("Spectral axis resampled to a linear grid: the axis is not "
                              "linear in the channel number")
            hdr["HISTORY"] = (f"(largest departure {resampled[0]:.3g} channel widths); rows "
                              "interpolated linearly")
        if note["spectral_note"]:
            hdr["HISTORY"] = str(note["spectral_note"])[:70]
    if r["bunit"]:
        hdr["BUNIT"] = r["bunit"]
    copy_intensity_provenance(src, hdr)
    if dataset.beam_source == "user":
        hdr.add_comment(USER_BEAM_NOTE)
    beam = dataset.beam
    if beam.major and beam.minor:
        hdr["BMAJ"] = float(beam.major)
        hdr["BMIN"] = float(beam.minor)
        hdr["BPA"] = float(beam.pa or 0.0)
    hdr["PVWIDTH"] = (int(r["width_pixels"]), "PV path width (cube pixels)")
    hdr["PVWIDARC"] = (float(r["width_pixels"] * r["pixel_scale_arcsec"]), "PV path width (arcsec)")
    hdr["PVCHAN1"] = (int(r["channel_start"]), "First cube channel kept (0-based)")
    hdr["PVCHAN2"] = (int(r["channel_end"]), "Last cube channel kept (0-based)")
    hdr["PVSTEP"] = (float(r["step_pixels"] * r["pixel_scale_arcsec"]), "Sample step along the path (arcsec)")
    hdr["HISTORY"] = f"VisIVO PV diagram of {Path(dataset.path).name}"
    sky = None
    if dataset.wcs is not None:
        try:
            sky = dataset.wcs.celestial.pixel_to_world_values(r["vertices"][:, 0], r["vertices"][:, 1])
        except Exception:  # noqa: BLE001 — sky positions are informative only
            sky = None
    # One card per line, each within the 72 characters a HISTORY card holds: a
    # longer line is wrapped by astropy in the middle of a number.
    hdr["HISTORY"] = "PV vertices: 0-based pixel (x, y); world (deg) in the cube's frame"
    for i, (x, y) in enumerate(r["vertices"]):
        # Numbered from 1 as on the display.
        line = f"PV vertex {i + 1}: pix {x:.3f} {y:.3f}"
        if sky is not None:
            line += f" world {float(sky[0][i]):.6f} {float(sky[1][i]):.6f}"
        hdr["HISTORY"] = line
    fits.PrimaryHDU(data=pv_rows, header=hdr).writeto(output_path, overwrite=False)
    finite = pv_rows[np.isfinite(pv_rows)]
    return {
        "output_path": output_path,
        "width": int(pv_rows.shape[1]),
        "height": int(pv_rows.shape[0]),
        "range_min": float(finite.min()) if finite.size else 0.0,
        "range_max": float(finite.max()) if finite.size else 0.0,
        "bunit": r["bunit"] or "",
    }


# ── Worker: per-channel noise (MAD → σ) ──────────────────────────────────────
