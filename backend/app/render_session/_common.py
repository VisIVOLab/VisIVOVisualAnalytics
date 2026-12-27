"""Server-side rendering session — one VTK offscreen render window per
WebSocket client.

Threading model
---------------

EGL contexts are thread-bound: a render window created on thread T can
only be rendered from thread T. We give each ``RenderSession`` a
dedicated single-thread ``ThreadPoolExecutor`` so:

  * the EGL context, VTK pipeline objects and CUDA-backed volume buffer
    all stay on the same thread for their entire lifetime
  * the async WebSocket handler talks to the thread via
    ``loop.run_in_executor`` → a clean asyncio↔VTK bridge with no
    Python-level shared mutable state
  * one session's render does NOT block another's — N concurrent
    sessions = N threads, each with its own EGL context, sharing the
    same GPU(s)

Frame coalescing
----------------

A rapid burst of camera-update commands (e.g. mouse drag) arrives at
the WebSocket faster than a single render frame takes (~16-33 ms for
30-60 FPS). We do NOT render every command — :meth:`apply_command`
just mutates session state; :meth:`render_frame` reads the *latest*
state and renders once. The WebSocket handler decides when to call
``render_frame`` (e.g. on idle, throttled to 30/60 FPS) so the user
sees fluid motion without backpressure.
"""
from __future__ import annotations

import math

import asyncio
import io
import logging
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
from typing import Any

import numpy as np
from PIL import Image

logger = logging.getLogger("visivo.render")


# ── LUT registry — match the desktop's ColorMaps ─────────────────────────────
#
# The desktop ``ColorMaps`` registers ~30 named LUTs. The matplotlib
# equivalents below cover the perceptual ones the user is likely to
# pick from the picker (Inferno is the default). For LUT names the
# desktop has but matplotlib does not (Glow, Sar, Temperature, …) we
# fall back to a small set of hand-built control points so the volume
# at least stays recognisable instead of resetting to Inferno silently.
#
# All matplotlib mappings sample 256 evenly-spaced colours and feed
# them as ``AddRGBPoint`` control points to a vtkColorTransferFunction
# — this is what the client does internally via
# ``ColorMaps::SetColorTransferFunction(lut, ctf)``, so the resulting
# colours are pixel-identical between local and remote rendering.

# Names sent by the desktop client (the keys in ColorMaps.cpp) that
# match matplotlib's registry verbatim once lower-cased. Anything
# matching this lookup goes through matplotlib for byte-identical
# colours; anything outside the lookup but matching a built-in
# matplotlib colormap (Rainbow, Hot, Jet, Hsv, …) is also picked up
# because the lookup falls through to a case-insensitive matplotlib
# probe before giving up.
_DESKTOP_TO_MPL = {
    "Default":         "inferno",
    "Inferno":         "inferno",
    "Viridis":         "viridis",
    "Magma":           "magma",
    "Plasma":          "plasma",
    "Cividis":         "cividis",
    "Gray":            "gray",
    "Glow":            "hot",        # closest perceptual match
    "Temperature":     "RdYlBu_r",
    "Sar":             "afmhot",
    "VolRenGreen":     "Greens",
    "VolRenGlow":      "hot",
    "VolRenRGB":       "jet",
    # NB: Pure* and All* are intentionally NOT here — they have
    # hand-built ramps below because their desktop equivalents go
    # BLACK→colour (Pure*) or SOLID colour (All*), not the matplotlib
    # WHITE→colour curves.
}


