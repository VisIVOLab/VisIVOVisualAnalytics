"""Server-side rendering of point data (issue #83): a VisIVO Binary Table point
table, or a catalogue, drawn on the backend and streamed like a cube's view.
The dataset is a VBT header path, or a JSON catalogue spec
``{"paths": [...], "format": str, "coordinates": {...}}``.

The session has the public surface of :class:`app.render_session.RenderSession`
(``initialize``, ``apply_command``, ``render_frame``, ``render_frame_if_changed``,
``render_rgb_frame``, ``levels``, ``close``...), so the render router, the
per-session process (``_process.py``, ``factory``) and both transports serve it
unchanged.

It draws what the desktop's point viewer draws (``vtkWindowVbt``): points or
emissive Gaussian splats, coloured by one column through a named colour map over
a range, with the same splat size and opacity rules, a bounding box and an
orientation marker. The table is memory-mapped where it lies; the columns drawn
are copied once into the GPU's arrays.

Commands (besides the camera / viewport ones the cube session takes):

``{"type": "set_point_fields", "x": str, "y": str, "z": str}``
``{"type": "set_color", "field": str | None, "lut": str,
   "min": float | None, "max": float | None,
   "points": [[x, r, g, b], ...], "log": bool}``  — field None: solid colour;
   ``points``, the client's own colour function (instead of ``lut``), ``log``
   its scale
``{"type": "set_point_style", "mode": "points" | "gaussian",
   "size": int 1..12, "intensity": int 1..100,
   "kernel": "auto" | "m4" | "wendland_c4" | "wendland_c6" | "gauss",
   "stereo_renderer": "splat" | "raytrace",
   "splat_rule": "v1" | "v2-8bit" | "v2-f16" | "v2-f32"}``
                                         — ``stereo_renderer``: how a headset's
                                           stereo splats are drawn (the page's
                                           rule, or ray-traced with depth,
                                           app/point_splat.py, issues #262
                                           and #264); ``splat_rule``: how the
                                           page draws its splats (opacity,
                                           tone curve: point_splat.SPLAT_RULES,
                                           issue #263; v1 for a page that
                                           sends none); both kept when
                                           omitted, echoed in stereo headers
``{"type": "set_filters", "filters": [{"field", "op", "value"}, ...]}``
``{"type": "set_background", "name": "Dark" | "Dark gray" | "White"}``
``{"type": "set_show_outline" | "set_show_axes" | "set_show_colorbar", "visible": bool}``
``{"type": "set_axis_titles", "x": str, "y": str, "z": str}``
                                         — the labels of the box's axes, as
                                           the client words them (it names the
                                           unit the stored numbers are in,
                                           issue #563); bare letters until sent
``{"type": "set_sky_positions", "frame": "fk5" | "galactic" | "supergalactic",
   "distance_mode": "comoving" | "redshift_space", "cosmology": str}``
                                         — a sky catalogue's positions
``{"type": "xr_pose", ..., "data_to_model": [16], "sample_rows": int,
   "viewport_size": [w, h], "occupied_fraction": 0..1}`` / ``{"type": "xr_stop"}``
                                         — a headset's stereo frames
                                           (_stereo_points.py, issue #190;
                                           splats sized as the page's sample
                                           of ``sample_rows``, drawn at its
                                           eye size ``viewport_size``,
                                           app/point_splat.py, issue #262;
                                           radius from ``occupied_fraction``,
                                           the share of the box the page's
                                           sample fills, issue #690)
"""
from __future__ import annotations

import asyncio
import json
import io
import logging
import math
import os
import time
from dataclasses import dataclass, field
from typing import Any

import numpy as np
import pandas as pd
from PIL import Image

from ..periodic import box_inside, selection_period, separation
from ..point_splat import (ADAPTIVE_REFERENCE_SIZE, SPLAT_RULES, WEIGHT_POWER,
                           adaptive_splat_radii, adaptive_splat_weights, occupied_fraction,
                           splat_opacity, splat_spacing, vtk_splat_shader)
from ..point_sample import _Q, _STAT_CHUNK, _colour_stats, place_rows, quantise64
from ._common import (SessionStats, _build_color_tf, _parse_tf_points, camera_preset,
                      set_camera)
from ._stereo_points import PointStereoMixin, _vtk_matrix
from ._window import (RenderThreadError, new_offscreen_window, offscreen_kind,
                      render_executor)

logger = logging.getLogger("visivo.render")

#: Points drawn at most; a larger table is drawn from an even sample of its rows
#: (the octree of issue #32 will replace the sample).
MAX_POINTS = int(os.environ.get("VISIVO_POINT_RENDER_MAX_POINTS", str(100_000_000)))
#: Points drawn while the view is dragged.
LOD_POINTS = int(os.environ.get("VISIVO_POINT_RENDER_LOD_POINTS", str(1_000_000)))
#: JPEG quality of a frame of a drag (as the cube session's).
_LOD_JPEG_QUALITY = 60

_BACKGROUNDS = {"White": (0.98, 0.98, 0.98), "Dark gray": (0.16, 0.17, 0.19),
                "Dark": (0.06, 0.06, 0.1)}
_SOLID = (0.8, 0.85, 1.0)
#: How a headset's stereo splats are drawn (_stereo_points.py).
STEREO_RENDERERS = ("splat", "raytrace")
_NUMERIC_OPS = {"=", "!=", ">", ">=", "<", "<="}




@dataclass
class PointViewState:
    width: int = 800
    height: int = 600
    interactive: bool = False
    jpeg_quality: int = 85
    x: str = ""
    y: str = ""
    z: str = ""
    color_field: str | None = None
    lut: str = "Inferno"
    color_min: float | None = None
    color_max: float | None = None
    color_points: list | None = None   # the client's colour function, (x, r, g, b)
    color_log: bool = False
    mode: str = "points"
    size: float = 3   # points: pixels; splats: the size step (0.25..12)
    stereo_renderer: str = "splat"   # a headset's splats: "splat" | "raytrace"
    splat_rule: str = "v1"           # and the page's splat rule (point_splat.SPLAT_RULES)
    intensity: int = 35
    # The splats' width (issue #603): ``uniform``, or per particle as the
    # ray-traced view sizes its Gaussians: ``smoothing_length`` (the table's
    # HSML) or ``neighbours`` (half the distance to the N-th nearest, round
    # a periodic box: ``period`` 0 none, None the table's own).
    size_mode: str = "uniform"
    neighbours: int = 32
    period: float | None = None
    # The SPH kernel whose Gaussian the splats of smoothing lengths have the
    # width of (``auto``: the run's, else the cubic spline), as the ray-traced
    # view's panel chose it.
    kernel: str = "auto"
    background: str = "Dark"
    show_outline: bool = True
    show_axes: bool = True
    show_colorbar: bool = True
    axis_titles: tuple[str, str, str] = ("X", "Y", "Z")
    # A sky catalogue's positions (app/catalogue_positions.py).
    sky_frame: str = "fk5"
    distance_mode: str = "comoving"
    cosmology: str = "Planck18"
    filters: list[dict] = field(default_factory=list)


