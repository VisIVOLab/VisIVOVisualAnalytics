from __future__ import annotations

import asyncio
import io
import time
from concurrent.futures import ThreadPoolExecutor
from typing import Any

import numpy as np
from PIL import Image

from ._framing import reframe_camera, shape_of
from ._regions import parse_regions
from ._clip_plane import parse_clip_plane, set_mapper_planes, vtk_planes
from ._common import (
    SessionStats,
    SessionViewState,
    _build_color_tf,
    _build_opacity_tf,
    _explicit_opacity_floor,
    _explicit_opacity_top,
    _opacity_floor,
    _parse_tf_points,
    camera_preset,
    logger,
    parse_hex_color,
    set_camera,
    zoom_camera,
)


# JPEG quality of the frames sent during a drag (interactive LOD).
_LOD_JPEG_QUALITY = 60


def crop_planes(box: Any, shape_xyz: tuple[int, int, int]) -> tuple[float, ...] | None:
    """VTK cropping planes ``(x0, x1, y0, y1, z0, z1)`` in voxel coordinates
    (voxel i at i) for the VR page's clipping box: ``{"min": [3], "max": [3]}``,
    fractions 0..1 of the cube along x (NAXIS1), y (NAXIS2), z (spectral), the
    faces at the outer pixel edges. None (no cropping) for ``None`` or the
    whole cube; ValueError for anything else malformed."""
    if box is None:
        return None
    if not isinstance(box, dict):
        raise ValueError("box must be {\"min\": [x, y, z], \"max\": [x, y, z]} or null")
    lo, hi = box.get("min"), box.get("max")
    is_number = lambda v: isinstance(v, (int, float)) and not isinstance(v, bool)  # noqa: E731
    if not isinstance(lo, (list, tuple)) or not isinstance(hi, (list, tuple)) or \
            not all(is_number(v) for v in (*lo, *hi)):
        raise ValueError("box.min and box.max must be three numbers each")
    lo, hi = [float(v) for v in lo], [float(v) for v in hi]
    if len(lo) != 3 or len(hi) != 3 or not all(np.isfinite(lo + hi)):
        raise ValueError("box.min and box.max must be three finite numbers each")
    if not all(0.0 <= a < b <= 1.0 for a, b in zip(lo, hi)):
        raise ValueError("the box needs 0 <= min < max <= 1 on every axis")
    if all(a <= 0.0 for a in lo) and all(b >= 1.0 for b in hi):
        return None
    planes: list[float] = []
    for a, b, n in zip(lo, hi, shape_xyz):
        planes += [a * n - 0.5, b * n - 0.5]
    return tuple(planes)


