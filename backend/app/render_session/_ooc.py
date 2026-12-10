"""Out-of-core volume rendering of a cube from its brick pyramid (issue #70).

A cube larger than ``VISIVO_RENDER_OUT_OF_CORE_BYTES`` is not loaded: the
session builds (or reuses) its brick pyramid (:mod:`app.brick_pyramid`) and
draws, for the current view, the blocks :func:`app.brick_lod.choose_nodes`
picks: fine where the view needs detail, coarse elsewhere, within
``VISIVO_RENDER_OOC_BUDGET_BYTES`` of GPU data and ``VISIVO_RENDER_OOC_MAX_BLOCKS``
blocks (each block is one ray-casting pass, about 5 ms per frame on a V100).

Each block is a ``vtkGPUVolumeRayCastMapper`` + ``vtkVolume`` sharing the
session's volume property; :class:`BlockVolumes` stands in for the single
mapper and volume of the in-core path, so the code that sets sampling, blend
mode and visibility does not change. Each block carries one ghost sample on
every side and its mapper is cropped to the region the block owns, so blocks of
different levels meet on the same plane, without gaps or overlaps. They are put
in back-to-front order (an octree traversal) before every frame, which
composites non-overlapping boxes correctly in Composite mode.

MIP and MinIP take an extremum along the whole ray, which separate passes
cannot combine (a near block's maximum would hide a larger one behind it), so in
those modes the view is one volume: the finest level that fits the budget.

The block set is chosen again when the view has changed and the user is not
dragging; the new blocks are read in the background of the frames (a time
budget per frame) and replace the old set only when all have arrived, so the
picture never shows holes or overlaps.
"""
from __future__ import annotations

import logging
import os
import time
from collections import OrderedDict
from dataclasses import dataclass

import numpy as np

from ..brick_lod import Camera, Node, PyramidLayout, choose_nodes, node_box, node_region

logger = logging.getLogger("visivo.render")

OOC_BYTES = int(os.environ.get("VISIVO_RENDER_OUT_OF_CORE_BYTES", str(6 * 1024 ** 3)))
OOC_BUDGET_BYTES = int(os.environ.get("VISIVO_RENDER_OOC_BUDGET_BYTES", str(2 * 1024 ** 3)))
OOC_MAX_BLOCKS = int(os.environ.get("VISIVO_RENDER_OOC_MAX_BLOCKS", "12"))
OOC_NODE = int(os.environ.get("VISIVO_RENDER_OOC_NODE", "256"))
# The coarse copy of the cube that outline, isosurface and percentiles use.
_PROXY_VOXELS = 256 ** 3
# Blocks own half-open boxes: the high face drawn this far (level-0 voxels) inside.
_FACE_EPS = 1e-3
# Time spent reading blocks per frame while a new set is loading.
_LOAD_SECONDS_PER_FRAME = 0.15
# Voxels of a block masked at a time (the boolean slab it needs, bytes).
_MASK_SLAB = 1 << 24


def wants_out_of_core(cube_bytes: int) -> bool:
    return cube_bytes > OOC_BYTES


