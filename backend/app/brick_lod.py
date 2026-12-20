"""Which blocks of a brick pyramid a view draws, and at which level (issue #70).

The renderer draws a cube larger than its GPU from the brick pyramid
(:mod:`app.brick_pyramid`): fine blocks where the view needs detail, coarse ones
elsewhere, within a memory budget. This module chooses them; it reads nothing
and draws nothing.

The blocks form an octree over the pyramid: a node is a cube of ``node``
voxels per side at some level (a multiple of the brick, so a node reads whole
chunks), its children are the up to eight nodes of the level below that cover
the same region. Starting from the coarsest nodes, the node whose voxels look
largest on screen is replaced by its children while the budget allows and its
voxels are larger than ``target_px`` pixels. Nodes outside the view frustum,
nodes with no finite voxel, and nodes entirely below the opacity threshold are
left out: they would draw nothing.

Coordinates are those of level 0 in voxels, axis order (x, y, z) as VTK and the
camera use them; the pyramid's arrays are (z, y, x).
"""
from __future__ import annotations

import heapq
import math
from collections import Counter
from dataclasses import dataclass, field
from typing import Sequence

import numpy as np


@dataclass(frozen=True, order=True)
class Node:
    """A block of the octree: ``level`` and its index along x, y, z at that
    level, in nodes.

    ``part`` (default -1: the whole node) is set by a partial split (issue
    #926): the octant ``part`` (bit 0 x, bit 1 y, bit 2 z) of the node, drawn
    from the node's own level. It covers exactly the box of one child of the
    node (level - 1), at the node's coarser resolution, so the children of a
    node that could not all be refined can be told apart: the refined ones are
    nodes of level - 1, the others are parts of the node, and together they
    tile the node's box without overlap."""
    level: int
    ix: int
    iy: int
    iz: int
    part: int = -1


@dataclass(frozen=True)
class Camera:
    """The view, in level-0 voxel coordinates (x, y, z).

    ``view_angle`` is the vertical field of view in degrees (perspective); with
    ``parallel_scale`` set the projection is parallel and it is half the height
    of the view in world units. ``planes`` are the six frustum planes as
    (a, b, c, d) with a*x + b*y + c*z + d >= 0 inside (VTK's
    ``GetFrustumPlanes`` order and sign), or None for no culling."""
    position: tuple[float, float, float]
    viewport_height_px: int
    view_angle: float = 30.0
    parallel_scale: float | None = None
    planes: Sequence[tuple[float, float, float, float]] | None = None
    # The direction of projection (unit vector, from the camera into the
    # scene): sizes are measured at a block's nearest depth along it. Without
    # it, the distance to the block's nearest point is used, which
    # underestimates blocks seen off-axis.
    direction: tuple[float, float, float] | None = None
    # Further frusta (each a list of six planes as ``planes``): a box is in
    # view when it is inside ``planes`` or inside any of these. The headset
    # draws two eyes: the union of their frusta, from one centre camera.
    more_planes: Sequence[Sequence[tuple[float, float, float, float]]] = ()


@dataclass(frozen=True)
class Focus:
    """Where the view matters most, for a headset with no eye tracking: the
    view axis (``axis``, unit vector from the eye) is "where the user looks".

    A node's refinement priority is its projected voxel size times
    ``floor + (1 - floor) * exp(-theta^2 / (2 sigma^2))``, theta being the
    angle (degrees) between the view axis and the node, taken to its nearest
    point (the node's angular radius is subtracted: a block that covers the
    view centre counts as on the axis). The weight only orders the
    refinements, so the budget goes to the centre first; it does not stop a
    node from being refined when the budget is left (its voxels still have to
    look larger than ``target_px``)."""
    axis: tuple[float, float, float]
    sigma_deg: float = 20.0
    floor: float = 0.1