# Hand-built ramps for desktop LUTs that don't map onto matplotlib's
# colour-named registry. Each ramp is described by a 2-control-point
# definition (r,g,b at vmin, r,g,b at vmax); the builder interpolates
# linearly. ``All*`` ramps repeat the same colour at both ends so the
# whole data range maps to one solid hue — same role as the desktop's
# ``ColorMaps::SetAllRed`` for single-colour overlay masks.
_HAND_BUILT_RAMPS = {
    # name           : ((r0,g0,b0), (r1,g1,b1))
    "PureRed":         ((0.0, 0.0, 0.0), (1.0, 0.0, 0.0)),
    "PureGreen":       ((0.0, 0.0, 0.0), (0.0, 1.0, 0.0)),
    "PureBlue":        ((0.0, 0.0, 0.0), (0.0, 0.0, 1.0)),
    "AllRed":          ((1.0, 0.0, 0.0), (1.0, 0.0, 0.0)),
    "AllGreen":        ((0.0, 1.0, 0.0), (0.0, 1.0, 0.0)),
    "AllBlue":         ((0.0, 0.0, 1.0), (0.0, 0.0, 1.0)),
    "AllCyan":         ((0.0, 1.0, 1.0), (0.0, 1.0, 1.0)),
    "AllMagenta":      ((1.0, 0.0, 1.0), (1.0, 0.0, 1.0)),
    "AllYellow":       ((1.0, 1.0, 0.0), (1.0, 1.0, 0.0)),
    "AllWhite":        ((1.0, 1.0, 1.0), (1.0, 1.0, 1.0)),
    "AllBlack":        ((0.0, 0.0, 0.0), (0.0, 0.0, 0.0)),
}


def set_camera(cam, command: dict[str, Any]) -> None:
    """Puts ``cam`` where ``command`` says (``set_camera``: position,
    focal_point, view_up, and optionally view_angle, parallel,
    parallel_scale): the desktop's ray-traced view hands back the camera it
    was turned to. Every value is checked before the camera changes; a
    malformed one is a ValueError (refused, the stream kept), never a
    TypeError."""
    try:
        vectors = [np.asarray(command.get(k), dtype=float).reshape(3)
                   for k in ("position", "focal_point", "view_up")]
        angle = command.get("view_angle")
        angle = None if angle is None else float(angle)
        scale = command.get("parallel_scale")
        scale = None if scale is None else float(scale)
    except (TypeError, ValueError) as exc:
        raise ValueError("set_camera needs three numbers for position, focal_point "
                         "and view_up, and numbers for view_angle and "
                         "parallel_scale.") from exc
    if not all(np.isfinite(v).all() for v in vectors):
        raise ValueError("set_camera needs a finite position, focal_point and view_up.")
    sight = vectors[1] - vectors[0]
    if not np.linalg.norm(sight) > 0 or not np.linalg.norm(np.cross(sight, vectors[2])) > 0:
        raise ValueError("set_camera: the position is the focal point, or the view up "
                         "lies along the line of sight.")
    cam.SetPosition(*vectors[0])
    cam.SetFocalPoint(*vectors[1])
    cam.SetViewUp(*vectors[2])
    cam.OrthogonalizeViewUp()
    if angle is not None and 0.0 < angle < 180.0:
        cam.SetViewAngle(angle)
    if "parallel" in command:
        cam.SetParallelProjection(bool(command["parallel"]))
    if scale is not None and scale > 0:
        cam.SetParallelScale(scale)


def zoom_camera(renderer, command: dict) -> None:
    """``zoom``: a wheel step of the client. With ``dolly`` the camera moves, as the
    desktop's own 3-D views do, so a step looks the same in both (issue #1066); an older
    client sends none and has its view angle narrowed."""
    factor = max(0.05, min(20.0, float(command.get("factor", 1.0))))
    cam = renderer.GetActiveCamera()
    if not command.get("dolly"):
        cam.Zoom(factor)
    elif cam.GetParallelProjection():
        cam.SetParallelScale(cam.GetParallelScale() / factor)
    else:
        cam.Dolly(factor)
        renderer.ResetCameraClippingRange()


