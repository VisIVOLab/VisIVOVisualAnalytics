"""The ray-traced inset of a still headset view, tier 2 (issue #896, epic #897).

Tier 1 of the multi-tier refinement is the GPU's stereo frame from the blocks
of the view (``_stereo.py``, ``_ooc.py``). It is bounded by the GPU's memory and
its largest 3-D texture. When the head has been still, the page asks for one
more frame of the same pose with an ``inset`` (``{"angle_deg": 36}``): the
middle of each eye's view, a rectangle that covers that angle around the view
axis, drawn at level 0 by the CPU ray marcher (``volume_raytrace.render_transfer``)
from the cube's own samples, with the session's colour and opacity transfer
functions, so it looks like the GPU frame it is laid over. The marcher has no
texture limit and needs no GPU, so the tier works where level 0 never fits a
texture and on a backend without a GPU.

The frame is an ordinary stereo frame (same wire message, same depth) whose
eyes are the inset rectangles: ``eyes`` and ``color`` are the rectangles' size,
``tier`` is 2, and ``inset`` says where each rectangle lies in the eye buffer
the pose describes (``x``, ``y``, ``w``, ``h`` in its pixels, rows from the
top) so the page can rebuild the rectangle's projection (:func:`sub_projection`)
and warp it as it warps tier 1. It always travels as a JPEG: it is a still,
sent once, in an image size that is not the video's.

Where the samples come from:

* In core: the session's array, the volume as drawn (log10 and the line mask
  baked in), never copied.
* Out of core: the part of the pyramid's level 0 the inset can see, the
  box of the two rectangles' frusta within the cube and the crop
  (:func:`view_box`), read with one ghost sample as the blocks are, through the
  same log and mask as they are (``BlockVolumes.drawn_values``). The finest
  level whose box fits ``VISIVO_VR_RAYTRACE_BYTES`` (default 4 GiB) is read:
  level 0 when it fits, a coarser one and a header that says so when not. The
  region is kept while the next inset asks for the same one (head jitter
  changes the frusta, not the box, which is rounded outwards), and let go with
  the stereo mode (``xr_stop``) or the session.

A new pose or a command that changes the look reaches the render process while
the marcher runs, and drops the inset between two bands of rows: the render
process polls its pipe (``abort_probe``), so the GPU frames of the new pose are
not kept waiting for more than a band.

The looks drawn (issue #939), each as the GPU frame it lies over draws it:
emission-absorption; the mapper's maximum and minimum intensity blends (no
depth, as the mapper writes none); the page's clipping plane (the rays start
and end at it, and the section is composited in front, in composite blending,
with the section's depth); the isosurface actor (the first crossing of the
iso value, headlight diffuse shading, the surface's depth; the actor is not
cropped or clipped, so neither is the inset), and only where it refines: tier 1's
surface is made from the session's whole-cube image (the cube itself in core,
the pyramid's coarse proxy out of core), so an inset at that sampling would only
trade the mesh's smooth normals for noisier ones (28 to 37 dB against 41 to 45
on a noisy synthetic cube) and is refused as ``"the isosurface is at full
resolution"``. Not drawn (``inset_unavailable``
in the header of the ordinary frame that answers instead): no volume on show,
no transfer function yet, no region that fits the budget.
"""
from __future__ import annotations

import itertools
import logging
import math
import os
import time
from dataclasses import dataclass, replace
from typing import Any

import numpy as np

from ._clip_plane import section_points
from ._common import ISO_SURFACE_COLOR
from ._stereo import XRFrame, eye_distance, eyes_jpeg, eyes_webp, nearest_per_block, pack_depth, stereo_eye

logger = logging.getLogger("visivo.render")

