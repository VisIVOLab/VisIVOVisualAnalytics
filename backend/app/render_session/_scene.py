from __future__ import annotations

import asyncio
import io
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from typing import Any

import numpy as np
from PIL import Image

from ._common import (
    SessionStats,
    SessionViewState,
    _build_color_tf,
    _build_opacity_tf,
    logger,
)

# Channels of the mask written at a time (voxels): bounds the temporaries.
_MASK_SLAB = 1 << 25


class SceneMixin:
    """Scene-build worker methods (run on the session's VTK thread)."""

    def _init_on_thread(self) -> None:
        """Build the VTK volume-rendering pipeline + EGL window.

        Runs ONCE per session on the dedicated worker thread. EGL +
        CUDA context, VTK objects, FITS read all happen here so the
        first ``apply_command`` / ``render_frame`` call is fast.

        On failure, log + re-raise so the manager's ``create_session``
        can map it to an HTTP 5xx.

        Scene layout (matches the desktop ``vtkWindowCube`` 3D view):
        ::

            vtkRenderer
            ├── vtkVolume          (cube, mapped through LUT + threshold TF)
            ├── vtkActor outline   (cube bounding-box wireframe)
            ├── vtkAxesActor       (XYZ orientation marker, bottom-left)
            └── vtkActor plane     (cutting plane, textured with slice colors)
        """
        t0 = time.time()
        import vtk
        from vtk.util.numpy_support import numpy_to_vtk
        from ._window import new_offscreen_window
        from ..cube_reader import CubeReader
        from ..volume_source import volume_cube_shape, volume_data, volume_shape

        # ── 1. Peek the FITS for cube shape WITHOUT loading data ─────
        # Phase 4 Path 1: the FITS read happens in a separate worker
        # process via CubeReader so this executor thread isn't blocked
        # for 2-3 minutes on a 22 GB cube. Here we just open the header
        # to discover (nz, ny, nx) so we can pre-allocate the shared
        # memory buffer that backs vtkImageData.
        # A FITS HDU, or a VBT volume's field (app/volume_source.py, #83).
        shape, hdu_index = volume_shape(self.dataset_path, getattr(self, "hdu", None))
        if len(shape) < 3:
            raise ValueError(
                f"Volume rendering requires a 3-D cube, got shape {shape}"
            )
        # (nz, ny, nx): the dataset's cube axes (fits_dataset.cube_axes), the
        # first plane of any other; an image one plane deep.
        disk_shape = volume_cube_shape(self.dataset_path, shape, hdu_index)
        nz, ny, nx = disk_shape
        cube_size_bytes = int(np.prod(disk_shape)) * 4   # float32

        # Threshold for the chunked path: cubes above this size load
        # progressively via CubeReader; smaller ones go through the
        # legacy synchronous path which is simpler and adds no extra
        # process. 256 MB (~256³ voxels) is the same threshold the
        # client uses for local-vs-remote rendering.
        chunked_threshold = 256 * 1024 * 1024
        # Larger still, the cube is not loaded at all: it is drawn from its
        # brick pyramid, block by block (_ooc.py, issue #70).
        from ._ooc import BlockVolumes, OutOfCoreCube, wants_out_of_core
        out_of_core = wants_out_of_core(cube_size_bytes)
        use_chunked = cube_size_bytes > chunked_threshold and not out_of_core
        proxy_origin, proxy_spacing = (0.0, 0.0, 0.0), 1.0

        # ── 2. Allocate the cube buffer + start reader if chunked ─────
        if out_of_core:
            self._cube_reader = None
            self._ooc = OutOfCoreCube(self.dataset_path, hdu_index, self.session_id)
            # The coarse proxy stands in for the cube wherever the whole of it
            # is needed (outline, isosurface, percentiles).
            cube, proxy_origin, proxy_spacing = self._ooc.proxy()
            finite_mask = np.ones(cube.shape, dtype=bool)
            vmin, vmax = self._ooc.vmin, self._ooc.vmax
            logger.info("[render-session %s] out-of-core rendering of a %.2f GB cube "
                        "(proxy %s, spacing %g)", self.session_id,
                        cube_size_bytes / (1024 ** 3), cube.shape, proxy_spacing)
        elif use_chunked:
            # Pick a chunk schedule. For a 109-deep cube that's
            # max(1, 109//32) = 3 → ~36 chunks; for a 6668-deep cube
            # that's 208 → ~32 chunks. The render side calls
            # Modified() after every chunk, which costs O(cube_size)
            # in GPU re-upload; keeping the count low (~32) limits
            # the upload churn to once every ~3 % of the cube.
            self._cube_reader = CubeReader(
                self.dataset_path, shape=disk_shape, hdu=hdu_index,
            )
            cube = self._cube_reader.cube   # numpy view into shared mem
            self._chunks_total = len(self._cube_reader.chunks)
            # Hide volume until enough chunks are in (revealed by
            # ``_poll_cube_chunks``). Outline + axes stay visible so
            # the user has spatial context.
            self._volume_revealed = False
            self._cube_complete = False
            self._cube_reader.start()
            logger.info(
                "[render-session %s] using chunked reader for %.2f GB cube "
                "(%d chunks scheduled)",
                self.session_id, cube_size_bytes / (1024**3),
                len(self._cube_reader.chunks),
            )
            # We don't know the real vmin/vmax yet — the reader posts
            # running estimates on the queue. Start with placeholders;
            # the per-frame chunk poll updates these and rebuilds the
            # transfer functions as more data arrives.
            vmin, vmax = 0.0, 1.0
            finite_mask = np.ones(disk_shape, dtype=bool)  # placeholder
            # Reader chunks have already had NaN replaced by 0; no
            # second pass needed here.
        else:
            # Legacy synchronous path — fast for small cubes (under
            # 256 MB), keeps the previous behaviour byte-identical so
            # WALLABY-class datasets don't regress.
            self._cube_reader = None
            with volume_data(self.dataset_path, hdu_index) as data:
                # A copy: the cube is kept, and its blanks are filled below,
                # once the defaults and the line mask have been read from it.
                cube = np.array(data, dtype=np.float32)
                finite_mask = np.isfinite(cube)
                some = finite_mask.any()
                vmin = float(cube.min(where=finite_mask, initial=np.inf)) if some else 0.0
                vmax = float(cube.max(where=finite_mask, initial=-np.inf)) if some else 0.0

        self._cube_np = cube
        self._nx, self._ny, self._nz = nx, ny, nz
        self._vmin, self._vmax = vmin, vmax
        # On the chunked path, the percentile-based threshold and
        # slice LUT range are deferred to ``_poll_cube_chunks`` once
        # data has actually landed. Sorting 2.5 billion zero-filled
        # voxels (a 10 GB cube on the chunked path) takes minutes and
        # would defeat the whole point of the background reader.
        if use_chunked:
            # Use placeholders matching the legacy code's branches —
            # ``_poll_cube_chunks`` overrides on the ``complete`` event
            # with real p1/p99 from the actual data.
            # No threshold yet: ``_poll_cube_chunks`` sets the default once data has
            # landed (a placeholder 0.0 would be read as a value and floor the cube).
            self._slice_vmin = 0.0
            self._slice_vmax = 1.0
        self.view.vmin = vmin if self.view.vmin is None else self.view.vmin
        self.view.vmax = vmax if self.view.vmax is None else self.view.vmax
        # Default threshold: from the cube's noise (app/noise_threshold.py),
        # so the FIRST frame already shows the emission and not the noise.
        # Without a default the initial render before the client pushes a
        # value looks like a solid noise block — vmin + 3 % span lets the
        # noise voxels render fully opaque.
        # The threshold + slice LUT range are ONLY
        # computed on the legacy synchronous path. The chunked path
        # already set placeholders above and defers the real values
        # to ``_poll_cube_chunks``'s ``complete`` handler — running
        # ``np.percentile`` on a 10 GB zero-filled buffer takes
        # minutes and blocks the whole executor thread, defeating
        # the point of the background reader.
        if not use_chunked:
            from ..noise_threshold import (array_pieces, clamp_range, stride_for,
                                           structured_defaults)
            # Out of core, from level-0 bricks: the proxy's averages would put
            # the threshold well inside the noise. In core, a stride over the
            # finite voxels. Blanks are still NaN here and in ``pieces``, as
            # in the local preview (issue #1043).
            spectral = self._has_spectral_axis()
            if out_of_core:
                sample, pieces = self._ooc.sample_and_pieces()
            else:
                st = stride_for(cube.size)
                sample = cube[::st, ::st, ::st][finite_mask[::st, ::st, ::st]]
                pieces = array_pieces(cube) if spectral else []
            if not spectral:
                pieces = []
            # The default threshold leaves about 100 noise voxels in the whole
            # cube above it (issue #93); where its voxels are mostly isolated
            # spikes it is raised, and the colour range trimmed to the emission
            # (issue #755): the same rule the desktop's preview applies.
            defaults = structured_defaults(sample, pieces, nz * ny * nx,
                                           self._is_simulation())
            self._default_threshold = defaults.threshold
            self._default_range = clamp_range(defaults.low, defaults.high, vmin, vmax)
            # A cube in memory with a spectral axis has a default line mask
            # (issue #755), ready for the client to switch on with
            # ``set_default_mask``: the view starts plain, as it always did, so
            # a client that does not know the mask is not changed under it.
            if spectral and not out_of_core:
                self._start_line_mask(cube, vmin, vmax)
            elif spectral:
                # From the brick pyramid (issue #790): the same decimated search,
                # read from level 0 on its own thread; the volume is drawn through
                # it block by block (``_sync_block_mask``).
                self._start_line_mask_in_background()
            if self.view.threshold is None:
                self.view.threshold = self._default_threshold
            # Slice-LUT range: the cube's vmin/vmax is dominated by a
            # few outlier voxels (galaxy peaks, edge artefacts), so
            # mapping the slice through the full [vmin, vmax] makes
            # the noise occupy only the bottom ~5% of the LUT —
            # that's the dark-purple end of Inferno, which then looks
            # "all-black" against the desktop's bright-orange slice.
            # The desktop builds ``lutSlice`` over the SLICE's own
            # scalar range (which excludes outliers naturally), so we
            # match that by using cube percentiles p1..p99 — robust
            # to the bright-tail outliers, close to what the desktop
            # sees when it samples a typical channel.
            finite = sample if out_of_core else (cube[finite_mask] if not finite_mask.all() else cube)
            if finite.size:     # an all-blank cube has none
                self._slice_vmin = float(np.percentile(finite, 1.0))
                self._slice_vmax = float(np.percentile(finite, 99.0))
            else:
                self._slice_vmin, self._slice_vmax = vmin, vmax
        # For drawing, blanks take the cube's minimum: after every estimate
        # above, which must not count them as values.
        if not use_chunked and not out_of_core and not finite_mask.all():
            np.copyto(cube, np.float32(vmin), where=~finite_mask)
        # Cutting plane defaults to the middle channel — matches the
        # local viewer's initial state. Cheap on either path.
        if self.view.cutting_plane_slice_index <= 0:
            self.view.cutting_plane_slice_index = nz // 2

        logger.info(
            "[render-session %s] cube loaded: shape=(%d,%d,%d) range=[%.4g,%.4g]",
            self.session_id, nz, ny, nx, vmin, vmax,
        )

        # ── 2. Wrap as vtkImageData ──────────────────────────────────
        img = vtk.vtkImageData()
        # Out of core this is the coarse proxy, placed in level-0 voxels so
        # that its bounds are the cube's.
        pz, py, px = cube.shape
        img.SetDimensions(px, py, pz)
        img.SetSpacing(proxy_spacing, proxy_spacing, proxy_spacing)
        img.SetOrigin(*proxy_origin)
        flat = cube.ravel(order="C")
        # Chunked path uses ``deep=False`` so the vtkFloatArray points
        # AT the shared-memory buffer the reader process is writing
        # into — zero-copy. Legacy path keeps the original ``deep=True``
        # so the cube can be released after this scope (CubeReader owns
        # the cube buffer in the chunked path; lifetime is bound to the
        # CubeReader).
        if use_chunked:
            arr = numpy_to_vtk(flat, deep=False, array_type=vtk.VTK_FLOAT)
        else:
            arr = numpy_to_vtk(flat, deep=True, array_type=vtk.VTK_FLOAT)
        arr.SetName("intensity")
        # Keep ``arr`` alive while ``self._image_data`` is alive. With
        # ``deep=False`` the underlying buffer is owned by ``cube`` /
        # ``CubeReader.shm``; ``arr`` only holds a weak reference and
        # would be reclaimed when this scope ends.
        self._vtk_intensity_array = arr
        # Same for the flat view — keep a reference so numpy doesn't
        # garbage-collect it out from under VTK.
        self._cube_flat_view = flat
        img.GetPointData().SetScalars(arr)
        self._image_data = img
        if self._line_mask_on:
            self._bake_line_mask_on_thread(True)

        # ── 3. Transfer functions — driven by view state ─────────────
        self._color_tf   = _build_color_tf(self.view.volume_lut_name, vmin, vmax)
        self._opacity_tf = _build_opacity_tf(vmin, vmax, self._opacity_threshold(vmin, vmax),
                                             self._drawn_through_mask(),
                                             int(self.view.blend_mode))

        prop = vtk.vtkVolumeProperty()
        prop.SetColor(self._color_tf)
        prop.SetScalarOpacity(self._opacity_tf)
        prop.SetInterpolationTypeToLinear()
        prop.ShadeOff()
        prop.SetScalarOpacityUnitDistance(1.0)
        self._volume_property = prop

        # ── 4. Mapper + actor ────────────────────────────────────────
        # Match the desktop's ``setupCubeRenderer`` mapper exactly:
        # vtkGPUVolumeRayCastMapper (NOT vtkSmartVolumeMapper — the
        # smart variant picks an internal renderer that's close but
        # not byte-identical), plus AutoAdjustSampleDistances and
        # UseJittering. The jittering is what gives the local volume
        # its "denser, more luminous" feel: it dithers the sample
        # positions per pixel so opacity accumulates more uniformly
        # along the ray, no banding, no per-voxel undersampling.
        if out_of_core:
            # The blocks of the view, behind the same interface: the code that
            # sets sampling, blend mode and visibility does not change.
            self._volume_mapper = BlockVolumes(prop)
            self._ooc.blocks = self._volume_mapper
        else:
            self._volume_mapper = vtk.vtkGPUVolumeRayCastMapper()
            self._volume_mapper.SetInputData(img)
        self._volume_mapper.SetAutoAdjustSampleDistances(1)
        self._volume_mapper.SetUseJittering(1)
        self._apply_blend_mode_on_thread(self.view.blend_mode)

        if out_of_core:
            self._volume = self._volume_mapper
        else:
            self._volume = vtk.vtkVolume()
            self._volume.SetMapper(self._volume_mapper)
            self._volume.SetProperty(prop)
        # Chunked path starts with the volume hidden — the outline +
        # axes are visible immediately so the user has spatial context,
        # but the volume only appears after enough chunks have landed
        # (revealed in ``_poll_cube_chunks``). Without this guard the
        # opaque solid-coloured block of all-zero voxels with a
        # placeholder LUT looks like a broken render.
        if not self._volume_revealed:
            self._volume.SetVisibility(0)

        # Suppress VTK's per-frame stderr complaints — on the GLES
        # build, vtkOpenGLRenderWindow::ReadPixels logs a cosmetic
        # "Failed to read pixels in <6408,5121>: 1282" every frame
        # even though the data IS readable. The flood of stderr
        # writes hits BeeGFS and slows the render thread.
        vtk.vtkObject.GlobalWarningDisplayOff()

        # ── 5. Renderer + EGL offscreen window ──────────────────────
        self._renderer = vtk.vtkRenderer()
        if out_of_core:
            self._volume.attach(self._renderer)
        else:
            self._renderer.AddVolume(self._volume)
        self._renderer.SetBackground(*self.view.background_rgb)

        # Bounding box wireframe + XYZ orientation marker — built
        # separately so set_show_outline / set_show_axes can toggle
        # visibility without touching the volume.
        self._build_outline_actor_on_thread()
        self._build_axes_actor_on_thread()
        # Isosurface (vtkFlyingEdges3D mesh at the threshold iso value)
        # — built hidden; ``set_cube_render_mode`` toggles between the
        # volume actor and this one.
        self._build_isosurface_on_thread()
        # Low-res "galaxy wireframe" iso for interactive LOD. Built
        # from a 4x-downsampled volume so it renders in <1 ms while
        # still showing the rough shape of the emission as the user
        # rotates. Shown only during set_interactive=True.
        self._build_iso_lod_on_thread()
        # Cutting plane is the heaviest piece: it needs a slice LUT,
        # an image-to-colours pipeline, a texture, and an actor.
        self._build_cutting_plane_on_thread()

        # EGL, or on a Mac a hidden Cocoa window (render_session/_window.py).
        self._render_window = new_offscreen_window(self._window_kind)
        self._render_window.SetSize(self.view.width, self.view.height)
        # The EGL device is the one the window's constructor took from
        # VTK_DEFAULT_EGL_DEVICE_INDEX, which the render process sets to this
        # session's GPU (render_session/_process.py); unset, VTK's default, 0.
        # Two layered renderers: 0=main scene, 1=corner-axes triad.
        self._render_window.SetNumberOfLayers(2)
        self._renderer.SetLayer(0)
        self._render_window.AddRenderer(self._renderer)
        if self._axes_renderer is not None:
            self._render_window.AddRenderer(self._axes_renderer)

        # Frame the volume — initial camera centred on the cube.
        self._renderer.ResetCamera()
        self._after_camera_fit_on_thread()
        cam = self._renderer.GetActiveCamera()
        cam.Azimuth(self.view.azimuth)
        cam.Elevation(self.view.elevation)
        cam.Zoom(self.view.zoom)

        # Warm-up render so the first client frame is sub-100 ms even on
        # cold V100 contexts (the first Render does shader compilation
        # + GPU upload; subsequent frames just bind+draw).
        self._render_window.Render()
        # Which GPU (or software renderer) the frames come from.
        renderer = next((line.split(":", 1)[1].strip()
                         for line in (self._render_window.ReportCapabilities() or "").splitlines()
                         if line.startswith("OpenGL renderer string")), "unknown")
        logger.info("[render-session %s] %s window, OpenGL renderer %s",
                    self.session_id, self._window_kind, renderer)
        # A software OpenGL fails above a texture size the budget would allow (#940).
        from ._ooc import limit_budget_for_renderer  # noqa: PLC0415
        limit_budget_for_renderer(renderer)

        logger.info(
            "[render-session %s] init OK in %.2f s (warm-up render done)",
            self.session_id, time.time() - t0,
        )

    # ── Scene-building helpers (worker thread only) ──────────────────────

    def _build_outline_actor_on_thread(self) -> None:
        """Build the cube bounding-box wireframe actor (always white)."""
        import vtk
        outline = vtk.vtkOutlineFilter()
        outline.SetInputData(self._image_data)
        mapper = vtk.vtkPolyDataMapper()
        mapper.SetInputConnection(outline.GetOutputPort())
        actor = vtk.vtkActor()
        actor.SetMapper(mapper)
        actor.GetProperty().SetColor(0.85, 0.85, 0.85)
        actor.GetProperty().SetLineWidth(1.5)
        actor.SetVisibility(1 if self.view.show_outline else 0)
        self._outline_actor = actor
        self._renderer.AddActor(actor)

    def _build_axes_actor_on_thread(self) -> None:
        """Build the XYZ orientation triad in a corner viewport.

        The desktop uses a ``vtkOrientationMarkerWidget`` which needs a
        live interactor — we don't have one offscreen, so we replicate
        its effect with a second ``vtkRenderer`` confined to the
        bottom-left corner of the render window via ``SetViewport``.
        That corner renderer holds ONLY a ``vtkAxesActor`` and its
        camera is synced to the main camera's orientation each frame
        in ``_render_frame_on_thread`` — so the triad rotates with the
        scene but stays anchored to the corner of the viewport
        regardless of zoom or pan.
        """
        import vtk
        axes = vtk.vtkAxesActor()
        axes.SetTotalLength(1.0, 1.0, 1.0)
        axes.SetShaftTypeToCylinder()
        axes.SetCylinderRadius(0.02)
        # Keep the X/Y/Z labels small and crisp — without an interactor
        # the default text scaling produces enormous letters.
        for cap in (axes.GetXAxisCaptionActor2D(),
                    axes.GetYAxisCaptionActor2D(),
                    axes.GetZAxisCaptionActor2D()):
            cap.GetTextActor().SetTextScaleModeToNone()
            cap.GetTextActor().GetTextProperty().SetFontSize(12)
        axes.SetVisibility(1 if self.view.show_axes else 0)
        self._axes_actor = axes

        # Corner viewport renderer. Layered ABOVE the main scene so the
        # axes are drawn last and not clipped by the volume's depth
        # buffer. ``InteractiveOff()`` keeps the offscreen pipeline from
        # trying to grab a non-existent interactor.
        axes_ren = vtk.vtkRenderer()
        # Bottom-left corner, ~18 % wide × ~22 % tall — matches the
        # desktop's vtkOrientationMarkerWidget default size.
        axes_ren.SetViewport(0.0, 0.0, 0.18, 0.22)
        axes_ren.SetBackground(0.0, 0.0, 0.0)
        axes_ren.SetLayer(1)              # above the main scene
        axes_ren.InteractiveOff()
        axes_ren.AddActor(axes)
        self._axes_renderer = axes_ren

    def _build_isosurface_on_thread(self) -> None:
        """Build an isosurface mesh extractor + actor, initially hidden.

        Matches the desktop ``vtkFlyingEdges3D`` → ``vtkPolyDataMapper``
        → ``vtkActor`` chain in ``setupCubeRenderer``. ``SetValue(0,
        threshold)`` is wired at build time and refreshed by
        ``_rebuild_isosurface_value_on_thread`` when ``set_threshold``
        arrives. Mapper colour is fed from the same colour TF as the
        volume so the LUT picker affects both modes.
        """
        import vtk
        flying = vtk.vtkFlyingEdges3D()
        flying.SetInputData(self._image_data)
        flying.SetNumberOfContours(1)
        flying.SetValue(0, self._threshold_or_vmin())
        flying.ComputeNormalsOn()
        flying.ComputeGradientsOff()
        flying.ComputeScalarsOn()
        mapper = vtk.vtkPolyDataMapper()
        mapper.SetInputConnection(flying.GetOutputPort())
        mapper.SetLookupTable(self._color_tf)
        mapper.SetScalarRange(self._vmin, self._vmax)
        mapper.ScalarVisibilityOn()
        actor = vtk.vtkActor()
        actor.SetMapper(mapper)
        self._iso_filter = flying
        self._iso_mapper = mapper
        self._iso_actor  = actor
        self._renderer.AddActor(actor)
        # Through the shared applier rather than deciding here: this runs during
        # construction and used to overwrite whatever visibility the client had
        # already asked for, so a session told to hide the rendering got it back
        # the moment the isosurface finished building.
        self._apply_cube_render_mode_on_thread(self.view.cube_render_mode)

    # ── The default line mask (issue #755) ────────────────────────────────────

    def _start_line_mask(self, cube: np.ndarray, vmin: float, vmax: float) -> None:
        """Compute the default line mask of ``cube`` (``app.line_mask``) and keep
        it with its threshold and colour range and the plain view's, for
        ``set_default_mask``. The volume is not drawn through it yet. Nothing
        changes where there is no mask (no connected emission)."""
        from ..line_mask import default_line_mask  # noqa: PLC0415
        self._line_mask_data_max = None     # of the cube this mask is for
        found = default_line_mask(cube)
        if found is not None:
            self._adopt_line_mask(found, found.mask, 1, vmin, vmax,
                                  self._default_threshold, self._default_range)

    def _adopt_line_mask(self, found, mask, stride: int, vmin: float, vmax: float,
                         plain_threshold, plain_range) -> None:
        """Keep ``found`` (a :class:`~app.line_mask.LineMask`) as the session's
        mask: ``mask`` is what bakes (the cube's own, or a ``StridedMask`` of a
        decimated read), its size counted in the cube's voxels."""
        from ..noise_threshold import clamp_range  # noqa: PLC0415
        self._line_mask = mask
        self._line_mask_info = {
            "voxels": int(found.voxels) * int(stride) ** 3,
            "threshold": float(found.threshold),
            "range": clamp_range(found.low, found.high, vmin, vmax),
            "plain_threshold": plain_threshold,
            "plain_range": plain_range,
        }

    def _start_line_mask_in_background(self) -> None:
        """The default mask of a cube that streamed in through the shared-memory
        reader (issue #769) or is drawn from its brick pyramid (issue #790): found
        on a decimated read of the cube, the grid the desktop's local preview uses
        (``line_mask.preview_stride``), by the same function, so Remote and Local
        decide alike. The streamed cube's read is copied here, the pyramid's is
        made on the search's thread (``OutOfCoreCube.strided_read``); the search
        runs on its own thread, and ``levels`` stays pending until it is done, so
        the client's poll sees the mask with the final threshold. Run once per
        cube (the session caches the answer)."""
        from ..cube_reader import restore_blanks  # noqa: PLC0415
        from ..line_mask import StridedMask, default_line_mask, preview_stride  # noqa: PLC0415
        cube = self._cube_np
        ooc = self._ooc
        if (cube is None or not self._has_spectral_axis()
                or getattr(self, "_line_mask_started", False)):
            return
        self._line_mask_started = True
        shape = ooc.shape if ooc is not None else cube.shape
        stride = preview_stride(shape)
        # The blanks of the shared cube are made NaN again in the copy, so the
        # search reads what the local preview does (issue #1043).
        vmin, vmax = self._vmin, self._vmax
        plain = (self._default_threshold, self._default_range)

        def search(preview: np.ndarray | None) -> None:
            try:
                if preview is None:
                    preview = ooc.strided_read(stride)
                if preview is None:         # the session closed
                    return
                found = default_line_mask(preview)
                if found is not None:
                    mask = found.mask if stride == 1 else StridedMask(found.mask, stride, shape)
                    self._adopt_line_mask(found, mask, stride, vmin, vmax, *plain)
            except Exception:  # noqa: BLE001 - no mask is the plain view
                logger.exception("[render-session %s] default mask failed", self.session_id)
            finally:
                self._line_mask_pending = False

        # Pending only once the thread is running: a read or a start that fails
        # (memory) must not leave the client polling for ever. Always a copy:
        # at stride 1 a slice would be a view into the shared cube.
        try:
            preview = (None if ooc is not None else restore_blanks(
                       np.array(cube[::stride, ::stride, ::stride], order="C", copy=True)))
            self._line_mask_pending = True
            threading.Thread(target=search, args=(preview,),
                             name=f"line-mask-{self.session_id}", daemon=True).start()
        except Exception:  # noqa: BLE001 - the plain view
            self._line_mask_pending = False
            logger.exception("[render-session %s] default mask not started", self.session_id)

    def _select_default_view(self, masked: bool) -> None:
        """The default threshold and colour range are the mask view's or the
        plain view's."""
        info = self._line_mask_info
        self._line_mask_on = bool(masked) and info is not None
        if info is None:
            return
        self._default_threshold = info["threshold"] if self._line_mask_on else info["plain_threshold"]
        self._default_range = info["range"] if self._line_mask_on else info["plain_range"]

    def _default_mask_levels(self) -> dict[str, Any] | None:
        """What the client needs to offer the switch: whether the volume is
        drawn through the mask, its size, and the threshold and range of each
        view."""
        info = self._line_mask_info
        if info is None:
            return None
        rng = info["range"]
        plain = info["plain_range"]
        return {"enabled": self._line_mask_on, "voxels": info["voxels"],
                "threshold": info["threshold"], "range": list(rng) if rng else None,
                "plain_threshold": info["plain_threshold"],
                "plain_range": list(plain) if plain else None}

    def _drawn_through_mask(self) -> bool:
        """True while the volume is drawn through the default mask: its opacity
        then starts from ``MASKED_OPACITY_FLOOR`` (``_build_opacity_tf``)."""
        return bool(getattr(self, "_line_mask_on", False)) and getattr(self, "_line_mask", None) is not None

    def _line_mask_log(self) -> bool:
        """True while the volume draws the log10 copy of the cube (issue #328):
        the mask is then written into that copy, which is what the mapper reads."""
        return bool(self.view.log_scalars) and getattr(self, "_log_flat", None) is not None

    def _line_mask_top(self) -> float:
        """The cube's maximum as the volume draws it: in values, or its log10
        (the floor where nothing is positive) on the log scale. Cached in values."""
        data_max = getattr(self, "_line_mask_data_max", None)
        if data_max is None and self._ooc is not None:
            # From the pyramid: the finest bricks' maxima, the whole cube's.
            data_max = self._line_mask_data_max = float(self._vmax)
        if data_max is None:
            # A slab of channels at a time: a streamed cube is gigabytes, and a
            # boolean of the whole cube plus the finite copy would be a spike.
            cube = self._cube_np
            best = -np.inf
            step = max(1, _MASK_SLAB // max(1, cube.shape[1] * cube.shape[2]))
            for z0 in range(0, cube.shape[0], step):
                part = cube[z0:z0 + step]
                finite = part[np.isfinite(part)]
                if finite.size:
                    best = max(best, float(finite.max()))
            data_max = best if np.isfinite(best) else float(self._vmax)
            self._line_mask_data_max = data_max
        if self._line_mask_log():
            return float(np.log10(data_max)) if data_max > 0 else float(self._log_floor)
        return data_max

    def _line_mask_excluded_value(self) -> float | None:
        """The value the voxels outside the mask take in a minimum-intensity
        projection: just above the data, where the opacity is closed (in the
        scale the volume is drawn in, values or log10). The cube's minimum would
        be the smallest sample on every ray that crosses one, and the emission the
        mask keeps would vanish. None in the other blend modes (the minimum serves
        there) or with the mask off."""
        if (not self._line_mask_on or self._line_mask is None or int(self.view.blend_mode) != 2
                or self.view.cube_render_mode == "isosurface"):
            # The isosurface reads the same array: there the minimum keeps the
            # emission's outer contour.
            return None
        top_value = self._line_mask_top()
        if self._line_mask_log():
            span = top_value - float(self._log_floor)
        else:
            span = float(self._vmax) - float(self._vmin)
        top = np.float32(top_value)
        gap = max(span * 1e-3, abs(top_value) * 1e-6, 1e-30)
        excluded = np.float32(top_value + gap)
        if not excluded > top:      # a gap lost in float32 rounding
            excluded = np.nextafter(top, np.float32(np.inf))
        if not np.isfinite(excluded):
            return None             # a maximum at the float32 limit: nothing above it
        return float(excluded)

    def _line_mask_fill_value(self) -> float:
        """What the excluded voxels hold now, in the drawn scale: the value above
        the data in a minimum-intensity projection, else the minimum (the log
        copy's floor, one decade below its smallest value) so they sit under any
        threshold, as a blank does."""
        excluded = self._line_mask_excluded_value()
        if excluded is not None:
            return float(np.float32(excluded))
        return float(np.float32(self._log_floor if self._line_mask_log() else self._vmin))

    def _refresh_line_mask_fill_on_thread(self) -> None:
        """After a blend, representation or scale change, write the drawn array
        again if what the excluded voxels hold should change (and the opacity with
        it). Each of the two arrays (values, log10) keeps its own state, so the
        one not drawn is brought up to date when it is drawn again."""
        if getattr(self, "_line_mask", None) is None:   # no mask (or a bare test session)
            return
        self._sync_block_mask()     # the blocks' fill follows the scale and blend too
        held = self._line_mask_log_fill if self._line_mask_log() else self._line_mask_fill
        want = self._line_mask_fill_value() if self._line_mask_on else None
        if want == held:
            return
        self._bake_line_mask_on_thread(self._line_mask_on)
        if self._line_mask_on:
            self._rebuild_volume_tfs_on_thread()

    def _close_opacity_above_data(self, tf) -> None:
        """In a minimum-intensity projection through the mask, keep the opacity of
        the data up to its maximum and close it at the value the excluded voxels
        hold, so a ray picks them and draws nothing there."""
        excluded = self._line_mask_excluded_value()
        if excluded is None or tf is None:
            return
        data_max = self._line_mask_top()
        tf.AddPoint(data_max, tf.GetValue(data_max))
        tf.AddPoint(excluded, 0.0)

    def _bake_line_mask_on_thread(self, masked: bool) -> None:
        """Draw the volume through the mask, or without it: the voxels outside
        the mask take the cube's minimum (below any threshold, as a blank is),
        or in a minimum-intensity projection a value just above the data where
        the opacity is closed (``_line_mask_excluded_value``). It is written into
        the array the mapper reads: the volume's own copy of the values, or on
        the log scale the log10 copy (issue #768); the cube the slices read is
        untouched. The mapper uploads it again on the next frame."""
        if self._line_mask is None or self._vtk_intensity_array is None:
            return
        plane = self._cube_np.shape[1] * self._cube_np.shape[2]
        if self._line_mask_log():
            # The values' masked copy of a streamed cube is not drawn: released
            # (it is made again when the scale returns to values).
            if self._cube_reader is not None:
                self._release_masked_copy()
            # The copy is plain log10 or already masked with another fill: only
            # the excluded voxels are written, no log10 is redone. Back to
            # plain, it is made again from the cube.
            if masked:
                fill = np.float32(self._line_mask_fill_value())
                for z0, z1, keep in self._mask_slabs():
                    np.copyto(self._log_flat[z0 * plane:z1 * plane], fill,
                              where=~keep.reshape(-1))
                self._line_mask_log_fill = float(fill)
            else:
                from ._common import to_log10  # noqa: PLC0415
                to_log10(self._cube_flat_view, self._log_floor, out=self._log_flat)
                self._line_mask_log_fill = None
            self._log_array.Modified()
        else:
            self._bake_line_mask_values(masked, plane)
        if self._image_data is not None:
            self._image_data.Modified()
        self._sync_block_mask()

    def _mask_slabs(self):
        """The mask in slabs over the array the volume draws: the cube's own, or
        out of core the coarse proxy, a level of the pyramid placed in level-0
        voxels."""
        from ..line_mask import mask_slabs  # noqa: PLC0415
        grid = self._ooc.proxy_grid if self._ooc is not None else None
        if grid is None:
            return mask_slabs(self._line_mask, self._cube_np.shape, _MASK_SLAB)
        (ox, oy, oz), spacing = grid
        return mask_slabs(self._line_mask, self._cube_np.shape, _MASK_SLAB, (oz, oy, ox), spacing)

    def _sync_block_mask(self) -> None:
        """Out of core, draw the blocks of the view through the mask as the
        switch, the scale and the blend mode have it now (issue #790): each block
        is masked when it is uploaded (``_ooc.BlockMask``) and made again from
        the cache when the mask or its fill changes. Nothing when the blocks
        already are as they should be."""
        ooc = self._ooc
        if ooc is None or ooc.blocks is None:
            return
        from ._ooc import BlockMask  # noqa: PLC0415
        mask = (BlockMask(self._line_mask, self._line_mask_fill_value())
                if self._line_mask_on and self._line_mask is not None else None)
        if ooc.blocks.set_mask(mask):
            self.mark_dirty()

    def _release_masked_copy(self) -> None:
        """Give the shared cube back as the values' array and let the masked copy
        of a streamed cube go (what the log10 copy shown instead does not need:
        the values return, masked again, when the scale does)."""
        if self._unmasked_array is not None:
            self._vtk_intensity_array = self._unmasked_array
            self._unmasked_array = None                 # the copy is freed here
            if self._image_data is not None and not self._line_mask_log():
                self._image_data.GetPointData().SetScalars(self._vtk_intensity_array)
        self._line_mask_fill = None

    def _bake_line_mask_values(self, masked: bool, plane: int) -> None:
        """The values' array through the mask, or plain again. A cube streamed in
        by the shared-memory reader (issue #769) is its own array, which must
        stay whole for the slices: the mask is written into a copy that replaces
        it while the mask is on, and goes when it is off."""
        from vtkmodules.util.numpy_support import numpy_to_vtk, vtk_to_numpy  # noqa: PLC0415
        from vtkmodules import vtkCommonCore  # noqa: PLC0415
        shared = self._cube_reader is not None
        img = self._image_data
        if shared and not masked:
            self._release_masked_copy()
            return
        if shared and self._unmasked_array is None:
            copy = numpy_to_vtk(self._cube_flat_view, deep=True,
                                array_type=vtkCommonCore.VTK_FLOAT)
            copy.SetName("intensity")
            self._unmasked_array, self._vtk_intensity_array = self._vtk_intensity_array, copy
            if img is not None and not self._line_mask_log():
                img.GetPointData().SetScalars(copy)
        target = vtk_to_numpy(self._vtk_intensity_array)
        raw = self._cube_np.reshape(-1)
        if masked:
            fill = np.float32(self._line_mask_fill_value())
            for z0, z1, keep in self._mask_slabs():
                a, b = z0 * plane, z1 * plane
                np.copyto(target[a:b], raw[a:b])
                np.copyto(target[a:b], fill, where=~keep.reshape(-1))
            self._line_mask_fill = float(fill)
        else:
            target[:] = raw
            self._line_mask_fill = None
        self._vtk_intensity_array.Modified()

    def _set_default_mask_on_thread(self, enabled: bool) -> None:
        """Switch the volume between the default mask view and the plain
        threshold view. A threshold or range the client chose stays; otherwise
        the view takes the default of the one it switches to."""
        if self._line_mask is None or bool(enabled) == self._line_mask_on:
            return
        self._select_default_view(enabled)
        self._bake_line_mask_on_thread(self._line_mask_on)
        if not self._threshold_from_client and self._default_threshold is not None:
            self.view.threshold = self._default_threshold
        self._rebuild_volume_tfs_on_thread()
        self._rebuild_isosurface_value_on_thread()
        self._scene_dirty = True
        self.request_idr()

    def _rebuild_isosurface_value_on_thread(self) -> None:
        """Push the current threshold into BOTH the full and LOD iso filters."""
        if self._iso_filter is not None:
            self._iso_filter.SetValue(0, self._threshold_or_vmin())
            self._iso_filter.Modified()
        if self._iso_lod_filter is not None:
            self._iso_lod_filter.SetValue(0, self._threshold_or_vmin())
            self._iso_lod_filter.Modified()

    def _build_iso_lod_on_thread(self) -> None:
        """Build a low-poly isosurface for the interactive LOD path.

        Pipeline:
        ::

            vtkImageData (full-res cube)
                ↓ vtkImageShrink3D (4× per axis = 1/64 voxels)
            vtkImageData (downsampled)
                ↓ vtkFlyingEdges3D
            vtkPolyData (sparse iso mesh)
                ↓ vtkPolyDataMapper (lighting off, wireframe representation)
            vtkActor (hidden by default)

        Why a downsampled volume instead of decimating the full iso:
        ``vtkDecimatePro`` runs on the polygons AFTER iso extraction;
        on a several-hundred-thousand-triangle mesh it's slow at
        threshold-change time (we'd block apply_command for ~200 ms
        each ``set_threshold``). Shrinking the source volume first
        means FlyingEdges3D produces a sparse mesh directly — sub-ms
        on a 27×70×49 grid.

        The mesh shows the rough silhouette of the emission, which is
        exactly what the user asked for ("wireframe della galassia"):
        rotation feels responsive AND keeps spatial reasoning intact.
        On release the full-quality volume comes back, IDR'd to a
        clean keyframe.
        """
        if self._image_data is None:
            return
        import vtk
        shrink = vtk.vtkImageShrink3D()
        shrink.SetInputData(self._image_data)
        shrink.SetShrinkFactors(4, 4, 4)
        shrink.AveragingOn()  # average voxels (vs nearest) — preserves
                              # the iso shape when the threshold sits
                              # near the noise tail of the cube
        flying = vtk.vtkFlyingEdges3D()
        flying.SetInputConnection(shrink.GetOutputPort())
        flying.SetNumberOfContours(1)
        flying.SetValue(0, self._threshold_or_vmin())
        flying.ComputeNormalsOff()    # not needed for wireframe
        flying.ComputeGradientsOff()
        flying.ComputeScalarsOff()
        mapper = vtk.vtkPolyDataMapper()
        mapper.SetInputConnection(flying.GetOutputPort())
        mapper.ScalarVisibilityOff()
        actor = vtk.vtkActor()
        actor.SetMapper(mapper)
        prop = actor.GetProperty()
        # Wireframe-only, lighting off — the wireframe should look the
        # same colour regardless of camera angle so the user can
        # always see it against the dark background.
        prop.SetRepresentationToWireframe()
        prop.SetColor(1.0, 0.6, 0.2)   # Inferno-ish orange, contrasts
                                        # well with both light and dark
                                        # backgrounds
        prop.LightingOff()
        prop.SetLineWidth(1.0)
        actor.SetVisibility(0)
        self._iso_lod_shrink = shrink
        self._iso_lod_filter = flying
        self._iso_lod_mapper = mapper
        self._iso_lod_actor  = actor
        self._renderer.AddActor(actor)

    def _build_cutting_plane_on_thread(self) -> None:
        """Build the textured cutting plane (slice colors over a vtkPlaneSource).

        Pipeline mirrors the desktop's:
        ::

            vtkImageData (current slice, 2D)
                ↓
            vtkImageMapToColors (slice LUT applied)
                ↓
            vtkTexture
                ↓
            vtkActor (vtkPlaneSource geometry positioned at z = slice_index)

        The slice LUT is built lazily because it depends on
        ``view.slice_lut_name`` which the client may change. The image
        data is filled by ``_update_cutting_plane_slice``.
        """
        import vtk

        # Slice LUT — built over the SLICE-typical range (p1..p99 of
        # the cube), not the full volume range. See _init_on_thread
        # for the why.
        self._slice_lut_ctf = _build_color_tf(
            self.view.slice_lut_name, self._slice_vmin, self._slice_vmax,
        )

        # vtkImageMapToColors expects a vtkScalarsToColors (vtkLookupTable
        # or vtkColorTransferFunction). Use the CTF directly.
        slice_img = vtk.vtkImageData()
        slice_img.SetDimensions(self._nx, self._ny, 1)
        slice_img.SetSpacing(1.0, 1.0, 1.0)
        slice_img.SetOrigin(0.0, 0.0, 0.0)
        # Place a zero-filled scalar array so the first call to Update()
        # in the texture pipeline doesn't crash before the slice index
        # is set. The first frame's render path calls
        # _update_cutting_plane_slice(slice_index) which replaces this.
        from vtk.util.numpy_support import numpy_to_vtk
        zeros = np.zeros((self._ny * self._nx,), dtype=np.float32)
        arr = numpy_to_vtk(zeros, deep=True, array_type=vtk.VTK_FLOAT)
        arr.SetName("slice")
        slice_img.GetPointData().SetScalars(arr)
        self._cutting_plane_slice_img = slice_img

        slice_colors = vtk.vtkImageMapToColors()
        slice_colors.SetInputData(slice_img)
        slice_colors.SetLookupTable(self._slice_lut_ctf)
        slice_colors.SetOutputFormatToRGBA()
        self._cutting_plane_slice_colors = slice_colors

        texture = vtk.vtkTexture()
        texture.SetInputConnection(slice_colors.GetOutputPort())
        texture.InterpolateOn()
        texture.RepeatOff()
        self._cutting_plane_texture = texture

        plane = vtk.vtkPlaneSource()
        # XY plane at z = slice_index, spanning the full cube footprint.
        # Position is refreshed by _update_cutting_plane_slice. From -0.5
        # to n - 0.5: texel i of the slice is then centred at i, where the
        # volume draws voxel i and the desktop's regions put pixel i (#356).
        plane.SetOrigin(-0.5, -0.5, 0.0)
        plane.SetPoint1(self._nx - 0.5, -0.5, 0.0)
        plane.SetPoint2(-0.5, self._ny - 0.5, 0.0)
        self._cutting_plane_source = plane

        mapper = vtk.vtkPolyDataMapper()
        mapper.SetInputConnection(plane.GetOutputPort())
        actor = vtk.vtkActor()
        actor.SetMapper(mapper)
        actor.SetTexture(texture)
        # Match the desktop ``setupCubeRenderer`` plane-actor settings
        # byte-for-byte: white base colour (so the texture's RGB values
        # pass through unmodulated), 50 % blend, red edges so the plane
        # is visible against the volume even when the slice is mostly
        # noise.
        prop = actor.GetProperty()
        prop.SetColor(1.0, 1.0, 1.0)
        prop.SetOpacity(self.view.cutting_plane_opacity)
        prop.EdgeVisibilityOn()
        prop.SetEdgeColor(1.0, 0.0, 0.0)
        prop.SetLineWidth(3.0)
        prop.LightingOff()
        prop.BackfaceCullingOff()
        prop.FrontfaceCullingOff()
        actor.SetVisibility(1 if self.view.cutting_plane_visible else 0)
        self._cutting_plane_actor = actor
        self._renderer.AddActor(actor)

        # Fill the slice with the initial channel — also moves the plane
        # to that z. Cheap (one numpy copy on a 2D slice).
        self._update_cutting_plane_slice_on_thread(self.view.cutting_plane_slice_index)

    def _update_cutting_plane_slice_on_thread(self, slice_index: int) -> None:
        """Refill the slice image with cube[z] and reposition the plane.

        ``slice_index`` is clamped to ``[0, nz-1]`` so a stale client
        index (e.g. after a resize that changed the channel range)
        never indexes out of bounds.
        """
        if self._cube_np is None or self._cutting_plane_slice_img is None:
            return
        z = max(0, min(self._nz - 1, int(slice_index)))
        if z == self._cutting_plane_slice_index:
            return   # idempotent
        self._cutting_plane_slice_index = z

        import vtk
        from vtk.util.numpy_support import numpy_to_vtk
        # Out of core the cube is not in memory: the plane is read from the
        # file at full resolution.
        slice2d = self._ooc.plane(z) if self._ooc is not None else self._cube_np[z]  # (ny, nx)
        flat = slice2d.ravel(order="C").astype(np.float32, copy=False)
        arr = numpy_to_vtk(flat, deep=True, array_type=vtk.VTK_FLOAT)
        arr.SetName("slice")
        self._cutting_plane_slice_img.GetPointData().SetScalars(arr)
        self._cutting_plane_slice_img.Modified()
        if self._cutting_plane_slice_colors is not None:
            self._cutting_plane_slice_colors.Modified()

        # Re-position the plane at z=slice_index in world space.
        if self._cutting_plane_source is not None:
            zf = float(z)
            self._cutting_plane_source.SetOrigin(-0.5, -0.5, zf)
            self._cutting_plane_source.SetPoint1(self._nx - 0.5, -0.5, zf)
            self._cutting_plane_source.SetPoint2(-0.5, self._ny - 0.5, zf)
            self._cutting_plane_source.Modified()
        self._place_regions_on_thread()   # the regions follow the channel