def camera_preset(renderer, command: dict[str, Any]) -> None:
    """Turns ``renderer``'s camera to one of the desktop's Camera presets
    (``camera_preset``: ``azimuth``, ``elevation`` in degrees, default 0):
    the cube seen from the front (looking down -z, y up) and fitted, then
    turned by the azimuth about y and the elevation about the screen's
    horizontal, as ``vtkWindowCube::setCameraAzimuth`` and
    ``setCameraElevation`` do locally. The view up turns with the elevation,
    so the top view (90) has one: vtkCamera.Elevation keeps the old view up,
    which at 90 lies along the line of sight. A value that is not a finite
    number is a ValueError, the camera unchanged."""
    try:
        az = float(command.get("azimuth", 0.0))
        el = float(command.get("elevation", 0.0))
    except (TypeError, ValueError) as exc:
        raise ValueError("camera_preset needs numbers for azimuth and elevation.") from exc
    if not (math.isfinite(az) and math.isfinite(el)):
        raise ValueError("camera_preset needs finite azimuth and elevation.")
    a, e = math.radians(az), math.radians(el)
    # Front (+z towards the viewer) turned by the azimuth about y, then by the
    # elevation towards the view up: the direction to the camera and the view
    # up, both unit and perpendicular.
    back = np.array([math.sin(a), 0.0, math.cos(a)])
    up = np.array([0.0, 1.0, 0.0])
    direction = math.cos(e) * back + math.sin(e) * up
    view_up = math.cos(e) * up - math.sin(e) * back
    cam = renderer.GetActiveCamera()
    focal = np.asarray(cam.GetFocalPoint(), dtype=float)
    cam.SetFocalPoint(*focal)
    cam.SetPosition(*(focal + direction))
    cam.SetViewUp(*view_up)
    # Fits the scene along that direction (centre, distance, clipping range).
    renderer.ResetCamera()


def resolve_lut_name(name: str) -> str | None:
    """The matplotlib colormap a desktop LUT ``name`` resolves to, or ``None``
    when ``name`` has no colormap (a hand-built ramp, or an unknown name that
    ``_build_color_tf`` draws as Inferno). The desktop's ray-trace Map list is
    checked against this, so a name offered there never falls back silently."""
    if name in _HAND_BUILT_RAMPS:
        return None
    mpl_key = _DESKTOP_TO_MPL.get(name)
    if mpl_key is not None:
        return mpl_key
    try:
        from matplotlib import colormaps as mpl_colormaps
    except ImportError:
        return None
    return {k.lower(): k for k in mpl_colormaps}.get(name.lower())


def _build_color_tf(name: str, vmin: float, vmax: float):
    """Build a vtkColorTransferFunction named ``name`` over ``[vmin, vmax]``.

    Lookup order:

    1. Exact-name match against the hand-built ramps (Pure*, All*).
    2. Exact-name match against the desktop ↔ matplotlib table.
    3. Direct matplotlib colormap lookup (lower-cased) — picks up any
       built-in mpl name the user might have configured (Rainbow, Jet,
       Hot, etc.).
    4. Fall back to Inferno + WARN log so the operator sees which name
       went unmatched.

    256 evenly-spaced control points; identical sampling to the
    desktop's ``ColorMaps::SetColorTransferFunction``.
    """
    import vtk
    ctf = vtk.vtkColorTransferFunction()

    # Hand-built ramps short-circuit the matplotlib path entirely.
    hand = _HAND_BUILT_RAMPS.get(name)
    if hand is not None:
        (r0, g0, b0), (r1, g1, b1) = hand
        n = 256
        for i in range(n):
            t = i / (n - 1)
            r = r0 + t * (r1 - r0)
            g = g0 + t * (g1 - g0)
            b = b0 + t * (b1 - b0)
            v = vmin + t * (vmax - vmin)
            ctf.AddRGBPoint(v, r, g, b)
        logger.info("[render-session] LUT %r → hand-built ramp", name)
        return ctf

    try:
        import matplotlib  # noqa: F401
        from matplotlib import colormaps as mpl_colormaps
    except ImportError:
        matplotlib = None  # type: ignore[assignment]

    if matplotlib is None:
        # No matplotlib available — flat fallback so the volume is at
        # least visible. Real fix: install matplotlib in the SIF.
        logger.warning(
            "[render-session] matplotlib unavailable, LUT %r becomes a "
            "grey ramp", name,
        )
        ctf.AddRGBPoint(vmin, 0.0, 0.0, 0.0)
        ctf.AddRGBPoint(vmax, 1.0, 1.0, 1.0)
        return ctf

    mpl_key = resolve_lut_name(name)
    if mpl_key is None:
        logger.warning(
            "[render-session] unknown LUT %r, falling back to Inferno", name,
        )
        mpl_key = "inferno"
    logger.info("[render-session] LUT %r → matplotlib %r", name, mpl_key)

    cmap = mpl_colormaps.get_cmap(mpl_key)
    n = 256
    for i in range(n):
        t = i / (n - 1)
        r, g, b, _ = cmap(t)
        v = vmin + t * (vmax - vmin)
        ctf.AddRGBPoint(v, r, g, b)
    return ctf