#: The angle (degrees) around the view axis the inset covers, by default and
#: at most / at least. 36 degrees is about a quarter of a Quest 3 eye's width.
DEFAULT_INSET_DEG, MIN_INSET_DEG, MAX_INSET_DEG = 36.0, 5.0, 90.0
#: The feather of the inset's edge, as a share of its shorter side: the page
#: blends the rectangle into the frame beneath over this width.
INSET_FEATHER = 0.15
#: Why an isosurface inset is not drawn when tier 1's surface is already at the
#: finest sampling (short: the page's HUD shows 60 characters).
ISO_FULL_RESOLUTION = "the isosurface is at full resolution"
#: The smallest inset side, in pixels.
MIN_INSET_PX = 16
#: CPU memory for the region the marcher reads, bytes: ``VISIVO_VR_RAYTRACE_BYTES``.
DEFAULT_RAYTRACE_BYTES = 4 * 1024 ** 3
#: The region's box is rounded outwards to this many level-0 voxels, so the
#: head's jitter does not make a new region of each pose.
REGION_QUANTUM = 16


@dataclass(frozen=True)
class InsetLook:
    """What the marcher draws: its ``mode`` (``volume_raytrace.MODES``), the
    iso value and its colour (iso), the page's clipping plane (``clip``, any
    mode but iso) and the inputs of its section (``section``: the colour and
    opacity points and the crop, composite blending with the page's own
    transfer functions)."""
    mode: str
    iso: float | None = None
    iso_rgb: tuple = (1.0, 1.0, 1.0)
    clip: Any = None
    section: Any = None


class InsetUnavailable(RuntimeError):
    """The session cannot draw an inset for this pose; the message is the
    reason the page is told."""


class InsetDropped(Exception):
    """The inset was given up for a newer request while its region was read
    (the frame is then None, as when the marcher is stopped between bands)."""


#: The share of the memory the process may still allocate that a region may take.
MEMORY_SHARE = 0.6


def raytrace_budget(kept_bytes: int = 0) -> int:
    """The bytes a region may take now: ``VISIVO_VR_RAYTRACE_BYTES``, and no
    more than :data:`MEMORY_SHARE` of what the process may still allocate
    (``node_status.available_memory_bytes``; the region kept from before is
    let go first, so it counts as free). A host that cannot say, or a cluster
    node already full, is not asked for more than it has."""
    budget = raytrace_bytes()
    from ..node_status import available_memory_bytes  # noqa: PLC0415
    room = available_memory_bytes()
    if room is not None:          # 0 is a full node, not an unknown one
        budget = min(budget, max(1, int(MEMORY_SHARE * (room + kept_bytes))))
    return budget


def raytrace_bytes() -> int:
    """``VISIVO_VR_RAYTRACE_BYTES``, by default 4 GiB (a bad value: the default)."""
    try:
        return max(1, int(float(os.environ.get("VISIVO_VR_RAYTRACE_BYTES", DEFAULT_RAYTRACE_BYTES))))
    except ValueError:
        return DEFAULT_RAYTRACE_BYTES


def parse_inset(value: Any) -> float | None:
    """The pose's ``inset`` as an angle in degrees, checked: None for no inset
    (absent, ``false``), ``true`` for the default angle, or ``{"angle_deg": n}``."""
    if value is None or value is False:
        return None
    if value is True:
        return DEFAULT_INSET_DEG
    if not isinstance(value, dict):
        raise ValueError("inset must be an object ({\"angle_deg\": n}) or false.")
    angle = value.get("angle_deg", DEFAULT_INSET_DEG)
    if isinstance(angle, bool) or not isinstance(angle, (int, float)) or not math.isfinite(angle) \
            or not MIN_INSET_DEG <= angle <= MAX_INSET_DEG:
        raise ValueError(f"inset.angle_deg must be a number in {MIN_INSET_DEG:g}..{MAX_INSET_DEG:g}.")
    return float(angle)


#: The encodings an inset may be asked in (``inset.format``): JPEG, the default
#: and what every page decodes; WebP, which a page asks for when its browser
#: decodes it (issue #938).
INSET_FORMATS = ("jpeg", "webp", "webp-lossless")