@dataclass(frozen=True)
class Content:
    """What a node holds above the look's opacity ramp, which weighs how soon
    the node is refined (issue #926).

    ``low`` is where the ramp leaves zero (the look's threshold or opacity
    floor) and ``high`` where it saturates. A brick's excess is
    ``clip((max - low) / (high - low), 0, 1)`` from its level-0 maximum (in
    log10 when ``log``); a node's content is the mean excess of the bricks it
    covers, a blank brick counting zero: zero when
    nothing reaches ``low``, 1 when every brick saturates the ramp. The mean
    over bricks, not the node's peak, because one hot noise voxel makes a
    node's peak but not its mean (against each node's opacity mass on four
    cubes the mean ranks the nodes with a Spearman correlation of 0.44 to 0.97
    where the peak gets 0.42 to 0.86, and it picks the node with the most mass
    first on all four). A node with no content is not refined; one with some
    is ordered by ``max(content, floor)``, so a faint node still gets what is
    left of the budget after the bright ones.

    Off by default (the desktop's choice does not look at content); the
    headset's blocks turn it on, where a budget of one or two level-0 blocks
    is what the view has."""
    low: float
    high: float
    floor: float = 0.02
    #: A node is split into its children as parts of the node (:attr:`Node.part`,
    #: its level, one child's box each) and the parts are refined one by one by
    #: priority, instead of all children at once or none: a budget that cannot
    #: refine every child goes to the ones with content, the others stay at
    #: the node's coarser level. The children of a node whose parts none was
    #: refined are the node again. Needs nodes of at least two bricks per side.
    split: bool = True
    #: The ramp is on log10 of the values (an explicit transfer function drawn
    #: on a log scale): the excess is measured in decades. Needs 0 < low < high.
    log: bool = False