def _opacity_floor(vmin: float, vmax: float, threshold: float) -> float | None:
    """The value at and below which ``_build_opacity_tf`` is fully transparent
    (None when the range is empty and everything has some opacity). Composite's
    ramp: MIP and MinIP draw one level or region and choose no blocks by it
    (``_ooc_opacity_floor`` returns None there), and a minimum-intensity ramp is
    transparent above the threshold, not below it."""
    span = vmax - vmin
    if span <= 0.0:
        return None
    if threshold > vmax:
        return vmax   # nothing reaches the threshold: all transparent
    threshold = max(vmin, threshold)
    return max(vmin, threshold - 0.01 * span)


#: At most this many points per transfer function from a client.
_MAX_TF_POINTS = 4096


def _parse_tf_points(points, width: int) -> list[tuple[float, ...]]:
    """Points ``[x, …]`` of ``width`` numbers each, finite, at most
    ``_MAX_TF_POINTS``, sorted by x; ValueError otherwise."""
    if not isinstance(points, list) or not points or len(points) > _MAX_TF_POINTS:
        raise ValueError(f"between 1 and {_MAX_TF_POINTS} points expected")
    out = []
    for p in points:
        if not isinstance(p, (list, tuple)) or len(p) != width:
            raise ValueError(f"each point has {width} numbers")
        values = tuple(float(v) for v in p)
        if not all(math.isfinite(v) for v in values):
            raise ValueError("a point is not finite")
        out.append(values)
    return sorted(out)


def log_floor(values) -> float:
    """The code a log-scaled session gives a value with no logarithm (at or
    below zero, NaN): one decade below the smallest positive value, so it is
    below every threshold and the scalar range VTK samples its lookup tables
    over stays a few decades wide (issue #328). 0 when nothing is positive."""
    import numpy as np  # noqa: PLC0415
    v = np.asarray(values)
    with np.errstate(invalid="ignore"):
        m = np.min(v, initial=np.inf, where=np.isfinite(v) & (v > 0))   # no cube-sized copy
    return float(np.log10(m)) - 1.0 if np.isfinite(m) else 0.0


def to_log10(values, floor: float, out=None):
    """log10 of ``values`` as a new float32 array, ``floor`` where there is
    none: a log-scaled cube drawn in log10, so the transfer functions'
    points, evenly spread in log10, are evenly spread in what VTK samples.
    Drawn in values, a range over seven decades needs a lookup texture of
    millions of texels; VTK falls back to 16384 and the faint decades share
    one texel (measured: a third of a density's halo lost)."""
    import numpy as np  # noqa: PLC0415
    v = np.asarray(values, dtype=np.float32)
    if out is None:
        out = np.full(v.shape, np.float32(floor), dtype=np.float32)
    else:
        out[...] = np.float32(floor)        # made again in place (the mask's re-bake)
    with np.errstate(divide="ignore", invalid="ignore"):
        np.log10(v, out=out, where=np.isfinite(v) & (v > 0))
    return out


def _build_explicit_tfs(color_points, opacity_points):
    """vtkColorTransferFunction and vtkPiecewiseFunction from client points."""
    import vtk
    ctf = vtk.vtkColorTransferFunction()
    for x, r, g, b in color_points:
        ctf.AddRGBPoint(x, r, g, b)
    otf = vtk.vtkPiecewiseFunction()
    for x, a in opacity_points:
        otf.AddPoint(x, a)
    return ctf, otf


def _explicit_opacity_floor(opacity_points) -> float | None:
    """The value below which the client's opacity is zero: blocks wholly
    below it are left out out of core, as below the ramp's knee. None when
    the opacity is not zero at its first point."""
    floor = None
    for x, a in opacity_points:
        if a > 0.0:
            break
        floor = x
    return floor


def _explicit_opacity_top(opacity_points) -> float | None:
    """The value at which the client's opacity first reaches its largest: where
    the ramp saturates (None when it never rises)."""
    peak = max((a for _, a in opacity_points), default=0.0)
    if peak <= 0.0:
        return None
    return next(x for x, a in opacity_points if a >= peak)


#: The opacity the ramp gives a voxel at the threshold.
THRESHOLD_OPACITY = 0.25