def _range_scale(cmin: float, cmax: float) -> float:
    """1, or the largest magnitude of a range wider than the largest double
    (cmax - cmin overflows): what point_sample.quantise64 divides by."""
    return 1.0 if math.isfinite(cmax - cmin) else max(abs(cmin), abs(cmax))


def _sampled_lut(ctf, cmin: float, cmax: float, log: bool, ctf_scale: float = 1.0):
    """``ctf`` as a 1024-entry vtkLookupTable over [cmin, cmax], as the desktop
    colours its points. A mapper colours every point through its table, and a
    colour transfer function of 256 nodes on a log scale took seconds per
    mapper for 3 M points on a POWER9 node; a table takes milliseconds.
    ``ctf`` is evaluated at x / ``ctf_scale`` (a map built over a range
    scaled down by :func:`_range_scale`)."""
    import vtk
    n = 1024
    lut = vtk.vtkLookupTable()
    lut.SetNumberOfTableValues(n)
    lut.SetRange(cmin, cmax)
    centres = (np.arange(n) + 0.5) / n
    if log:
        lut.SetScaleToLog10()
        # Worked in log10 (cmax / cmin overflows for a range over 308 decades).
        xs = 10.0 ** (math.log10(cmin) + (math.log10(cmax) - math.log10(cmin)) * centres)
    else:
        # Worked on the range scaled down when cmax - cmin overflows.
        s = _range_scale(cmin, cmax)
        xs = s * (cmin / s + (cmax / s - cmin / s) * centres)
    for i, x in enumerate(xs):
        lut.SetTableValue(i, *ctf.GetColor(float(x) / ctf_scale), 1.0)
    return lut


def _code_lut(lut):
    """``lut``'s colours over the 16-bit codes (0.._Q, linear): the mapper's
    table. The codes already carry the range and the scale (:func:`colour_codes`),
    so the table that labels the colour bar keeps the column's own units."""
    import vtk
    out = vtk.vtkLookupTable()
    n = lut.GetNumberOfTableValues()
    out.SetNumberOfTableValues(n)
    out.SetRange(0.0, float(_Q))
    for i in range(n):
        out.SetTableValue(i, *lut.GetTableValue(i))
    return out


def _solid_lut():
    """The one colour of a table drawn without a colour column, as a table
    over the codes (all 0 then)."""
    import vtk
    out = vtk.vtkLookupTable()
    out.SetNumberOfTableValues(2)
    out.SetRange(0.0, float(_Q))
    for i in range(2):
        out.SetTableValue(i, *_SOLID, 1.0)
    return out


def column_stats(column, rows: np.ndarray) -> tuple[float, float, float] | None:
    """(min, max) of the finite values of ``column[rows]`` and the smallest
    positive one (inf when none), read in float64 a chunk at a time
    (point_sample._colour_stats per chunk); None when no value is finite."""
    lo, hi, pos = math.inf, -math.inf, math.inf
    for start in range(0, len(rows), _STAT_CHUNK):
        v = np.asarray(column[rows[start:start + _STAT_CHUNK]], dtype=np.float64)
        if np.isfinite(v).any():
            c_lo, c_hi, c_pos = _colour_stats(v)
            lo, hi, pos = min(lo, c_lo), max(hi, c_hi), min(pos, c_pos)
    return (lo, hi, pos) if math.isfinite(lo) else None


def colour_codes(column, rows: np.ndarray, cmin: float, cmax: float,
                 log: bool) -> np.ndarray:
    """``column[rows]`` as 16-bit codes over [cmin, cmax] (log: over their
    log10, values below cmin at code 0), the VR page's colour codes
    (point_sample.sample_points): read in float64 a chunk at a time and
    quantised in float64 (point_sample.quantise64, which also scales a range
    wider than the largest double). A float32 copy of the column merged
    1e9, 1e9 + 1 and 1e9 + 2 into one colour. NaN and -inf get code 0 (the
    map's lowest colour) and +inf the highest, as on the VR page."""
    lo, hi = (math.log10(cmin), math.log10(cmax)) if log else (cmin, cmax)
    out = np.empty(len(rows), dtype=np.uint16)
    for start in range(0, len(rows), _STAT_CHUNK):
        v = np.asarray(column[rows[start:start + _STAT_CHUNK]], dtype=np.float64)
        if log:
            with np.errstate(divide="ignore", invalid="ignore"):
                np.maximum(v, cmin, out=v)
                np.log10(v, out=v)
        out[start:start + _STAT_CHUNK] = quantise64(v, lo, hi)
    return out


def _widened(lo: float) -> float:
    """An upper end for a column of one value ``lo``: lo + 1 (lo + a millionth
    of lo when 1 is below its float64 resolution)."""
    hi = lo + max(1.0, abs(lo) * 1e-6)
    return hi if math.isfinite(hi) else lo


def _box_mask(columns, f: dict, rows: np.ndarray) -> np.ndarray:
    """A box filter (issue #259, the headset's box selection):
    ``{"box": {"fields": [x, y, z], "min": [...], "max": [...], "period":
    optional}, "op": "inside" | "outside"}``: the rows inside the box (bounds
    included), or those outside it. On a periodic coordinate (the snapshot's
    box, ``columns.column_periods``, or the ``period`` given) the box wraps round
    the volume (app/periodic.py)."""
    box = f.get("box") or {}
    fields, lo, hi = box.get("fields") or [], box.get("min") or [], box.get("max") or []
    op = str(f.get("op", "inside"))
    if not (len(fields) == len(lo) == len(hi)) or not fields or op not in ("inside", "outside"):
        raise ValueError("A box filter is {box: {fields, min, max}, op: inside | outside}.")
    periods = getattr(columns, "column_periods", None)
    inside = np.ones(len(rows), dtype=bool)
    for name, a, b in zip(fields, lo, hi):
        if name not in columns:
            raise ValueError(f"Unknown field: {name!r}")
        inside &= box_inside(columns[name][rows], float(a), float(b),
                             selection_period(box.get("period"), name, periods))
    return inside if op == "inside" else ~inside


def _sphere_mask(columns, f: dict, rows: np.ndarray) -> np.ndarray:
    """A spherical selection in the units of its three coordinate fields,
    by the nearest image on a periodic coordinate (see _box_mask)."""
    sphere = f.get("sphere") or {}
    fields = sphere.get("fields") or []
    center = sphere.get("center") or []
    radius = float(sphere.get("radius", 0.0))
    op = str(f.get("op", "inside"))
    if len(fields) != 3 or len(center) != 3 or not math.isfinite(radius) or radius <= 0 \
            or op not in ("inside", "outside"):
        raise ValueError(
            "A sphere filter is {sphere: {fields: [x,y,z], center: [x,y,z], "
            "radius: positive}, op: inside | outside}.")
    periods = getattr(columns, "column_periods", None)
    distance2 = np.zeros(len(rows), dtype=np.float64)
    for name, origin in zip(fields, center):
        if name not in columns:
            raise ValueError(f"Unknown field: {name!r}")
        delta = separation(columns[name][rows], float(origin),
                           selection_period(sphere.get("period"), name, periods))
        distance2 += delta * delta
    inside = distance2 <= radius * radius
    return inside if op == "inside" else ~inside


