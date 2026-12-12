from __future__ import annotations

import base64
import math
import textwrap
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

from ..fits_dataset import ScientificFitsDataset, cube_axes  # noqa: F401
from ..noise_threshold import plane_mad
from ._common import (  # noqa: F401
    logger,
    _qt_zlib_compress,
    _b64f32,
    _b64i32,
    _b64f32_compressed,
    _b64u8_compressed,
    _b64i32_compressed,
    _finite_range,
    _integrated_spacing,
    scaled_f32,
)
from .imutils import cube_header


def plane_view(
    width: int, height: int, max_longest_side: int = 0,
    region: tuple[int, int, int, int] | None = None,
) -> tuple[int, int, int, int, int]:
    """``(x0, x1, y0, y1, stride)`` of the samples a slice request is answered
    with (issue #381): the region, inclusive and clamped to the plane (the
    whole plane without one), read every ``stride`` pixels, the smallest
    integer stride that keeps both sides within ``max_longest_side``.

    An integer stride rather than a resampled grid: each sample is a source
    pixel, so the values are the cube's own and the client places them with an
    origin and a spacing, no interpolation of the frame. ``max_longest_side``
    0 keeps every pixel.
    """
    if region is None:
        x0, x1, y0, y1 = 0, width - 1, 0, height - 1
    else:
        x0, x1, y0, y1 = (int(v) for v in region)
        x0, x1 = max(0, x0), min(x1, width - 1)
        y0, y1 = max(0, y0), min(y1, height - 1)
        if x0 > x1 or y0 > y1:
            raise ValueError("The slice region lies outside the plane.")
    longest = max(x1 - x0 + 1, y1 - y0 + 1)
    stride = 1 if max_longest_side <= 0 else max(1, -(-longest // int(max_longest_side)))
    return x0, x1, y0, y1, stride


SLICE_AXES = ("x", "y", "z")


def axis_plane_index(coordinate: float, crpix: float, crval: float, cdelt: float,
                     n: int) -> int:
    """The 0-based plane of an ``n``-plane axis nearest to ``coordinate``, in the
    axis' own world units (``crval`` at 1-based pixel ``crpix``, ``cdelt`` per
    plane: the linear axes of a simulation grid). A coordinate beyond the first
    or last plane by more than half a plane is an error, not a clamp: a typed
    ``x = 12`` on a grid that ends at 1 must not silently show the last plane.
    """
    if not (math.isfinite(coordinate) and math.isfinite(cdelt)) or cdelt == 0.0:
        raise ValueError("The axis has no usable spacing for a coordinate.")
    pixel = (coordinate - crval) / cdelt + crpix - 1.0
    index = int(round(pixel))
    if pixel < -0.5 or pixel > n - 0.5:
        lo, hi = sorted((crval + (0 - (crpix - 1.0)) * cdelt,
                         crval + (n - 1 - (crpix - 1.0)) * cdelt))
        raise ValueError(f"Coordinate {coordinate:g} is outside the axis ({lo:g} to {hi:g}).")
    return min(max(index, 0), n - 1)


def slice_plane_dims(shape: tuple[int, int, int], axis: str) -> tuple[int, int, int]:
    """``(planes, width, height)`` of the slices along ``axis`` of a ``(z, y, x)``
    cube: z planes are x by y, y planes x by z, x planes y by z (the plane's
    horizontal axis first, as the other two axes follow the cube's order)."""
    depth, height, width = (int(n) for n in shape)
    if axis == "z":
        return depth, width, height
    if axis == "y":
        return height, width, depth
    if axis == "x":
        return width, height, depth
    raise ValueError(f"Unknown slice axis {axis!r}; expected x, y or z.")


def axis_plane(data, axis: str, index: int, rows: slice, cols: slice) -> np.ndarray:
    """The ``rows`` x ``cols`` window of plane ``index`` along ``axis`` of a
    ``(z, y, x)`` cube, read through the memory map so only that window is
    touched (a strided x plane reads one sample per row, not the cube)."""
    if axis == "z":
        return data[index, rows, cols]
    if axis == "y":
        return data[rows, index, cols]
    return data[rows, cols, index]


def worker_cube_slice(
    path: str, index: int, max_longest_side: int = 0,
    region: tuple[int, int, int, int] | None = None,
    axis: str = "z", coordinate: float | None = None, value_scale: float = 1.0,
) -> dict[str, Any]:
    """One plane of a cube along ``axis`` (z: a channel, x or y: a section of a
    simulation volume), or the strided part of it a view needs.

    A plane is ``width`` x ``height`` with the horizontal axis first among the
    two left: z planes are x by y, y planes x by z, x planes y by z. With
    ``coordinate`` (the axis' world unit) the plane is the nearest one to it
    and ``index`` is ignored.

    With memmap=True astropy reads only the bytes of the samples asked for: a
    stride skips whole rows, so a view-sized answer of a wide channel reads a
    fraction of the plane and encodes a few MB instead of hundreds (issue
    #381: a 7233 x 7233 channel took over the client's 30 s, most of it zlib
    on 209 MB of noise and the transfer of the base64 text).
    """
    import time as _time
    t0 = _time.perf_counter()
    axis = axis.lower()
    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 3:
            raise ValueError("Slice endpoint requires a 3D cube.")
        planes, full_w, full_h = slice_plane_dims(data.shape, axis)
        if coordinate is not None:
            geo = dataset.geometry_metadata()
            k = SLICE_AXES.index(axis)
            index = axis_plane_index(coordinate, geo["crpix"][k], geo["crval"][k],
                                     geo["cdelt"][k], planes)
        if index < 0 or index >= planes:
            raise ValueError(f"Slice index {index} out of range [0, {planes - 1}].")
        x0, x1, y0, y1, stride = plane_view(full_w, full_h, max_longest_side, region)
        plane = np.asarray(axis_plane(data, axis, index, slice(y0, y1 + 1, stride),
                                      slice(x0, x1 + 1, stride)), dtype=np.float32)
        plane = scaled_f32(plane, value_scale)
        t_read = _time.perf_counter()
    finally:
        hdul.close()

    range_min, range_max = _finite_range(plane)
    # Level 1: on float32 noise level 6 saves under 1 % more and costs 10 %
    # more time; neither saves much, so the payload is kept small by the stride.
    compression, data_b64 = _b64f32_compressed(plane, level=1)
    t_encode = _time.perf_counter()
    print(
        "[slice-timing] {}={} shape=({},{}) stride={} raw_kB={:.0f} wire_kB={:.0f} "
        "stages_s: read={:.3f} encode={:.3f} total={:.3f}".format(
            axis, index, int(plane.shape[0]), int(plane.shape[1]), stride,
            plane.nbytes / 1024.0, len(data_b64) / 1024.0,
            t_read - t0, t_encode - t_read, t_encode - t0,
        ),
        flush=True,
    )
    return {
        "width": int(plane.shape[1]),
        "height": int(plane.shape[0]),
        "scalar_type": "float32",
        "range_min": range_min,
        "range_max": range_max,
        "compression": compression,
        "data_base64": data_b64,
        "full_width": full_w,
        "full_height": full_h,
        "x0": x0,
        "y0": y0,
        "stride": stride,
        "axis": axis,
        "index": int(index),
        "planes": int(planes),
    }


def _save_simulation_plane(src_path: str, output_path: str, plane: np.ndarray, axis: str,
                           index: int, geometry: dict[str, Any], src_header,
                           physical: bool) -> dict[str, Any]:
    """The plane of a simulation volume as a 2-D FITS image: linear axes in the
    grid's units (physical when asked and known), the plane's position and,
    with ``physical``, the values scaled by the variable's factor."""
    from astropy.io import fits as _fits  # noqa: PLC0415
    from ..physical_units import VALUE, scales  # noqa: PLC0415

    table = scales(src_path) if physical else {}
    value = table.get(VALUE)
    value_factor = value["factor"] if value else 1.0
    lengths = [table.get(c) for c in ("x", "y", "z")]       # one conversion per axis
    factors = [e["factor"] if e else 1.0 for e in lengths]
    units = [e["unit"] if e else "" for e in lengths]
    if value_factor != 1.0:
        plane = scaled_f32(plane, value_factor)
    k = SLICE_AXES.index(axis)
    horizontal, vertical = ({"z": (0, 1), "y": (0, 2), "x": (1, 2)})[axis]
    header = _fits.Header()
    header["NAXIS"] = 2
    header["NAXIS1"] = int(plane.shape[1])
    header["NAXIS2"] = int(plane.shape[0])
    for number, cube_axis in ((1, horizontal), (2, vertical)):
        header[f"CTYPE{number}"] = SLICE_AXES[cube_axis].upper()
        header[f"CRPIX{number}"] = float(geometry["crpix"][cube_axis])
        header[f"CRVAL{number}"] = float(geometry["crval"][cube_axis]) * factors[cube_axis]
        header[f"CDELT{number}"] = float(geometry["cdelt"][cube_axis]) * factors[cube_axis]
        if units[cube_axis]:
            header[f"CUNIT{number}"] = units[cube_axis]
    position = (float(geometry["crval"][k])
                + (index + 1 - float(geometry["crpix"][k])) * float(geometry["cdelt"][k]))
    header["SLICEAX"] = (axis, "axis the plane is normal to")
    header["SLICEIDX"] = (index, "0-based plane along that axis")
    header["SLICEPOS"] = (position * factors[k],
                          f"plane position{(' [' + units[k] + ']') if units[k] else ''}")
    # A declared scale names the physical unit even when its factor is 1 (the
    # pixels are then unchanged, their unit is not): #611.
    # A blank declared unit means no unit, not the file's.
    bunit = str(value.get("unit") or "") if value else str(src_header.get("BUNIT", ""))
    if bunit:
        header["BUNIT"] = bunit
    for key in ("OBJECT", "PLUTOVAR", "PLUTOTIM", "PLUTOGEO", "VBTFIELD"):
        if key in src_header:
            header[key] = (src_header[key], src_header.comments[key])
    if physical and (value or any(lengths)):
        known = next((e for e in lengths if e), None)
        header["CODEUNIT"] = ("code units", "the file's own values and axes")
        header["UNITFAC"] = (value_factor, "values multiplied by this (code -> physical)")
        header["LENFAC"] = (factors[k], "plane-normal axis coordinates multiplied by this")
        header["UNITSRC"] = ((value or known).get("source", ""),
                             "where the factors came from")
    header.add_history(
        f"VisIVO plane export from {Path(src_path).name}: {axis} plane {index} (0-indexed)"
        + (", physical units" if physical else ""))
    _fits.HDUList([_fits.PrimaryHDU(data=plane, header=header)]).writeto(output_path,
                                                                        overwrite=True)
    range_min, range_max = _finite_range(plane)
    return {
        "width": int(plane.shape[1]),
        "height": int(plane.shape[0]),
        "channel": int(index),
        "range_min": float(range_min),
        "range_max": float(range_max),
        "output_path": output_path,
    }


# ── Worker: cube subvolume ────────────────────────────────────────────────────


def worker_cube_subvolume_raw(
    path: str, x0: int, x1: int, y0: int, y1: int, z0: int, z1: int,
    value_scale: float = 1.0,
) -> dict[str, Any]:
    """Binary-streaming variant of :func:`worker_cube_subvolume`.

    Returns the metadata as usual BUT the voxel buffer is a raw
    little-endian float32 ``bytes`` value (``raw_bytes``) — NO base64
    wrapping, NO compression. The wrapping route streams this body
    directly with metadata in response headers.

    Why NO compression: empirically zlib level 1 on HI cube noise
    achieved ~5% compression (1655 MB → 2055 MB after base64) while
    spending ~50 s of single-CPU time. The encoding pipeline became
    the bottleneck (81 s of the 82 s end-to-end). On noise-dominated
    float32 data zlib effectively cannot save bandwidth, only spend
    it. Skipping compression and base64 together turns a ~80 s
    pipeline into ~5-10 s of pure memcpy + transport.

    Why NOT use Dask: the data path is read-once, no compute. The
    monolithic ProcessPoolExecutor task is simpler and avoids the
    pickle-the-1.6-GB-result-across-cluster overhead.
    """
    import time as _time
    t0 = _time.perf_counter()

    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 3:
            raise ValueError("Subvolume endpoint requires a 3D cube.")
        depth, height, width = data.shape
        x0, x1 = max(0, x0), min(x1, width - 1)
        y0, y1 = max(0, y0), min(y1, height - 1)
        z0, z1 = max(0, z0), min(z1, depth - 1)
        if x0 > x1 or y0 > y1 or z0 > z1:
            raise ValueError("Invalid subvolume ROI.")
        sub = scaled_f32(np.asarray(data[z0 : z1 + 1, y0 : y1 + 1, x0 : x1 + 1],
                                    dtype=np.float32), value_scale)
        t_read = _time.perf_counter()
    finally:
        hdul.close()

    range_min, range_max = _finite_range(sub)
    try:
        spectral = dataset.spectral_axis_metadata(z0, z1)
        spectral_axis_type = str(spectral.get("axis_type", ""))
        spectral_axis_unit = str(spectral.get("axis_unit", ""))
    except Exception:
        spectral_axis_type = ""
        spectral_axis_unit = ""

    # Raw little-endian float32 bytes — what numpy stores natively
    # on x86 / ppc64le. No base64, no compression. The wrapping route
    # streams this as ``application/octet-stream``.
    raw_bytes = np.ascontiguousarray(sub, dtype=np.float32).tobytes()
    t_bytes = _time.perf_counter()
    print(
        "[subvolume-bin-timing] roi=({},{},{},{},{},{}) "
        "shape=({},{},{}) raw={:.1f}MB "
        "stages_s: read={:.2f} tobytes={:.2f} total={:.2f}".format(
            x0, x1, y0, y1, z0, z1,
            int(sub.shape[0]), int(sub.shape[1]), int(sub.shape[2]),
            len(raw_bytes) / 1e6,
            t_read - t0, t_bytes - t_read, t_bytes - t0,
        ),
        flush=True,
    )
    return {
        "width": int(sub.shape[2]),
        "height": int(sub.shape[1]),
        "depth": int(sub.shape[0]),
        "scalar_type": "float32",
        "range_min": float(range_min),
        "range_max": float(range_max),
        "spectral_axis_type": spectral_axis_type,
        "spectral_axis_unit": spectral_axis_unit,
        "bunit": dataset.intensity_unit or "",
        "raw_bytes": raw_bytes,
    }


def worker_cube_subvolume(
    path: str, x0: int, x1: int, y0: int, y1: int, z0: int, z1: int,
    value_scale: float = 1.0,
) -> dict[str, Any]:
    # Stage-by-stage timing so we can prove (or disprove) the
    # "transport is the bottleneck" hypothesis. The result is logged
    # but not returned to the client; it goes into the backend log.
    import time as _time
    t0 = _time.perf_counter()

    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 3:
            raise ValueError("Subvolume endpoint requires a 3D cube.")
        depth, height, width = data.shape
        x0, x1 = max(0, x0), min(x1, width - 1)
        y0, y1 = max(0, y0), min(y1, height - 1)
        z0, z1 = max(0, z0), min(z1, depth - 1)
        if x0 > x1 or y0 > y1 or z0 > z1:
            raise ValueError("Invalid subvolume ROI.")
        t_open = _time.perf_counter()
        # np.asarray on a memmap forces a real disk read of the slab.
        # On BeeGFS this is the dominant I/O cost; if it dwarfs the
        # encoding/transport stages below the bottleneck is the
        # filesystem, not the wire.
        sub = scaled_f32(np.asarray(data[z0 : z1 + 1, y0 : y1 + 1, x0 : x1 + 1],
                                    dtype=np.float32), value_scale)
        t_read = _time.perf_counter()
    finally:
        hdul.close()

    range_min, range_max = _finite_range(sub)
    t_range = _time.perf_counter()

    # Spectral metadata for each channel in the sub-volume — used by
    # Channel Maps to label each panel with velocity / frequency.
    try:
        spectral = dataset.spectral_axis_metadata(z0, z1)
        spectral_coords = list(spectral.get("coordinates", []))
        spectral_axis_type = str(spectral.get("axis_type", ""))
        spectral_axis_unit = str(spectral.get("axis_unit", ""))
    except Exception:
        spectral_coords = []
        spectral_axis_type = ""
        spectral_axis_unit = ""

    # Empirical finding: zlib (level 1) on float32 HI-cube noise data
    # achieves ~5 % compression (1655 MB → 2055 MB after base64) while
    # spending ~50 s of single-CPU time on a 1.6 GB subcube. Noise is
    # high-entropy; zlib finds no patterns and just adds overhead.
    # We skip compression entirely on this endpoint and pay only the
    # base64 cost (~25-30 s on 1.6 GB). For real speedup the operator
    # should adopt /v1/cube/subvolume_bin which skips base64 too.
    data_b64 = _b64f32(sub)
    compression = ""
    t_encode = _time.perf_counter()

    raw_bytes = int(sub.nbytes)
    final_bytes = int(len(data_b64))
    # Use ``print(flush=True)`` instead of ``logger.info`` because:
    #   1. When Dask dispatches this function, it runs in a dask worker
    #      process whose root logger is NOT configured at INFO. Calls
    #      to ``logger.info(...)`` are silently dropped.
    #   2. ``print`` lands on the worker's stdout, which dask redirects
    #      to the per-node worker log we already write to disk
    #      (``~/.visivo_logs/dask_worker_<host>_<jobid>.log``).
    # So this line is reliably grep-able regardless of where the
    # function actually runs (backend process or distributed worker).
    print(
        "[subvolume-timing] roi=({},{},{},{},{},{}) "
        "shape=({},{},{}) raw={:.1f}MB on_wire={:.1f}MB "
        "stages_s: open={:.2f} read={:.2f} range={:.2f} encode={:.2f} total={:.2f}".format(
            x0, x1, y0, y1, z0, z1,
            int(sub.shape[0]), int(sub.shape[1]), int(sub.shape[2]),
            raw_bytes / 1e6, final_bytes / 1e6,
            t_open - t0, t_read - t_open, t_range - t_read, t_encode - t_range,
            t_encode - t0,
        ),
        flush=True,
    )
    return {
        "width": int(sub.shape[2]),
        "height": int(sub.shape[1]),
        "depth": int(sub.shape[0]),
        "scalar_type": "float32",
        "range_min": float(range_min),
        "range_max": float(range_max),
        "spectral_axis_type": spectral_axis_type,
        "spectral_axis_unit": spectral_axis_unit,
        "bunit": dataset.intensity_unit or "",
        "compression": compression,
        "data_base64": data_b64,
    }


# ── Worker: save a cube sub-region as a new FITS file ────────────────────────


def _in_display_unit(values: np.ndarray, header, file_bunit: str,
                     display_unit: str | None) -> np.ndarray:
    """``values`` shown in the brightness unit ``display_unit`` (a unit the file
    offers, issue #582) with ``header`` saying so: BUNIT, and a HISTORY line.
    Pure scaling; ``values`` itself comes back for the file's own unit."""
    from ..display_units import brightness_conversion  # noqa: PLC0415
    conversion = brightness_conversion(file_bunit, display_unit)
    if conversion is None:
        return values
    scale, bunit = conversion
    header["BUNIT"] = bunit
    header.add_history(f"Brightness shown in {bunit}: values multiplied by {scale:g} "
                       f"(file unit {str(file_bunit).strip()})")
    return scaled_f32(values, scale)


def worker_cube_save_subregion(
    src_path: str,
    output_path: str,
    x0: int, x1: int,
    y0: int, y1: int,
    z0: int, z1: int,
    display_unit: str | None = None,
) -> dict[str, Any]:
    """Crop the source cube to ``[z0..z1, y0..y1, x0..x1]`` (all inclusive,
    0-indexed) and write the result as a standalone FITS file at
    ``output_path``.

    The output preserves the source WCS, only shifting the reference pixels
    (``CRPIX1/2/3``) to account for the new origin so coordinates of any
    pixel in the cropped cube match the same physical position in the
    source. ``BUNIT`` and the spectral keywords (``CTYPE3``, ``CUNIT3``,
    ``CRVAL3``, ``CDELT3``) are kept verbatim.

    Returns a dict with the cropped cube's dimensions and value range plus
    the output path, ready to be registered as a new session dataset.
    """
    from astropy.io import fits as _fits  # noqa: PLC0415 (lazy)

    dataset = ScientificFitsDataset(src_path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 3:
            raise ValueError("Sub-region export requires a 3D cube dataset.")
        depth, height, width = data.shape
        x0c, x1c = max(0, int(x0)), min(int(x1), width - 1)
        y0c, y1c = max(0, int(y0)), min(int(y1), height - 1)
        z0c, z1c = max(0, int(z0)), min(int(z1), depth - 1)
        if x0c > x1c or y0c > y1c or z0c > z1c:
            raise ValueError(
                f"Invalid sub-region: x=({x0c}..{x1c}), y=({y0c}..{y1c}), "
                f"z=({z0c}..{z1c})."
            )
        sub = np.asarray(data[z0c:z1c + 1, y0c:y1c + 1, x0c:x1c + 1],
                         dtype=np.float32)
        # Header cloned from the source image HDU so BUNIT, OBJECT, HISTORY and
        # the WCS stay, but only for the cube's own axes (renumbered 1..3): a
        # 4-D source with a STOKES axis of length 1 would otherwise keep NAXIS4
        # and CTYPE4.. on 3-D data, which astropy refuses. NAXIS / CRPIX get the
        # crop-aware updates below.
        header = cube_header(dataset.header, dataset.axis_sizes)
        # Shown in another brightness unit (issue #582): the file carries that
        # unit, the values multiplied into it.
        sub = _in_display_unit(sub, header, dataset.intensity_unit, display_unit)
    finally:
        hdul.close()

    new_depth, new_height, new_width = sub.shape
    header["NAXIS"]  = 3
    header["NAXIS1"] = int(new_width)
    header["NAXIS2"] = int(new_height)
    header["NAXIS3"] = int(new_depth)
    # CRPIX is FITS 1-indexed; cropping at numpy index x0 means the old pixel
    # x0 becomes the new pixel 0 → CRPIX1' = CRPIX1 - x0 (and analogously for
    # the other two axes). The crop preserves orientation, scale and rotation.
    for axis_num, offset in ((1, x0c), (2, y0c), (3, z0c)):
        key = f"CRPIX{axis_num}"
        if key in header:
            header[key] = float(header[key]) - float(offset)

    # Provenance trail — astropy splits long HISTORY lines automatically.
    header.add_history(
        f"VisIVO sub-cube extraction from {Path(src_path).name}: "
        f"x={x0c}..{x1c} y={y0c}..{y1c} z={z0c}..{z1c} (0-indexed, inclusive)"
    )

    logger.info(
        "[save_subregion] writing FITS  src=%s  out=%s  shape=%s  "
        "crop=(x=%s..%s, y=%s..%s, z=%s..%s)",
        src_path, output_path, sub.shape,
        x0c, x1c, y0c, y1c, z0c, z1c,
    )
    primary_hdu = _fits.PrimaryHDU(data=sub, header=header)
    _fits.HDUList([primary_hdu]).writeto(output_path, overwrite=True)
    logger.info("[save_subregion] FITS written successfully")

    range_min, range_max = _finite_range(sub)
    return {
        "width": int(new_width),
        "height": int(new_height),
        "depth": int(new_depth),
        "range_min": float(range_min),
        "range_max": float(range_max),
        "output_path": output_path,
    }


def worker_cube_mask(
    src_path: str,
    output_path: str,
    x0: int, x1: int,
    y0: int, y1: int,
    z0: int, z1: int,
    mode: str,
) -> dict[str, Any]:
    """Blank (set to NaN) the voxels INSIDE or OUTSIDE the box
    ``[z0..z1, y0..y1, x0..x1]`` (inclusive, 0-indexed), keeping the cube's FULL
    dimensions + WCS, and write the masked cube to ``output_path`` as a new FITS
    dataset.

    ``mode="blank_inside"``  removes the boxed region (e.g. a bright artefact or
    a satellite line) while keeping the rest of the field.
    ``mode="blank_outside"`` isolates the boxed region (e.g. a clump of anomalous
    gas), blanking everything else — the SlicerAstro / van der Hulst use case of
    3D selection coupled to the analysis backend: the masked cube can then be
    moment-mapped, profiled or noise-estimated on just the selection.

    Unlike :func:`worker_cube_save_subregion` this does NOT crop — the output has
    the same shape as the source, so its WCS (CRPIX/CDELT/…) and full structure
    are preserved verbatim and every voxel keeps its original sky/spectral
    coordinate.

    Out-of-core: the source file is copied, then the masked voxels are written in
    place through a memmap so peak RAM stays bounded (only the blanked regions are
    touched) — masking a 100 GB cube does not materialise it.
    """
    import shutil                             # noqa: PLC0415
    from astropy.io import fits as _fits      # noqa: PLC0415

    if mode not in ("blank_inside", "blank_outside"):
        raise ValueError(
            f"Unknown mask mode {mode!r}; expected 'blank_inside' or 'blank_outside'.")

    # Read the geometry (not the data) to clamp/validate the box.
    dataset = ScientificFitsDataset(src_path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 3:
            raise ValueError("3D masking requires a 3D cube dataset.")
        depth, height, width = data.shape
    finally:
        hdul.close()

    x0c, x1c = max(0, int(x0)), min(int(x1), width - 1)
    y0c, y1c = max(0, int(y0)), min(int(y1), height - 1)
    z0c, z1c = max(0, int(z0)), min(int(z1), depth - 1)
    if x0c > x1c or y0c > y1c or z0c > z1c:
        raise ValueError(
            f"Invalid mask box: x=({x0c}..{x1c}), y=({y0c}..{y1c}), z=({z0c}..{z1c}).")

    # Copy the source verbatim, then edit the copy in place via a memmap. This
    # preserves the exact header/WCS/structure and stays out-of-core.
    shutil.copyfile(src_path, output_path)
    logger.info(
        "[cube_mask] masking in place  out=%s  mode=%s  box=(x=%s..%s, y=%s..%s, z=%s..%s)",
        output_path, mode, x0c, x1c, y0c, y1c, z0c, z1c,
    )
    out_hdul = _fits.open(output_path, mode="update", memmap=True)
    try:
        # Same 3-D reduction the geometry read (and the viewer) use, so a
        # degenerate-or-non-degenerate 4D source is treated consistently. Returns
        # a view onto the update-mode memmap, so assignments write back on flush.
        # The HDU the dataset read, which the copy has at the same index: an
        # ESO/APEX product keeps the primary empty and the cube in DATA_EXT.
        arr =ScientificFitsDataset.squeeze_to_3d(out_hdul[dataset.hdu_index].data)
        if arr.ndim != 3:
            raise ValueError("3D masking requires a 3D cube dataset.")
        if mode == "blank_inside":
            arr[z0c:z1c + 1, y0c:y1c + 1, x0c:x1c + 1] = np.nan   # touches only the box
        else:  # blank_outside — blank everything except the box, region by region
            arr[:z0c] = np.nan
            arr[z1c + 1:] = np.nan
            inbox = arr[z0c:z1c + 1]
            if y0c > 0:          inbox[:, :y0c, :] = np.nan
            if y1c + 1 < height: inbox[:, y1c + 1:, :] = np.nan
            if x0c > 0:          inbox[:, :, :x0c] = np.nan
            if x1c + 1 < width:  inbox[:, :, x1c + 1:] = np.nan
        out_hdul[dataset.hdu_index].header.add_history(
            f"VisIVO 3D mask ({mode}) from {Path(src_path).name}: "
            f"box x={x0c}..{x1c} y={y0c}..{y1c} z={z0c}..{z1c} (0-indexed, inclusive)"
        )
        # Value range of the KEPT data (for the client's initial autoscale),
        # sampled bounded so it stays out-of-core: the box for blank_outside, a
        # strided whole-cube sample for blank_inside (where the box is now NaN).
        if mode == "blank_outside":
            sample = arr[z0c:z1c + 1, y0c:y1c + 1, x0c:x1c + 1]
        else:
            sz = max(1, depth // 32)
            sy = max(1, height // 64)
            sx = max(1, width // 64)
            sample = arr[::sz, ::sy, ::sx]
        range_min, range_max = _finite_range(sample)
        out_hdul.flush()
    finally:
        out_hdul.close()

    return {
        "width": int(width),
        "height": int(height),
        "depth": int(depth),
        "range_min": float(range_min),
        "range_max": float(range_max),
        "output_path": output_path,
    }


def worker_cube_save_channel_2d(
    src_path: str,
    output_path: str,
    channel: int,
    axis: str = "z",
    physical: bool = False,
    display_unit: str | None = None,
) -> dict[str, Any]:
    """Extract a single spectral channel from a 3-D cube and write it as a
    **standalone 2-D FITS image** at ``output_path``.

    Unlike :func:`worker_cube_save_subregion` with a 1-channel z-range — which
    keeps the spectral axis degenerate — this writer drops the spectral axis
    entirely, so the output is `NAXIS=2` and opens directly in the image
    viewer. Designed for the Stokes-analysis workflow where the user needs
    several single-frequency 2-D maps (Q, U, I, V at one channel each).

    The output header inherits ``BUNIT``, ``OBJECT``, the **celestial** WCS
    of the source cube (axes 1 and 2 only) and a HISTORY card recording the
    source file and the channel that was extracted.

    A simulation volume (issue #524) may be cut along ``axis`` x or y as well,
    and with ``physical`` written in physical units: the values multiplied by
    the variable's factor (``app.physical_units``), BUNIT and the axes' unit
    the physical ones, and the factors recorded in the header (UNITFAC,
    CODEUNIT, LENFAC, UNITSRC) so the file says what was done to the data.
    """
    from astropy.io import fits as _fits  # noqa: PLC0415
    from astropy.wcs import WCS as _WCS   # noqa: PLC0415

    axis = axis.lower()
    dataset = ScientificFitsDataset(src_path)
    from ..physical_units import is_simulation_volume  # noqa: PLC0415
    sim = is_simulation_volume(src_path, "cube",
                               [dataset.header.get(f"CTYPE{i}", "") for i in (1, 2, 3)])
    if (axis != "z" or physical) and not sim:
        raise ValueError("A slice along x or y, or in physical units, applies to a "
                         "simulation volume.")
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 3:
            raise ValueError("Channel extraction requires a 3-D cube dataset.")
        planes, _w, _h = slice_plane_dims(data.shape, axis)
        ch = int(channel)
        if ch < 0 or ch >= planes:
            raise ValueError(
                f"Plane {ch} is out of range (the {axis} axis has {planes} planes)."
            )
        plane = np.asarray(axis_plane(data, axis, ch, slice(None), slice(None)),
                           dtype=np.float32).copy()
        src_header = dataset.header.copy()
        sim_geometry = dataset.geometry_metadata() if sim else None
    finally:
        hdul.close()

    if sim:
        return _save_simulation_plane(src_path, output_path, plane, axis, ch, sim_geometry,
                                      src_header, physical)

    # Build a clean 2-D header from the source WCS by projecting away the
    # spectral / Stokes axes. This is the same trick used by
    # worker_moment_save_fits — it gives us a valid (RA, Dec) / (l, b) WCS
    # with no degenerate axis.
    try:
        wcs2d = _WCS(src_header, relax=True).celestial
        out_header = wcs2d.to_header()
    except Exception as exc:
        logger.warning(
            "[save_channel_2d] WCS extraction failed for %s (%s), "
            "writing array with no celestial WCS.", src_path, exc,
        )
        out_header = _fits.Header()

    out_header["NAXIS"]  = 2
    out_header["NAXIS1"] = int(plane.shape[1])
    out_header["NAXIS2"] = int(plane.shape[0])
    for key in ("BUNIT", "OBJECT", "TELESCOP", "INSTRUME"):
        if key in src_header:
            out_header[key] = src_header[key]
    plane = _in_display_unit(plane, out_header, src_header.get("BUNIT", ""), display_unit)

    # Record the source channel's spectral coordinate (e.g. central frequency)
    # so the user knows what frequency this 2-D map represents — vital for
    # the Stokes / spectral-index / Faraday-RM workflows in the image viewer.
    # The channel indexes the cube's first numpy axis, FITS axis ``zax``; it is a
    # spectral channel when that is the axis the dataset names as spectral (the
    # 4th behind a degenerate STOKES third, not always number 3). With a
    # non-degenerate axis beyond the cube, the spectral axis may be the one the
    # reader fixed at plane 0: then ``ch`` is no position along it, and no
    # spectral value is written.
    ndim = len(dataset.axis_sizes)
    cube_fits_axes = [ndim - i for i in cube_axes(tuple(reversed(dataset.axis_sizes)))]
    zax = max(cube_fits_axes, default=3)
    try:
        sax = dataset.cube_numpy_spectral_fits_axis()
    except ValueError:
        sax = zax
    if sax != zax:
        sax = 0
    if sax and f"CRVAL{sax}" in src_header and f"CRPIX{sax}" in src_header and f"CDELT{sax}" in src_header:
        try:
            spec_value = (
                float(src_header[f"CRVAL{sax}"])
                + (float(ch + 1) - float(src_header[f"CRPIX{sax}"]))
                * float(src_header[f"CDELT{sax}"])
            )
            out_header["SPECVAL"] = (spec_value, "Spectral coord of channel")
            for key in (f"CTYPE{sax}", f"CUNIT{sax}"):
                if key in src_header:
                    out_header["SPECTYPE" if key.startswith("CTYPE") else "SPECUNIT"] = (
                        src_header[key],
                        "Spectral axis type/unit of source cube",
                    )
        except Exception:
            pass

    out_header.add_history(
        f"VisIVO 2-D channel export from {Path(src_path).name}: "
        f"channel {ch} (0-indexed)"
    )

    logger.info(
        "[save_channel_2d] writing FITS  src=%s  out=%s  channel=%s  shape=%s",
        src_path, output_path, ch, plane.shape,
    )
    primary_hdu = _fits.PrimaryHDU(data=plane, header=out_header)
    _fits.HDUList([primary_hdu]).writeto(output_path, overwrite=True)
    logger.info("[save_channel_2d] FITS written successfully")

    range_min, range_max = _finite_range(plane)
    return {
        "width":  int(plane.shape[1]),
        "height": int(plane.shape[0]),
        "channel": ch,
        "range_min": float(range_min),
        "range_max": float(range_max),
        "output_path": output_path,
    }


# ── Worker: moment map ────────────────────────────────────────────────────────


# ── Parallelised CPU moment helpers (used when GPU is unavailable) ────────────


def worker_noise_estimate(
    path: str,
    x0: int, x1: int,
    y0: int, y1: int,
    channel_start: int,
    channel_end: int,
) -> dict[str, Any]:
    """
    Estimate per-channel noise in a user-specified emission-free spatial region.

    Returns the per-channel median absolute deviation (MAD) and the derived
    Gaussian sigma (MAD × 1.4826).  The spatial region [x0:x1, y0:y1] should
    be an area of the cube that contains only noise (no astronomical emission).
    """
    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 3:
            raise ValueError("Noise estimation requires a 3D cube.")
        depth = data.shape[0]
        height = data.shape[1]
        width = data.shape[2]
        x0c, x1c = max(0, x0), min(x1, width - 1)
        y0c, y1c = max(0, y0), min(y1, height - 1)
        z0 = max(0, min(channel_start, depth - 1))
        z1 = max(0, min(channel_end,   depth - 1))
        if x0c > x1c or y0c > y1c or z0 > z1:
            raise ValueError("Invalid spatial or spectral region for noise estimation.")
        # Materialise only the requested region.
        region = np.asarray(data[z0 : z1 + 1, y0c : y1c + 1, x0c : x1c + 1], dtype=np.float32)
    finally:
        hdul.close()

    mad_values: list[float] = []
    sigma_values: list[float] = []
    total_finite = 0
    total_zero   = 0
    for z in range(region.shape[0]):
        plane = region[z].ravel()
        finite = plane[np.isfinite(plane)]
        total_finite += int(finite.size)
        if finite.size:
            total_zero += int(np.count_nonzero(finite == 0))
        # Zero-as-blank heuristic (plane_mad): a lot of radio/IR cubes use
        # exactly 0.0 for off-source pixels instead of NaN. If you compute MAD
        # over a region that mostly overlaps that blanked area, the median of
        # the finite pixels is 0 and |finite - 0| also has median 0 — you get
        # a flat zero noise that hides the actual data noise. When more than
        # half the finite pixels in this channel are exactly 0, they are
        # blanks and only the non-zero pixels count. Zeros stay when they are
        # a minority because some cubes (post-baseline subtraction, calibrated
        # brightness temperatures) legitimately have noise centred on zero.
        # The same rule gives the headset's σ (issue #258: noise_threshold).
        mad = plane_mad(finite)
        mad_values.append(mad)
        sigma_values.append(mad * 1.4826)  # MAD → σ for Gaussian noise (NaN stays NaN)

    # Surface what fraction of finite pixels in the whole selection are
    # exactly zero — the dialog uses this to warn the user when the result
    # is suspicious (e.g. "80 % of the region is blanked; pick a tighter
    # box inside the data footprint").
    blank_fraction = float(total_zero / total_finite) if total_finite else 0.0

    return {
        "channel_start": z0,
        "channel_end": z1,
        "num_channels": z1 - z0 + 1,
        "mad": mad_values,
        "sigma": sigma_values,
        "region": {"x0": x0c, "x1": x1c, "y0": y0c, "y1": y1c},
        "blank_fraction": blank_fraction,
    }


# ── Worker: image full / preview ──────────────────────────────────────────────


def _build_preview(image: np.ndarray, max_side: int) -> tuple[np.ndarray, float]:
    h, w = image.shape
    longest = max(w, h)
    limit = max(1, int(max_side))
    if longest <= limit:
        return np.ascontiguousarray(image, dtype=np.float32), 1.0
    scale = float(limit) / float(longest)
    pw = max(1, int(round(w * scale)))
    ph = max(1, int(round(h * scale)))
    xi = np.clip(
        np.floor((np.arange(pw, dtype=np.float64) + 0.5) * (w / pw)).astype(np.int64), 0, w - 1
    )
    yi = np.clip(
        np.floor((np.arange(ph, dtype=np.float64) + 0.5) * (h / ph)).astype(np.int64), 0, h - 1
    )
    preview = np.ascontiguousarray(image[np.ix_(yi, xi)], dtype=np.float32)
    return preview, float(longest) / float(max(preview.shape[0], preview.shape[1]))


def worker_image_full(path: str) -> dict[str, Any]:
    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 2:
            raise ValueError(dataset.not_a_plane_reason() or "Image endpoint requires a 2D FITS dataset.")
        image = np.asarray(data, dtype=np.float32)
    finally:
        hdul.close()

    range_min, range_max = _finite_range(image)
    compression, data_b64 = _b64f32_compressed(image)
    return {
        "width": int(image.shape[1]),
        "height": int(image.shape[0]),
        "full_width": int(image.shape[1]),
        "full_height": int(image.shape[0]),
        "scalar_type": "float32",
        "range_min": range_min,
        "range_max": range_max,
        "is_preview": False,
        "preview_scale_factor": 1.0,
        "compression": compression,
        "data_base64": data_b64,
    }


def worker_image_preview(path: str, max_longest_side: int) -> dict[str, Any]:
    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 2:
            raise ValueError(dataset.not_a_plane_reason() or "Image preview endpoint requires a 2D FITS dataset.")
        full_h, full_w = int(data.shape[0]), int(data.shape[1])
        # Out-of-core: _build_preview reads only the decimated pixels straight
        # from the memmap (via np.ix_), so a multi-GB mosaic is never fully
        # loaded into RAM just to be downsampled for the initial preview.
        preview, scale = _build_preview(data, max_longest_side)
    finally:
        hdul.close()

    is_preview = preview.shape[0] != full_h or preview.shape[1] != full_w
    range_min, range_max = _finite_range(preview)
    compression, data_b64 = _b64f32_compressed(preview)
    return {
        "width": int(preview.shape[1]),
        "height": int(preview.shape[0]),
        "full_width": full_w,
        "full_height": full_h,
        "scalar_type": "float32",
        "range_min": range_min,
        "range_max": range_max,
        "is_preview": is_preview,
        "preview_scale_factor": scale,
        "compression": compression,
        "data_base64": data_b64,
    }


def _num_pyramid_levels(full_w: int, full_h: int, tile_size: int) -> int:
    """Number of pyramid levels until the whole image fits in a single tile.

    Level 0 is full resolution; each level halves the resolution. Level
    ``num_levels - 1`` is the coarsest, where the image is ≤ tile_size on both
    axes.
    """
    levels = 1
    w, h = int(full_w), int(full_h)
    ts = max(1, int(tile_size))
    while w > ts or h > ts:
        w = (w + 1) // 2
        h = (h + 1) // 2
        levels += 1
    return levels


def worker_image_tile(
    path: str, level: int, tile_x: int, tile_y: int, tile_size: int = 256,
    pyramid: str | None = None,
) -> dict[str, Any]:
    """Serve one pyramid tile of a 2-D image, **out-of-core**.

    Level 0 is full resolution; level ``L`` decimates by ``2**L``. A tile
    ``(tile_x, tile_y)`` covers ``tile_size`` downsampled pixels per axis. Only
    the strided sub-region is materialised (≤ ``tile_size²`` floats), so a
    multi-GB mosaic never loads into RAM — unlike ``worker_image_full`` /
    ``worker_image_preview`` which read the whole plane.

    Without ``pyramid``, downsampling is nearest-neighbour decimation (a stride
    read): bounded memory at any level, at the cost of aliasing on coarse
    levels. With ``pyramid`` (an averaged image pyramid, issue #85) the tile is
    read from it: each pixel of level ``L`` the mean of a ``2**L`` square of
    source pixels (``averaged`` in the result), and nothing is read from the
    file.
    """
    level = int(level)
    tile_x = int(tile_x)
    tile_y = int(tile_y)
    tile_size = int(tile_size)
    if level < 0 or tile_x < 0 or tile_y < 0:
        raise ValueError("level, tile_x and tile_y must be non-negative.")
    if tile_size < 1 or tile_size > 4096:
        raise ValueError("tile_size must be in [1, 4096].")

    if pyramid is not None:
        return _image_tile_from_pyramid(pyramid, level, tile_x, tile_y, tile_size)

    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 2:
            raise ValueError(dataset.not_a_plane_reason() or "Image tile endpoint requires a 2D FITS dataset.")
        full_h, full_w = int(data.shape[0]), int(data.shape[1])
        num_levels = _num_pyramid_levels(full_w, full_h, tile_size)
        if level >= num_levels:
            raise ValueError(
                f"level {level} is out of range: this {full_w}x{full_h} image has "
                f"{num_levels} pyramid level(s) (0..{num_levels - 1}) for tile_size "
                f"{tile_size}."
            )
        step = 1 << level  # 2 ** level
        x0 = tile_x * tile_size * step
        y0 = tile_y * tile_size * step
        if x0 >= full_w or y0 >= full_h:
            raise ValueError(
                f"Tile (level={level}, x={tile_x}, y={tile_y}) is out of range "
                f"for a {full_w}x{full_h} image."
            )
        x_stop = min(x0 + tile_size * step, full_w)
        y_stop = min(y0 + tile_size * step, full_h)
        # Out-of-core: the strided slice copies only the decimated tile
        # (≤ tile_size² floats), never the full plane.
        tile = np.asarray(data[y0:y_stop:step, x0:x_stop:step], dtype=np.float32)
    finally:
        hdul.close()

    return _image_tile_result(tile, full_w, full_h, level, num_levels, tile_x, tile_y,
                              tile_size, averaged=False)


def _image_tile_result(tile: np.ndarray, full_w: int, full_h: int, level: int, num_levels: int,
                       tile_x: int, tile_y: int, tile_size: int, averaged: bool) -> dict[str, Any]:
    range_min, range_max = _finite_range(tile)
    compression, data_b64 = _b64f32_compressed(tile)
    return {
        "width": int(tile.shape[1]),
        "height": int(tile.shape[0]),
        "full_width": full_w,
        "full_height": full_h,
        "level": level,
        "num_levels": num_levels,
        "tile_x": tile_x,
        "tile_y": tile_y,
        "tile_size": tile_size,
        "scalar_type": "float32",
        "range_min": range_min,
        "range_max": range_max,
        "averaged": averaged,
        "compression": compression,
        "data_base64": data_b64,
    }


def _image_tile_from_pyramid(pyramid: str, level: int, tile_x: int, tile_y: int,
                             tile_size: int) -> dict[str, Any]:
    """:func:`worker_image_tile` from an averaged image pyramid: the same tiling
    (level ``L`` is ``ceil(n / 2**L)`` pixels per axis, as the halving rounds
    up), the pixels averaged rather than sampled."""
    import h5py

    from ..image_pyramid import read_level

    with h5py.File(pyramid, "r") as h5:
        _, full_h, full_w = (int(n) for n in h5.attrs["shape"])
    num_levels = _num_pyramid_levels(full_w, full_h, tile_size)
    if level >= num_levels:
        raise ValueError(
            f"level {level} is out of range: this {full_w}x{full_h} image has "
            f"{num_levels} pyramid level(s) (0..{num_levels - 1}) for tile_size {tile_size}."
        )
    step = 1 << level
    level_w, level_h = -(-full_w // step), -(-full_h // step)
    x0, y0 = tile_x * tile_size, tile_y * tile_size
    if x0 >= level_w or y0 >= level_h:
        raise ValueError(
            f"Tile (level={level}, x={tile_x}, y={tile_y}) is out of range "
            f"for a {full_w}x{full_h} image."
        )
    tile = read_level(pyramid, level, y0, min(y0 + tile_size, level_h),
                      x0, min(x0 + tile_size, level_w))
    return _image_tile_result(tile, full_w, full_h, level, num_levels, tile_x, tile_y,
                              tile_size, averaged=level > 0)


def worker_cube_preview(path: str, downsample: int,
                        pyramid_path: str | None = None,
                        value_scale: float = 1.0,
                        default_mask: bool = True) -> dict[str, Any]:
    """The cube seen every ``downsample`` voxels along each axis, for the
    desktop's first view of a large cube.

    With ``pyramid_path`` (the cube's brick pyramid, complete and current:
    ``app.preview_pyramid.ready_pyramid``) each voxel is the mean of its cell,
    read from one pyramid level without touching the cube's file (issue #320);
    otherwise, or when that pyramid turns out stale or unreadable, every
    ``downsample``-th voxel of the cube. Both have the same shape; ``source``
    says which was used.

    A cube with a spectral axis also carries its default line mask on the
    preview's grid (``default_mask``, issue #755; ``app.line_mask``) unless the
    caller turns it off with ``default_mask=False``."""
    stride = max(1, int(downsample))
    if pyramid_path and stride > 1:
        try:
            return _cube_preview_from_pyramid(path, stride, pyramid_path, value_scale, default_mask)
        except Exception as exc:  # noqa: BLE001 - e.g. the file changed since the check
            logger.warning("[preview] the brick pyramid of %s was not used: %s", path, exc)
    dataset = ScientificFitsDataset(path)
    hdul, raw = dataset.open_memmap()
    try:
        data = dataset.squeeze_to_3d(raw)
        if data.ndim != 3:
            raise ValueError("Cube preview requires a 3D cube.")
        preview = np.asarray(data[::stride, ::stride, ::stride], dtype=np.float32)
        n_voxels = int(np.prod(data.shape))
        # The cube's own channels in triples, for the spikes-against-emission
        # test (issue #755); read from the file, in part.
        # Only a cube with a spectral axis: elsewhere neighbours along the third
        # axis are not channels.
        from ..noise_threshold import array_pieces
        spectral = dataset.declares_spectral_axis()
        pieces = array_pieces(data) if spectral else []
    finally:
        hdul.close()

    # The preview samples the cube with a stride, so its noise is the cube's:
    # the default threshold of the whole cube, from it (issue #93), by the rule
    # a remote view of this cube starts from (on another sample: within a few
    # per cent of its value).
    from ..noise_threshold import stride_for, structured_defaults
    from ..physical_units import is_simulation_path
    st = stride_for(preview.size)
    sample = preview[::st, ::st, ::st]
    # A simulation's field has no noise to read: its own rule, whatever the
    # histogram looks like (a velocity component is symmetric about zero).
    defaults = (structured_defaults(sample, pieces, n_voxels, is_simulation_path(path))
                if np.isfinite(sample).any() else None)
    return _preview_answer(preview, defaults, {
        "source": "strided", "level": None, "levels": None, "level_factors": None,
        "factors": [stride] * 3, "voxel_offset": 0.0}, value_scale,
        _preview_line_mask(preview, spectral and default_mask))


def _cube_preview_from_pyramid(path: str, stride: int, pyramid_path: str,
                               value_scale: float = 1.0,
                               default_mask: bool = True) -> dict[str, Any]:
    """:func:`worker_cube_preview` from the cube's brick pyramid: refused
    (StalePyramid) when the cube's file changed since it was built."""
    from ..brick_pyramid import BrickPyramid  # noqa: PLC0415
    from ..noise_threshold import structured_defaults  # noqa: PLC0415
    from ..physical_units import is_simulation_path  # noqa: PLC0415
    from ..preview_pyramid import choose_level, describe, pyramid_preview  # noqa: PLC0415
    from ..fits_dataset import cube_shape, declares_spectral_axis  # noqa: PLC0415
    from ..volume_source import volume_shape  # noqa: PLC0415

    full, _ = volume_shape(path, None)
    shape0 = tuple(int(n) for n in cube_shape(full))
    with BrickPyramid(pyramid_path, source=path) as pyr:
        shapes = [pyr.shape(k) for k in range(pyr.levels)]
        if tuple(shapes[0]) != shape0:
            raise ValueError(f"The brick pyramid holds a {shapes[0]} cube, not {shape0}.")
        level = choose_level(shapes, stride)
        preview = pyramid_preview(pyr._h5[f"level{level}/data"], shape0, level, stride)  # noqa: SLF001
        # The cube's threshold, from level-0 bricks, as its out-of-core view
        # and its headset view take it: block means have less noise than the
        # cube, so the preview itself would set it too low.
        sample, pieces = _sample_and_pieces(pyr, spectral=declares_spectral_axis(path))
        defaults = (structured_defaults(sample, pieces, int(np.prod(shape0)),
                                        is_simulation_path(path))
                    if sample.size else None)
        info = describe(level, stride, pyr.levels)
        spectral = declares_spectral_axis(path)
    return _preview_answer(preview, defaults, info, value_scale,
                           _preview_line_mask(preview, spectral and default_mask))


def _sample_and_pieces(pyr, spectral: bool = True) -> tuple[np.ndarray, list[np.ndarray]]:
    """The level-0 sample of an opened pyramid and the bricks it comes from;
    no pieces for a cube without a spectral axis (they would not be channels)."""
    from ..render_session._ooc import flat_finite, level0_pieces  # noqa: PLC0415
    pieces = level0_pieces(pyr)
    return flat_finite(pieces), (pieces if spectral else [])


def worker_cube_region_level_raw(path: str, level: int, x0: int, x1: int, y0: int, y1: int,
                                 z0: int, z1: int, ghost: int, pyramid_path: str | None,
                                 source: str = "auto",
                                 value_scale: float = 1.0) -> dict[str, Any]:
    """A box of one level of detail of the cube with ``ghost`` samples on every
    side, as raw little-endian float32 (z, y, x) bytes (issue #321; the rules
    are in ``app.region_level``). The box is inclusive and in voxels of the
    level; outside the level it is refused (ValueError).

    Level 0 is read from the cube's file as :func:`worker_cube_subvolume_raw`
    reads it. A higher level comes from ``pyramid_path`` (the cube's brick
    pyramid, complete and current when it was looked for) unless ``source``
    is ``strided``; with no pyramid, or one that has turned stale since, it is
    a strided read of the cube, except with ``source`` ``pyramid``, which
    refuses (``region_level.NoPyramid``)."""
    from ..region_level import (NoPyramid, check_level, default_level_shapes,  # noqa: PLC0415
                                level_region, strided_region, voxel_offset)
    import time as _time
    t0 = _time.perf_counter()
    level, ghost = int(level), int(ghost)
    box = (x0, x1, y0, y1, z0, z1)
    block = None
    used = "cube" if level == 0 else "strided"
    if level > 0 and source != "strided":
        if pyramid_path:
            from ..brick_pyramid import BrickPyramid  # noqa: PLC0415
            try:
                # Stale since it was looked for, replaced by another format
                # version, unreadable: none, as when there was none.
                pyr = BrickPyramid(pyramid_path, source=path)
            except (RuntimeError, ValueError, OSError) as exc:
                if source == "pyramid":
                    raise NoPyramid(f"The cube's brick pyramid cannot be read: {exc}") from exc
                logger.warning("[region-level] the brick pyramid of %s was not used: %s",
                               path, exc)
                pyr = None
            if pyr is not None:
                with pyr:
                    shapes = [pyr.shape(k) for k in range(pyr.levels)]
                    if level < len(shapes) or source == "pyramid":
                        region = level_region(box, check_level(level, shapes))
                        try:
                            block = pyr.read_region(level, region, ghost=ghost, edge="repeat")
                            used = "pyramid"
                        except OSError as exc:   # a level truncated or replaced under us
                            if source == "pyramid":
                                raise NoPyramid("The cube's brick pyramid cannot be read: "
                                                f"{exc}") from exc
                            logger.warning("[region-level] the brick pyramid of %s was not "
                                           "used: %s", path, exc)
                    # else: a pyramid built by hand with a larger brick has
                    # fewer levels than a default one; the strided read below
                    # offers the default levels.
        elif source == "pyramid":
            raise NoPyramid("The cube has no complete and current brick pyramid.")
    if block is None:
        dataset = ScientificFitsDataset(path)
        hdul, raw = dataset.open_memmap()
        try:
            data = dataset.squeeze_to_3d(raw)
            if data.ndim != 3:
                raise ValueError("A level of detail requires a 3D cube.")
            shapes = default_level_shapes(data.shape)
            region = level_region(box, check_level(level, shapes))
            block = strided_region(data, level, region, ghost)
        finally:
            hdul.close()
    block = scaled_f32(np.asarray(block, dtype=np.float32), value_scale)
    range_min, range_max = _finite_range(block)
    raw_bytes = np.ascontiguousarray(block, dtype="<f4").tobytes()
    print("[region-level-timing] level={} source={} box=({},{},{},{},{},{}) ghost={} "
          "shape=({},{},{}) raw={:.1f}MB total_s={:.3f}".format(
              level, used, *box, ghost, *block.shape, len(raw_bytes) / 1e6,
              _time.perf_counter() - t0), flush=True)
    return {
        "width": int(block.shape[2]),
        "height": int(block.shape[1]),
        "depth": int(block.shape[0]),
        "range_min": float(range_min),
        "range_max": float(range_max),
        "level": level,
        "source": used,
        # The level index of sample 0 (x, y, z), ghost included: -ghost at the
        # cube's low border, where the sample repeats the edge.
        "level_origin": (int(x0) - ghost, int(y0) - ghost, int(z0) - ghost),
        "voxel_offset": voxel_offset(level, used),
        "raw_bytes": raw_bytes,
    }


def _preview_line_mask(preview: np.ndarray, wanted: bool):
    """The default line mask of a preview of a spectral cube
    (:func:`app.line_mask.default_line_mask`), or None where it is not wanted
    or there is nothing to draw through it."""
    if not wanted:
        return None
    from ..line_mask import default_line_mask  # noqa: PLC0415
    return default_line_mask(preview)


def _preview_answer(preview: np.ndarray, defaults, info: dict[str, Any],
                    value_scale: float = 1.0, line_mask=None) -> dict[str, Any]:
    """The preview answer. ``defaults`` is a
    :class:`~app.noise_threshold.Defaults` (the default threshold and colour
    range, issue #755) or None; ``line_mask`` the preview's default mask
    (:class:`~app.line_mask.LineMask`) or None. The top-level default threshold
    and range stay those of the plain view: a client that does not know the mask
    draws that; the mask's own come with it, in ``default_mask``."""
    threshold = None if defaults is None else float(defaults.threshold)
    low = None if defaults is None else defaults.low
    high = None if defaults is None else defaults.high
    if value_scale != 1.0:
        # The values and the defaults chosen on them, in the unit the viewer shows.
        preview = scaled_f32(preview, value_scale)
        threshold = None if threshold is None else threshold * value_scale
        if low is not None and high is not None:
            low, high = sorted((float(low) * value_scale, float(high) * value_scale))
    range_min, range_max = _finite_range(preview)
    from ..noise_threshold import clamp_range  # noqa: PLC0415
    default_range = clamp_range(low, high, range_min, range_max)
    # zlib level 1 — same speed-vs-ratio rationale as worker_cube_subvolume.
    # For a 10 GB cube + downsample 4 the preview is ~170 MB; compression
    # brings it to ~70-90 MB on the wire and shaves seconds off the tunnel
    # transit on slow links.
    compression, data_b64 = _b64f32_compressed(preview, level=1)
    default_mask = None
    if line_mask is not None:
        mask_range = clamp_range(float(line_mask.low) * value_scale,
                                 float(line_mask.high) * value_scale, range_min, range_max)
        mask_compression, mask_b64 = _b64u8_compressed(line_mask.mask, level=1)
        default_mask = {
            "voxels": int(line_mask.voxels),
            "compression": mask_compression,
            "data_base64": mask_b64,
            "threshold": float(line_mask.threshold) * value_scale,
            "range": list(mask_range) if mask_range else None,
            "plain_threshold": threshold,
            "plain_range": list(default_range) if default_range else None,
        }
    return {
        "width": int(preview.shape[2]),
        "height": int(preview.shape[1]),
        "depth": int(preview.shape[0]),
        "scalar_type": "float32",
        "range_min": range_min,
        "range_max": range_max,
        "default_threshold": threshold,
        "default_range": list(default_range) if default_range else None,
        "default_mask": default_mask,
        "compression": compression,
        "data_base64": data_b64,
        **info,
    }


#: A FITS header may hold only printable ASCII. Astronomy text is full of what
#: it may not: "rad m⁻²", "φ", "σ²_QU", "…". Astropy refuses the whole card, so
#: without this every polarimetry export — the maps this path exists for —
#: failed with a 422 while the ASCII-only tests passed.
_FITS_ASCII_SUBSTITUTIONS = {
    "\u00b5": "u", "\u03bc": "u",                        # micro / mu
    "\u03c6": "phi", "\u03c3": "sigma", "\u03bb": "lambda",
    "\u03b1": "alpha", "\u03b2": "beta", "\u0394": "Delta", "\u03b4": "delta",
    "\u00b0": "deg", "\u2212": "-", "\u2013": "-", "\u2014": "-",
    "\u2026": "...", "\u00d7": "x", "\u00b7": ".",
    "\u00b2": "2", "\u00b3": "3", "\u00b9": "1",         # superscript digits
    "\u2070": "0", "\u2074": "4", "\u2075": "5", "\u2076": "6",
    "\u2077": "7", "\u2078": "8", "\u2079": "9",
    "\u207b": "-", "\u207a": "+",                        # superscript sign
    "\u2080": "0", "\u2081": "1", "\u2082": "2", "\u2083": "3",
    "\u2018": "'", "\u2019": "'", "\u201c": '"', "\u201d": '"',
}


def _fits_ascii(text: str) -> str:
    """`text` reduced to what a FITS header card can hold.

    Transliterates the characters astronomy actually uses — "rad m⁻²" becomes
    "rad m-2", "φ" becomes "phi" — rather than dropping them, because a unit
    with its exponent silently removed is worse than an ugly one. Anything left
    outside printable ASCII is replaced with "?" so the card still says
    something was there.
    """
    out = []
    for ch in str(text):
        mapped = _FITS_ASCII_SUBSTITUTIONS.get(ch, ch)
        for m in mapped:
            out.append(m if 32 <= ord(m) <= 126 else "?")
    return "".join(out)


#: Upper bound on an uploaded map. 8192² float32 is 256 MiB decoded, well past
#: any map a viewer displays, and the check runs on the ENCODED length before
#: anything is decoded — a caller that announces 1 x 1 and sends a gigabyte
#: should not get a gigabyte of allocation first.
_MAP_MAX_PIXELS = 8192 * 8192


def worker_save_map_2d(
    src_path: str,
    output_path: str,
    pixels_b64: str,
    width: int,
    height: int,
    bunit: str = "",
    history: list[str] | None = None,
    region: tuple[int, int] | None = None,
) -> dict[str, Any]:
    """Write a 2-D map the CLIENT computed as a standalone FITS in the workspace.

    The generic counterpart to :func:`worker_cube_save_channel_2d`. That one
    re-derives its pixels here from a recipe, which only works for a product
    the service knows how to recompute — a moment. Everything else the cube
    viewer produces (polarised intensity, position angle, peak Faraday depth,
    line-width) arrives as finished pixels, and had no way out of the
    application at all: it could be looked at and not kept.

    So the pixels come up with the request and the HEADER is built here, from
    `src_path`, because that is where the WCS is. A client-side writer would
    have to reimplement the celestial-axis projection and would get a different
    answer the day the source is a cube with a Stokes axis.

    `bunit` overrides the source's, since a derived map rarely shares it: a
    position angle is in degrees and a Faraday depth in rad/m², whatever the
    cube was measured in. `region` is the (x0, y0) pixel origin of a map
    computed over a sub-region, and shifts CRPIX so the output still points at
    the right sky rather than silently claiming the full field's astrometry.
    """
    from astropy.io import fits as _fits  # noqa: PLC0415
    from astropy.wcs import WCS as _WCS   # noqa: PLC0415

    w, h = int(width), int(height)
    if w <= 0 or h <= 0:
        raise ValueError(f"A map needs positive dimensions, got {w} x {h}.")
    if w * h > _MAP_MAX_PIXELS:
        raise ValueError(
            f"A {w} x {h} map is larger than the {_MAP_MAX_PIXELS} pixel limit for an export.")
    expected = w * h * 4
    # Checked on the ENCODED length, before decoding: base64 is 4 characters
    # per 3 bytes, so the declared shape bounds the payload without allocating
    # it first. A caller announcing a tiny map and sending a huge body is
    # refused here rather than after the allocation.
    encoded = len(pixels_b64)
    if encoded > ((expected + 2) // 3) * 4 + 4:
        raise ValueError(
            f"The payload is larger than the {w} x {h} shape it declares.")
    raw = base64.b64decode(pixels_b64)
    if len(raw) != expected:
        raise ValueError(
            f"The payload is {len(raw)} bytes but {w} x {h} float32 pixels need {expected}.")
    plane = np.frombuffer(raw, dtype="<f4").reshape(h, w).copy()

    dataset = ScientificFitsDataset(src_path)
    hdul, _ = dataset.open_memmap()
    try:
        src_header = dataset.header.copy()
    finally:
        hdul.close()

    wcs_note = ""
    celestial = None
    try:
        full = _WCS(src_header, relax=True)
        celestial = full.celestial if full.has_celestial else None
    except Exception as exc:  # noqa: BLE001
        # A SIP-distorted cube cannot be built as an N-D WCS at all: astropy
        # refuses, because SIP is defined in two dimensions only. Selecting two
        # axes up front does work and keeps the distortion, so the failure is a
        # reason to try the narrower construction — not to give up and export a
        # map with no astrometry, which is what the plain `.celestial` path did.
        logger.info("[save_map_2d] N-D WCS refused for %s (%s); trying the 2-D subset.",
                    src_path, exc)
        try:
            narrow = _WCS(src_header, relax=True, naxis=2)
            celestial = narrow if narrow.has_celestial else None
        except Exception as exc2:  # noqa: BLE001
            logger.warning("[save_map_2d] no usable WCS for %s (%s).", src_path, exc2)
            wcs_note = f"VisIVO: no celestial WCS could be derived from the source ({exc2})"

    if celestial is not None:
        # relax=True on to_header() as well as on the read: the default
        # serialisation drops non-standard conventions, and a source with SIP
        # distortion would export its linear terms only — right at the
        # reference pixel and increasingly wrong away from it.
        out_header = celestial.to_header(relax=True)
    else:
        out_header = _fits.Header()
        if not wcs_note:
            # has_celestial False raises nothing, so without this a source with
            # no sky axes exported silently — and a map with no astrometry looks
            # exactly like one with astrometry until somebody overlays it.
            wcs_note = "VisIVO: the source has no celestial axes; this map has no astrometry"
        logger.warning("[save_map_2d] %s: %s", src_path, wcs_note)

    if region is not None:
        # A cropped map keeps the parent's pixel scale but not its reference
        # pixel. Without this the file claims the whole field's astrometry and
        # every position read off it is wrong by the crop offset.
        x0, y0 = int(region[0]), int(region[1])
        for key, offset in (("CRPIX1", x0), ("CRPIX2", y0)):
            if key in out_header and offset:
                out_header[key] = float(out_header[key]) - offset
        out_header.add_history(
            f"VisIVO: sub-region origin (x={x0}, y={y0}) of the source grid")

    out_header["NAXIS"] = 2
    out_header["NAXIS1"] = w
    out_header["NAXIS2"] = h
    # Sanitised too: these come from the SOURCE file, which is somebody else's
    # data. A published cube with a non-ASCII OBJECT would otherwise fail the
    # export at the last step, having done all the work.
    for key in ("OBJECT", "TELESCOP", "INSTRUME", "BMAJ", "BMIN", "BPA"):
        if key in src_header:
            value = src_header[key]
            out_header[key] = _fits_ascii(value) if isinstance(value, str) else value
    from ..fits_dataset import UNKNOWN_INTENSITY_UNIT  # noqa: PLC0415
    if bunit.startswith(UNKNOWN_INTENSITY_UNIT):
        out_header.add_comment(_fits_ascii(
            f"No BUNIT: the source intensity unit is unknown, so this map is in {bunit}."))
    elif bunit:
        out_header["BUNIT"] = _fits_ascii(bunit)
    elif "BUNIT" in src_header:
        out_header["BUNIT"] = _fits_ascii(str(src_header["BUNIT"]))

    out_header.add_history(
        _fits_ascii(f"VisIVO 2-D map export derived from {Path(src_path).name}"))
    if wcs_note:
        out_header.add_history(_fits_ascii(wcs_note))
    for line in (history or []):
        # HISTORY cards are 72 characters wide; astropy splits longer ones, but
        # splitting mid-word makes the provenance hard to read back.
        for chunk in textwrap.wrap(_fits_ascii(line), width=68) or [""]:
            out_header.add_history(chunk)

    logger.info("[save_map_2d] writing FITS  src=%s  out=%s  shape=(%s, %s)",
                src_path, output_path, h, w)
    _fits.HDUList([_fits.PrimaryHDU(data=plane, header=out_header)]).writeto(
        output_path, overwrite=True)

    finite = plane[np.isfinite(plane)]
    return {
        "output_path": output_path,
        "width": w,
        "height": h,
        "range_min": float(finite.min()) if finite.size else 0.0,
        "range_max": float(finite.max()) if finite.size else 0.0,
    }


# ── S-02: Spectral line-width maps ────────────────────────────────────────────