#: Through the default line mask (issue #769) the voxels at and above the
#: threshold are signal, the noise is already gone, and the ramp starts from
#: this opacity instead of ``THRESHOLD_OPACITY``: a faint masked voxel (the
#: bulk of a line sits at a few sigma, in the first fifth of the colour range)
#: is then drawn clearly, where the plain ramp's 0.25 left it dim next to the
#: bright core. 0.4 is the plain ramp's first two steps (0.25, then 0.6 at
#: 5 % of the span) taken at their middle: a feature three voxels deep reaches
#: 78 % opacity, as against 58 %. It must stay under the next knee (0.6).
#: The desktop's ``kMaskedOpacityFloor`` (DefaultMask.h) is the same number;
#: a test on each side holds them together.
MASKED_OPACITY_FLOOR = 0.4

#: Through the mask the floor's point is kept at least this fraction of the
#: span above ``vmin``, where the excluded voxels sit (Composite and MIP):
#: a threshold at the data's minimum must not give them the floor's opacity.
#: Only a threshold at (or under) the minimum is moved, to this far above it.
MASKED_FILL_GUARD = 1e-6


#: The blend mode that projects the minimum along the ray (0 Composite, 1 MIP).
MIN_INTENSITY_BLEND = 2


def _build_min_intensity_opacity_tf(vmin: float, vmax: float, threshold: float):
    """The opacity of a minimum-intensity projection (issue #1002): the mirror of
    the other modes' ramp. A MinIP ray carries the smallest value along it, so the
    threshold keeps what lies *below* it: opaque at ``vmin``, down to transparent at
    the threshold, transparent above. The desktop's
    ``visivo::volramp::minIntensityKnots`` (VolumeOpacityRamp.h) draws the same
    shape on the linear scale::

        vmin                   → 1.0
        threshold - 20 % span  → 0.9
        threshold - 5 % span   → 0.6
        threshold - 1 % span   → 0.25
        threshold              → 0.0
        vmax                   → 0.0

    A threshold at or under ``vmin`` keeps nothing; one at or above ``vmax`` keeps
    everything (a flat ramp: the top of the slider shows the whole cube)."""
    import vtk
    span = vmax - vmin
    tf = vtk.vtkPiecewiseFunction()
    if span <= 0.0:
        # No range to draw on: the gentle flat ramp the desktop falls back to.
        tf.AddPoint(vmin, 0.0)
        tf.AddPoint(vmax, 0.4)
        return tf
    if threshold is None or not threshold > vmin:
        tf.AddPoint(vmin, 0.0)
        tf.AddPoint(vmax, 0.0)
        return tf
    if threshold >= vmax:
        # The top of the slider keeps the whole cube, its last fraction included.
        tf.AddPoint(vmin, 1.0)
        tf.AddPoint(vmax, 1.0)
        return tf
    tf.AddPoint(vmin, 1.0)
    for back, opacity in ((0.20, 0.90), (0.05, 0.60), (0.01, 0.25)):
        x = threshold - back * span
        if x > vmin:
            tf.AddPoint(x, opacity)
    tf.AddPoint(threshold, 0.0)
    tf.AddPoint(vmax, 0.0)
    return tf