def _filter_mask(columns, filters: list[dict], rows: np.ndarray) -> np.ndarray:
    """The rows (of ``rows``) passing every filter. Numeric operators only: a
    VBT holds numbers; or a box/sphere spatial predicate. Unknown fields or
    operators raise ValueError."""
    keep = np.ones(len(rows), dtype=bool)
    for f in filters:
        if "box" in f:
            keep &= _box_mask(columns, f, rows)
            continue
        if "sphere" in f:
            keep &= _sphere_mask(columns, f, rows)
            continue
        name, op = str(f.get("field", "")), str(f.get("op", ""))
        if name not in columns:
            raise ValueError(f"Unknown field: {name!r}")
        if op not in _NUMERIC_OPS:
            raise ValueError(f"Unsupported filter operator for point data: {op!r}")
        value = float(f.get("value"))
        col = np.asarray(columns[name][rows])
        keep &= {"=": col == value, "!=": col != value, ">": col > value,
                 ">=": col >= value, "<": col < value, "<=": col <= value}[op]
    return keep


def uniform_scale(placed):
    """``placed`` (point_sample.PlacedRows) with one scale on every axis, its
    largest: VTK scales a splat by its actor's matrix, so a different scale
    per axis would stretch the splats into ellipsoids. Every axis has scale
    1 (float32 offsets) unless one could not keep its precision and holds
    fractions of its range (rare): then the others are divided down to it in
    place, which keeps their float32 precision (an exponent's shift) unless
    the spans differ by some 1e38 (a box no view shows but as a plane)."""
    top = float(placed.scale.max())
    if np.all(placed.scale == top):
        return placed
    for i in range(3):
        factor = placed.scale[i] / top
        if factor != 1.0:
            placed.xyz[:, i] *= np.float32(factor)
            placed.local[i] *= factor
    placed.scale[:] = top
    return placed


def gaussian_splat(bounds, npts: int, size: float, intensity: int,
                   occupied: float = 1.0) -> tuple[float, float]:
    """Splat radius and per-splat opacity, as the desktop viewer derives them
    (vtkWindowCatalogue3D::updateGaussianSplats): radius = mean spacing ×
    size / 8, the spacing ∛(occupied volume / N) of the box the points fill
    (point_splat.splat_spacing: ``occupied`` is the share of the box the
    points occupy, issue #690; a filter that cuts a slab keeps it, as it
    keeps the density); opacity is normalized
    to 1.5 / D at the standard intensity, D the splats along the longest
    sightline (longest side / the box's spacing: ∛N for a cube, and unchanged
    by a filter), unquantised (point_splat.splat_opacity with ``steps`` false):
    the session adds its splats into a float target (issue #457), where N
    splats give the same light for any N; in 8-bit steps, at least 8, a
    table of 10 M rows came out 4.5 times too bright."""
    spacing, box, longest = splat_spacing(bounds, npts, occupied)
    radius = spacing * size / 8.0
    depth = max(longest / box, 1.0)
    return radius, splat_opacity(depth, intensity, steps=False)


# vtkCubeAxesActor lays an axis title (and the tick labels) along the axis in
# 3-D, so seen nearly end-on they are foreshortened to a long diagonal white
# streak instead of text. The foreshortening of an axis is the sine of the angle
# between it and the line of sight; below this the axis is left out until the
# view turns away from it (the desktop viewer applies the same rule,
# vtkWindowCatalogue3D::hideEdgeOnAxes). 0.5 is 30 degrees: in the app the
# title was still squashed and unreadable at 25.
EDGE_ON_SINE = 0.5


def axis_sines(eye, aim) -> list[float]:
    """The sine of the angle between each axis of the box and the line of sight
    from ``eye`` to ``aim`` (1 across the view, 0 along it)."""
    sight = np.asarray(aim, dtype=float) - np.asarray(eye, dtype=float)
    norm = float(np.linalg.norm(sight))
    if norm <= 0.0:
        return [1.0, 1.0, 1.0]
    sight /= norm
    return [math.sqrt(max(0.0, 1.0 - float(sight[i]) ** 2)) for i in range(3)]


def readable_axes(sines) -> tuple[bool, bool, bool]:
    """Which axes of the box carry a readable title and labels."""
    return tuple(s >= EDGE_ON_SINE for s in sines)


def hide_edge_on_axes(cube_axes, camera, bounds) -> None:
    """Show only the axes of ``cube_axes`` that are readable from ``camera``.
    A perspective view looks from the eye at the middle of the box; a parallel
    one along its direction of projection, whatever it is centred on."""
    if camera.GetParallelProjection():
        aim = camera.GetFocalPoint()
    else:
        aim = [(bounds[2 * i] + bounds[2 * i + 1]) / 2.0 for i in range(3)]
    ok = readable_axes(axis_sines(camera.GetPosition(), aim))
    # The axis switch alone leaves the title and the labels of a nearly
    # end-on axis drawn (VTK 9.6); the labels switch takes the title with it.
    for axis, readable in zip("XYZ", ok):
        for part in ("Axis", "AxisLabel", "AxisTick", "AxisMinorTick"):
            getattr(cube_axes, f"Set{axis}{part}Visibility")(bool(readable))


def _float_target_pass():
    """The renderer's passes drawn into a float32 target and clamped onto the
    window (vtkToneMappingPass, Clamp; VTK 9.0 and later): splats of an
    opacity below an 8-bit step add up there instead of being rounded away at
    every addition. The clamp leaves what is within 0..1 (the background, the
    box, the labels) as it was."""
    import vtk
    tone = vtk.vtkToneMappingPass()
    tone.SetToneMappingType(vtk.vtkToneMappingPass.Clamp)
    tone.SetDelegatePass(vtk.vtkRenderStepsPass())
    return tone