def level0_pieces(pyramid, voxels: int = 8_000_000) -> list[np.ndarray]:
    """Whole level-0 bricks of an opened :class:`~app.brick_pyramid.BrickPyramid`
    (3-D, blanks as NaN, float32), drawn at random (seeded: the same bricks
    every time) among those that hold data; empty when none does. They keep
    the voxels' neighbours, which the default view's spikes-against-emission
    test needs (``noise_threshold.structured_defaults``)."""
    brick = pyramid.brick
    peaks = pyramid.stats(0)[1]
    cells = np.argwhere(np.isfinite(peaks))
    if not len(cells):
        return []
    count = min(len(cells), max(1, voxels // brick ** 3))
    rng = np.random.default_rng(0)
    chosen = cells[rng.choice(len(cells), size=count, replace=False)]
    data = pyramid._h5["level0/data"]  # noqa: SLF001 - the pyramid's own reader
    return [np.asarray(data[bz * brick:(bz + 1) * brick, by * brick:(by + 1) * brick,
                            bx * brick:(bx + 1) * brick], dtype=np.float32)
            for bz, by, bx in sorted(map(tuple, chosen))]


def flat_finite(pieces) -> np.ndarray:
    """The finite values of ``pieces`` as one flat float32 array (empty when
    there are none): the sample of :func:`level0_sample`."""
    parts = [p[np.isfinite(p)] for p in pieces]
    return np.concatenate(parts) if parts else np.empty(0, dtype=np.float32)


def level0_sample(pyramid, voxels: int = 8_000_000) -> np.ndarray:
    """Finite level-0 values of an opened pyramid, from the whole bricks of
    :func:`level0_pieces`. What the out-of-core session's default threshold
    and the VR page's reduced cube from the pyramid (``app.compute.reduced``)
    take their percentiles from."""
    return flat_finite(level0_pieces(pyramid, voxels))


@dataclass(frozen=True)
class WholeLevel:
    """A whole pyramid level as one block (MIP and MinIP)."""
    level: int


def _vtk_crop_planes(crop, origin, spacing: float, dims) -> tuple[float, ...]:
    """The cropping planes that make ``vtkGPUVolumeRayCastMapper`` draw exactly
    ``crop`` (x0, x1, y0, y1, z0, z1, world units).

    The mapper takes a plane p as a fraction of the samples' extent,
    (p - o) / ((n - 1) s), but draws it on the cells' extent, which is one
    sample longer and starts half a sample earlier: it draws up to
    d = o - s/2 + (p - o) n / (n - 1). Measured with VTK 9.3.1 (EGL, V100) and
    9.6.2; given ``crop`` itself, adjacent blocks overlapped by a sample and
    their faces showed as bright lines. The mapper includes both faces, so a
    ray lying exactly on a shared face would be drawn by both blocks: the
    boxes are half-open, the high plane at least ``_FACE_EPS`` inside. VTK keeps
    the planes as float32, so each is rounded there, the low one up and the
    high one strictly down (at large coordinates ``_FACE_EPS`` is below
    float32's resolution)."""
    def plane(d, o, n):
        return o + (d - o + spacing / 2) * (n - 1) / n if n > 1 else o

    planes = []
    for axis, n in enumerate(dims):
        o = origin[axis]
        lo = plane(crop[2 * axis], o, n)
        hi = plane(crop[2 * axis + 1] - _FACE_EPS, o, n)
        lo32 = np.float32(lo)
        if float(lo32) < lo:            # in float64: NumPy would compare in float32
            lo32 = np.nextafter(lo32, np.float32(np.inf))
        hi32 = np.float32(hi)
        if float(hi32) >= hi:
            hi32 = np.nextafter(hi32, np.float32(-np.inf))
        planes += [float(lo32), float(hi32)]
    return tuple(planes)


class BlockMask:
    """The default line mask (``app.line_mask``, issue #790) as the blocks of the
    view are drawn through it: ``mask`` (a boolean array on the cube's grid or a
    ``StridedMask`` of a decimated read) and ``fill``, the value the voxels
    outside it take, in the scale the blocks are drawn in. It is applied to a
    block when the block is uploaded, to a copy of it, so the cache keeps the
    values and no cube-sized array ever exists. Compared by what it draws
    (:attr:`signature`), not by its contents."""

    __slots__ = ("mask", "fill")

    def __init__(self, mask, fill: float) -> None:
        self.mask, self.fill = mask, float(np.float32(fill))

    @property
    def signature(self) -> tuple[int, float]:
        return id(self.mask), self.fill

    def apply(self, values: np.ndarray, origin, spacing: float) -> None:
        """Write ``fill`` into the voxels of ``values`` (3-D, in place) that lie
        outside the mask. ``origin`` (x, y, z) and ``spacing`` place it, in
        level-0 voxels, as a block's are (:meth:`BlockVolumes.replace`)."""
        from ..line_mask import mask_slabs  # noqa: PLC0415
        grid = (origin[2], origin[1], origin[0])
        for z0, z1, keep in mask_slabs(self.mask, values.shape, _MASK_SLAB, grid, spacing):
            np.copyto(values[z0:z1], np.float32(self.fill), where=~keep)


class BlockVolumes:
    """Several volume blocks behind the interface of one mapper and one volume.

    The session's code calls the methods it calls on a ``vtkGPUVolumeRayCastMapper``
    (sample distances, jittering, blend mode) and on a ``vtkVolume``
    (visibility); they are remembered and applied to every block, present and
    future."""

    def __init__(self, prop) -> None:
        self._prop = prop
        self._renderer = None
        self._blocks: dict = {}                   # key -> (image, mapper, volume)
        self._arrays: dict = {}                   # key -> the array VTK reads, kept alive
        self._order: list = []                    # keys in the order last drawn
        self._geometry: dict = {}                 # key -> (origin, spacing, dims, own crop)
        self._s = {"auto": 1, "image_sd": 1.0, "sample_d": 1.0, "jitter": 1,
                   "blend": "composite", "visible": 1, "user_matrix": None,
                   "to_image": 0}
        # The VR page's clipping box (set_crop), level-0 world units
        # (x0, x1, y0, y1, z0, z1), or None: intersected with each block's own.
        self._user_crop = None
        # The VR page's clipping plane (issue #369): vtkPlanes, world units, on every block.
        self._clip_planes: list = []
        # Drawn in log10 of the values (issue #328): the code of a value with
        # no logarithm (_common.log_floor), else None (drawn in values).
        self.log_floor: float | None = None
        # Drawn through the default line mask (issue #790): a BlockMask, or None.
        # The blocks shown are made with it (or without) and carry its signature.
        self.mask: BlockMask | None = None
        self._mask_of: dict = {}                  # key -> the signature it was made with

    def set_mask(self, mask: "BlockMask | None") -> bool:
        """Draw through ``mask`` (None: plain). The blocks shown are dropped when
        it is not what they were made with, to be made again from the cache at
        the next frame (no disk read); True then."""
        old = self.mask.signature if self.mask is not None else None
        new = mask.signature if mask is not None else None
        self.mask = mask
        if old == new and all(sig == new for sig in self._mask_of.values()):
            return False
        self.clear()
        return True

    # -- the mapper's interface ------------------------------------------
    def SetAutoAdjustSampleDistances(self, v):
        self._set("auto", int(v))

    def GetAutoAdjustSampleDistances(self):
        return self._s["auto"]

    def SetImageSampleDistance(self, v):
        self._set("image_sd", float(v))

    def GetImageSampleDistance(self):
        return self._s["image_sd"]

    def SetSampleDistance(self, v):
        self._set("sample_d", float(v))

    def GetSampleDistance(self):
        return self._s["sample_d"]

    def SetUseJittering(self, v):
        self._set("jitter", int(v))

    def SetBlendModeToMaximumIntensity(self):
        self._set("blend", "max")

    def SetBlendModeToMinimumIntensity(self):
        self._set("blend", "min")

    def SetBlendModeToComposite(self):
        self._set("blend", "composite")

    # -- the volume's interface ------------------------------------------
    def SetVisibility(self, v):
        self._set("visible", int(v))

    def GetVisibility(self):
        return self._s["visible"]

    def SetUserMatrix(self, m):
        # The spectral stretch of a stereo frame (_stereo.py): every block.
        self._set("user_matrix", m)

    def GetUserMatrix(self):
        return self._s["user_matrix"]

    # -- render to image (stereo frames, _stereo.py) ----------------------
    # A stereo frame takes its colour and the depth of the first sample above
    # the threshold from the mapper's render-to-image buffers. One mapper's
    # buffers hold only its own block, so stereo frames are drawn from one
    # block, a whole pyramid level (OutOfCoreCube.update with whole=True).
    def SetRenderToImage(self, v):
        self._set("to_image", int(v))

    def GetRenderToImage(self):
        return self._s["to_image"]

    def SetDepthImageScalarTypeToFloat(self):
        pass        # set on every block's mapper with its render to image

    def _single_mapper(self):
        if len(self._blocks) != 1:
            return None
        return next(iter(self._blocks.values()))[1]

    def GetColorImage(self, image):
        mapper = self._single_mapper()
        if mapper is not None:
            mapper.GetColorImage(image)

    def GetDepthImage(self, image):
        mapper = self._single_mapper()
        if mapper is not None:
            mapper.GetDepthImage(image)

    # -- the VR page's clipping plane (set_clip_plane, issue #369) ---------
    def set_clip_planes(self, planes: list) -> None:
        """Clip every block, present and future, with ``planes`` (vtkPlane, world
        units; none: no clipping)."""
        from ._clip_plane import set_mapper_planes  # noqa: PLC0415
        self._clip_planes = list(planes)
        for _, mapper, _ in self._blocks.values():
            set_mapper_planes(mapper, self._clip_planes)

    def drawn_sample(self):
        """``(array z, y, x, origin, spacing)`` of the one block drawn (a stereo
        frame's whole level), or None with several or none."""
        if len(self._blocks) != 1:
            return None
        key = next(iter(self._blocks))
        origin, spacing, (nx, ny, nz), _ = self._geometry[key]
        return self._arrays[key].reshape(nz, ny, nx), origin, spacing

    # -- the VR page's clipping box (set_crop) ----------------------------
    def set_user_crop(self, planes) -> None:
        """Crop every block, present and future, to ``planes`` (x0, x1, y0, y1,
        z0, z1: the box's faces in level-0 voxel coordinates, voxel i at i, as
        ``_pipeline.crop_planes`` gives them), or to its own region alone for
        None. A block wholly outside the box is hidden."""
        self._user_crop = None if planes is None else tuple(float(p) for p in planes)
        for key, (_, mapper, volume) in self._blocks.items():
            self._apply(mapper, volume, key)

    def _crop_of(self, key):
        """The block's drawn box: its own region, within the user's box. None
        when the two do not overlap."""
        own = self._geometry[key][3]
        if self._user_crop is None:
            return own
        out = []
        for axis in range(3):
            lo = max(own[2 * axis], self._user_crop[2 * axis])
            hi = min(own[2 * axis + 1], self._user_crop[2 * axis + 1])
            if not lo < hi:
                return None
            out += [lo, hi]
        return tuple(out)

    # -- blocks -----------------------------------------------------------
    @property
    def blend(self) -> str:
        return self._s["blend"]

    def attach(self, renderer) -> None:
        self._renderer = renderer
        for _, _, volume in self._blocks.values():
            renderer.AddVolume(volume)

    @property
    def nodes(self) -> set:
        return set(self._blocks)

    def replace(self, blocks: dict) -> None:
        """Show exactly ``blocks`` (key -> (array z,y,x, origin x,y,z, spacing,
        crop box x0,x1,y0,y1,z0,z1)); blocks already shown are kept as they are."""
        import vtk  # noqa: PLC0415
        from vtk.util.numpy_support import numpy_to_vtk  # noqa: PLC0415

        self._order = []
        for key in [k for k in self._blocks if k not in blocks]:
            image, _, volume = self._blocks.pop(key)
            # Detached explicitly: otherwise VTK's wrapper can keep the shared
            # array alive after the block is gone (seen with VTK 9.6.2).
            image.GetPointData().SetScalars(None)
            self._arrays.pop(key, None)
            self._mask_of.pop(key, None)
            self._geometry.pop(key, None)
            if self._renderer is not None:
                self._renderer.RemoveVolume(volume)
        for key, (array, origin, spacing, crop) in blocks.items():
            if key in self._blocks:
                continue
            nz, ny, nx = array.shape
            image = vtk.vtkImageData()
            image.SetDimensions(nx, ny, nz)
            image.SetSpacing(spacing, spacing, spacing)
            image.SetOrigin(*origin)
            # Shared with the cache, not copied: the block's data is never
            # changed after it is read, and a copy would double what a block
            # costs in memory (a whole level, in MIP).
            flat = np.ascontiguousarray(array, dtype=np.float32).ravel()
            if self.log_floor is not None:
                # Drawn in log10 (issue #328): a copy, the cache keeps the values.
                from ._common import to_log10  # noqa: PLC0415
                flat = to_log10(flat, self.log_floor)
            if self.mask is not None:
                # Through the default line mask (issue #790): written into a
                # copy, held only while the block is shown. A copy of the block,
                # never of the cube; the cache stays unmasked for the switch.
                if np.shares_memory(flat, array):
                    flat = flat.copy()
                self.mask.apply(flat.reshape(nz, ny, nx), origin, spacing)
            self._mask_of[key] = self.mask.signature if self.mask is not None else None
            self._arrays[key] = flat
            scalars = numpy_to_vtk(flat, deep=False, array_type=vtk.VTK_FLOAT)
            scalars.SetName("intensity")
            image.GetPointData().SetScalars(scalars)
            mapper = vtk.vtkGPUVolumeRayCastMapper()
            mapper.SetInputData(image)
            # Draw only the region the block owns (within the VR page's box,
            # if any: _apply); the ghost samples outside it are there for
            # interpolation up to its faces.
            self._geometry[key] = (tuple(origin), float(spacing), (nx, ny, nz), tuple(crop))
            mapper.SetCropping(1)
            mapper.SetCroppingRegionFlagsToSubVolume()
            volume = vtk.vtkVolume()
            volume.SetMapper(mapper)
            volume.SetProperty(self._prop)
            self._blocks[key] = (image, mapper, volume)
            if self._clip_planes:
                from ._clip_plane import set_mapper_planes  # noqa: PLC0415
                set_mapper_planes(mapper, self._clip_planes)
            self._apply(mapper, volume, key)
            if self._renderer is not None:
                self._renderer.AddVolume(volume)

    def draw_in_order(self, keys: list) -> None:
        """Draw the blocks in ``keys`` order (the first is drawn first).

        The renderer's prop collection is reordered directly:
        ``RemoveVolume`` would release each block's GPU textures, so every
        frame would upload them again."""
        if self._renderer is None or len(self._blocks) < 2 or keys == self._order:
            return
        props = self._renderer.GetViewProps()
        for key in keys:
            volume = self._blocks[key][2]
            props.RemoveItem(volume)
            props.AddItem(volume)
        self._order = list(keys)

    def clear(self) -> None:
        self.replace({})

    def _set(self, key, value) -> None:
        self._s[key] = value
        for block, (_, mapper, volume) in self._blocks.items():
            self._apply(mapper, volume, block)

    def _apply(self, mapper, volume, key) -> None:
        s = self._s
        mapper.SetAutoAdjustSampleDistances(s["auto"])
        if not s["auto"]:
            mapper.SetImageSampleDistance(s["image_sd"])
            mapper.SetSampleDistance(s["sample_d"])
        mapper.SetUseJittering(s["jitter"])
        {"max": mapper.SetBlendModeToMaximumIntensity,
         "min": mapper.SetBlendModeToMinimumIntensity,
         "composite": mapper.SetBlendModeToComposite}[s["blend"]]()
        if hasattr(mapper, "SetRenderToImage") and bool(mapper.GetRenderToImage()) != bool(s["to_image"]):
            mapper.SetRenderToImage(s["to_image"])
            if s["to_image"]:
                mapper.SetDepthImageScalarTypeToFloat()
        volume.SetUserMatrix(s["user_matrix"])
        crop = self._crop_of(key)
        if crop is not None:
            origin, spacing, dims, _ = self._geometry[key]
            planes = _vtk_crop_planes(crop, origin, spacing, dims)
            if tuple(mapper.GetCroppingRegionPlanes()) != planes:
                mapper.SetCroppingRegionPlanes(*planes)
        volume.SetVisibility(s["visible"] if crop is not None else 0)


class OutOfCoreCube:
    """The pyramid of the session's cube, the coarse proxy, and the blocks
    of the current view."""

    def __init__(self, dataset_path: str, hdu: int, session_id: str) -> None:
        from ..brick_pyramid import BrickPyramid, StalePyramid, build_pyramid, default_pyramid_path  # noqa: PLC0415

        self.dataset_path, self.hdu, self.session_id = dataset_path, hdu, session_id
        path = default_pyramid_path(dataset_path, hdu)
        pyramid = None
        if path.exists():
            try:
                pyramid = BrickPyramid(path, source=dataset_path)
            except (StalePyramid, ValueError, OSError) as exc:
                logger.warning("[render-session %s] pyramid %s unusable (%s): rebuilding",
                               session_id, path, exc)
        if pyramid is None:
            t0 = time.time()
            logger.info("[render-session %s] building the brick pyramid of %s",
                        session_id, dataset_path)
            build_pyramid(dataset_path, path, hdu=hdu)
            logger.info("[render-session %s] pyramid built in %.0f s", session_id, time.time() - t0)
            pyramid = BrickPyramid(path, source=dataset_path)
        self.pyramid = pyramid
        self.layout = PyramidLayout.of(pyramid)
        self.shape = pyramid.shape(0)                         # (z, y, x)
        lo, hi = pyramid.stats(0)
        finite_lo, finite_hi = lo[np.isfinite(lo)], hi[np.isfinite(hi)]
        self.vmin = float(finite_lo.min()) if finite_lo.size else 0.0
        self.vmax = float(finite_hi.max()) if finite_hi.size else 1.0
        self.blocks: BlockVolumes | None = None
        self._cache: OrderedDict = OrderedDict()   # key -> (array, origin, spacing, crop)
        self._cache_bytes = 0
        self._view_key = None
        self._target: list = []
        self._source = None
        self._whole_side: int | None = None     # the 3-D texture side of the stereo block
        self.proxy_grid: tuple[tuple[float, float, float], float] | None = None
        self._closed = False

    # -- the coarse proxy ---------------------------------------------------
    def proxy(self) -> tuple[np.ndarray, tuple[float, float, float], float]:
        """The finest level of at most ``_PROXY_VOXELS`` voxels, with blank
        voxels set to the cube's minimum (as the in-core path does), its origin
        and spacing in level-0 voxels."""
        level = next(level for level in range(self.pyramid.levels)
                     if int(np.prod(self.pyramid.shape(level))) <= _PROXY_VOXELS)
        data = self.pyramid._h5[f"level{level}/data"][...]
        data = np.where(np.isfinite(data), data, np.float32(self.vmin)).astype(np.float32)
        spacing = float(2 ** level)
        offset = (spacing - 1.0) / 2.0
        self.proxy_grid = ((offset, offset, offset), spacing)
        return data, (offset, offset, offset), spacing

    # -- the decimated read the default line mask is searched on -----------------
    def strided_read(self, stride: int) -> np.ndarray | None:
        """Every ``stride``-th voxel of the cube along each axis (float32, blanks
        NaN), read from the pyramid's level 0 a tile of bricks at a time: the
        grid of ``cube[::s, ::s, ::s]`` the desktop's local preview searches
        (``line_mask.preview_stride``), at a few tens of MB of memory a tile
        beyond the result. A coarse level would not do: it is the mean of
        ``2**level`` voxels per side, with a smaller noise than the preview's
        samples, so the search could decide otherwise than Local does. None when
        the session closed meanwhile."""
        stride = max(1, int(stride))
        data = self.pyramid._h5["level0/data"]  # noqa: SLF001 - the pyramid's own reader
        shape = tuple(int(n) for n in self.shape)
        out = np.empty(tuple(-(-n // stride) for n in shape), dtype=np.float32)
        # Tiles of whole bricks (a multiple of the stride, so the samples fall on
        # the cube's own grid): the file's lock is let go between them, and the
        # frames' block reads are not kept waiting for the whole cube.
        step = stride * -(-self.pyramid.brick // stride)
        for z0 in range(0, shape[0], step):
            for y0 in range(0, shape[1], step):
                if self._closed:
                    return None
                tile = data[z0:z0 + step:stride, y0:y0 + step:stride, ::stride]
                out[z0 // stride:z0 // stride + tile.shape[0],
                    y0 // stride:y0 // stride + tile.shape[1]] = tile
        return out

    # -- a sample of the full-resolution values ----------------------------
    def sample(self, voxels: int = 8_000_000) -> np.ndarray:
        """Finite level-0 values from whole bricks drawn at random among those
        that hold data, for the percentiles (threshold, slice range): the
        proxy's averages have a narrower spread than the cube's voxels."""
        return self.sample_and_pieces(voxels)[0]

    def sample_and_pieces(self, voxels: int = 8_000_000) -> tuple[np.ndarray, list[np.ndarray]]:
        """:meth:`sample` and the bricks it comes from (3-D, with their
        neighbours), read once."""
        pieces = level0_pieces(self.pyramid, voxels)
        out = flat_finite(pieces)
        return (out if out.size else np.array([self.vmin], dtype=np.float32)), pieces

    # -- the full-resolution plane for the cutting plane ---------------------
    def plane(self, z: int) -> np.ndarray:
        """Channel ``z`` at full resolution, read from the FITS file (a plane is
        contiguous there; from the pyramid it would cost a whole row of
        bricks)."""
        if self._source is None:
            from ..brick_pyramid import _SourceCube  # noqa: PLC0415
            self._source = _SourceCube(self.dataset_path, self.hdu, 1 << 62)
        _, ny, nx = self.shape
        plane = np.array(self._source.block(z, z + 1, 0, ny, 0, nx)[0], dtype=np.float32)
        # Blanks as the in-memory cube has them (the minimum): the slice's
        # colours would otherwise give NaN and infinities colours of their own.
        plane[~np.isfinite(plane)] = self.vmin
        return plane

    # -- choosing and loading blocks ------------------------------------------
    def update(self, renderer, window_size, threshold, interactive: bool,
               whole: bool = False) -> bool:
        """Choose the blocks for the current view (not while dragging) and read
        some of the missing ones; True when more remain to read, so the caller
        renders again. ``threshold``: blocks whose values all lie below it are
        left out (Composite only). ``whole``: one block, the finest level that
        fits the budget, whatever the view (the headset's stereo frames)."""
        if self.blocks is None:
            return False
        cam = renderer.GetActiveCamera()
        if interactive and not whole:
            # The set stays while dragging; the drawing order follows the eye.
            self._sort(cam.GetPosition())
            return False
        w, h = (int(window_size[0]) or 1, int(window_size[1]) or 1)
        blend = self.blocks.blend
        # Everything the frustum the blocks are chosen by depends on: a roll
        # (view up) or a new near/far plane shows other blocks.
        # The stereo block depends on the GPU's 3-D texture side too: a side
        # read only after the first pose chooses the level again.
        key = ("whole", self._whole_side) if whole else (
               tuple(round(v, 3) for v in cam.GetPosition()),
               tuple(round(v, 3) for v in cam.GetFocalPoint()),
               tuple(round(v, 4) for v in cam.GetViewUp()),
               tuple(round(v, 3) for v in cam.GetClippingRange()),
               round(cam.GetViewAngle(), 3), int(cam.GetParallelProjection()),
               round(cam.GetParallelScale(), 3), round(cam.GetWindowCenter()[1], 4),
               w, h, threshold, blend)
        if key != self._view_key:
            self._view_key = key
            budget = OOC_BUDGET_BYTES // 4
            if whole or blend != "composite":
                try:
                    self._target = [self._whole_level(budget, self._whole_side if whole else None)]
                except ValueError as exc:
                    logger.warning("[render-session %s] %s", self.session_id, exc)
                    return False
            else:
                planes = [0.0] * 24
                cam.GetFrustumPlanes(w / h, planes)
                camera = Camera(
                    position=tuple(cam.GetPosition()), viewport_height_px=h,
                    view_angle=cam.GetViewAngle(),
                    parallel_scale=cam.GetParallelScale() if cam.GetParallelProjection() else None,
                    planes=[tuple(planes[i:i + 4]) for i in range(0, 24, 4)],
                    direction=tuple(cam.GetDirectionOfProjection()))
                try:
                    # halo=1: each block is uploaded with a ghost sample per side.
                    self._target = choose_nodes(self.layout, camera, budget_voxels=budget,
                                                node_size=OOC_NODE, threshold=threshold,
                                                max_nodes=OOC_MAX_BLOCKS, halo=1)
                except ValueError as exc:
                    logger.warning("[render-session %s] %s", self.session_id, exc)
                    return False
        missing = [k for k in self._target if k not in self._cache]
        deadline = time.perf_counter() + _LOAD_SECONDS_PER_FRAME
        for k in missing:
            if time.perf_counter() > deadline:
                break
            self._load(k)
        if any(k not in self._cache for k in self._target):
            self._sort(cam.GetPosition())
            return True
        if set(self._target) != self.blocks.nodes:
            self.blocks.replace({k: self._cache[k] for k in self._target})
        self._sort(cam.GetPosition())
        return False

    def show_whole_level(self, renderer, window_size, max_side: int | None = None) -> int:
        """Show the finest level that fits the budget as one block, reading it
        now if it is not shown yet, and return it: what a stereo frame is
        drawn from (its colour and depth come from one mapper's render to
        image). ``max_side``: the GPU's largest 3-D texture side, which every
        axis of the block (ghosts included) must fit. ValueError when no level
        fits (no stereo frames can come from this cube); RuntimeError when the
        level could not be shown this time (a frame may be asked again)."""
        level = self._whole_level(OOC_BUDGET_BYTES // 4, max_side).level
        if self.whole_level != level:
            t0 = time.perf_counter()
            self._whole_side = max_side
            while self.update(renderer, window_size, None, interactive=False, whole=True):
                pass
            logger.info("[render-session %s] stereo: level %d of %d shown whole in %.2f s "
                        "(3-D texture side %s)", self.session_id, level, len(self.layout.shapes),
                        time.perf_counter() - t0, max_side)
        if self.whole_level != level:
            raise RuntimeError(f"pyramid level {level} could not be shown for stereo frames")
        return level

    @property
    def whole_level(self) -> int | None:
        """The level shown as one whole block (MIP, MinIP, stereo frames), or
        None when blocks of the view are shown."""
        nodes = self.blocks.nodes if self.blocks is not None else set()
        if len(nodes) == 1:
            (key,) = nodes
            if isinstance(key, WholeLevel):
                return key.level
        return None

    def _whole_level(self, budget_voxels: int, max_side: int | None = None) -> WholeLevel:
        """The finest level that fits the budget as one block, ghosts included,
        and, with ``max_side``, the GPU's 3-D texture side on every axis."""
        for level, shape in enumerate(self.layout.shapes):
            padded = [n + 2 for n in shape]
            if int(np.prod(padded)) <= budget_voxels and (max_side is None or max(padded) <= max_side):
                return WholeLevel(level)
        raise ValueError(f"no level of the cube fits the budget ({budget_voxels} voxels"
                         + (f", {max_side} per side" if max_side else "") + ") as one block")

    def _sort(self, eye) -> None:
        """Back to front by an octree traversal: from the top level down, the
        siblings farthest from the eye's cell come first along x, then y, then
        z. For boxes of a hierarchical partition this is a correct visibility
        order (distance between centres is not, for boxes of different sizes)."""
        keys = [k for k in self.blocks.nodes if isinstance(k, Node)]
        if len(keys) < 2:
            return
        top = len(self.layout.shapes) - 1
        ex, ey, ez = (float(v) for v in eye)

        def path(node: Node):
            out = []
            for level in range(top, node.level - 1, -1):
                shift = level - node.level
                cell = OOC_NODE * 2 ** level          # level-0 voxels per cell
                # Cell k spans [k*cell - 0.5, (k+1)*cell - 0.5) in world units.
                out.append(tuple(-abs((i >> shift) - np.floor((e + 0.5) / cell))
                                 for i, e in ((node.ix, ex), (node.iy, ey), (node.iz, ez))))
            return out

        self.blocks.draw_in_order(sorted(keys, key=path))

    def _region(self, key):
        """(level, (z, y, x) slices at that level, level-0 lower and upper
        corners (x, y, z))."""
        if isinstance(key, Node):
            lo, hi = node_box(self.layout, OOC_NODE, key)
            return key.level, node_region(self.layout, OOC_NODE, key), lo, hi
        nz, ny, nx = self.layout.shapes[key.level]
        z0, y0, x0 = self.shape
        return (key.level, (slice(0, nz), slice(0, ny), slice(0, nx)),
                np.zeros(3), np.array([x0, y0, z0], dtype=float))

    def _load(self, key) -> None:
        """Read a block with one ghost sample on every side (repeating the edge
        at the cube's border) and the crop box of the region it owns: voxel i
        spans [i - 0.5, i + 0.5] in level-0 units, clipped to the cube's
        sample range [0, n - 1] as in the in-core path. Blank voxels are set to
        the cube's minimum, as in the in-core path."""
        level, (zs, ys, xs), lo, hi = self._region(key)
        data = self.pyramid.read_region(level, (zs, ys, xs), ghost=1, edge="repeat")
        np.copyto(data, np.float32(self.vmin), where=~np.isfinite(data))
        spacing = float(2 ** level)
        offset = (spacing - 1.0) / 2.0
        origin = tuple((r.start - 1) * spacing + offset for r in (xs, ys, zs))
        n0 = (self.shape[2], self.shape[1], self.shape[0])
        crop = []
        for a, b, n in zip(lo, hi, n0):
            crop += [max(float(a) - 0.5, 0.0), min(float(b) - 0.5, float(n - 1))]
        self._cache[key] = (data, origin, spacing, tuple(crop))
        self._cache_bytes += data.nbytes
        # Bounded by twice the budget: the shown set and the one loading
        # (each within the budget, ghosts included).
        while self._cache_bytes > 2 * OOC_BUDGET_BYTES and len(self._cache) > 1:
            old, (array, *_rest) = next(iter(self._cache.items()))
            if old in self._target or (self.blocks and old in self.blocks.nodes):
                self._cache.move_to_end(old)
                if all(k in self._target or (self.blocks and k in self.blocks.nodes) for k in self._cache):
                    break
                continue
            self._cache.pop(old)
            self._cache_bytes -= array.nbytes

    def close(self) -> None:
        if self.blocks is not None:
            self.blocks.clear()
        self.release_files()

    def release_files(self) -> None:
        """Close the pyramid and the source file only, leaving the VTK
        blocks alone: for a close from a thread that may not touch them."""
        self._closed = True             # a decimated read in progress stops
        if self._source is not None:
            self._source.close()
        self.pyramid.close()