def _build_opacity_tf(vmin: float, vmax: float, threshold: float, masked: bool = False,
                      blend_mode: int = 0):
    """Build a vtkPiecewiseFunction matching ``vtkWindowCube::applyThresholdToPipeline``.

    The desktop curve is a 6-point ramp anchored at the threshold:
    ::

        vmin                   → 0.0
        threshold - 1 % span   → 0.0   ← sharp knee
        threshold              → 0.25
        threshold + 5 % span   → 0.6
        threshold + 20 % span  → 0.9
        vmax                   → 1.0

    Reproducing it byte-for-byte means the SSR and local volumes show
    the same opacity vs intensity. A ``threshold`` below ``vmin`` is taken as
    ``vmin``; above ``vmax`` everything is transparent, as on the desktop.

    ``masked`` is the volume drawn through the default line mask: the opacity
    at the threshold is ``MASKED_OPACITY_FLOOR`` (see there) in every blend
    mode. The voxels outside the mask hold ``vmin`` (or a value above the data
    in a minimum-intensity projection, where the caller closes the opacity),
    so they stay fully transparent.

    ``blend_mode`` 2 (minimum intensity) takes the mirrored ramp of
    ``_build_min_intensity_opacity_tf``: the voxels outside the mask are above
    the data there and closed by the caller (``_close_opacity_above_data``).
    """
    if blend_mode == MIN_INTENSITY_BLEND:
        return _build_min_intensity_opacity_tf(vmin, vmax, threshold)
    if threshold is None:
        threshold = vmin       # none yet (a cube still streaming in): the range's start
    import vtk
    span = vmax - vmin
    tf = vtk.vtkPiecewiseFunction()
    if span <= 0.0:
        tf.AddPoint(vmin, 0.0)
        tf.AddPoint(vmax, 1.0)
        return tf
    if threshold > vmax:
        # Nothing in the data reaches it: nothing is drawn, as on the desktop
        # (a noise threshold can lie above a sampled maximum).
        tf.AddPoint(vmin, 0.0)
        tf.AddPoint(vmax, 0.0)
        return tf
    at_threshold = THRESHOLD_OPACITY
    threshold = max(vmin, threshold)
    if masked:
        at_threshold = MASKED_OPACITY_FLOOR
        if threshold <= vmin:
            # At the minimum, where the excluded voxels sit: a point just above.
            threshold = min(vmin + MASKED_FILL_GUARD * span, vmax)
    knee = max(vmin, threshold - 0.01 * span)
    tf.AddPoint(vmin,                            0.00)
    tf.AddPoint(knee,                            0.00)
    tf.AddPoint(threshold,                       at_threshold)
    tf.AddPoint(min(threshold + 0.05 * span, vmax), 0.60)
    tf.AddPoint(min(threshold + 0.20 * span, vmax), 0.90)
    tf.AddPoint(vmax,                            1.00)
    return tf


# NB: the EGL capability probe (`server_side_rendering_available` +
# `_EGL_AVAILABLE`) lives in the package `__init__` so the documented
# re-probe hook stays at ``app.render_session._EGL_AVAILABLE``.


# ── Session state (plain dataclass, mutated by apply_command) ────────────────


#: The isosurface's colour until the client picks one: the desktop's
#: (``vtkWindowCube_Setup.cpp``).
ISO_SURFACE_COLOR = (1.0, 0.5, 1.0)


def parse_hex_color(text: Any) -> tuple[float, float, float] | None:
    """``"#rrggbb"`` as RGB in [0, 1]; None for anything else."""
    if not (isinstance(text, str) and len(text) == 7 and text[0] == "#"
            and all(c in "0123456789abcdefABCDEF" for c in text[1:])):
        return None
    return tuple(int(text[i:i + 2], 16) / 255.0 for i in (1, 3, 5))