def parse_inset_format(value: Any) -> str:
    """``inset.format`` of the pose (``"jpeg"`` when absent), checked."""
    fmt = value.get("format", "jpeg") if isinstance(value, dict) else "jpeg"
    if fmt not in INSET_FORMATS:
        raise ValueError(f"inset.format must be one of {', '.join(INSET_FORMATS)}.")
    return fmt


# ── The rectangle of each eye ─────────────────────────────────────────────────


def inset_rects(eyes, width: int, height: int, angle_deg: float) -> list[tuple[int, int, int, int]]:
    """Per eye the rectangle ``(x, y, w, h)`` of its ``width`` x ``height``
    buffer (rows from the top) around the direction both eyes look along (the
    mean of their axes): ``angle_deg`` across, in the projection's own
    perspective (``P00 tan(a / 2)`` of the half width in clip units), the same
    size for both eyes and inside the buffer. The eyes' axes differ a little
    (a headset's eyes are canted), so the rectangles' positions do."""
    axes = []
    for e in eyes:
        inv = np.linalg.inv(e.view)
        a = -inv[:3, 2]
        axes.append(a / np.linalg.norm(a))
    axis = np.mean(axes, axis=0)
    axis /= np.linalg.norm(axis)
    k = math.tan(math.radians(angle_deg) / 2.0)
    centres, sizes = [], []
    for e in eyes:
        p = e.projection
        d = e.view[:3, :3] @ axis                      # the axis in this eye's space
        if not d[2] < -1e-6:                           # behind the eye: its middle
            cx = cy = 0.0
        else:
            cx = (p[0, 0] * d[0] + p[0, 2] * d[2]) / -d[2]
            cy = (p[1, 1] * d[1] + p[1, 2] * d[2]) / -d[2]
        centres.append(((cx + 1.0) * width / 2.0, (1.0 - cy) * height / 2.0))
        sizes.append((p[0, 0] * k * width, abs(p[1, 1]) * k * height))
    w = int(min(width, max(MIN_INSET_PX, round(min(s[0] for s in sizes)))))
    h = int(min(height, max(MIN_INSET_PX, round(min(s[1] for s in sizes)))))
    out = []
    for cx, cy in centres:
        x = int(min(max(round(cx - w / 2.0), 0), width - w))
        y = int(min(max(round(cy - h / 2.0), 0), height - h))
        out.append((x, y, w, h))
    return out


def sub_projection(projection: np.ndarray, rect, width: int, height: int) -> np.ndarray:
    """``projection`` (the eye buffer's, ``width`` x ``height``) narrowed to
    ``rect`` ``(x, y, w, h)`` (pixels, rows from the top): the projection of an
    image that is just that rectangle. Its clip x and y are the rectangle's
    own: ``x' = (x - cx w) / hx`` with ``cx`` and ``hx`` the rectangle's
    centre and half width in clip units, likewise y. The same rule as
    ``refine.js``'s ``insetProjection``."""
    x, y, w, h = rect
    x0, x1 = 2.0 * x / width - 1.0, 2.0 * (x + w) / width - 1.0
    y0, y1 = 1.0 - 2.0 * (y + h) / height, 1.0 - 2.0 * y / height
    cx, hx, cy, hy = (x0 + x1) / 2.0, (x1 - x0) / 2.0, (y0 + y1) / 2.0, (y1 - y0) / 2.0
    out = np.array(projection, dtype=np.float64)
    out[0] = (projection[0] - cx * projection[3]) / hx
    out[1] = (projection[1] - cy * projection[3]) / hy
    return out


# ── The rays of an inset, in voxel coordinates ────────────────────────────────


@dataclass(frozen=True)
class InsetEye:
    """One eye's inset: its rectangle, its projection and its rays, and the
    voxel-to-eye matrix (the eye's ``stereo_eye`` view and stretch)."""
    rect: tuple[int, int, int, int]
    projection: np.ndarray
    to_eye: np.ndarray
    fan: Any                       # volume_raytrace.RayFan
    scale: float                   # metres per voxel