class PointRenderSession(PointStereoMixin):
    """One client × one point table × one render thread (see the module doc)."""

    def __init__(self, session_id: str, dataset_path: str, hdu: int | None = None):
        self.session_id = session_id
        self.dataset_path = dataset_path
        self.view = PointViewState()
        self.stats = SessionStats()
        self.changed = asyncio.Event()
        # A thread of its own for EGL; on a Mac the caller's, which must be the
        # main thread (render_session/_window.py).
        self._window_kind = offscreen_kind()
        self._executor = render_executor(self._window_kind, f"vtk-pts-{session_id[:8]}")
        self._render_lock = asyncio.Lock()
        self._closed = False
        self._scene_version = 1
        self._scene_dirty = True
        self._idr = False
        self._last_rgba = None
        self._last_render_ms = 0.0
        # Data.
        self._columns: dict[str, np.memmap] = {}
        self._names: list[str] = []
        self._num_rows = 0
        self._rows = np.empty(0, dtype=np.int64)   # rows drawn (sample ∩ filters)
        self._splat_basis = None   # (bounds, count, occupied share) of the unfiltered points
        self._lengths = None       # (key, per-row widths, rows that have one)
        self._weight_opacity = None
        self._splat_lut = np.array([_SOLID], dtype=np.float32)   # stereo splats' colours
        # The drawn points' bounds in the table's coordinates, and the map
        # from the points' local float32 coordinates to them (the actor's).
        self._bounds = [0.0] * 6
        self._local_to_table = np.eye(4)
        self._table = None  # app/point_table.py's PointTable
        self._camera: dict[str, Any] | None = None   # copied on the render thread
        self._sky = None    # (ra, dec) columns of a sky catalogue
        self._frame = None  # the catalogue's table, for its positions
        self._data_range: tuple[float, float] | None = None
        # VTK, on the worker thread.
        self._render_window = self._renderer = None
        self._polydata = self._lod_polydata = None
        # Mappers per mode and per point set (all rows; the drag's sample):
        # giving one mapper the other set re-uploads every point to the GPU.
        self._mappers: dict[tuple[str, bool], Any] = {}
        self._actor = None
        self._outline = self._axes_renderer = self._axes_actor = None
        self._colorbar = None

    # ── Public API (the RenderSession surface) ───────────────────────────

    def levels(self) -> dict[str, Any]:
        """The colour field's data range, as a cube session reports its own."""
        lo, hi = self._data_range if self._data_range else (None, None)
        # What the session draws, for the client's badge: an even sample of at
        # most MAX_POINTS rows (then the filters), out of the table's rows.
        return {"threshold": None, "data_min": lo, "data_max": hi, "pending": False,
                "camera": self._camera, "drawn_rows": int(len(self._rows)),
                "total_rows": int(self._num_rows)}

    async def initialize(self) -> None:
        await self._run(self._init_on_thread)
        self._camera = await self._run(self._camera_on_thread)

    def _camera_on_thread(self) -> dict[str, Any] | None:
        """The view's camera, for a render made elsewhere of the same view (the
        ray-traced still, app/routers/particle_render.py)."""
        if self._renderer is None:
            return None
        cam = self._renderer.GetActiveCamera()
        return {"position": list(cam.GetPosition()), "focal_point": list(cam.GetFocalPoint()),
                "view_up": list(cam.GetViewUp()), "view_angle": cam.GetViewAngle(),
                "parallel": bool(cam.GetParallelProjection()),
                "parallel_scale": cam.GetParallelScale()}

    def mark_dirty(self) -> None:
        self._scene_dirty = True
        self._scene_version += 1

    def is_dirty(self) -> bool:
        return self._scene_dirty

    def request_idr(self) -> None:
        self._idr = True

    def consume_idr_flag(self) -> bool:
        idr, self._idr = self._idr, False
        return idr

    async def apply_command(self, command: dict[str, Any]) -> None:
        self.stats.commands_received += 1
        self.stats.last_command_at = time.time()
        if command.get("type") == "keepalive":
            return
        try:
            await self._run(self._apply_command_on_thread, command)
        except ValueError as exc:
            # Refused, the view unchanged: raised, it would close the stream,
            # and a client that resends its state on reconnecting would close
            # it again.
            logger.warning("[point-render %s] %s refused: %s", self.session_id[:8],
                           command.get("type"), exc)
            return
        self._camera = await self._run(self._camera_on_thread)
        self.mark_dirty()
        self.changed.set()

    async def render_frame(self) -> bytes:
        self._check_open()
        async with self._render_lock:
            return await self._run(self._render_frame_on_thread)

    async def render_frame_if_changed(self, since: int) -> tuple[bytes | None, int]:
        self._check_open()
        async with self._render_lock:
            version = self._scene_version
            if version == since:
                return None, since
            jpeg = await self._run(self._render_frame_on_thread)
            return jpeg, version

    async def render_rgb_frame(self):
        self._check_open()
        async with self._render_lock:
            if not self._scene_dirty and self._last_rgba is not None:
                self.stats.frames_rendered += 1
                return self._last_rgba, self._last_render_ms
            rgba, ms = await self._run(self._render_rgb_on_thread)
            self._scene_dirty = False
            self._last_rgba, self._last_render_ms = rgba, ms
        self.stats.frames_rendered += 1
        self.stats.last_render_ms = ms
        return rgba, ms

    async def close(self) -> None:
        if self._closed:
            return
        self._closed = True
        try:
            await self._run(self._close_on_thread)
        except RenderThreadError:
            # Nothing but VTK to release, and it may not be touched from here.
            logger.warning("[point-render %s] closed off the main thread: VTK left "
                           "to the process exit", self.session_id[:8])
        finally:
            self._executor.shutdown(wait=False, cancel_futures=True)

    async def _run(self, fn, *args):
        """``fn`` on the render thread: the session's own (EGL), or on a Mac
        the calling one, refused unless it is the main thread."""
        return await asyncio.get_event_loop().run_in_executor(self._executor, fn, *args)

    def _check_open(self) -> None:
        if self._closed:
            raise RuntimeError(f"Session {self.session_id} is closed.")

    # ── Worker thread ────────────────────────────────────────────────────

    def _open_table(self) -> None:
        """The table, read as app/point_table.py reads it for every point
        renderer: a VBT in place, or a catalogue (a sky one with its scene
        positions in ``@x``, ``@y``, ``@z``)."""
        from ..point_table import open_point_table
        self._table = open_point_table(self.dataset_path)
        self._names = self._table.names
        self._columns = self._table.columns
        self._num_rows = self._table.num_rows
        self._frame = self._table.frame
        self._sky = self._table.sky
        self.view.x, self.view.y, self.view.z = self._table.axes

    def _compute_sky_positions(self) -> None:
        self._table.set_sky_positions(self.view.sky_frame, self.view.distance_mode,
                                      self.view.cosmology)

    def _drawable(self) -> np.ndarray | None:
        """The rows the current axes can place (a sky catalogue's unplaced
        ones left out, issue #265); None: every row."""
        return self._table.drawable((self.view.x, self.view.y, self.view.z))

    @property
    def _placed_rows(self) -> int:
        """The rows that can be drawn: what the splat size counts, as the
        page's sample counts them (X-Visivo-Placed-Rows)."""
        rows = self._drawable() if self._table is not None else None
        return self._num_rows if rows is None else len(rows)

    def _sample_rows(self) -> np.ndarray:
        """Every drawable row, or an even sample of MAX_POINTS of them: the
        budget is not spent on rows without a position."""
        base = self._drawable()
        count = self._num_rows if base is None else len(base)
        if count <= MAX_POINTS:
            return np.arange(count, dtype=np.int64) if base is None else base.copy()
        logger.info("[point-render %s] %d rows, drawing an even sample of %d",
                    self.session_id[:8], count, MAX_POINTS)
        picks = np.linspace(0, count - 1, MAX_POINTS).astype(np.int64)
        return picks if base is None else base[picks]

    def _make_window(self):
        import vtk
        if self._window_kind is not None:   # EGL, or a hidden Cocoa window on a Mac
            window = new_offscreen_window(self._window_kind)
        else:   # neither (tests on a desktop): VTK's own offscreen window
            window = vtk.vtkRenderWindow()
            window.SetOffScreenRendering(1)
        window.SetSize(self.view.width, self.view.height)
        return window

    def _init_on_thread(self) -> None:
        import vtk
        t0 = time.time()
        self._open_table()
        self._polydata = vtk.vtkPolyData()
        self._lod_polydata = vtk.vtkPolyData()
        self._gauss_opacity = vtk.vtkPiecewiseFunction()
        self._gauss_opacity.AddPoint(-1.0e15, 1.0)
        self._gauss_opacity.AddPoint(1.0e15, 1.0)
        # Per-particle splats: the opacity array holds each splat's weight
        # (point_splat.adaptive_splat_weights), taken as it is.
        self._weight_opacity = vtk.vtkPiecewiseFunction()
        self._weight_opacity.AddPoint(0.0, 0.0)
        self._weight_opacity.AddPoint(1.0, 1.0)
        self._float_pass = _float_target_pass()
        for lod, poly in ((False, self._polydata), (True, self._lod_polydata)):
            points = vtk.vtkPolyDataMapper()
            # The Gaussian mapper draws the same arrays and VTK shares their
            # vertex buffer: stored shifted and scaled by the points mapper (it
            # does from about a million points), it drew the splats as a dot.
            points.SetVBOShiftScaleMethod(0)
            points.SetInputData(poly)
            gauss = vtk.vtkPointGaussianMapper()
            gauss.SetEmissive(True)
            # Splats drawn out to 3 σ. VTK before 9.4 (the POWER9 EGL image
            # builds 9.3.1) names it TriangleScale.
            (getattr(gauss, "SetBoundScale", None) or gauss.SetTriangleScale)(3.0)
            gauss.SetOpacityArray("VbtScalar")
            gauss.SetScalarOpacityFunction(self._gauss_opacity)
            gauss.SetInputData(poly)
            self._mappers[("points", lod)] = points
            self._mappers[("gaussian", lod)] = gauss
        self._actor = vtk.vtkActor()
        self._actor.GetProperty().SetRepresentationToPoints()
        self._renderer = vtk.vtkRenderer()
        self._renderer.AddActor(self._actor)
        # The labelled box of the desktop viewer (vtkCubeAxesActor).
        self._outline = vtk.vtkCubeAxesActor()
        self._outline.SetCamera(self._renderer.GetActiveCamera())
        self._apply_axis_titles_on_thread()
        self._outline.SetFlyModeToOuterEdges()
        for axis in "XYZ":
            getattr(self._outline, f"Draw{axis}GridlinesOff")()
        self._renderer.AddActor(self._outline)
        # The colour bar the desktop viewer shows, at the same place.
        self._colorbar = vtk.vtkScalarBarActor()
        self._colorbar.SetMaximumWidthInPixels(100)
        self._colorbar.SetPosition(0.88, 0.1)
        self._renderer.AddViewProp(self._colorbar)
        self._axes_renderer = vtk.vtkRenderer()
        self._axes_renderer.SetViewport(0.0, 0.0, 0.14, 0.14)
        self._axes_renderer.SetLayer(1)
        self._axes_renderer.InteractiveOff()
        self._axes_actor = vtk.vtkAxesActor()
        self._axes_renderer.AddActor(self._axes_actor)
        self._render_window = self._make_window()
        self._render_window.SetNumberOfLayers(2)
        self._renderer.SetLayer(0)
        self._render_window.AddRenderer(self._renderer)
        self._render_window.AddRenderer(self._axes_renderer)
        self._sample = self._sample_rows()
        self._rebuild_points_on_thread()
        self._apply_background_on_thread()
        self._renderer.ResetCamera()
        logger.info("[point-render %s] %d of %d rows ready in %.1f s", self.session_id[:8],
                    len(self._rows), self._num_rows, time.time() - t0)

    def _rebuild_points_on_thread(self) -> None:
        """Positions of the drawn rows (sample ∩ filters), then their colours."""
        import vtk
        from vtk.util.numpy_support import numpy_to_vtk
        rows = self._sample
        if self.view.filters:
            rows = rows[_filter_mask(self._columns, self.view.filters, rows)]
        # Float32 coordinates local to the rows and their map back to the
        # table's (point_sample.place_rows, as the VR page's sample reads
        # them): a float32 cast of the positions merged 1e9, 1e9 + 1 and
        # 1e9 + 2 into one point. The map is the actor's matrix, so VTK's
        # world, the camera, the outline and the stereo placement stay in
        # the table's coordinates; the points still cost 12 bytes. A row
        # without a position (no RA/Dec, a NaN coordinate, beyond float32's
        # range) is not drawn, as the desktop skips it when it parses the rows.
        placed = uniform_scale(place_rows(self._columns,
                                          (self.view.x, self.view.y, self.view.z), rows))
        rows, xyz = placed.rows, placed.xyz
        self._rows = rows
        self._local_to_table = placed.matrix()
        self._actor.SetUserMatrix(_vtk_matrix(self._local_to_table))
        self._bounds = list(placed.bounds)
        local = placed.local
        del placed
        stride = max(1, -(-len(rows) // LOD_POINTS))
        for poly, pts in ((self._polydata, xyz), (self._lod_polydata, xyz[::stride])):
            points = vtk.vtkPoints()
            arr = numpy_to_vtk(np.ascontiguousarray(pts), deep=True)
            points.SetData(arr)
            poly.SetPoints(points)
            verts = vtk.vtkCellArray()
            n = len(pts)
            # One vertex cell per point, offsets 0..n and connectivity 0..n-1.
            verts.SetData(numpy_to_vtk(np.arange(n + 1, dtype=np.int64), deep=True),
                          numpy_to_vtk(np.arange(n, dtype=np.int64), deep=True))
            poly.SetVerts(verts)
        self._lod_stride = stride
        # The splats are sized on the points drawn with no filter: a filter
        # removes points, it does not restyle the others.
        if not self.view.filters or self._splat_basis is None:
            # The share of the box the points occupy sizes the splats with
            # the box (issue #690), by the estimator of the page's sample header.
            self._splat_basis = (tuple(self._bounds), self._polydata.GetNumberOfPoints(),
                                 occupied_fraction(xyz, local[:, 0], local[:, 1],
                                                  [self._bounds[1] - self._bounds[0],
                                                   self._bounds[3] - self._bounds[2],
                                                   self._bounds[5] - self._bounds[4]]))
        self._outline.SetBounds(self._bounds)
        self._outline.SetVisibility(1 if self.view.show_outline and len(rows) else 0)
        self._recolour_on_thread(field_changed=True)

    def _apply_axis_titles_on_thread(self) -> None:
        x, y, z = self.view.axis_titles
        self._outline.SetXTitle(x)
        self._outline.SetYTitle(y)
        self._outline.SetZTitle(z)

    def _recolour_on_thread(self, field_changed: bool = False) -> None:
        """Colour codes of the drawn rows and the tables that colour them.

        The column is read and its range, log scale and codes worked out in
        float64 (:func:`colour_codes`, as the VR page's sample does); VTK gets
        the 16-bit codes, 2 bytes a point where the float32 values took 4, and
        a table over the codes. The colour bar keeps a table over the
        column's own range, so its labels (and ``levels``) stay in the
        table's units."""
        from vtk.util.numpy_support import numpy_to_vtk
        name = self.view.color_field
        if name and name in self._columns and len(self._rows):
            stats = column_stats(self._columns[name], self._rows)
            lo, hi = (stats[0], stats[1]) if stats else (0.0, 1.0)
            # A column of one value has its colours over lo..widened (the
            # scale needs a span), but it reports the range it has, lo..lo:
            # the client's bar then shows that one value, not a made-up span
            # (issue #563).
            span_hi = hi if hi > lo else _widened(lo)
            self._data_range = (lo, hi)
            if field_changed or self.view.color_min is None or self.view.color_max is None:
                cmin = self.view.color_min if self.view.color_min is not None else lo
                cmax = self.view.color_max if self.view.color_max is not None else span_hi
            else:
                cmin, cmax = self.view.color_min, self.view.color_max
            if not cmax > cmin:
                cmin, cmax = lo, span_hi
        else:
            self._data_range, cmin, cmax = None, 0.0, 1.0
        # The client's log scale (with its own colour function only).
        log = bool(self.view.color_points) and self.view.color_log and cmin > 0
        # A linear map is built over the range scaled down when it, or the
        # span of the client's nodes, is wider than the largest double: VTK
        # interpolates over node differences, which overflow there. (On a log
        # scale VTK interpolates the nodes' log10: finite differences.)
        xs = [cmin, cmax] + [p[0] for p in (self.view.color_points or [])]
        ctf_scale = 1.0 if log else _range_scale(min(xs), max(xs))
        if self.view.color_points:
            import vtk
            ctf = vtk.vtkColorTransferFunction()
            for x, r, g, b in self.view.color_points:
                ctf.AddRGBPoint(x / ctf_scale, r, g, b)
            if log:
                ctf.SetScale(1)   # VTK_CTF_LOG10: interpolated as the client does
        else:
            ctf = _build_color_tf(self.view.lut, cmin / ctf_scale, cmax / ctf_scale)
        if self._data_range is not None and cmax > cmin:
            codes = colour_codes(self._columns[name], self._rows, cmin, cmax, log)
        else:
            codes = np.zeros(len(self._rows), dtype=np.uint16)
        for poly, vals in ((self._polydata, codes), (self._lod_polydata,
                                                      codes[::self._lod_stride])):
            scalars = numpy_to_vtk(np.ascontiguousarray(vals), deep=True)
            scalars.SetName("VbtScalar")
            poly.GetPointData().SetScalars(scalars)
        del codes
        lut = _sampled_lut(ctf, cmin, cmax, log, ctf_scale)
        code_lut = _code_lut(lut)
        coloured = self._data_range is not None
        if not coloured:
            code_lut = _solid_lut()
        for (mode, _lod), mapper in self._mappers.items():
            mapper.SetLookupTable(code_lut)
            mapper.SetScalarRange(0.0, float(_Q))
            # Splats keep their scalars without a column (one colour through
            # the table): vtkPointGaussianMapper applies its opacity function
            # only to mapped scalars, so with them off every intensity gave
            # the same picture (issue #263).
            mapper.SetScalarVisibility(1 if coloured or mode == "gaussian" else 0)
        self._actor.GetProperty().SetColor(*_SOLID)
        # The same colours for the stereo splats drawn on the CPU (point_splat.py).
        self._splat_lut = (np.array([lut.GetTableValue(i)[:3]
                                     for i in range(lut.GetNumberOfTableValues())],
                                    dtype=np.float32)
                           if coloured else np.array([_SOLID], dtype=np.float32))
        self._colorbar.SetLookupTable(lut)
        self._colorbar.SetTitle(name if coloured else "")
        self._colorbar.SetVisibility(1 if coloured and self.view.show_colorbar else 0)
        self._apply_style_on_thread()

    def _row_widths(self) -> tuple[np.ndarray, int] | None:
        """The ray-traced view's width of each row drawn, in the table's units
        (NaN: none), and the rows of the population that have one; None for
        uniform splats, or a table that cannot give them (no smoothing
        length). Worked out once for the table, axes, filters and size chosen."""
        v = self.view
        if v.size_mode == "uniform" or not len(self._rows):
            return None
        sky = ({"frame": v.sky_frame, "distance_mode": v.distance_mode,
                "cosmology": v.cosmology} if self._sky is not None else None)
        key = json.dumps([v.x, v.y, v.z, sky, v.filters, v.size_mode, v.neighbours, v.period,
                          v.kernel],
                         sort_keys=True, default=str)
        if self._lengths is None or self._lengths[0] != key:
            from ..routers.particle_render import ParticleLengthsRequest, splat_lengths
            req = ParticleLengthsRequest(dataset_id="", x=v.x, y=v.y, z=v.z, sky=sky,
                                         filters=v.filters, neighbours=v.neighbours,
                                         period=v.period, size_mode=v.size_mode,
                                         kernel=v.kernel)
            try:
                dense, count = splat_lengths(self.dataset_path, req)
            except ValueError as exc:
                logger.warning("[point-render %s] per-particle splats: %s",
                               self.session_id[:8], exc)
                self._lengths = (key, None, 0)
            else:
                self._lengths = (key, dense, count)
        _, dense, count = self._lengths
        return None if dense is None else (dense[self._rows], count)

    def _apply_style_on_thread(self) -> None:
        if self.view.mode == "gaussian":
            bounds, count, occupied = self._splat_basis
            radius, gain = gaussian_splat(bounds, count, self.view.size, self.view.intensity,
                                          occupied)
            widths = self._row_widths()
            sizes = None
            if widths is not None:
                # Each splat is a Gaussian of the row's width, wider by the
                # cube root of the population over the rows drawn, and
                # carries the light of a uniform splat (adaptive_splat_weights).
                lengths, population = widths
                grow = math.cbrt(max(1.0, population / max(1, len(self._rows))))
                table_radius = adaptive_splat_radii(
                    lengths, radius, self.view.size / ADAPTIVE_REFERENCE_SIZE, grow)
                alpha, scale = adaptive_splat_weights(table_radius, radius)
                sizes = (table_radius / np.float32(self._local_to_table[0, 0]), alpha, scale)
            for lod in (False, True):
                # The radius is in the table's units; VTK scales a splat by
                # the actor's matrix (uniform, see uniform_scale). A drag's
                # sample of every stride-th row carries the stride's light, so
                # the view does not dim while it moves.
                mapper = self._mappers[("gaussian", lod)]
                stride = self._lod_stride if lod else 1
                poly = self._lod_polydata if lod else self._polydata
                if sizes is None:
                    mapper.SetScaleArray(None)
                    mapper.SetOpacityArray("VbtScalar")
                    mapper.SetScalarOpacityFunction(self._gauss_opacity)
                    mapper.SetScaleFactor(radius / float(self._local_to_table[0, 0]))
                    shader = vtk_splat_shader(gain * stride)
                else:
                    from vtk.util.numpy_support import numpy_to_vtk
                    for name, values in (("SplatSize", sizes[0]), ("SplatWeight", sizes[1])):
                        arr = numpy_to_vtk(np.ascontiguousarray(values[::stride]), deep=True)
                        arr.SetName(name)
                        poly.GetPointData().AddArray(arr)
                    poly.Modified()
                    mapper.SetScaleArray("SplatSize")
                    mapper.SetScaleFactor(1.0)
                    mapper.SetOpacityArray("SplatWeight")
                    mapper.SetScalarOpacityFunction(self._weight_opacity)
                    shader = vtk_splat_shader(gain * sizes[2] * stride, WEIGHT_POWER)
                if (mapper.GetSplatShaderCode() or "") != shader:
                    mapper.SetSplatShaderCode(shader)
            self._renderer.SetPass(self._float_pass)
        else:
            # Points write the depth a headset's frame reads back, which the
            # float target's pass keeps in its own framebuffer.
            self._renderer.SetPass(None)
            self._actor.GetProperty().SetPointSize(self.view.size)
        self._actor.SetMapper(self._mappers[(self.view.mode, self.view.interactive)])
        self._actor.GetProperty().SetOpacity(1.0)

    def _apply_background_on_thread(self) -> None:
        bg = _BACKGROUNDS.get(self.view.background, _BACKGROUNDS["Dark"])
        self._renderer.SetBackground(*bg)
        dark = bg[0] < 0.5
        title, label, line = (0.85, 0.75, 0.8) if dark else (0.1, 0.2, 0.15)
        for axis in range(3):
            self._outline.GetTitleTextProperty(axis).SetColor(title, title, title)
            self._outline.GetLabelTextProperty(axis).SetColor(label, label, label)
        for prop in (self._outline.GetXAxesLinesProperty(), self._outline.GetYAxesLinesProperty(),
                     self._outline.GetZAxesLinesProperty()):
            prop.SetColor(line, line, line)
        text = 1.0 if bg[0] < 0.5 else 0.1
        for prop in (self._colorbar.GetTitleTextProperty(),
                     self._colorbar.GetLabelTextProperty()):
            prop.SetColor(text, text, text)

    def _apply_command_on_thread(self, command: dict[str, Any]) -> None:
        ctype = command.get("type", "")
        if ctype in ("xr_pose", "xr_stop"):
            self._apply_xr_command_on_thread(command)
            return
        if ctype == "set_interactive" and self._xr_pose is not None:
            return      # a stereo frame always draws every row
        cam = self._renderer.GetActiveCamera() if self._renderer is not None else None
        if ctype == "rotate" and cam is not None:
            cam.Azimuth(float(command.get("d_azimuth", 0.0)))
            cam.Elevation(float(command.get("d_elevation", 0.0)))
            cam.OrthogonalizeViewUp()
        elif ctype == "zoom" and cam is not None:
            cam.Zoom(max(0.05, min(20.0, float(command.get("factor", 1.0)))))
        elif ctype == "pan" and cam is not None:
            # Screen-aligned: the focal point and position move together in
            # the view plane, by a fraction of the view's height.
            dx, dy = float(command.get("dx", 0.0)), float(command.get("dy", 0.0))
            fp, pos, up = map(np.array, (cam.GetFocalPoint(), cam.GetPosition(),
                                         cam.GetViewUp()))
            right = np.cross(fp - pos, up)
            right /= np.linalg.norm(right) or 1.0
            scale = 2.0 * np.linalg.norm(fp - pos) * math.tan(math.radians(cam.GetViewAngle()) / 2)
            shift = (-dx * right + dy * up) * scale
            cam.SetFocalPoint(*(fp + shift))
            cam.SetPosition(*(pos + shift))
        elif ctype == "reset":
            self._renderer.ResetCamera()
        elif ctype == "set_camera" and cam is not None:
            # A camera given whole: the desktop's ray-traced view, turned
            # meanwhile, hands it back.
            set_camera(cam, command)
            self._renderer.ResetCameraClippingRange()
        elif ctype == "camera_preset" and self._renderer is not None:
            # The desktop's Camera menu (issues #390, #448): as for a volume
            # session, the view is named, the scene fitted along it.
            try:
                camera_preset(self._renderer, command)
            except ValueError as exc:
                logger.warning("[point-render %s] camera_preset refused: %s",
                               self.session_id[:8], exc)
        elif ctype == "set_interactive":
            self.view.interactive = bool(command.get("value", False))
            self._apply_style_on_thread()
        elif ctype == "set_sky_positions":
            if self._sky is None:
                raise ValueError("Not a sky catalogue: its positions are columns.")
            from ..catalogue_positions import DISTANCE_MODES, FRAMES
            frame = str(command.get("frame", self.view.sky_frame))
            mode = str(command.get("distance_mode", self.view.distance_mode))
            cosmology = str(command.get("cosmology", self.view.cosmology))
            if frame not in FRAMES or mode not in DISTANCE_MODES:
                raise ValueError(f"Unknown frame or distance mode: {frame!r}, {mode!r}")
            if (frame, mode, cosmology) != (self.view.sky_frame, self.view.distance_mode,
                                            self.view.cosmology):
                previous = (self.view.sky_frame, self.view.distance_mode, self.view.cosmology)
                self.view.sky_frame, self.view.distance_mode, self.view.cosmology = (
                    frame, mode, cosmology)
                try:
                    self._compute_sky_positions()
                except ValueError:
                    (self.view.sky_frame, self.view.distance_mode,
                     self.view.cosmology) = previous
                    raise
                self._splat_basis = None
                self._sample = self._sample_rows()   # the placed rows, sampled again
                self._rebuild_points_on_thread()
                self._renderer.ResetCamera()
                self.request_idr()
        elif ctype == "set_point_fields":
            fields = {axis: command[axis] for axis in ("x", "y", "z")
                      if command.get(axis) is not None}
            for name in fields.values():
                if name not in self._columns:
                    raise ValueError(f"Unknown field: {name!r}")
            if any(getattr(self.view, axis) != name for axis, name in fields.items()):
                for axis, name in fields.items():
                    setattr(self.view, axis, name)
                self._splat_basis = None   # new positions: sized again
                self._sample = self._sample_rows()   # which rows can be placed may change
                self._rebuild_points_on_thread()
                self._renderer.ResetCamera()
                self.request_idr()
        elif ctype == "set_color":
            name = command.get("field") or None
            if name is not None and name not in self._columns:
                raise ValueError(f"Unknown field: {name!r}")
            cmin = None if command.get("min") is None else float(command["min"])
            cmax = None if command.get("max") is None else float(command["max"])
            points = (_parse_tf_points(command["points"], 4)
                      if command.get("points") else None)
            changed = name != self.view.color_field
            self.view.color_field = name
            self.view.lut = str(command.get("lut", self.view.lut))
            self.view.color_min, self.view.color_max = cmin, cmax
            self.view.color_points = points
            self.view.color_log = bool(command.get("log", False))
            self._recolour_on_thread(field_changed=changed)
            self.request_idr()
        elif ctype == "set_point_style":
            renderer = command.get("stereo_renderer", self.view.stereo_renderer)
            if renderer not in STEREO_RENDERERS:   # refused whole (apply_command)
                raise ValueError(f"stereo_renderer must be one of {STEREO_RENDERERS}.")
            rule = command.get("splat_rule", self.view.splat_rule)
            if rule not in SPLAT_RULES:
                raise ValueError(f"splat_rule must be one of {SPLAT_RULES}.")
            size_mode = str(command.get("size_mode", self.view.size_mode))
            if size_mode not in ("uniform", "smoothing_length", "neighbours"):
                raise ValueError("size_mode must be uniform, smoothing_length or neighbours.")
            kernel = str(command.get("kernel", self.view.kernel))
            if kernel not in ("auto", "m4", "wendland_c4", "wendland_c6", "gauss"):
                raise ValueError("kernel must be auto, m4, wendland_c4, wendland_c6 or gauss.")
            mode = str(command.get("mode", self.view.mode))
            self.view.mode = mode if mode in ("points", "gaussian") else "points"
            # Points: pixels, physical (a Retina client sends twice its own);
            # splats: the size step, 1..12.
            size = float(command.get("size", self.view.size))
            self.view.size = (min(max(size, 0.25), 12.0) if self.view.mode == "gaussian"
                              else int(round(min(max(size, 1.0), 64.0))))
            self.view.intensity = max(1, min(100, int(command.get("intensity",
                                                                  self.view.intensity))))
            self.view.size_mode = size_mode
            self.view.kernel = kernel
            self.view.neighbours = max(1, min(512, int(command.get("neighbours",
                                                                    self.view.neighbours))))
            if "period" in command:
                period = command["period"]
                self.view.period = None if period is None else max(0.0, float(period))
            self.view.stereo_renderer = renderer
            self.view.splat_rule = rule
            self._apply_style_on_thread()
            self.request_idr()
        elif ctype == "set_filters":
            filters = [dict(f) for f in command.get("filters", [])]
            _filter_mask(self._columns, filters, self._sample[:1])   # validate first
            if filters != self.view.filters:
                self.view.filters = filters
                self._rebuild_points_on_thread()
                self.request_idr()
        elif ctype == "set_background":
            self.view.background = str(command.get("name", "Dark"))
            self._apply_background_on_thread()
        elif ctype == "set_show_outline":
            self.view.show_outline = bool(command.get("visible", True))
            self._outline.SetVisibility(1 if self.view.show_outline else 0)
        elif ctype == "set_show_colorbar":
            self.view.show_colorbar = bool(command.get("visible", True))
            self._colorbar.SetVisibility(
                1 if self.view.show_colorbar and self._data_range is not None else 0)
        elif ctype == "set_axis_titles":
            titles = tuple(str(command.get(a) or a.upper())[:80] for a in "xyz")
            if titles != self.view.axis_titles:
                self.view.axis_titles = titles
                self._apply_axis_titles_on_thread()
        elif ctype == "set_show_axes":
            self.view.show_axes = bool(command.get("visible", True))
            self._axes_actor.SetVisibility(1 if self.view.show_axes else 0)
        elif ctype == "resize":
            self.view.width = max(64, min(4096, int(command.get("width", self.view.width))))
            self.view.height = max(64, min(4096, int(command.get("height", self.view.height))))
            self._render_window.SetSize(self.view.width, self.view.height)
        elif ctype == "jpeg_quality":
            self.view.jpeg_quality = max(1, min(100, int(command.get("quality", 85))))
        elif ctype == "keepalive":
            pass
        else:
            logger.warning("[point-render %s] unknown command type %r",
                           self.session_id[:8], ctype)

    def _render_rgb_on_thread(self):
        import vtk
        from vtk.util.numpy_support import vtk_to_numpy
        if self._render_window is None:
            raise RuntimeError(f"Session {self.session_id} not initialised.")
        cam = self._renderer.GetActiveCamera()
        axes_cam = self._axes_renderer.GetActiveCamera()
        pos, fp = np.array(cam.GetPosition()), np.array(cam.GetFocalPoint())
        d = pos - fp
        d /= np.linalg.norm(d) or 1.0
        axes_cam.SetFocalPoint(0.0, 0.0, 0.0)
        axes_cam.SetPosition(*d)
        axes_cam.SetViewUp(cam.GetViewUp())
        self._axes_renderer.ResetCamera()
        self._renderer.ResetCameraClippingRange()
        hide_edge_on_axes(self._outline, cam, self._bounds)
        t0 = time.perf_counter()
        self._render_window.Render()
        render_ms = (time.perf_counter() - t0) * 1000.0
        w2if = vtk.vtkWindowToImageFilter()
        w2if.SetInput(self._render_window)
        w2if.ReadFrontBufferOff()
        w2if.SetInputBufferTypeToRGBA()
        w2if.Update()
        arr = vtk_to_numpy(w2if.GetOutput().GetPointData().GetScalars())
        w, h = self._render_window.GetSize()
        return arr.reshape((h, w, 4)), render_ms

    def _render_frame_on_thread(self):
        if self._xr_active():
            # Between an xr_pose and an xr_stop: the headset's stereo frame.
            return self._render_xr_frame_on_thread()
        rgba, render_ms = self._render_rgb_on_thread()
        self._scene_dirty = False
        self._last_rgba, self._last_render_ms = rgba, render_ms
        h, w = rgba.shape[:2]
        img = Image.frombuffer("RGBX", (w, h), rgba, "raw", "RGBX", 0, -1)
        buf = io.BytesIO()
        quality = (min(self.view.jpeg_quality, _LOD_JPEG_QUALITY)
                   if self.view.interactive else self.view.jpeg_quality)
        img.save(buf, format="JPEG", quality=quality)
        jpeg = buf.getvalue()
        self.stats.frames_rendered += 1
        self.stats.last_render_ms = render_ms
        self.stats.last_jpeg_kb = len(jpeg) / 1024.0
        self.stats.bytes_sent += len(jpeg)
        return jpeg

    def _close_on_thread(self) -> None:
        if self._render_window is not None:
            if getattr(self, "_float_pass", None) is not None:
                self._float_pass.ReleaseGraphicsResources(self._render_window)
            self._render_window.Finalize()
        self._render_window = self._renderer = None
        self._columns = {}