@dataclass
class PyramidLayout:
    """What the choice needs from a pyramid: the brick, the shape of every level
    (z, y, x) and, optionally, the per-brick maxima to leave out what the
    threshold hides."""
    brick: int
    shapes: list[tuple[int, int, int]]
    brick_max: list[np.ndarray] | None = None       # per level, (gz, gy, gx)
    _node_max: dict = field(default_factory=dict, repr=False)
    # Contents of the nodes for the look of the last call (a new ramp empties it).
    _node_content: dict = field(default_factory=dict, repr=False)
    _content_look: tuple | None = field(default=None, repr=False)

    @classmethod
    def of(cls, pyramid, with_stats: bool = True) -> "PyramidLayout":
        """The layout of an opened :class:`~app.brick_pyramid.BrickPyramid`.

        The maxima are not the pyramid's own per-level ones: those are of the
        averaged data, and an average can hide a bright voxel that the finer
        levels show. Each level's maxima are instead the largest of level 0
        under each brick (max-pooled up from level 0), so a block is left out
        only if nothing beneath it reaches the threshold."""
        shapes = [pyramid.shape(level) for level in range(pyramid.levels)]
        maxima = None
        if with_stats:
            maxima = [pyramid.stats(0)[1]]
            for level in range(1, pyramid.levels):
                maxima.append(_pool_max(maxima[-1], tuple(-(-n // pyramid.brick) for n in shapes[level])))
        return cls(pyramid.brick, shapes, maxima)


def _pool_max(grid: np.ndarray, out_shape: tuple[int, int, int]) -> np.ndarray:
    """The maximum of each 2x2x2 group of ``grid`` over its finite values (NaN
    where none is finite), cut to ``out_shape``."""
    pad = tuple((0, 2 * o - n) if 2 * o >= n else (0, 0) for n, o in zip(grid.shape, out_shape))
    padded = np.pad(grid, pad, constant_values=np.nan)[:2 * out_shape[0], :2 * out_shape[1], :2 * out_shape[2]]
    cells = padded.reshape(out_shape[0], 2, out_shape[1], 2, out_shape[2], 2)
    finite = np.isfinite(cells)
    pooled = np.where(finite, cells, -np.inf).max(axis=(1, 3, 5))
    return np.where(finite.any(axis=(1, 3, 5)), pooled, np.nan).astype(np.float32)


def node_box(layout: PyramidLayout, node_size: int, node: Node) -> tuple[np.ndarray, np.ndarray]:
    """The node's extent in level-0 voxels, (x, y, z) lower and upper corners,
    clipped to the cube."""
    scale = 2 ** node.level
    nz, ny, nx = layout.shapes[0]
    size = node_size * scale
    lo = np.array([node.ix, node.iy, node.iz], dtype=float) * size
    if node.part >= 0:                         # the octant: one child's box
        size //= 2
        lo += np.array([node.part & 1, node.part >> 1 & 1, node.part >> 2 & 1]) * size
    hi = np.minimum(lo + size, [nx, ny, nz])
    return lo, hi


def node_region(layout: PyramidLayout, node_size: int, node: Node) -> tuple[slice, slice, slice]:
    """The node's (z, y, x) slices into its level's array."""
    nz, ny, nx = layout.shapes[node.level]
    size = node_size if node.part < 0 else node_size // 2
    bits = (0, 0, 0) if node.part < 0 else (node.part >> 2 & 1, node.part >> 1 & 1, node.part & 1)
    return tuple(slice(i * node_size + b * size, min(n, i * node_size + (b + 1) * size))
                 for i, b, n in zip((node.iz, node.iy, node.ix), bits, (nz, ny, nx)))


def _grid(layout: PyramidLayout, node_size: int, level: int) -> tuple[int, int, int]:
    nz, ny, nx = layout.shapes[level]
    return (math.ceil(nx / node_size), math.ceil(ny / node_size), math.ceil(nz / node_size))


def _children(layout: PyramidLayout, node_size: int, node: Node) -> list[Node]:
    if node.level == 0:
        return []
    gx, gy, gz = _grid(layout, node_size, node.level - 1)
    return [Node(node.level - 1, x, y, z)
            for z in (2 * node.iz, 2 * node.iz + 1) if z < gz
            for y in (2 * node.iy, 2 * node.iy + 1) if y < gy
            for x in (2 * node.ix, 2 * node.ix + 1) if x < gx]


def _part_of(node: Node, kid: Node) -> Node:
    """The part of ``node`` that covers the box of its child ``kid``, drawn
    from the node's level."""
    return Node(node.level, node.ix, node.iy, node.iz,
                (kid.ix - 2 * node.ix) | (kid.iy - 2 * node.iy) << 1 | (kid.iz - 2 * node.iz) << 2)


def _node_voxels(layout: PyramidLayout, node_size: int, node: Node, halo: int = 0) -> int:
    zs, ys, xs = node_region(layout, node_size, node)
    return ((zs.stop - zs.start + 2 * halo) * (ys.stop - ys.start + 2 * halo)
            * (xs.stop - xs.start + 2 * halo))


def _brick_tile(layout: PyramidLayout, node_size: int, node: Node, margin: int = 0) -> np.ndarray:
    """The brick maxima of the bricks the node covers, with ``margin`` more
    bricks on every side (clipped to the grid)."""
    per = node_size // layout.brick
    size = per if node.part < 0 else per // 2
    bits = (0, 0, 0) if node.part < 0 else (node.part >> 2 & 1, node.part >> 1 & 1, node.part & 1)
    sl = tuple(slice(max(0, i * per + b * size - margin), (i * per + (b + 1) * size) + margin)
               for i, b in zip((node.iz, node.iy, node.ix), bits))
    return layout.brick_max[node.level][sl]


def _node_max(layout: PyramidLayout, node_size: int, node: Node, halo: int = 0) -> float:
    """The largest finite value in the node (NaN if none), from the bricks it
    covers; with ``halo``, also the bricks around it, whose values the drawn
    node interpolates up to its faces."""
    key = (node_size, node, bool(halo))
    if key not in layout._node_max:
        tile = _brick_tile(layout, node_size, node, 1 if halo else 0)
        finite = tile[np.isfinite(tile)]
        layout._node_max[key] = float(finite.max()) if finite.size else math.nan
    return layout._node_max[key]


def _mean_excess(tile: np.ndarray, content: Content) -> float:
    """The mean of the bricks' excess above the ramp; NaN (blank) bricks count
    zero, so a node that is mostly blank is not weighed by its few bricks."""
    if not tile.size:
        return 0.0
    finite = np.isfinite(tile)
    with np.errstate(invalid="ignore", divide="ignore"):
        if content.high <= content.low:               # a degenerate ramp: a step at ``low``
            excess = (tile >= content.low).astype(np.float64)
        elif content.log and content.low > 0.0:
            excess = np.clip((np.log10(tile) - math.log10(content.low))
                             / (math.log10(content.high) - math.log10(content.low)), 0.0, 1.0)
        else:
            excess = np.clip((tile - content.low) / (content.high - content.low), 0.0, 1.0)
    return float(np.where(finite & np.isfinite(excess), excess, 0.0).mean())


def _node_content(layout: PyramidLayout, node_size: int, node: Node, content: Content) -> float:
    """The :class:`Content` of the node, in [0, 1], from the bricks it covers
    (0 for a node with no finite brick)."""
    look = (content.low, content.high, content.log)
    if layout._content_look != look:
        layout._node_content.clear()
        layout._content_look = look
    key = (node_size, node)
    if key not in layout._node_content:
        layout._node_content[key] = _mean_excess(_brick_tile(layout, node_size, node), content)
    return layout._node_content[key]


def _inside(planes, lo: np.ndarray, hi: np.ndarray) -> bool:
    """False when the box is entirely outside one of ``planes``."""
    for a, b, c, d in planes:
        # The corner farthest along the plane's normal: if even it is
        # outside, the whole box is.
        px = hi[0] if a >= 0 else lo[0]
        py = hi[1] if b >= 0 else lo[1]
        pz = hi[2] if c >= 0 else lo[2]
        if a * px + b * py + c * pz + d < 0:
            return False
    return True


def _visible(camera: Camera, lo: np.ndarray, hi: np.ndarray) -> bool:
    """False when the box is outside every frustum of the camera."""
    if not camera.planes:
        return True
    return _inside(camera.planes, lo, hi) or any(_inside(p, lo, hi) for p in camera.more_planes)


def _overlaps(clip_box, lo: np.ndarray, hi: np.ndarray) -> bool:
    """Whether the box [lo, hi] meets ``clip_box`` (x0, x1, y0, y1, z0, z1)."""
    return all(hi[i] > clip_box[2 * i] and lo[i] < clip_box[2 * i + 1] for i in range(3))


def focus_weight(layout: PyramidLayout, node_size: int, node: Node, camera: Camera,
                 focus: Focus) -> float:
    """The weight in (0, 1] of the node under ``focus`` (see :class:`Focus`)."""
    lo, hi = node_box(layout, node_size, node)
    lo, hi = lo - 0.5, hi - 0.5
    eye = np.asarray(camera.position, dtype=float)
    centre = (lo + hi) / 2.0
    radius = float(np.linalg.norm(hi - lo)) / 2.0
    to_node = centre - eye
    distance = float(np.linalg.norm(to_node))
    if distance <= radius:                    # the eye is inside the node's sphere
        return 1.0
    axis = np.asarray(focus.axis, dtype=float)
    axis = axis / np.linalg.norm(axis)
    cos = float(np.clip(np.dot(to_node, axis) / distance, -1.0, 1.0))
    theta = math.degrees(math.acos(cos) - math.asin(min(1.0, radius / distance)))
    theta = max(theta, 0.0)
    return focus.floor + (1.0 - focus.floor) * math.exp(-theta * theta / (2.0 * focus.sigma_deg ** 2))


def projected_voxel_px(layout: PyramidLayout, node_size: int, node: Node, camera: Camera) -> float:
    """How many screen pixels one voxel of ``node`` spans, at the node's point
    nearest the camera."""
    voxel = float(2 ** node.level)
    if camera.parallel_scale:
        return voxel * camera.viewport_height_px / (2.0 * camera.parallel_scale)
    lo, hi = node_box(layout, node_size, node)
    eye = np.asarray(camera.position, dtype=float)
    if camera.direction is not None:
        # The smallest view-space depth of the box: perspective scales by
        # depth, not by distance, and the nearest depth gives the largest
        # projected voxel. A box reaching the camera's plane gets the floor.
        d = np.asarray(camera.direction, dtype=float)
        d = d / np.linalg.norm(d)
        corner = np.where(d >= 0, lo, hi)          # the corner least far along d
        distance = max(float(np.dot(corner - eye, d)), 1e-6)
    else:
        nearest = np.clip(eye, lo, hi)
        distance = max(float(np.linalg.norm(eye - nearest)), 1e-6)
    world_per_px = 2.0 * distance * math.tan(math.radians(camera.view_angle) / 2.0) \
        / camera.viewport_height_px
    return voxel / world_per_px


def choose_nodes(layout: PyramidLayout, camera: Camera, *, budget_voxels: int,
                 node_size: int = 256, target_px: float = 1.0,
                 threshold: float | None = None, max_nodes: int | None = None,
                 halo: int = 0, clip_box: Sequence[float] | None = None,
                 focus: Focus | None = None, content: Content | None = None,
                 max_side: int | None = None) -> list[Node]:
    """The nodes to draw: non-overlapping, covering what the view can show,
    each as fine as ``target_px`` asks while the total stays within
    ``budget_voxels`` (and ``max_nodes`` blocks, when given).

    Refinement is greedy: the node whose voxels look largest on screen is split
    first, so a budget too small for the whole view still spends its voxels
    where they show most. A split is taken only if it fits; otherwise the node
    stays at its level. Nodes whose maximum is below ``threshold`` (nothing
    above the opacity ramp) or that hold no finite voxel are left out.
    A node costs its voxels plus ``halo`` samples on every side, as uploaded,
    and is kept if the bricks around it hold values above ``threshold``.

    The options are off by default, and then the choice is the desktop's.
    ``clip_box`` (x0, x1, y0, y1, z0, z1, level-0 voxels, voxel i at i, as the
    camera's coordinates) leaves out the nodes outside it, so the budget is
    spent inside a crop or a velocity slab. ``focus`` orders the refinements by
    projected voxel size times a weight that falls with the angle from the
    view axis (:class:`Focus`), so the centre of the view is refined first;
    whether a node is refined at all still depends on its own voxels
    looking larger than ``target_px``. ``content`` multiplies that priority by
    the node's content above the opacity ramp (:class:`Content`) and leaves a
    node with none at its level, so a budget that holds one level-0 block gives
    it to the emission and not to the cheapest empty node; and, as
    ``content.split``, it splits a node into parts (:attr:`Node.part`) that
    are refined one by one, so a block can be refined without its siblings
    (the octree's all-or-none split needed the budget of every sibling). Parts
    and refined children do not overlap: they tile the node's box.
    ``max_side`` is the GPU's 3-D texture side: a node with its ghosts wider
    than that cannot be uploaded, and the choice is refused (ValueError), as
    when the budget is too small, for the caller to show the whole level.
    """
    if node_size % layout.brick:
        raise ValueError("node_size must be a multiple of the pyramid's brick")
    if max_side is not None and node_size + 2 * halo > max_side:
        raise ValueError(f"a block of {node_size} voxels with its ghosts is wider than the "
                         f"3-D texture side {max_side}")

    def keep(node: Node) -> bool:
        lo, hi = node_box(layout, node_size, node)
        # Voxel i spans [i - 0.5, i + 0.5]: the node's extent, as drawn.
        if not _visible(camera, lo - 0.5, hi - 0.5):
            return False
        if clip_box is not None and not _overlaps(clip_box, lo - 0.5, hi - 0.5):
            return False
        if layout.brick_max is not None:
            peak = _node_max(layout, node_size, node, halo)
            if math.isnan(peak) or (threshold is not None and peak < threshold):
                return False
        return True

    # The roots are the nodes of the coarsest level: the cheapest cover of the
    # whole cube, refined from there.
    top = len(layout.shapes) - 1
    gx, gy, gz = _grid(layout, node_size, top)
    chosen = [Node(top, x, y, z) for z in range(gz) for y in range(gy) for x in range(gx)]
    chosen = [n for n in chosen if keep(n)]
    used = sum(_node_voxels(layout, node_size, n, halo) for n in chosen)
    count = len(chosen)
    if used > budget_voxels or (max_nodes is not None and count > max_nodes):
        raise ValueError(f"the coarsest cover needs {used} voxels in {count} blocks, more than the "
                         f"budget ({budget_voxels} voxels, {max_nodes} blocks)")

    use_content = content is not None and layout.brick_max is not None
    can_split = (use_content and content.split
                 and node_size % (2 * layout.brick) == 0)    # parts are whole bricks

    def weight(node: Node) -> float:
        w = 1.0 if focus is None else focus_weight(layout, node_size, node, camera, focus)
        if use_content:
            w *= max(_node_content(layout, node_size, node, content), content.floor)
        return w

    def priority(node: Node) -> float:
        return -projected_voxel_px(layout, node_size, node, camera) * weight(node)

    heap = [(priority(n), n) for n in chosen]
    heapq.heapify(heap)

    def upgrade(part: Node) -> Node:
        """The child of ``node`` whose box the part covers, at the finer level."""
        return Node(part.level - 1, 2 * part.ix + (part.part & 1),
                    2 * part.iy + (part.part >> 1 & 1), 2 * part.iz + (part.part >> 2 & 1))

    final: list[Node] = []
    split_into: dict[Node, tuple[int, int]] = {}    # node -> (its parts, their voxels)
    while heap:
        _, node = heapq.heappop(heap)
        # A part is refined because its node's voxels looked larger than a
        # pixel (the split was taken then): its box, farther than the node's
        # nearest point, is not asked again.
        if node.level == 0 or (node.part < 0
                               and projected_voxel_px(layout, node_size, node, camera) <= target_px):
            final.append(node)
            continue
        if use_content and _node_content(layout, node_size, node, content) <= 0.0:
            final.append(node)              # nothing above the ramp to show finer
            continue
        if node.part >= 0:
            # A part of a split node: refined on its own, to the child whose
            # box it covers, if the budget still holds the difference.
            kid = upgrade(node)
            extra = _node_voxels(layout, node_size, kid, halo) - _node_voxels(layout, node_size, node, halo)
            if used + extra > budget_voxels:
                final.append(node)
                continue
            used += extra
            heapq.heappush(heap, (priority(kid), kid))
            continue
        kids = [k for k in _children(layout, node_size, node) if keep(k)]
        # Children of a node of whole bricks: each as a part of the node at its
        # own level, refined one by one in the order of their priority, so a
        # budget that cannot refine them all goes to the ones with content.
        # (A part has the voxels of its box at the node's level and a ghost
        # sample of its own: a split costs a little more than the node.)
        pieces = ([_part_of(node, k) for k in kids] if can_split and len(kids) > 1 else kids)
        extra = (sum(_node_voxels(layout, node_size, k, halo) for k in pieces)
                 - _node_voxels(layout, node_size, node, halo))
        extra_count = len(kids) - 1
        if used + extra > budget_voxels or (max_nodes is not None and count + extra_count > max_nodes):
            final.append(node)
            continue
        used += extra
        count += extra_count
        if pieces is not kids:
            split_into[node] = (len(pieces), extra + _node_voxels(layout, node_size, node, halo))
        for piece, kid in zip(pieces, kids):
            heapq.heappush(heap, (priority(kid), piece))
    # A node none of whose parts was refined is the node again, the same
    # samples in one block instead of several, unless children left out of the
    # view or below the threshold made the parts cover less than the node (the
    # node would cost more than the parts did).
    whole = Counter(Node(n.level, n.ix, n.iy, n.iz) for n in final if n.part >= 0)
    merged = {n for n, parts in whole.items() if split_into.get(n, (None,))[0] == parts
              and _node_voxels(layout, node_size, n, halo) <= split_into[n][1]}
    final = [n for n in final if n.part < 0 or Node(n.level, n.ix, n.iy, n.iz) not in merged]
    return sorted(final + sorted(merged))