def inset_eye(geometry: dict, rect, width: int, height: int) -> InsetEye:
    """The inset ``rect`` of the eye whose geometry is :func:`stereo_eye`'s,
    as rays from the eye through each pixel of a ``rect`` image. The rays are
    in the cube's voxel coordinates, with the depth along the eye's axis 1
    (``volume_raytrace.RayFan``): voxel v is at ``view @ stretch @ v`` in the
    eye's space, so the eye is at the inverse's origin and a direction in the
    eye's space is mapped by its 3 x 3 part. Depth in voxels times
    ``scale`` is metres along the eye's -z, the definition of the frame's
    depth image."""
    from ..volume_raytrace import RayFan  # noqa: PLC0415

    x, y, w, h = rect
    proj = sub_projection(geometry["depth_projection"], rect, width, height)
    to_eye = geometry["view"] @ geometry["stretch"]
    inv = np.linalg.inv(to_eye)
    a, c, b, e = proj[0, 0], proj[0, 2], proj[1, 1], proj[1, 2]
    rot = inv[:3, :3]
    # Clip x = 2 u / w - 1 and y = 1 - 2 v / h, so the point at depth 1 is
    # x_eye = (clip x + P02) / P00 and y_eye = (clip y + P12) / P11.
    fan = RayFan(eye=inv[:3, 3].copy(), d00=rot @ np.array([(c - 1.0) / a, (1.0 + e) / b, -1.0]),
                 ddx=rot @ np.array([2.0 / (w * a), 0.0, 0.0]),
                 ddy=rot @ np.array([0.0, -2.0 / (h * b), 0.0]),
                 t_near=float(geometry["clipping"][0]), t_far=float(geometry["clipping"][1]),
                 width=int(w), height=int(h))
    return InsetEye(tuple(int(v) for v in rect), proj, to_eye, fan, float(geometry["scale"]))


def _frustum_planes(fan: RayFan) -> list[tuple[np.ndarray, float]]:
    """The six planes ``n . x >= c`` (``n`` unit) of the cut of ``fan``'s
    rays: the four sides through the eye along the picture's edges, and the
    near and far planes, constant ``t`` (the ray parameter is the depth along
    the eye's axis, so ``n . d = 1`` for the plane's normal ``n`` and every
    ray ``d``)."""
    w, h = float(fan.width), float(fan.height)
    centre = fan.d00 + 0.5 * w * fan.ddx + 0.5 * h * fan.ddy
    sides = [np.cross(fan.d00, fan.ddy), np.cross(fan.d00 + w * fan.ddx, fan.ddy),
             np.cross(fan.d00, fan.ddx), np.cross(fan.d00 + h * fan.ddy, fan.ddx)]
    planes = []
    for n in sides:
        n = n if n @ centre > 0 else -n
        n = n / np.linalg.norm(n)
        planes.append((n, float(n @ fan.eye)))
    axis = np.cross(fan.ddx, fan.ddy)
    axis = axis / (axis @ fan.d00)                      # n . d00 = 1 (ddx, ddy are across it)
    unit = axis / np.linalg.norm(axis)
    scale = float(np.linalg.norm(axis))                 # unit . (x - eye) = t / scale
    near, far = float(fan.t_near), float(fan.t_far)
    planes.append((unit, float(unit @ fan.eye) + near / scale))
    planes.append((-unit, -(float(unit @ fan.eye) + far / scale)))
    return planes


def _polytope_vertices(planes: list[tuple[np.ndarray, float]]) -> list[np.ndarray]:
    """The vertices of the convex set ``n . x >= c`` for every plane: each
    triple of planes' common point that satisfies all of them (to a
    tolerance)."""
    n = np.array([p[0] for p in planes])
    c = np.array([p[1] for p in planes])
    out = []
    for i, j, k in itertools.combinations(range(len(planes)), 3):
        m = n[[i, j, k]]
        if abs(np.linalg.det(m)) < 1e-9:
            continue
        x = np.linalg.solve(m, c[[i, j, k]])
        if np.all(n @ x - c >= -1e-6 * max(1.0, float(np.abs(x).max()))):
            out.append(x)
    return out