class PipelineMixin:
    """Command-apply, chunk-poll, frame-render and close worker methods."""

    def _after_camera_fit_on_thread(self) -> None:
        """A ResetCamera has just fitted the whole render window: the box is then framed
        for that shape with no strip, and goes into the visible part of the pane."""
        size = self._render_window.GetSize() if self._render_window is not None else None
        if size and size[0] > 0 and size[1] > 0:
            self._framed_shape = shape_of(size[0], size[1])
        self._reframe_to_pane_on_thread()

    def _reframe_to_pane_on_thread(self) -> None:
        """Moves the camera from the shape it is framed for to the pane's own, keeping its
        direction and relative zoom (_framing.py). Nothing before the first fit or the
        first resize."""
        pane, framed = self._pane_shape, self._framed_shape
        if self._renderer is None or pane is None or framed is None:
            return
        if reframe_camera(self._renderer.GetActiveCamera(), framed, pane):
            self._renderer.ResetCameraClippingRange()
        self._framed_shape = pane
        self.mark_dirty()

    def _ooc_opacity_floor(self) -> float | None:
        """The value below which an out-of-core block draws nothing, so the
        view leaves it out: in Composite, where the opacity leaves zero; None
        in MIP and MinIP (they draw one level or region, see _ooc.py). The mono
        view and the headset's stereo frames choose their blocks by it."""
        if self.view.blend_mode != 0:
            return None
        if self.view.explicit_tf is not None:
            floor = _explicit_opacity_floor(self.view.explicit_tf[1])
            # The bricks' statistics are values: a floor in log10 back to one.
            if floor is not None and self.view.log_scalars:
                floor = float(10.0 ** floor)
            return floor
        return _opacity_floor(self._vmin, self._vmax, self._threshold_or_vmin())

    def _ooc_opacity_top(self) -> float | None:
        """Where the opacity ramp saturates (the colour range's top; an explicit
        transfer function's first point at its largest opacity): with the floor,
        what the headset's blocks weigh a node's content by
        (``brick_lod.Content``). None in MIP and MinIP."""
        if self.view.blend_mode != 0:
            return None
        if self.view.explicit_tf is not None:
            top = _explicit_opacity_top(self.view.explicit_tf[1])
            if top is not None and self.view.log_scalars:
                top = float(10.0 ** top)
            return top
        return float(self._vmax)

    def _apply_crop_on_thread(self, planes: tuple[float, ...] | None) -> None:
        """Crop the volume to ``planes``, the box's faces in voxel coordinates
        (None: the whole cube). Out of core, every block is cropped to the box
        within its own region (``_ooc.BlockVolumes.set_user_crop``)."""
        mapper = self._volume_mapper
        if getattr(self, "_ooc", None) is not None:
            if mapper is not None and hasattr(mapper, "set_user_crop"):
                mapper.set_user_crop(planes)
            return
        if mapper is None or not hasattr(mapper, "SetCropping"):
            return
        if planes is None:
            mapper.SetCropping(0)
        else:
            # The mapper reads a plane on the samples' extent and draws it on
            # the cells' (see _ooc._vtk_crop_planes): converted, the faces are
            # drawn where the box has them, as the out-of-core blocks are.
            from ._ooc import _vtk_crop_planes  # noqa: PLC0415
            mapper.SetCroppingRegionPlanes(*_vtk_crop_planes(
                planes, (0.0, 0.0, 0.0), 1.0, (self._nx, self._ny, self._nz)))
            mapper.SetCroppingRegionFlagsToSubVolume()
            mapper.SetCropping(1)

    def _apply_clip_plane_on_thread(self, scale=(1.0, 1.0, 1.0)) -> None:
        """Clip the volume with the VR page's plane (issue #369), given in voxel
        coordinates, in a world where voxel v is at ``scale * v`` (a stereo
        frame's prop matrix; the mono view's voxels are the world's). Out of
        core, every block, present and future (``_ooc.BlockVolumes``)."""
        planes = vtk_planes(getattr(self, "_clip_plane", None), scale)
        mapper = self._volume_mapper
        if mapper is None:
            return
        if hasattr(mapper, "set_clip_planes"):
            mapper.set_clip_planes(planes)
        else:
            set_mapper_planes(mapper, planes)

    def _apply_command_on_thread(self, command: dict[str, Any]) -> None:
        """Apply one client command to ``self.view``.

        Camera / interaction commands:

        ``{"type": "rotate", "d_azimuth": float, "d_elevation": float}``
        ``{"type": "zoom",   "factor":    float, "dolly"?: bool}``
        ``{"type": "pan",    "dx": float, "dy": float}``
        ``{"type": "reset"}``
        ``{"type": "set_camera", "position": [3], "focal_point": [3],
          "view_up": [3], "view_angle"?, "parallel"?, "parallel_scale"?}``
        ``{"type": "camera_preset", "azimuth": float, "elevation": float}``
        ``{"type": "camera_reset"}``
          — the desktop's Camera ▸ Front/Back/Left/Right/Top/Bottom

        Volume rendering commands — these mutate VTK state on the
        worker thread so the next ``render_frame`` reflects the new
        look immediately:

        ``{"type": "set_lut",            "name": str}``         — volume LUT
        ``{"type": "set_slice_lut",      "name": str}``         — cutting-plane LUT
        ``{"type": "set_threshold",      "value": float}``      — opacity ramp anchor
        ``{"type": "set_iso_color",      "color": "#rrggbb"}``  — the isosurface's colour
        ``{"type": "set_blend_mode",     "mode":  int}``        — 0/1/2
        ``{"type": "set_cutting_plane",  "visible": bool,
                                          "opacity": float,
                                          "slice_index": int}`` — partial; any subset
        ``{"type": "set_show_outline",   "visible": bool}``
        ``{"type": "set_show_axes",      "visible": bool}``
        ``{"type": "set_show_rendering",  "visible": bool}``    — volume/iso on/off
        ``{"type": "set_regions", "regions": [...]}``            — the desktop's
          regions on the cutting plane (_regions.py); replaces the previous ones
        ``{"type": "set_clip_plane", "plane": {...} | null}``    — the VR page's
          clipping plane (_clip_plane.py, issue #369)

        Viewport / encoding:

        ``{"type": "resize",       "width": int, "height": int,
                                    "bottom_inset": int}``      — the strip (px) at the
          bottom that the client's channel slider covers; the box is framed in the rest
          (_framing.py)
        ``{"type": "jpeg_quality", "quality": int}``           — 1..100

        Legacy (kept for backward compat with the spike client):

        ``{"type": "colormap", "name": str, ...}`` → alias of ``set_lut``
        ``{"type": "opacity",  "scale": float}``  → ignored (use set_threshold)

        Unknown commands are logged and ignored — the client may be
        newer than the server.
        """
        ctype = command.get("type", "")
        if ctype in ("xr_pose", "xr_stop") or ctype.startswith("xr_video"):
            # The headset's stereo mode (_stereo.py, issue #169).
            self._apply_xr_command_on_thread(command)
            return
        xr = getattr(self, "_xr_pose", None)
        if xr is not None and getattr(xr, "inset", None) is not None:
            # A command that changes the scene (the look, the crop) makes the
            # inset of the pose in waiting a picture of the old one: the page
            # asks again, as it does after any change of look (#896).
            from ._stereo_inset import inset_pose_served  # noqa: PLC0415
            self._xr_pose = inset_pose_served(xr)
        if ctype == "set_interactive" and getattr(self, "_xr_pose", None) is not None:
            # The drag level of detail is the mono view's: in stereo it would
            # save the eye's window size as the view's and give it back on
            # release. A stereo frame has its own fixed sampling.
            logger.info("[render-session %s] set_interactive ignored in stereo",
                        self.session_id)
            return

        # ── Camera / interaction ─────────────────────────────────────
        # All camera mutations go directly to vtkCamera so the next
        # render frame just snapshots. We deliberately do NOT keep
        # view.zoom in sync: it is dead state, only used when the window
        # is made.
        if ctype == "rotate":
            if self._renderer is not None:
                cam = self._renderer.GetActiveCamera()
                cam.Azimuth(float(command.get("d_azimuth", 0.0)))
                cam.Elevation(float(command.get("d_elevation", 0.0)))
                # OrthogonalizeViewUp prevents view-up drift that
                # accumulates after repeated Elevation calls — same
                # behaviour as vtkInteractorStyleTrackballCamera.
                cam.OrthogonalizeViewUp()
        elif ctype == "set_camera":
            # The desktop's ray-traced view hands back the camera it was
            # turned to (in the cube's voxel coordinates, as this view's).
            if self._renderer is not None:
                set_camera(self._renderer.GetActiveCamera(), command)
                self._renderer.ResetCameraClippingRange()
        elif ctype == "camera_preset":
            # The desktop's Camera menu (issue #390): its own camera is not
            # the one on show, so it names the view rather than sending it.
            if self._renderer is not None:
                try:
                    camera_preset(self._renderer, command)
                    self._after_camera_fit_on_thread()
                except ValueError as exc:
                    logger.warning("[render-session %s] camera_preset refused: %s",
                                   self.session_id, exc)
        elif ctype == "camera_reset":
            # The desktop's "r" (issue #1055): fitted again along the
            # direction on show, as vtkWindowCube does locally.
            if self._renderer is not None:
                self._renderer.ResetCamera()
                self._after_camera_fit_on_thread()
        elif ctype == "zoom":
            if self._renderer is not None:
                zoom_camera(self._renderer, command)
        elif ctype == "pan":
            # Pan via Dolly is not quite the right semantic but matches
            # what the spike has; pan in screen-aligned space requires
            # the focal-plane projection — TODO when needed.
            self.view.pan_x += float(command.get("dx", 0.0))
            self.view.pan_y += float(command.get("dy", 0.0))
        elif ctype == "reset":
            # A drag in progress ends first: the new view starts
            # non-interactive, so a later release would be ignored and leave
            # the coarse sampling and the halved window size in place.
            if self.view.interactive:
                self.view.interactive = False
                self._apply_interactive_mode_on_thread(False)
            keep_w, keep_h = self.view.width, self.view.height
            # The threshold is the default again: no longer the client's own
            # (the default mask's switch may replace it).
            self._threshold_from_client = False
            # Drawn in values again before the view forgets it was log (#328).
            self._set_log_scalars_on_thread(False)
            self.view = SessionViewState(width=keep_w, height=keep_h,
                                          vmin=self._vmin, vmax=self._vmax,
                                          # A look, not a view state: the actor keeps it.
                                          iso_color=self.view.iso_color,
                                          threshold=(self._default_threshold
                                                     if self._default_threshold is not None
                                                     else self._vmin + 0.03 * (self._vmax - self._vmin)),
                                          cutting_plane_slice_index=self._nz // 2)
            self._rebuild_volume_tfs_on_thread()
            self._rebuild_slice_lut_on_thread()
            self._apply_blend_mode_on_thread(self.view.blend_mode)
            self._apply_crop_on_thread(None)
            self._crop_voxel = None
            self._clip_plane = None
            self._apply_clip_plane_on_thread()
            if self._outline_actor is not None:
                self._outline_actor.SetVisibility(1 if self.view.show_outline else 0)
            if self._axes_actor is not None:
                self._axes_actor.SetVisibility(1 if self.view.show_axes else 0)
            if self._cutting_plane_actor is not None:
                self._cutting_plane_actor.SetVisibility(
                    1 if self.view.cutting_plane_visible else 0)
                self._cutting_plane_actor.GetProperty().SetOpacity(
                    self.view.cutting_plane_opacity)
            self._update_cutting_plane_slice_on_thread(
                self.view.cutting_plane_slice_index)
            # The plane may already have been on that channel, and the update
            # then places nothing: the regions follow its visibility here.
            self._place_regions_on_thread()
            # Camera back to the cube-fitting default.
            if self._renderer is not None:
                self._renderer.ResetCamera()
                self._after_camera_fit_on_thread()

        # ── Volume LUT / opacity / blend ─────────────────────────────
        elif ctype == "set_transfer_functions":
            # The client's own transfer functions, point by point (a VBT
            # volume on a log scale, issue #83); the blend mode with them.
            try:
                color = _parse_tf_points(command.get("color"), 4)
                opacity = _parse_tf_points(command.get("opacity"), 2)
            except (TypeError, ValueError) as exc:
                logger.warning("[render-session %s] set_transfer_functions refused: %s",
                               self.session_id, exc)
                return
            self.view.explicit_tf = (color, opacity)
            # A log-scaled cube (issue #328): the points are in log10 of the
            # values, and the volume is drawn in log10.
            self._set_log_scalars_on_thread(command.get("scale") == "log")
            if "blend_mode" in command:
                self.view.blend_mode = int(command["blend_mode"])
                self._apply_blend_mode_on_thread(self.view.blend_mode)
            self._rebuild_volume_tfs_on_thread()
            self.request_idr()
        elif ctype in ("set_lut", "colormap"):
            self.view.explicit_tf = None
            self._set_log_scalars_on_thread(False)
            self.view.volume_lut_name = str(command.get("name", self.view.volume_lut_name))
            self._rebuild_volume_tfs_on_thread()
            self.request_idr()
        elif ctype == "set_slice_lut":
            self.view.slice_lut_name = str(command.get("name", self.view.slice_lut_name))
            self._rebuild_slice_lut_on_thread()
            self.request_idr()
        elif ctype == "set_threshold":
            self.view.explicit_tf = None
            self._set_log_scalars_on_thread(False)
            self._threshold_from_client = True
            self.view.threshold = float(command.get("value", self._threshold_or_vmin()))
            self._rebuild_volume_tfs_on_thread()
            self.request_idr()
        elif ctype == "set_iso_color":
            color = parse_hex_color(command.get("color"))
            if color is None:
                logger.warning("[render-session %s] set_iso_color refused: %r",
                               self.session_id, command.get("color"))
                return
            self.view.iso_color = color
            if self._iso_actor is not None:
                self._iso_actor.GetProperty().SetColor(*color)
            self.request_idr()
        elif ctype == "set_default_mask":
            # The default line mask of a spectral-line cube (issue #755).
            self._set_default_mask_on_thread(bool(command.get("enabled", True)))
        elif ctype == "set_blend_mode":
            self.view.blend_mode = int(command.get("mode", 0))
            self._apply_blend_mode_on_thread(self.view.blend_mode)
            # The opacity ramp is the mode's own: a minimum-intensity projection
            # keeps what lies below the threshold (issue #1002).
            self._rebuild_volume_tfs_on_thread()
            self.request_idr()
        elif ctype == "set_crop":
            # The VR page's clipping box (issue #170): its refined frames must
            # show what the headset's own rendering shows.
            try:
                planes = crop_planes(command.get("box"), (self._nx, self._ny, self._nz))
            except ValueError as exc:
                logger.warning("[render-session %s] set_crop refused: %s", self.session_id, exc)
                return
            self._apply_crop_on_thread(planes)
            self._crop_voxel = planes          # the section stays inside the box (#369)
            self.request_idr()
        elif ctype == "set_clip_plane":
            # The VR page's clipping plane (issue #369): its refined frames
            # must show the cut, and the section on it, as the headset does.
            try:
                clip = parse_clip_plane(command.get("plane"))
            except ValueError as exc:
                logger.warning("[render-session %s] set_clip_plane refused: %s", self.session_id, exc)
                return
            self._clip_plane = clip
            self._apply_clip_plane_on_thread()
            self.request_idr()
        elif ctype == "set_cube_render_mode":
            mode = str(command.get("mode", "volume")).lower()
            if mode not in ("volume", "isosurface"):
                mode = "volume"
            self.view.cube_render_mode = mode
            self._apply_cube_render_mode_on_thread(mode)
            self.request_idr()
        elif ctype == "set_interactive":
            new_state = bool(command.get("value", False))
            logger.info(
                "[render-session %s] set_interactive value=%s (current=%s)",
                self.session_id, new_state, self.view.interactive,
            )
            if new_state != self.view.interactive:
                self.view.interactive = new_state
                self._apply_interactive_mode_on_thread(new_state)
                # IDR on BOTH transitions: entering wireframe mode the
                # decoder needs a clean ref, and leaving it the full-quality
                # frame is visually a totally different image.
                self.request_idr()
        elif ctype == "opacity":
            # Legacy spike command — no-op for new clients; honoured
            # only if they really push it.
            self.view.opacity_scale = max(0.0, min(1.0, float(command.get("scale", 0.5))))

        # ── Cutting plane ────────────────────────────────────────────
        elif ctype == "set_cutting_plane":
            if "visible" in command:
                self.view.cutting_plane_visible = bool(command["visible"])
                if self._cutting_plane_actor is not None:
                    self._cutting_plane_actor.SetVisibility(
                        1 if self.view.cutting_plane_visible else 0)
                self._place_regions_on_thread()   # the regions go with the plane
            if "opacity" in command:
                self.view.cutting_plane_opacity = max(0.0, min(1.0,
                        float(command["opacity"])))
                if self._cutting_plane_actor is not None:
                    self._cutting_plane_actor.GetProperty().SetOpacity(
                            self.view.cutting_plane_opacity)
            if "slice_index" in command:
                idx = int(command["slice_index"])
                self.view.cutting_plane_slice_index = idx
                # Diagnostic: log the requested vs realised slice index
                # along with whether the plane infrastructure is ready.
                # The bootstrap can race the cube load — if cube_np /
                # slice_img is still None the update silently no-ops and
                # the user sees the build-time default (nz//2, center)
                # frozen on screen. The log makes that race visible.
                ready = (self._cube_np is not None
                         and self._cutting_plane_slice_img is not None)
                logger.info(
                    "[render-session %s] set_cutting_plane slice_index=%d "
                    "(infra ready=%s, current=%d)",
                    self.session_id, idx, ready,
                    self._cutting_plane_slice_index,
                )
                self._update_cutting_plane_slice_on_thread(idx)
            self.request_idr()

        elif ctype == "set_regions":
            try:
                regions = parse_regions(command)
            except ValueError as exc:
                logger.warning("[render-session %s] set_regions refused: %s",
                               self.session_id, exc)
                return
            self._apply_regions_on_thread(regions)
            self.request_idr()

        # ── Chrome toggles ───────────────────────────────────────────
        elif ctype == "set_show_outline":
            self.view.show_outline = bool(command.get("visible", True))
            if self._outline_actor is not None:
                self._outline_actor.SetVisibility(1 if self.view.show_outline else 0)
        elif ctype == "set_show_rendering":
            self.view.show_rendering = bool(command.get("visible", True))
            # Through the mode applier, so the flag and cube_render_mode are
            # resolved in one place rather than two that can disagree.
            self._apply_cube_render_mode_on_thread(self.view.cube_render_mode)
            self.request_idr()
        elif ctype == "set_show_axes":
            self.view.show_axes = bool(command.get("visible", True))
            if self._axes_actor is not None:
                self._axes_actor.SetVisibility(1 if self.view.show_axes else 0)

        # ── Viewport / encoding ──────────────────────────────────────
        elif ctype == "resize":
            w = max(64,  min(4096, int(command.get("width",  self.view.width))))
            h = max(64,  min(4096, int(command.get("height", self.view.height))))
            inset = max(0, min(h, int(command.get("bottom_inset", 0) or 0)))
            if self.view.interactive and self._lod_prev_size is not None:
                # We're in half-res LOD mode. Store the new full-res
                # target so the LOD-exit restore picks it up; don't
                # actually resize the render window now (the user is
                # still dragging, doesn't need the extra resolution).
                self._lod_prev_size = (w, h)
            else:
                self.view.width, self.view.height = w, h
                if self._render_window is not None:
                    self._render_window.SetSize(w, h)
            # The box is framed in the part of the pane the client can see (the strip at
            # the bottom is under its channel slider), and again when the pane changes shape.
            self._pane_shape = shape_of(w, h, inset)
            self._reframe_to_pane_on_thread()
        elif ctype == "jpeg_quality":
            self.view.jpeg_quality = max(1, min(100, int(command.get("quality", 85))))

        elif ctype == "keepalive":
            pass
        else:
            logger.warning("[render-session %s] unknown command type %r",
                           self.session_id, ctype)

    def _poll_cube_chunks(self) -> None:
        """Drain reader-process progress events; update VTK accordingly.

        Called at the top of every render pass when the chunked load
        path is in use (``self._cube_reader is not None``). Cheap
        when nothing new has landed.

        Effects per ``chunk`` event:
          * vmin/vmax tracking (running min/max across chunks)
          * ``vtkImageData.Modified()`` so the next ``Render()``
            re-uploads the volume texture (VTK observes the change
            via its modification-time machinery)
          * Counters for the per-second timing log

        On ``complete``:
          * Rebuild transfer functions with the final vmin/vmax
            (initial chunks may have been rendered with placeholder
            colour mapping)
          * Force an IDR so the H.264 stream cuts cleanly to the
            full-quality cube
        """
        if self._cube_reader is None:
            return
        events = self._cube_reader.poll_progress()
        if not events:
            return
        any_chunk = False
        complete = False
        for ev in events:
            kind = ev.get("event")
            if kind == "chunk":
                any_chunk = True
                self._chunks_loaded += 1
                # Track the running global min/max so transfer
                # functions can be rebuilt with progressively-better
                # estimates. We DON'T rebuild every chunk (expensive
                # vtkPiecewiseFunction reconstruction); the per-second
                # log line shows when we cross significant boundaries
                # and ``complete`` handles the final accurate pass.
                # The reader sends its running range, so it is taken as is.
                self._vmin = float(ev.get("vmin", self._vmin))
                self._vmax = float(ev.get("vmax", self._vmax))
            elif kind == "complete":
                complete = True
                # A log10 copy made while the cube streamed in is made again
                # from the whole cube (#328).
                self._relog_after_load = bool(self.view.log_scalars)
                # _cube_complete is set once the final threshold is computed
                # (below): /levels read in between would report the loading
                # threshold as final, and the client would stop asking.
                self._vmin = float(ev.get("vmin", self._vmin))
                self._vmax = float(ev.get("vmax", self._vmax))
                logger.info(
                    "[render-session %s] cube load complete vmin=%.4g vmax=%.4g "
                    "(loaded %d/%d chunks)",
                    self.session_id, self._vmin, self._vmax,
                    self._chunks_loaded, self._chunks_total,
                )
            elif kind == "start":
                logger.info(
                    "[render-session %s] cube reader started, shape=%s",
                    self.session_id, ev.get("shape"))
            elif kind == "error":
                # Nothing more will arrive: the values are as final as they get.
                self._cube_complete = True
                self._relog_after_load = bool(self.view.log_scalars)
                logger.warning(
                    "[render-session %s] cube reader error: %s",
                    self.session_id, ev.get("message"))
        if getattr(self, "_relog_after_load", False):
            self._relog_after_load = False
            self._set_log_scalars_on_thread(False)
            self._set_log_scalars_on_thread(True)
        if any_chunk and self._image_data is not None:
            # Throttle ``Modified()`` to once every ~3 s. Each call
            # forces a 10 GB GPU texture re-upload on the next render,
            # which stalls the executor for several seconds — long
            # enough to time out the client's /v1/health probe (5 s).
            # The user sees progress less granularly but the backend
            # stays responsive to commands and the WebRTC stream
            # doesn't freeze.
            self._pending_modified = True
            now = time.time()
            if now - self._last_modified_wall >= 3.0:
                self._image_data.Modified()
                if self._vtk_intensity_array is not None:
                    self._vtk_intensity_array.Modified()
                self._last_modified_wall = now
                self._pending_modified = False
                # Force a re-render so the user sees the new slab.
                self.mark_dirty()
            # Reveal threshold: 25 % of chunks loaded AND running
            # vmin/vmax are well-separated (real data range exists,
            # not just zeros). The 25 % threshold keeps the initial
            # blank-cube illusion short on huge cubes while avoiding
            # a "single tile of cube floating in space" early render.
            if (not self._volume_revealed
                and self._chunks_total > 0
                and self._chunks_loaded * 4 >= self._chunks_total
                and self._vmax > self._vmin + 1e-9):
                # The default threshold from the noise of the loaded part
                # (app/noise_threshold.py, as the in-core path does). It
                # replaces the placeholder (0.0) from init, unless the client
                # sent a threshold during loading (even 0): then its pick is
                # respected.
                if self._cube_np is not None:
                    from ..noise_threshold import default_threshold, stride_for
                    # Sample stride: target ~5M voxels in the sample
                    # regardless of cube size (sub-100 ms statistics).
                    stride = stride_for(self._cube_np.size)
                    sample = self._cube_np[::stride, ::stride, ::stride]
                    # Mask out the still-zero (unloaded) regions: loaded
                    # chunks have real data including negatives; only the
                    # unloaded z-slabs are EXACTLY zero.
                    nonzero = sample[sample != 0.0]
                    if nonzero.size > 1000:
                        self._default_threshold = default_threshold(
                            nonzero, self._cube_np.size, self._is_simulation())
                    else:
                        self._default_threshold = self._vmin + 0.05 * (
                            self._vmax - self._vmin)
                    # Kept for ``reset`` even when the client chose its own.
                    if not self._threshold_from_client:
                        self.view.threshold = self._default_threshold
                self._rebuild_volume_tfs_on_thread()
                # Force a Modified() at reveal regardless of throttle
                # — the user expects to SEE the volume the moment we
                # toggle visibility.
                self._image_data.Modified()
                if self._vtk_intensity_array is not None:
                    self._vtk_intensity_array.Modified()
                self._last_modified_wall = time.time()
                self._pending_modified = False
                # Resolve against the flag and the mode rather than showing the
                # volume outright. A client that hid the rendering before the
                # cube finished streaming — or attached to a session still
                # loading — would otherwise have it appear on its own at the
                # 25 % mark, with the checkbox still clear.
                self._apply_cube_render_mode_on_thread(self.view.cube_render_mode)
                self._volume_revealed = True
                logger.info(
                    "[render-session %s] volume revealed at %d/%d chunks "
                    "vmin=%.4g vmax=%.4g threshold=%.4g",
                    self.session_id, self._chunks_loaded,
                    self._chunks_total, self._vmin, self._vmax,
                    self.view.threshold or 0.0,
                )
                self.request_idr()
                self.mark_dirty()
        if complete:
            # Set even when the cut-over fails: /levels would otherwise say
            # "loading" for good, and the client poll for ever.
            try:
                # Rebuild transfer functions + threshold with the final
                # accurate min/max — placeholder LUT during loading
                # rendered with bad scalar range, this is the cutover.
                # Sampling with a stride keeps np.percentile fast on
                # multi-GB cubes (a 10 GB cube with stride 8 → ~20 MB
                # sample, p99 in <100 ms instead of minutes).
                if self._cube_np is not None:
                    from ..noise_threshold import (array_pieces, clamp_range, stride_for,
                                                   structured_defaults)
                    from ..cube_reader import restore_blanks
                    stride = stride_for(self._cube_np.size)
                    # Copies with the blanks NaN again (issue #1043): the
                    # statistics see the finite voxels the local preview does.
                    sample = restore_blanks(
                        self._cube_np[::stride, ::stride, ::stride].copy())
                    pieces = ([restore_blanks(p) for p in array_pieces(self._cube_np)]
                              if self._has_spectral_axis() else [])
                    # The whole cube is in: the threshold from all of it replaces
                    # the one from the first quarter, unless the client chose one.
                    defaults = structured_defaults(
                        sample, pieces, self._cube_np.size, self._is_simulation())
                    self._default_threshold = defaults.threshold
                    self._default_range = clamp_range(defaults.low, defaults.high,
                                                      self._vmin, self._vmax)
                    if not self._threshold_from_client:
                        self.view.threshold = self._default_threshold
                    finite = sample[np.isfinite(sample)]
                    if finite.size:
                        self._slice_vmin = float(np.percentile(finite, 1.0))
                        self._slice_vmax = float(np.percentile(finite, 99.0))
                    # The default line mask of the whole cube (issue #769),
                    # found on a decimated read in the background.
                    try:
                        self._start_line_mask_in_background()
                    except Exception:  # noqa: BLE001 - the plain view; the cut-over goes on
                        self._line_mask_pending = False
                        logger.exception("[render-session %s] default mask not started",
                                         self.session_id)
                    logger.info(
                        "[render-session %s] cube complete percentiles "
                        "(stride=%d sample=%d): threshold=%.4g slice_vmin=%.4g "
                        "slice_vmax=%.4g",
                        self.session_id, stride, sample.size,
                        self.view.threshold, self._slice_vmin, self._slice_vmax,
                    )
                # Final Modified() so the last chunk is on the GPU before
                # the next render — overrides the throttle below.
                if self._image_data is not None:
                    self._image_data.Modified()
                    if self._vtk_intensity_array is not None:
                        self._vtk_intensity_array.Modified()
                    self._last_modified_wall = time.time()
                    self._pending_modified = False
                self.mark_dirty()
                self._rebuild_volume_tfs_on_thread()
                self._rebuild_slice_lut_on_thread()
                self.request_idr()
            finally:
                self._cube_complete = True

    def _render_rgb_on_thread(self) -> tuple:
        """Render one frame and return ``(rgb_ndarray, render_ms)``.

        Shared sub-step of both JPEG and WebRTC transports. The JPEG
        path (``_render_frame_on_thread``) calls this, then encodes
        the numpy array via PIL. The WebRTC path (``webrtc_session``)
        calls this directly and pushes the array into an
        ``av.VideoFrame`` for the NVENC encoder — no PIL round-trip,
        no JPEG layer.

        Readback uses ``RGBA`` (not ``RGB``) because the GLES build of
        VTK 9.3 on ppc64le EGL refuses ``glReadPixels`` with
        ``GL_RGB``/``GL_UNSIGNED_BYTE`` (GL error 1282 INVALID_OPERATION).
        We drop the alpha channel after readback. Returned array is
        contiguous ``uint8`` shape ``(height, width, 3)`` and is safe
        to pass to ``av.VideoFrame.from_ndarray`` directly.
        """
        if self._render_window is None or self._renderer is None:
            raise RuntimeError(
                f"Session {self.session_id} not initialised (call await initialize())."
            )
        import numpy as np_local
        import vtk
        from vtk.util.numpy_support import vtk_to_numpy

        # Phase 4 Path 1: drain any new cube chunks from the background
        # reader BEFORE rendering this frame. Each completed chunk has
        # already been written into the shared-memory buffer the
        # vtkImageData points to; here we just call Modified() so VTK
        # re-uploads the relevant slabs to VRAM on the next draw.
        self._poll_cube_chunks()
        # The near and far planes around the whole scene for this camera
        # (issue #390). Every camera command moves the camera without them,
        # and the ones the first ResetCamera set would then cut the box's
        # corners off; a desktop view gets them from its interactor style on
        # every move. Before the out-of-core update, which chooses its blocks
        # in this frustum.
        self._renderer.ResetCameraClippingRange()
        # Out of core: choose the blocks of this view and read some of them
        # before drawing; while some are still missing, ask for another frame.
        self._ooc_more = False
        if self._ooc is not None:
            self._ooc_more = self._ooc.update(self._renderer, self._render_window.GetSize(),
                                              self._ooc_opacity_floor(), self.view.interactive)
            if self._ooc_more:
                self.mark_dirty()

        cam = self._renderer.GetActiveCamera()

        # Sync the corner-axes camera so the orientation triad rotates
        # with the main scene. We copy direction-of-projection + view-up
        # from the main camera, then reset the axes renderer's own camera
        # so the (unit-sized) triad fills its tiny viewport.
        if self._axes_renderer is not None:
            axes_cam = self._axes_renderer.GetActiveCamera()
            mp = cam.GetPosition()
            mf = cam.GetFocalPoint()
            mu = cam.GetViewUp()
            # Mirror only ORIENTATION — use a unit-distance camera so
            # the axes are sized by ResetCamera() afterwards, not by
            # the main camera's huge cube-fitting distance.
            dir_p = (mp[0] - mf[0], mp[1] - mf[1], mp[2] - mf[2])
            n = (dir_p[0]**2 + dir_p[1]**2 + dir_p[2]**2) ** 0.5 or 1.0
            ux, uy, uz = dir_p[0]/n, dir_p[1]/n, dir_p[2]/n
            axes_cam.SetFocalPoint(0.0, 0.0, 0.0)
            axes_cam.SetPosition(ux, uy, uz)
            axes_cam.SetViewUp(mu)
            self._axes_renderer.ResetCamera()

        # If the client asked to resize between this frame and the last
        # one, honour it now (apply_command also calls SetSize but only
        # on the worker; here we double-check the window matches view).
        cur_w, cur_h = self._render_window.GetSize()
        if cur_w != self.view.width or cur_h != self.view.height:
            self._render_window.SetSize(self.view.width, self.view.height)

        # 2. Render. Times this — useful for client-visible telemetry.
        t0 = time.perf_counter()
        self._render_window.Render()
        t1 = time.perf_counter()

        # 3. Capture framebuffer as RGBA.
        w2if = vtk.vtkWindowToImageFilter()
        w2if.SetInput(self._render_window)
        w2if.ReadFrontBufferOff()
        w2if.SetInputBufferTypeToRGBA()      # GLES-safe; see docstring
        w2if.Update()
        t2 = time.perf_counter()
        out = w2if.GetOutput()
        scalars = out.GetPointData().GetScalars()
        if scalars is None:
            raise RuntimeError(
                "vtkWindowToImageFilter returned no scalars, readback failed"
            )
        arr = vtk_to_numpy(scalars)
        t3 = time.perf_counter()
        h, w = self.view.height, self.view.width
        # NO Y FLIP, NO ALPHA DROP. Two pieces of folklore that used
        # to live here, both expensive:
        #
        #   1. ``arr.reshape((h,w,4))[::-1]`` — flipping with a
        #      negative stride on axis 0 forces numpy out of its
        #      memcpy-per-row path. The QImage::mirrored() call in
        #      the Qt client does the same job in SIMD. Saved ~15 ms.
        #
        #   2. ``ascontiguousarray(... [:, :, :3])`` — dropping the
        #      alpha channel forces numpy to read 4 bytes and write 3
        #      per pixel: no memcpy, generic strided iterator. PyAV's
        #      ``VideoFrame.from_ndarray(rgba, format="rgba")``
        #      accepts a 4-channel array directly and NVENC ignores
        #      the alpha during RGB→YUV conversion. Saves ~15-20 ms.
        #
        # Net: the WebRTC frame-prep step drops from ~26 ms to
        # essentially zero (just a no-copy view).
        # JPEG path still flips + drops alpha explicitly because PIL's
        # JPEG encoder needs RGB.
        rgba = arr.reshape((h, w, 4))
        t4 = time.perf_counter()

        # Per-step timing breakdown — once a second to keep log noise
        # tolerable. Reveals whether the per-frame ``render_total``
        # we see at the track layer lives in the GPU readback
        # (``w2if.Update``), the numpy bridge (``vtk_to_numpy``), or
        # the reshape view (now near-zero).
        self._render_step_counter = getattr(self, "_render_step_counter", 0) + 1
        if self._render_step_counter % 60 == 0:
            logger.info(
                "[render-session %s] frame steps: vtk_render=%.1fms "
                "readback(w2if)=%.1fms vtk_to_numpy=%.1fms "
                "rgba_view=%.1fms total=%.1fms",
                self.session_id,
                (t1 - t0) * 1000.0,
                (t2 - t1) * 1000.0,
                (t3 - t2) * 1000.0,
                (t4 - t3) * 1000.0,
                (t4 - t0) * 1000.0,
            )
        render_ms = (t1 - t0) * 1000.0
        # The LOD adapts to render AND readback: Render() returns before the
        # GPU has finished, and the readback waits for it, so the first alone
        # was half of the frame's GPU time (20-40 ms of 40-75 on PLEIADI-GPU).
        self._adapt_lod_on_thread((t2 - t0) * 1000.0)
        return rgba, render_ms

    def _render_frame_on_thread(self) -> bytes:
        """Render one frame and return JPEG bytes. Legacy WS transport path.

        ``_render_rgb_on_thread`` returns an RGBA bottom-up buffer (the
        WebRTC path consumes it as-is). The JPEG must be top-down RGB: Pillow
        reads the buffer bottom-up (negative stride) as RGBX, which the JPEG
        encoder takes, so neither the flip nor the alpha drop is a copy. The
        numpy flip-and-drop it replaces took ~10 ms of a ~21 ms drag frame
        (1270×780 on PLEIADI-GPU), holding the GIL; the image is the same.
        """
        # Between an xr_pose and an xr_stop: the headset's stereo frame. Looked
        # up, not assumed: the mixin works without the stereo one.
        xr_active = getattr(self, "_xr_active", None)
        if xr_active is not None and xr_active():
            return self._render_xr_frame_on_thread()
        rgba, render_ms = self._render_rgb_on_thread()
        h, w = rgba.shape[:2]
        img = Image.frombuffer("RGBX", (w, h), rgba, "raw", "RGBX", 0, -1)
        buf = io.BytesIO()
        # A frame of a drag is on screen for tens of milliseconds: its
        # quality buys nothing the eye keeps, its size costs frame rate.
        quality = (min(self.view.jpeg_quality, _LOD_JPEG_QUALITY)
                   if self.view.interactive else self.view.jpeg_quality)
        img.save(buf, format="JPEG", quality=quality,
                  optimize=False, progressive=False)
        jpeg = buf.getvalue()

        # Telemetry.
        self.stats.frames_rendered += 1
        self.stats.last_render_ms = render_ms
        self.stats.last_jpeg_kb = len(jpeg) / 1024.0
        self.stats.bytes_sent += len(jpeg)
        return jpeg

    def _close_on_thread(self) -> None:
        """Release VTK objects in the right order — finalize the window LAST."""
        try:
            if self._volume is not None:
                self._volume = None
            if self._volume_mapper is not None:
                self._volume_mapper = None
            if self._renderer is not None:
                self._renderer = None
            if self._render_window is not None:
                # VTK's Finalize() releases the EGL context cleanly.
                try:
                    self._render_window.Finalize()
                except Exception as e:
                    logger.warning(
                        "[render-session %s] Finalize() raised: %s",
                        self.session_id, e,
                    )
                self._render_window = None
            # Order matters: VTK objects that may hold references into
            # the shared-memory buffer (vtkImageData, vtkFloatArray)
            # must be released BEFORE the CubeReader tears down its
            # SharedMemory segment — otherwise we'd be reading from
            # freed pages on the way out.
            self._vtk_intensity_array = self._unmasked_array = None
            self._line_mask = None
            self._cube_flat_view = None
            self._log_flat = self._log_array = None
            self._image_data = None
            self._cube_np = None
            if self._ooc is not None:
                self._ooc.close()
                self._ooc = None
            if self._cube_reader is not None:
                try:
                    self._cube_reader.close()
                except Exception as e:
                    logger.warning(
                        "[render-session %s] CubeReader close raised: %s",
                        self.session_id, e,
                    )
                self._cube_reader = None
        except Exception:
            logger.exception(
                "[render-session %s] close raised, leaking is the lesser evil",
                self.session_id,
            )