@dataclass
class SessionViewState:
    """Mutable rendering parameters, modified by client commands.

    Kept as a plain dataclass so the render thread can read/write
    without a lock — at any moment the in-progress render reads a
    consistent-enough snapshot; the worst case is one frame using a
    "torn" state where one field is post-command and another pre. The
    next frame (issued by the client immediately after the command)
    catches up. Adding a lock would serialise the render loop with
    every command and cost more than it saves.

    Volume rendering parity with the desktop pipeline
    -------------------------------------------------
    The desktop ``vtkWindowCube`` builds its opacity TF with five
    explicit control points driven by the user's threshold slider:
    ::

        invisibleSentinel → 0.0
        cubeRange[0]      → 0.0
        threshold         → 0.12
        midpoint          → 0.45
        cubeRange[1]      → 0.85

    We mirror that here so the same ``threshold`` value yields the
    same volume look on the remote and local renderers.
    """
    zoom: float = 1.0
    pan_x: float = 0.0
    pan_y: float = 0.0

    # ── Render mode ───────────────────────────────────────────────
    # ``volume``     → ray-cast volume render (default)
    # ``isosurface`` → vtkFlyingEdges3D mesh at ``threshold`` isovalue
    cube_render_mode: str = "volume"
    # The isosurface is one colour, the desktop's *Surface color*
    # (``set_iso_color``), never the colour map at its level (issue #1109):
    # that is near black for the low levels of most maps.
    iso_color: tuple[float, float, float] = ISO_SURFACE_COLOR

    # ── Volume LUT / TF state ─────────────────────────────────────
    volume_lut_name: str = "Inferno"           # picker in 3D View Settings
    slice_lut_name:  str = "Inferno"           # picker in 2D View Settings
    # ``threshold`` is the user's lower-bound slider value; the
    # opacity TF is rebuilt around it. ``None`` until either the
    # backend computes a sensible default after FITS load OR the
    # client pushes the slider's current value.
    threshold: float | None = None
    # 0 = Composite, 1 = MIP, 2 = MinIP  — VTK ray-cast blend modes.
    blend_mode: int = 0
    # Transfer functions given point by point by the client
    # (``set_transfer_functions``): ``([(x, r, g, b), …], [(x, a), …])``, in
    # data values. They replace the LUT and threshold ramp above until a
    # ``set_lut`` or ``set_threshold``; a viewer whose scale is not the
    # cube's (log, sqrt, power) draws remotely what it draws locally.
    explicit_tf: tuple[list, list] | None = None
    # The explicit transfer functions' points are in log10 of the values, and
    # the volume is drawn in log10 (``set_transfer_functions`` with
    # ``scale: "log"``, issue #328); off again with ``set_lut`` or
    # ``set_threshold``, or with a linear ``set_transfer_functions``.
    log_scalars: bool = False
    vmin: float | None = None
    vmax: float | None = None
    # Backward-compat: still honoured by ``opacity`` command for older
    # clients that don't speak threshold yet. New clients send the
    # local threshold directly and ignore this knob.
    opacity_scale: float = 0.5

    # ── Scene chrome (matches the local cube view) ────────────────
    show_outline: bool = True       # cube bounding-box wireframe
    show_axes:    bool = True       # XYZ orientation marker
    # The volume / isosurface itself, independent of WHICH of the two
    # cube_render_mode selects. Clearing it leaves the outline, the cutting
    # plane and the overlays — the desktop's LAYERS > "3D rendering" row.
    show_rendering: bool = True
    # Matches the desktop cube renderer (``vtkWindowCube_Setup.cpp``,
    # ``ren->SetBackground(0.0, 0.0, 0.0157)``, #000004 from VisivoTheme.h):
    # scientific colour maps need a black ground, and the colour bar strip
    # beside the view is that colour, so Remote and Local look the same.
    background_rgb: tuple[float, float, float] = (0.0, 0.0, 0.0157)

    # ── Cutting plane (textured with the slice colors) ────────────
    cutting_plane_visible: bool = True
    cutting_plane_opacity: float = 0.5
    cutting_plane_slice_index: int = 0     # in [0, nz)

    # ── Interactive LOD ─────────────────────────────────────────────
    # When True (client sends ``set_interactive`` on mouse press), the
    # volume + cutting-plane + isosurface actors are hidden so only the
    # cheap bounding-box wireframe renders. Goes back to False on mouse
    # release. Lets us sustain 60 FPS during rotations without giving
    # up the full-quality still frame at rest.
    interactive: bool = False

    # ── Viewport / encoding ────────────────────────────────────────
    # 1920×1080 default keeps the first frames at near-Retina quality
    # even on desktop docks of ~1500 px wide — the client resize-on-Live
    # command catches up within a frame or two, but downscale-from-FHD
    # always looks better than upscale-from-XGA. NVENC encodes 1080p
    # in ~5 ms on a V100, well inside the 30-60 FPS budget.
    width: int = 1920
    height: int = 1080
    # HI cube renderings have lots of fine-grained noise + chrome
    # (slice texture, axes triad, bounding-box edges) that JPEG q=85
    # smears into mosquito artefacts — a side-by-side comparison
    # against the local QVTKOpenGLNativeWidget reads as "blurry". q=95
    # gets us almost-lossless at ~2× the byte cost; on a tunneled WS
    # this is still under 250 KB/frame at 1080p, plenty of headroom.
    jpeg_quality: int = 95


@dataclass
class SessionStats:
    """Per-session telemetry surfaced to the client + ops dashboards."""
    frames_rendered: int = 0
    bytes_sent: int = 0
    commands_received: int = 0
    last_render_ms: float = 0.0
    last_jpeg_kb: float = 0.0
    created_at: float = field(default_factory=time.time)
    last_command_at: float = field(default_factory=time.time)


# ── The session itself ───────────────────────────────────────────────────────