def view_box(insets: list[InsetEye], lo, hi) -> tuple[np.ndarray, np.ndarray] | None:
    """The smallest axis-aligned box that holds what the insets' frusta see of
    the box ``lo..hi`` (voxel faces), rounded outwards to
    :data:`REGION_QUANTUM` and kept inside ``lo..hi``; None when they see
    none of it. The frustum cut by the box is convex, so the box around its
    vertices is the box: the vertices are where three of the twelve planes
    (six of the frustum, six of the box) meet, inside all the others. This
    holds the slab that crosses the frustum with no corner of its own inside
    it, which the frustum's corner rays alone would miss."""
    lo, hi = np.asarray(lo, dtype=np.float64), np.asarray(hi, dtype=np.float64)
    box = [(np.eye(3)[k] * sign, sign * (lo[k] if sign > 0 else hi[k]))
           for k in range(3) for sign in (1.0, -1.0)]
    pts = []
    for ie in insets:
        pts += _polytope_vertices(_frustum_planes(ie.fan) + box)
    if not pts:
        return None
    pts = np.array(pts)
    a = np.floor((pts.min(axis=0) - 1.0) / REGION_QUANTUM) * REGION_QUANTUM
    b = np.ceil((pts.max(axis=0) + 1.0) / REGION_QUANTUM) * REGION_QUANTUM
    return np.maximum(a, lo), np.minimum(b, hi)


def clip_planes(clip) -> list[tuple[np.ndarray, float]]:
    """The page's clipping plane as the marcher's ``(normal, c)`` half spaces,
    each keeping ``normal . x >= c`` in the cube's voxel coordinates (a slab is
    two), the voxels ``_clip_plane.ClipPlane.keeps`` keeps."""
    if clip is None:
        return []
    n = np.asarray(clip.normal, dtype=np.float64)
    d = float(n @ np.asarray(clip.origin, dtype=np.float64))
    if clip.half is None:
        return [(n, d)]
    return [(n, d - clip.half), (-n, -d - clip.half)]


def to_rgba8(rgba: np.ndarray, background) -> np.ndarray:
    """The marcher's premultiplied colour over ``background`` (0..1 triple) as
    RGBA bytes, opaque: what the GPU path's ``over_background`` gives."""
    bg = np.asarray(background, dtype=np.float32)
    rgb = rgba[..., :3] + (1.0 - rgba[..., 3:4]) * bg
    out = np.empty(rgba.shape, dtype=np.uint8)
    out[..., :3] = np.clip(np.rint(rgb * 255.0), 0, 255)
    out[..., 3] = 255
    return out


# ── On the render thread ──────────────────────────────────────────────────────


