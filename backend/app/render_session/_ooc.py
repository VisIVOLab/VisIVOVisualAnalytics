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

The headset's stereo frames (``_stereo.py``) use the same blocks, chosen by the
head's pose instead of the desktop camera (:meth:`OutOfCoreCube.show_stereo`,
issue #895): the crop and the view centre get the budget, the whole level is
shown while a finer set loads, and each eye composites its blocks' render-to-
image colour and nearest depth (``BlockVolumes.drawn_mappers``).
"""
from __future__ import annotations

import logging
import os
import time
from collections import OrderedDict
from dataclasses import dataclass

import numpy as np

from ..brick_lod import Camera, Content, Focus, Node, PyramidLayout, choose_nodes, node_box, node_region
from ..region_level import box_bytes, finest_box_level

logger = logging.getLogger("visivo.render")

OOC_BYTES = int(os.environ.get("VISIVO_RENDER_OUT_OF_CORE_BYTES", str(6 * 1024 ** 3)))
OOC_BUDGET_BYTES = int(os.environ.get("VISIVO_RENDER_OOC_BUDGET_BYTES", str(2 * 1024 ** 3)))
#: The largest 3-D float texture a software OpenGL (Mesa llvmpipe) takes. Above about 1.8 GiB its
#: proxy allocation fails, VTK logs "Capabilities check via proxy texture 3D allocation failed" and
#: the volume draws blank (frames of black, no depth) instead of raising; measured with Mesa 22.3
#: (issue #940). 1.5 GiB keeps clear of it.
SOFTWARE_GL_BUDGET_BYTES = 3 * 1024 ** 3 // 2
_SOFTWARE_RENDERERS = ("llvmpipe", "softpipe", "swrast")


def limit_budget_for_renderer(renderer: str) -> bool:
    """Cap the GPU budget at what a software OpenGL can allocate as one texture
    (``renderer``: the context's "OpenGL renderer string"). A whole level, or a
    block, over the cap would draw as a blank frame, so the finer one is not
    chosen however large the operator set ``VISIVO_RENDER_OOC_BUDGET_BYTES``.
    True when the cap lowered the budget."""
    global OOC_BUDGET_BYTES
    if not any(name in renderer.lower() for name in _SOFTWARE_RENDERERS):
        return False
    if OOC_BUDGET_BYTES <= SOFTWARE_GL_BUDGET_BYTES:
        return False
    logger.warning("[render-session] software OpenGL (%s): GPU budget %d MiB lowered to %d MiB "
                   "(its 3-D textures fail above about 1.8 GiB)", renderer,
                   OOC_BUDGET_BYTES >> 20, SOFTWARE_GL_BUDGET_BYTES >> 20)
    OOC_BUDGET_BYTES = SOFTWARE_GL_BUDGET_BYTES
    return True


OOC_MAX_BLOCKS = int(os.environ.get("VISIVO_RENDER_OOC_MAX_BLOCKS", "12"))
OOC_NODE = int(os.environ.get("VISIVO_RENDER_OOC_NODE", "256"))
# The coarse copy of the cube that outline, isosurface and percentiles use.
_PROXY_VOXELS = 256 ** 3
# Blocks own half-open boxes: the high face drawn this far (level-0 voxels) inside.
_FACE_EPS = 1e-3
# Time spent reading blocks per frame while a new set is loading.
_LOAD_SECONDS_PER_FRAME = 0.15
# The headset's blocks (issue #895). Off with VISIVO_XR_BLOCKS=0: the stereo
# frames then come from one whole level, as before.
STEREO_BLOCKS = os.environ.get("VISIVO_XR_BLOCKS", "1") != "0"
# A stereo block is one ray-casting pass per eye and one image read back each.
STEREO_MAX_BLOCKS = int(os.environ.get("VISIVO_XR_MAX_BLOCKS", "8"))
# A node whose children do not all fit the budget is refined only where they hold
# something above the opacity ramp, the rest staying at the node's level as parts
# of it (issue #926, ``brick_lod.Content.split``). VISIVO_XR_PARTIAL_SPLIT=0: the
# node stays whole, as with the content weight alone.
STEREO_PARTIAL_SPLIT = os.environ.get("VISIVO_XR_PARTIAL_SPLIT", "1") != "0"
# Hysteresis. A new block set is chosen only when the view is still (it moved
# less than STILL since the previous pose) and has moved more than MOVE since
# the set was chosen: degrees of the view axis, or a fraction of the cube's
# longest side for the eye's position. The page sends poses only while the
# head is still or slow, so a pose that arrives is already slow.
STEREO_STILL_DEG, STEREO_STILL_FRAC = 1.0, 0.01
STEREO_MOVE_DEG, STEREO_MOVE_FRAC = 4.0, 0.03
# A pose that comes this long after the previous one is still, whatever it
# moved since: the page sends a pose only when the head changes, so a head that
# settled sends nothing, and a page that does not ask again (one from before
# #895) must still get its finer set.
STEREO_STILL_SECONDS = 0.4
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


@dataclass(frozen=True)
class RegionBlock:
    """A box of one pyramid level as one block: the crop at the finest level
    that fits (MIP and MinIP of a stereo frame, issue #895). ``box`` is
    inclusive, (x0, x1, y0, y1, z0, z1) in voxels of the level
    (:func:`app.region_level.finest_box_level`)."""
    level: int
    box: tuple[int, int, int, int, int, int]


@dataclass(frozen=True)
class StereoView:
    """What the headset's pose asks of the blocks: the centre eye's camera with
    the frusta of both eyes, where the view centre is, the crop box in
    level-0 voxels (or None), the opacity floor of the transfer function
    (blocks wholly below it are left out), where it saturates (``top``: a
    node's content above the ramp weighs its refinement, see
    :class:`app.brick_lod.Content`), and whether the blend is Composite
    (a set of blocks) or MIP/MinIP (one region)."""
    camera: Camera
    focus: Focus
    clip_box: tuple[float, float, float, float, float, float] | None
    floor: float | None
    composite: bool
    # The page's clipping plane draws its section from one block's samples
    # (``BlockVolumes.drawn_sample``): the whole level is drawn then.
    whole_only: bool = False
    top: float | None = None
    log: bool = False                # the opacity ramp is on log10 of the values

    @property
    def content(self) -> Content | None:
        """How the choice weighs a node's content above the opacity ramp (None
        without a floor: MIP and MinIP draw no set of blocks)."""
        if self.floor is None:
            return None
        return Content(self.floor, self.floor if self.top is None else self.top,
                       split=STEREO_PARTIAL_SPLIT,
                       log=self.log and self.top is not None and 0.0 < self.floor < self.top)


@dataclass(frozen=True)
class StereoInfo:
    """What a stereo frame is drawn from, for its header (``"volume"``)."""
    level_min: int
    level_max: int
    blocks: int
    bytes_read: int          # block data read from the pyramid for this frame
    refining: bool           # a finer set is still loading: ask again

    def header(self, levels: int) -> dict:
        return {"out_of_core": True, "level": self.level_min, "levels": levels,
                "level_range": [self.level_min, self.level_max], "blocks": self.blocks,
                "bytes_read": self.bytes_read, "refining": self.refining}


#: The size of one slab of a ray-traced inset's region read: the unit of its cancellation.
RAYTRACE_SLAB_BYTES = 256 << 20


@dataclass
class RaytraceRegion:
    """A box of the pyramid's finest level that fits the CPU budget, as the
    ray-traced inset reads it (issue #896): ``array`` (z, y, x) float32 as
    drawn (blanks at the minimum, log10, mask), the level-0 position of its
    first sample ``origin`` (x, y, z) and the distance between samples
    ``spacing`` (``2^level``), the inclusive ``box`` of the level it holds
    (without the ghost sample on each side) and what it was made for."""
    key: tuple
    array: np.ndarray
    origin: tuple[float, float, float]
    spacing: float
    level: int
    box: tuple[int, ...]
    cached: bool = False
    read_ms: float = 0.0


def _frusta(camera: Camera) -> list:
    return [camera.planes, *camera.more_planes] if camera.planes else []


def view_moved(a: Camera, b: Camera, angle_deg: float, extent_frac: float, extent: float) -> bool:
    """Whether the view axis turned more than ``angle_deg``, a frustum plane
    turned by more than that (a roll of the head, a change of the field of
    view: the axis and the eye do not change then), or the eye moved more than
    ``extent_frac`` of ``extent`` (level-0 voxels) from ``a`` to ``b``."""
    def angle(u, v) -> float:
        u, v = np.asarray(u, dtype=float), np.asarray(v, dtype=float)
        cos = float(np.clip(np.dot(u, v) / (np.linalg.norm(u) * np.linalg.norm(v)), -1.0, 1.0))
        return float(np.degrees(np.arccos(cos)))

    if angle(a.direction, b.direction) > angle_deg:
        return True
    fa, fb = _frusta(a), _frusta(b)
    if len(fa) != len(fb) or any(angle(pa[:3], pb[:3]) > angle_deg
                                 for ga, gb in zip(fa, fb) for pa, pb in zip(ga, gb)):
        return True
    shift = np.asarray(b.position, dtype=float) - np.asarray(a.position, dtype=float)
    return float(np.linalg.norm(shift)) > extent_frac * extent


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
                   "to_image": 0, "per_block": False}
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
        self._s["per_block"] = False
        self._set("sample_d", float(v))

    def set_block_sample_distance(self, v):
        """The ray step in voxels of each block's own level: a block of level l
        steps ``v * 2^l`` (level-0 voxels), so blocks of different levels are
        sampled alike per voxel drawn (a stereo frame's step, issue #895)."""
        self._s["per_block"] = True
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
    # buffers hold only its own block: the frame reads each drawn block's
    # (drawn_mappers) and combines them, per eye, in _stereo.composite_blocks
    # (colour, back to front) and nearest_depth (the nearest first hit).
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

    def drawn_mappers(self) -> list:
        """The mappers of the blocks drawn (visible and inside the page's box),
        back to front in the order last set (:meth:`draw_in_order`)."""
        keys = [k for k in self._order if k in self._blocks]
        keys += [k for k in self._blocks if k not in keys]
        return [self._blocks[k][1] for k in keys
                if self._s["visible"] and self._crop_of(k) is not None]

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

    def drawn_values(self, array: np.ndarray, origin, spacing: float,
                     own: bool = False) -> np.ndarray:
        """The values of a block as they are drawn, flat float32: in log10
        when the volume is drawn so (issue #328; a copy, the cache keeps the
        values) and through the default line mask (issue #790; written into a
        copy, held only while the block is shown, so the cache stays unmasked
        for the switch). ``own``: ``array`` is the caller's to write in place
        (the ray-traced inset's region, issue #896), so no copy is made for the
        mask. The one rule the GPU blocks and the CPU's ray marcher share."""
        flat = np.ascontiguousarray(array, dtype=np.float32).ravel()
        if self.log_floor is not None:
            from ._common import to_log10  # noqa: PLC0415
            flat = to_log10(flat, self.log_floor)
        if self.mask is not None:
            if not own and np.shares_memory(flat, array):
                flat = flat.copy()
            self.mask.apply(flat.reshape(array.shape), origin, spacing)
        return flat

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
            flat = self.drawn_values(array, origin, spacing)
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
            mapper.SetSampleDistance(s["sample_d"] * (self._geometry[key][1] if s["per_block"] else 1.0))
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
        self.bytes_read = 0                     # block data read from the pyramid, ghosts included
        # The headset's blocks (show_stereo): whether the set on show was chosen
        # for a pose, the pose it was chosen for, the previous pose, and what
        # the choice depended on besides the pose.
        self._stereo_owned = False
        self._stereo_baseline: int | None = None
        self._stereo_chosen: Camera | None = None
        self._stereo_last: Camera | None = None
        self._stereo_last_t = 0.0
        self._stereo_key = None
        # The region the ray-traced inset reads, kept while the next inset
        # asks for the same one (raytrace_region); at most one.
        self._rt_region: RaytraceRegion | None = None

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
        if not whole:
            self._stereo_owned = False       # the mono view chooses its own blocks again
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

    # -- the headset's blocks (issue #895) -----------------------------------
    def show_stereo(self, renderer, window_size, view: StereoView, max_side: int | None = None) -> StereoInfo:
        """Show the blocks a stereo frame is drawn from, for the headset's
        pose ``view``, and say which they are.

        The whole level that fits the budget (:meth:`show_whole_level`) is
        shown first and stays until a finer set is read: a frame is never
        waiting for blocks. A set is chosen again only when the view is still
        and has moved beyond a threshold since the last choice (so head
        jitter reads nothing), or when the crop or the opacity floor changed.
        Composite: :func:`app.brick_lod.choose_nodes` with the crop as clip
        box and the view centre as focus, in at most ``STEREO_MAX_BLOCKS``
        blocks; MIP and MinIP: one block, the crop at the finest level that
        fits (:func:`app.region_level.finest_box_level`), or the whole level
        without a crop. Missing blocks are read for at most
        ``_LOAD_SECONDS_PER_FRAME`` per call; ``refining`` in the answer asks
        the caller to come again. ValueError when no level fits (as
        :meth:`show_whole_level`); RuntimeError when the whole level cannot be shown."""
        read0 = self.bytes_read
        budget = OOC_BUDGET_BYTES // 4
        baseline = self._whole_level(budget, max_side).level
        if not self._stereo_owned or self._stereo_baseline != baseline:
            self.show_whole_level(renderer, window_size, max_side)
            self._stereo_owned, self._stereo_baseline = True, baseline
            self._stereo_chosen = self._stereo_last = self._stereo_key = None
        self._whole_side = max_side
        if STEREO_BLOCKS:
            extent = float(max(self.shape))
            # The eye's resolution too: the blocks are chosen against the pixels a voxel covers.
            key = (view.composite, view.clip_box, view.floor, view.top, view.log, view.whole_only,
                   view.camera.viewport_height_px)
            moved = self._stereo_chosen is None or view_moved(
                self._stereo_chosen, view.camera, STEREO_MOVE_DEG, STEREO_MOVE_FRAC, extent)
            now = time.monotonic()
            still = (self._stereo_last is None or now - self._stereo_last_t >= STEREO_STILL_SECONDS
                     or not view_moved(self._stereo_last, view.camera, STEREO_STILL_DEG,
                                       STEREO_STILL_FRAC, extent))
            self._stereo_last, self._stereo_last_t = view.camera, now
            deferred = moved and not still and key == self._stereo_key
            if key != self._stereo_key or (moved and still):
                self._stereo_key, self._stereo_chosen = key, view.camera
                self._target = self._stereo_target(view, WholeLevel(baseline), budget, max_side)
                self._view_key = ("stereo",)      # the mono view chooses again afterwards
                if (not all(k in self._cache for k in self._target)
                        and not self._covers(self.blocks.nodes, self._target)):
                    # What is on show was culled for another view or crop and
                    # would leave holes (or nothing) in this one: the whole
                    # level meanwhile.
                    self._show_baseline(WholeLevel(baseline))
            deadline = time.perf_counter() + _LOAD_SECONDS_PER_FRAME
            for k in self._target:
                if k not in self._cache and time.perf_counter() <= deadline:
                    self._load(k)
            if all(k in self._cache for k in self._target):
                if set(self._target) != self.blocks.nodes:
                    self.blocks.replace({k: self._cache[k] for k in self._target})
        keys = self.blocks.nodes
        levels = [k.level for k in keys]
        # Asked again while blocks load, and while a choice waits for the head
        # to be still (the page sends no pose of a view that does not change).
        refining = STEREO_BLOCKS and (deferred or any(k not in self._cache for k in self._target))
        return StereoInfo(min(levels), max(levels), len(keys), self.bytes_read - read0, refining)

    def _covers(self, shown, target) -> bool:
        """Whether the blocks ``shown`` cover every block of ``target`` (boxes
        in level-0 voxels; the shown blocks do not overlap each other)."""
        boxes = [self._region(k)[2:] for k in shown]
        for key in target:
            lo, hi = self._region(key)[2:]
            volume = float(np.prod(hi - lo))
            inter = sum(float(np.prod(np.clip(np.minimum(hi, h) - np.maximum(lo, l), 0, None)))
                        for l, h in boxes)
            if inter < volume - 1e-6:
                return False
        return True

    def _show_baseline(self, baseline: WholeLevel) -> None:
        # The entry load gives back: reading it may evict it from the cache at once.
        entry = self._cache.get(baseline) or self._load(baseline)
        self.blocks.replace({baseline: entry})

    def _stereo_target(self, view: StereoView, baseline: WholeLevel, budget: int,
                       max_side: int | None) -> list:
        """The blocks to show for ``view``; the whole level when no finer set
        can be chosen."""
        if view.whole_only:
            return [baseline]
        if view.composite:
            try:
                # halo=1: each block is uploaded with a ghost sample per side.
                nodes = choose_nodes(self.layout, view.camera, budget_voxels=budget,
                                     node_size=OOC_NODE, threshold=view.floor,
                                     max_nodes=STEREO_MAX_BLOCKS, halo=1,
                                     clip_box=view.clip_box, focus=view.focus,
                                     content=view.content, max_side=max_side)
            except ValueError as exc:
                logger.warning("[render-session %s] stereo blocks: %s", self.session_id, exc)
                return [baseline]
            # Blocks only where they show something finer than the whole level
            # (a budget split into nodes with ghosts may not reach its level).
            return nodes if nodes and min(n.level for n in nodes) < baseline.level else [baseline]
        if view.clip_box is None:
            return [baseline]
        hit = finest_box_level(view.clip_box, self.layout.shapes, budget, 1, max_side)
        return [RegionBlock(*hit)] if hit is not None and hit[0] < baseline.level else [baseline]

    def sort_for_eye(self, eye) -> None:
        """Order the blocks back to front for an eye at ``eye`` (level-0 voxel
        coordinates): the composite of a stereo frame follows it."""
        self._sort(eye)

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
            if node.part >= 0:
                # A part of a node (a partial split) is drawn from the node's
                # level but is one child's cell: one more step down, as that
                # child's own path would be, so the parts and the refined
                # children of a node order among themselves as an octree's.
                cell = OOC_NODE * 2 ** (node.level - 1)
                out.append(tuple(-abs(2 * i + (node.part >> b & 1) - np.floor((e + 0.5) / cell))
                                 for b, (i, e) in enumerate(((node.ix, ex), (node.iy, ey), (node.iz, ez)))))
            return out

        self.blocks.draw_in_order(sorted(keys, key=path))

    def _region(self, key):
        """(level, (z, y, x) slices at that level, level-0 lower and upper
        corners (x, y, z))."""
        if isinstance(key, Node):
            lo, hi = node_box(self.layout, OOC_NODE, key)
            return key.level, node_region(self.layout, OOC_NODE, key), lo, hi
        if isinstance(key, RegionBlock):
            x0, x1, y0, y1, z0, z1 = key.box
            step = 2 ** key.level
            z, y, x = self.shape
            return (key.level, (slice(z0, z1 + 1), slice(y0, y1 + 1), slice(x0, x1 + 1)),
                    np.array([x0 * step, y0 * step, z0 * step], dtype=float),
                    np.minimum([(x1 + 1) * step, (y1 + 1) * step, (z1 + 1) * step], [x, y, z]).astype(float))
        nz, ny, nx = self.layout.shapes[key.level]
        z0, y0, x0 = self.shape
        return (key.level, (slice(0, nz), slice(0, ny), slice(0, nx)),
                np.zeros(3), np.array([x0, y0, z0], dtype=float))

    def _load(self, key) -> tuple:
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
        entry = self._cache[key] = (data, origin, spacing, tuple(crop))
        self._cache_bytes += data.nbytes
        self.bytes_read += data.nbytes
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
        return entry

    def raytrace_region(self, want, max_bytes: int, abort=None) -> RaytraceRegion | None:
        """The region for a ray-traced inset (issue #896): the finest level of
        the pyramid whose box for ``want`` (``(x0, x1, y0, y1, z0, z1)``
        faces in level-0 voxels, from ``_stereo_inset.view_box``) fits
        ``max_bytes`` as float32 with a ghost sample on every side. Level 0
        when it fits, else the next level that does. Read through the log
        and the mask the blocks are drawn with, and kept (one region) for the
        next call that wants the same level, box and look. ValueError when
        no level fits.

        The region is read in slabs of about :data:`RAYTRACE_SLAB_BYTES`, each
        made ready (non-finite to the minimum, log, mask) on its own, so the
        memory is the region and one slab, never a second copy of it, and
        ``abort()`` (the render process's pipe probe) is asked between slabs:
        True gives up with None, nothing kept (the previous region was let
        go before the read, and a partial one is never stored)."""
        # The peak is the region and two slabs (the one read and its log
        # copy): the level is chosen for what is left of the budget after them,
        # a slab being at least one plane (and its two ghost planes).
        base = min(RAYTRACE_SLAB_BYTES, max(1, int(max_bytes) // 8))
        too_big = (f"no pyramid level's region for the inset fits {max_bytes} bytes "
                   "(VISIVO_VR_RAYTRACE_BYTES)")
        first = 0
        while True:
            hit = finest_box_level(want, self.layout.shapes, max(0, int(max_bytes) - 2 * base) // 4, 1,
                                   first_level=first)
            if hit is None:
                raise ValueError(too_big)
            floor = 12 * (hit[1][3] - hit[1][2] + 3) * (hit[1][1] - hit[1][0] + 3)   # 3 planes
            if floor <= base:
                reserve = base
                break
            # This level's slabs need more than the base: it stays only if it still fits with
            # that much set aside. If not, a coarser level is judged on its own planes, from
            # the base again (a reserve grown for a finer level must not refuse it).
            if box_bytes(hit[1], 1) <= max(0, int(max_bytes) - 2 * floor):
                reserve = floor
                break
            first = hit[0] + 1
        level, box = hit
        blocks = self.blocks
        look = (None if blocks is None else blocks.log_floor,
                None if blocks is None or blocks.mask is None else blocks.mask.signature)
        key = (level, tuple(box), look)
        kept = self._rt_region
        if kept is not None and kept.key == key:
            return RaytraceRegion(**{**kept.__dict__, "cached": True, "read_ms": 0.0})
        self._rt_region = None                      # one region at a time
        del kept                                    # ... and not held by this frame either
        t0 = time.perf_counter()
        x0, x1, y0, y1, z0, z1 = box
        ys, xs = slice(y0, y1 + 1), slice(x0, x1 + 1)
        spacing = float(2 ** level)
        offset = (spacing - 1.0) / 2.0
        nz, ny, nx = z1 - z0 + 1, y1 - y0 + 1, x1 - x0 + 1
        out = np.empty((nz + 2, ny + 2, nx + 2), dtype=np.float32)
        step = max(1, int(reserve // (4 * (ny + 2) * (nx + 2))) - 2)           # planes, ghosts apart
        for a in range(0, nz, step):
            if abort is not None and abort():
                return None
            m = min(step, nz - a)
            # Planes a .. a+m+1 of ``out`` are the level's planes z0+a-1 .. z0+a+m (ghosts included).
            slab = self.pyramid.read_region(level, (slice(z0 + a, z0 + a + m), ys, xs),
                                            ghost=1, edge="repeat")
            np.copyto(slab, np.float32(self.vmin), where=~np.isfinite(slab))
            origin = tuple(float(v) for v in ((x0 - 1) * spacing + offset, (y0 - 1) * spacing + offset,
                                              (z0 + a - 1) * spacing + offset))
            flat = blocks.drawn_values(slab, origin, spacing, own=True) if blocks is not None else slab.ravel()
            out[a:a + m + 2] = flat.reshape(slab.shape)
            del slab, flat
        origin = tuple((r - 1) * spacing + offset for r in (x0, y0, z0))
        region = RaytraceRegion(key, out, origin, spacing, level, tuple(box), False,
                                round(1000 * (time.perf_counter() - t0), 1))
        self._rt_region = region
        return region

    def release_raytrace(self) -> None:
        """Let go of the inset's region (stereo stopped, or the cube closing)."""
        self._rt_region = None

    def close(self) -> None:
        if self.blocks is not None:
            self.blocks.clear()
        self.release_files()

    def release_files(self) -> None:
        """Close the pyramid and the source file only, leaving the VTK
        blocks alone: for a close from a thread that may not touch them."""
        self._closed = True             # a decimated read in progress stops
        self._rt_region = None
        if self._source is not None:
            self._source.close()
        self.pyramid.close()