class InsetMixin:
    """The inset of :class:`app.render_session.RenderSession`'s stereo frame."""

    #: Returns True when the render process has more requests waiting (set by
    #: its loop, ``_process._serve``); polled between the marcher's bands.
    abort_probe = None
    #: Whether the frame being rendered may be dropped for that (the push
    #: stream's; a request for a frame that is waited for may not).
    abortable = False

    def _drawn_sample(self):
        """``(array z, y, x, origin, spacing)`` of the volume as the mapper
        draws it in core, or None."""
        img = getattr(self, "_image_data", None)
        if img is None or img.GetPointData().GetScalars() is None:
            return None
        from vtk.util.numpy_support import vtk_to_numpy  # noqa: PLC0415
        nx, ny, nz = img.GetDimensions()
        return (vtk_to_numpy(img.GetPointData().GetScalars()).reshape(nz, ny, nx),
                img.GetOrigin(), img.GetSpacing()[0])

    def _surface_spacing(self) -> float:
        """The distance (level-0 voxels) between the samples tier 1's
        isosurface is made from: the session's whole-cube image, the cube
        itself in core (1) and the pyramid's proxy out of core."""
        ooc = getattr(self, "_ooc", None)
        grid = getattr(ooc, "proxy_grid", None) if ooc is not None else None
        if grid is not None:
            return float(grid[1])
        img = getattr(self, "_image_data", None)
        return float(img.GetSpacing()[0]) if img is not None else 1.0

    def _inset_look(self) -> InsetLook:
        """The look to draw, or ``InsetUnavailable`` with the reason."""
        if getattr(self, "_color_tf", None) is None or getattr(self, "_opacity_tf", None) is None:
            raise InsetUnavailable("no transfer function yet")
        iso = getattr(self, "_iso_actor", None)
        if iso is not None and iso.GetVisibility():
            # The surface at the threshold, in the colour tier 1 draws it in.
            view = getattr(self, "view", None)
            value = float(getattr(view, "threshold", None) or getattr(self, "_vmin", 0.0))
            return InsetLook("iso", value, getattr(view, "iso_color", ISO_SURFACE_COLOR))
        if self._volume is None or not self._volume.GetVisibility():
            raise InsetUnavailable("no volume is on show")
        blend = int(getattr(getattr(self, "view", None), "blend_mode", 0) or 0)
        clip = getattr(self, "_clip_plane", None)
        section = None
        if clip is not None and blend == 0:
            section = section_points(clip, getattr(getattr(self, "view", None), "explicit_tf", None),
                                     getattr(self, "_crop_voxel", None))
        return InsetLook({0: "composite", 1: "mip", 2: "minip"}.get(blend, "composite"),
                         clip=clip, section=section)

    def _try_inset_frame_on_thread(self, pose) -> tuple[XRFrame | None, str | None]:
        """``(frame, None)``: the inset (``frame`` None: it was dropped for a
        newer request); or ``(None, reason)``: it cannot be drawn and the
        ordinary frame answers with that reason. Any failure is that, never an
        exception: one from here would end the render process's request and
        close the headset's WebSocket, for a picture that is a luxury."""
        try:
            return self._render_inset_frame_on_thread(pose), None
        except InsetUnavailable as exc:
            return None, str(exc)
        except Exception as exc:   # noqa: BLE001 - a read error, memory, the compiler
            logger.exception("[render-session %s] inset failed", self.session_id)
            self._release_inset_on_thread()
            return None, f"the inset failed: {type(exc).__name__}"

    def _render_inset_frame_on_thread(self, pose) -> XRFrame | None:
        """The ray-traced inset of ``pose`` (tier 2), None when it was dropped
        for a newer request, ``InsetUnavailable`` when this session cannot
        draw one (the caller then answers with the ordinary frame)."""
        from .. import volume_raytrace as vr  # noqa: PLC0415

        look = self._inset_look()
        if look.mode == "iso" and self._surface_spacing() <= 1.0:
            raise InsetUnavailable(ISO_FULL_RESOLUTION)      # nothing to refine: before any read
        t_start = time.time()
        shape = (self._nx, self._ny, self._nz)
        W, H = pose.width, pose.height
        cameras = [stereo_eye(e.view, e.projection, pose.model, shape, pose.z_stretch, pose.aspect)
                   for e in pose.eyes]
        rects = inset_rects(pose.eyes, W, H, pose.inset)
        insets = [inset_eye(g, r, W, H) for g, r in zip(cameras, rects)]
        # The part of the cube the picture is limited to: the samples' range
        # (the mapper draws first sample to last), within the page's box.
        lo = np.zeros(3)
        hi = np.array(shape, dtype=np.float64) - 1.0
        crop = None if look.mode == "iso" else getattr(self, "_crop_voxel", None)
        if crop is not None:
            c = np.asarray(crop, dtype=np.float64)
            lo, hi = np.maximum(lo, c[0::2]), np.minimum(hi, c[1::2])
        want = view_box(insets, lo, hi) if np.all(hi > lo) else None
        info = {"renderer": "raytrace"}
        region = None
        if want is not None:
            try:
                region, sample = self._inset_samples(want, info)
            except InsetDropped:
                logger.info("[render-session %s] inset dropped for a newer request (region read)",
                            self.session_id)
                return None
            if look.mode == "iso" and sample[2] >= self._surface_spacing():
                self._release_inset_on_thread()
                raise InsetUnavailable(ISO_FULL_RESOLUTION)   # the budget gave no finer level
        t_region = time.time()
        w, h = rects[0][2], rects[0][3]
        eyes, dists, march_ms = [], [], []
        tables = vr.transfer_tables(self._color_tf, self._opacity_tf)
        planes = clip_planes(look.clip)
        for ie in insets:
            if want is None:
                rgba = np.zeros((h, w, 4), np.float32)
                first = np.full((h, w), np.inf, np.float32)
            else:
                array, origin, spacing = sample
                t0 = time.perf_counter()
                drawn = vr.render_transfer(
                    array, tables, ie.fan, grid_origin=origin, spacing=spacing,
                    box=(want[0][0], want[1][0], want[0][1], want[1][1], want[0][2], want[1][2]),
                    step=pose.sample_distance * spacing, abort=self._inset_abort, mode=look.mode,
                    clip_planes=planes, iso=look.iso, iso_rgb=look.iso_rgb,
                    normal_matrix=np.linalg.inv(ie.to_eye[:3, :3]).T)
                if drawn is None:
                    logger.info("[render-session %s] inset dropped for a newer request",
                                self.session_id)
                    return None
                rgba, first = drawn
                if look.section is not None:
                    self._composite_inset_section(rgba, first, ie, look, shape, sample, (w, h))
                march_ms.append(round(1000 * (time.perf_counter() - t0), 1))
            eyes.append(to_rgba8(rgba, pose.background))
            dists.append(np.where(np.isfinite(first), first * ie.scale, np.inf).astype(np.float32))
        t_render = time.time()
        depth_payload = depth_info = None
        no_depth = "not requested"
        if look.mode in ("mip", "minip"):
            # The mapper writes none in these blends: the frame below warps by
            # the pose, and so does the inset.
            no_depth = "no first-hit depth in " + ("MIP" if look.mode == "mip" else "MinIP")
        elif pose.depth_scale is not None:
            depth_payload, depth_info = pack_depth(
                [nearest_per_block(d, pose.depth_scale) for d in dists], pose.depth_scale,
                "raytrace-surface" if look.mode == "iso" else "raytrace-first-hit")
        t_depth = time.time()
        quality = pose.quality or self.view.jpeg_quality
        both = np.concatenate(eyes, axis=1)
        if pose.inset_format == "jpeg":
            jpeg, color = eyes_jpeg(both, quality), {"format": "jpeg"}
        else:
            lossless = pose.inset_format == "webp-lossless"
            jpeg = eyes_webp(both, quality, lossless)
            color = {"format": "webp", "lossless": lossless}
        t_encode = time.time()
        header = {
            "v": 1, "pose_id": pose.pose_id, "t_client": pose.t_client, "tier": 2,
            "eyes": [{"eye": "left", "x": 0, "y": 0, "width": w, "height": h},
                     {"eye": "right", "x": w, "y": 0, "width": w, "height": h}],
            "color": {**color, "width": 2 * w, "height": h},
            "depth": depth_info,
            "reprojection": "depth" if depth_info else "pose",
            "depth_unavailable": None if depth_info else no_depth,
            # Where each rectangle lies in the eye buffer the pose describes.
            "inset": {"of": {"width": W, "height": H}, "angle_deg": pose.inset,
                      "feather": INSET_FEATHER,
                      "eyes": [{"eye": e.eye, "x": r[0], "y": r[1], "w": r[2], "h": r[3]}
                               for e, r in zip(pose.eyes, rects)]},
            "volume": {**info, "march_ms": march_ms},
            "timing": {"received": pose.t_received, "render_start": t_start,
                       "render_end": t_render, "depth_end": t_depth, "encode_end": t_encode},
            "eye_ms": [{"eye": e.eye, "render": ms, "readback": 0.0}
                       for e, ms in zip(pose.eyes, march_ms or [0.0, 0.0])],
        }
        header["volume"]["region_ms"] = round(1000 * (t_region - t_start), 1)
        self.stats.frames_rendered += 1
        self.stats.last_render_ms = 1000.0 * (t_render - t_start)
        self.stats.last_jpeg_kb = len(jpeg) / 1024.0
        self.stats.bytes_sent += len(jpeg) + len(depth_payload or b"")
        return XRFrame(header, jpeg, depth_payload)

    def _composite_inset_section(self, rgba, first, ie, look, shape, sample, size) -> None:
        """The page's clipping section (``_clip_plane.section_layer``) in front
        of one eye's marched picture, in place, with its nearest depth, as the
        GPU frame composites it: colour over, opacity as the section's, depth
        the nearer of the two. Sample: the region the marcher read."""
        from ._clip_plane import section_layer  # noqa: PLC0415

        eye = {"projection": ie.projection @ np.diag([ie.scale, ie.scale, ie.scale, 1.0]),
               "view": ie.to_eye, "stretch": np.eye(4)}
        colour_points, opacity_points, crop = look.section
        layer = section_layer(look.clip, eye, size, shape, sample, colour_points, opacity_points, crop)
        if layer is None:
            return
        r, c, a = layer.rows, layer.cols, np.float32(layer.alpha)
        rgba[r, c, :3] = layer.rgb + (1.0 - a) * rgba[r, c, :3]
        rgba[r, c, 3] = a + (1.0 - a) * rgba[r, c, 3]
        metres = eye_distance(layer.depth, ie.projection)
        first[r, c] = np.minimum(first[r, c], metres / ie.scale)

    def _inset_abort(self) -> bool:
        probe = self.abort_probe
        return bool(self.abortable and probe is not None and probe())

    def _inset_samples(self, want, info: dict):
        """``(region or None, (array, origin, spacing))`` for the box ``want``
        and the header's ``volume`` fields: in core the session's array, out
        of core the pyramid's finest region that fits the CPU budget."""
        ooc = getattr(self, "_ooc", None)
        if ooc is None:
            sample = self._drawn_sample()
            if sample is None:
                raise InsetUnavailable("the volume is not loaded")
            array, origin, spacing = sample
            info.update(out_of_core=False, level=0, levels=1, cached=True,
                        region_voxels=[int(n) for n in array.shape[::-1]], bytes=int(array.nbytes))
            return None, (array, tuple(float(o) for o in origin), float(spacing))
        kept = getattr(ooc, "_rt_region", None)
        kept_bytes = 0 if kept is None else int(kept.array.nbytes)
        del kept                                    # the cube lets it go before it reads
        try:
            region = ooc.raytrace_region(tuple(v for k in range(3) for v in (want[0][k], want[1][k])),
                                         raytrace_budget(kept_bytes), abort=self._inset_abort)
        except ValueError as exc:
            raise InsetUnavailable(str(exc)) from exc
        if region is None:
            raise InsetDropped
        info.update(out_of_core=True, level=region.level, levels=len(ooc.layout.shapes),
                    cached=region.cached, region_voxels=[int(n) for n in region.array.shape[::-1]],
                    bytes=int(region.array.nbytes), read_ms=region.read_ms)
        return region, (region.array, region.origin, region.spacing)

    def _release_inset_on_thread(self) -> None:
        """Let go of the region kept for the next inset (stereo stopped, or
        the session closing)."""
        ooc = getattr(self, "_ooc", None)
        if ooc is not None:
            ooc.release_raytrace()


def inset_pose_served(pose):
    """The pose after its inset was answered: without it, so a command that
    redraws the scene (a look change) does not ray-trace the same pose again
    before the page's new one arrives."""
    return replace(pose, inset=None)
