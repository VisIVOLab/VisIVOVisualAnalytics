"""Choosing the blocks of a brick pyramid a view draws (#70)."""
from __future__ import annotations

import numpy as np
import pytest

from app.brick_lod import (Camera, Content, Focus, Node, PyramidLayout, _node_content, _node_voxels,
                           _pool_max, choose_nodes, focus_weight, node_box, node_region,
                           projected_voxel_px)
from app.brick_pyramid import level_shapes

BRICK, NODE = 16, 32


def _layout(shape=(100, 120, 140), maxima=False, fill=1.0):
    shapes = level_shapes(shape, BRICK)
    stats = None
    if maxima:
        stats = [np.full(tuple(-(-n // BRICK) for n in s), fill, dtype=np.float32) for s in shapes]
    return PyramidLayout(BRICK, shapes, stats)


def _covered(layout, nodes):
    """Level-0 voxels covered by the chosen nodes, counting overlaps."""
    nz, ny, nx = layout.shapes[0]
    count = np.zeros((nz, ny, nx), dtype=np.int8)
    for n in nodes:
        lo, hi = node_box(layout, NODE, n)
        x0, y0, z0 = (int(v) for v in lo)
        x1, y1, z1 = (int(v) for v in hi)
        count[z0:z1, y0:y1, x0:x1] += 1
    return count


def _near(layout):
    nz, ny, nx = layout.shapes[0]
    return Camera(position=(nx / 2, ny / 2, -5.0), viewport_height_px=4000)


def test_a_block_wider_than_the_texture_side_is_refused():
    layout = _layout()
    camera = _near(layout)
    # NODE samples and a ghost on each side must fit the GPU's 3-D texture side.
    assert choose_nodes(layout, camera, budget_voxels=10 ** 9, node_size=NODE, halo=1,
                        max_side=NODE + 2)
    with pytest.raises(ValueError, match="texture side"):
        choose_nodes(layout, camera, budget_voxels=10 ** 9, node_size=NODE, halo=1,
                     max_side=NODE + 1)


def test_with_room_and_a_close_camera_everything_is_full_resolution():
    layout = _layout()
    nodes = choose_nodes(layout, _near(layout), budget_voxels=10 ** 9, node_size=NODE)
    assert all(n.level == 0 for n in nodes)
    assert (_covered(layout, nodes) == 1).all()            # every voxel once, no overlap


def test_the_budget_is_kept_and_the_cover_stays_complete():
    layout = _layout()
    budget = 120_000
    nodes = choose_nodes(layout, _near(layout), budget_voxels=budget, node_size=NODE)
    from app.brick_lod import _node_voxels
    assert sum(_node_voxels(layout, NODE, n) for n in nodes) <= budget
    assert (_covered(layout, nodes) == 1).all()
    assert len({n.level for n in nodes}) > 1                # mixed resolutions


def test_a_far_camera_needs_only_coarse_blocks():
    layout = _layout()
    far = Camera(position=(70.0, 60.0, -1e6), viewport_height_px=1000)
    nodes = choose_nodes(layout, far, budget_voxels=10 ** 9, node_size=NODE)
    assert min(n.level for n in nodes) == len(layout.shapes) - 1


def test_nearer_blocks_are_finer():
    layout = _layout((64, 64, 512))
    # Looking along +x on a small viewport: the far end needs no full resolution.
    eye = Camera(position=(-10.0, 32.0, 32.0), viewport_height_px=100)
    nodes = choose_nodes(layout, eye, budget_voxels=10 ** 9, node_size=NODE, target_px=1.0)
    near = [n for n in nodes if node_box(layout, NODE, n)[0][0] < 64]
    far = [n for n in nodes if node_box(layout, NODE, n)[0][0] >= 384]
    assert max(n.level for n in near) < min(n.level for n in far)


def test_parallel_projection_uses_one_scale():
    layout = _layout()
    cam = Camera(position=(0.0, 0.0, -100.0), viewport_height_px=1000, parallel_scale=500.0)
    assert projected_voxel_px(layout, NODE, Node(0, 0, 0, 0), cam) == pytest.approx(1.0)
    nodes = choose_nodes(layout, cam, budget_voxels=10 ** 9, node_size=NODE, target_px=1.0)
    assert {n.level for n in nodes} == {0}


def test_blocks_below_the_threshold_or_blank_are_left_out():
    layout = _layout(maxima=True, fill=0.5)
    nodes = choose_nodes(layout, _near(layout), budget_voxels=10 ** 9, node_size=NODE, threshold=1.0)
    assert nodes == []
    blank = _layout(maxima=True, fill=np.nan)
    assert choose_nodes(blank, _near(blank), budget_voxels=10 ** 9, node_size=NODE) == []
    bright = _layout(maxima=True, fill=2.0)
    assert choose_nodes(bright, _near(bright), budget_voxels=10 ** 9, node_size=NODE, threshold=1.0)


def test_blocks_outside_the_frustum_are_culled():
    layout = _layout()
    # One plane keeping only x >= 64: x - 64 >= 0.
    cam = Camera(position=(70.0, 60.0, -5.0), viewport_height_px=4000, planes=[(1.0, 0.0, 0.0, -64.0)])
    nodes = choose_nodes(layout, cam, budget_voxels=10 ** 9, node_size=NODE)
    # A block that reaches the plane is kept; none lies wholly on the wrong side.
    assert nodes and all(node_box(layout, NODE, n)[1][0] >= 64 for n in nodes)
    assert all(node_box(layout, NODE, n)[0][0] >= 32 for n in nodes)


def test_a_node_count_limit_is_kept():
    layout = _layout()
    nodes = choose_nodes(layout, _near(layout), budget_voxels=10 ** 9, node_size=NODE, max_nodes=10)
    assert 0 < len(nodes) <= 10
    assert (_covered(layout, nodes) == 1).all()


def test_the_node_must_be_whole_bricks():
    layout = _layout()
    with pytest.raises(ValueError):
        choose_nodes(layout, _near(layout), budget_voxels=10 ** 9, node_size=24)


def test_a_single_bright_voxel_keeps_its_block(tmp_path):
    """Coarse levels are averages: a lone voxel of 100 is 1.6 at the top level.
    Pruning uses the level-0 maxima beneath each block, so it is not lost."""
    from astropy.io import fits

    from app.brick_pyramid import BrickPyramid, build_pyramid

    data = np.zeros((32, 32, 32), dtype=np.float32)
    data[10, 10, 10] = 100.0
    fits.PrimaryHDU(data).writeto(tmp_path / "spike.fits")
    with BrickPyramid(build_pyramid(tmp_path / "spike.fits", tmp_path / "p.h5", brick=8)) as p:
        assert p.stats(p.levels - 1)[1].max() < 10                 # the average hides it
        layout = PyramidLayout.of(p)
    nodes = choose_nodes(layout, Camera((16.0, 16.0, -5.0), 1000), budget_voxels=10 ** 6,
                         node_size=8, threshold=10.0)
    assert nodes
    covered = [n for n in nodes if all(lo <= c < hi for c, lo, hi in
                                       zip((10, 10, 10), *node_box(layout, 8, n)))]
    assert covered and covered[0].level == 0                       # refined down to the voxel


def test_a_budget_below_the_coarsest_cover_is_refused():
    layout = _layout()
    with pytest.raises(ValueError, match="coarsest cover"):
        choose_nodes(layout, _near(layout), budget_voxels=1, node_size=NODE)


def test_off_axis_blocks_are_measured_at_their_depth():
    """Perspective scales with depth along the view, not with distance: a block
    to the side at depth 128 under a 90-degree field on 1000 px shows a level-1
    voxel (2 units) over 2 / (2 * 128 / 1000) = 7.81 px."""
    layout = PyramidLayout(16, level_shapes((256, 256, 256), 16))
    cam = Camera((0.0, 0.0, 0.0), 1000, view_angle=90.0, direction=(0.0, 0.0, 1.0))
    assert projected_voxel_px(layout, NODE, Node(1, 2, 0, 2), cam) == pytest.approx(7.8125)


def test_a_bright_voxel_across_a_face_keeps_the_neighbouring_block(tmp_path):
    """A drawn block interpolates up to its faces from its ghost samples: the
    block next to a bright voxel shows part of it and must not be pruned."""
    from astropy.io import fits

    from app.brick_pyramid import BrickPyramid, build_pyramid

    data = np.zeros((32, 32, 32), dtype=np.float32)
    data[20, 20, 16] = 100.0                                   # first voxel of the x=16.. node
    fits.PrimaryHDU(data).writeto(tmp_path / "edge.fits")
    with BrickPyramid(build_pyramid(tmp_path / "edge.fits", tmp_path / "p.h5", brick=8)) as p:
        layout = PyramidLayout.of(p)
    camera = Camera((16.0, 16.0, -50.0), 4000, direction=(0.0, 0.0, 1.0))
    nodes = choose_nodes(layout, camera, budget_voxels=10 ** 6, node_size=16,
                         threshold=9.0, halo=1)
    assert Node(0, 0, 1, 1) in nodes and Node(0, 1, 1, 1) in nodes
    # Without the halo only the voxel's own block is kept.
    nodes = choose_nodes(layout, camera, budget_voxels=10 ** 6, node_size=16, threshold=9.0)
    assert Node(0, 0, 1, 1) not in nodes and Node(0, 1, 1, 1) in nodes


def test_culling_uses_the_extent_of_the_voxels():
    """Voxel 16 spans [15.5, 16.5]: a frustum ending at x = 15.75 still sees it."""
    layout = PyramidLayout(8, level_shapes((32, 32, 32), 8), None)
    camera = Camera((16.0, 16.0, -50.0), 4000, direction=(0.0, 0.0, 1.0),
                    planes=[(-1.0, 0.0, 0.0, 15.75)])
    nodes = choose_nodes(layout, camera, budget_voxels=10 ** 6, node_size=16)
    assert any(n.level == 0 and n.ix == 1 for n in nodes)


# -- the headset's options (#895): off by default, the desktop's choice unchanged --

def _keys(nodes):
    return [(n.level, n.ix, n.iy, n.iz) for n in nodes]


def test_without_the_options_the_choice_is_the_desktops():
    """Two fixed choices, taken from the code before ``clip_box``, ``focus`` and
    several frusta existed: a mixed-level cover under a budget, and a
    perspective view with frustum planes, a direction, a halo and a block
    limit."""
    layout = _layout()
    nodes = choose_nodes(layout, _near(layout), budget_voxels=120_000, node_size=NODE)
    assert _keys(nodes) == [(0, 4, 0, 0), (0, 4, 0, 1), (0, 4, 0, 2), (0, 4, 0, 3), (0, 4, 1, 0),
                            (0, 4, 1, 1), (0, 4, 1, 2), (0, 4, 1, 3), (1, 2, 1, 0), (1, 2, 1, 1),
                            (2, 0, 0, 0)]
    camera = Camera(position=(60.0, 60.0, -30.0), viewport_height_px=1500, view_angle=40,
                    direction=(0.1, 0.1, 1.0),
                    planes=[(1, 0, 0, -30), (-1, 0, 0, 100), (0, 1, 0, -20), (0, -1, 0, 120),
                            (0, 0, 1, 50), (0, 0, -1, 300)])
    nodes = choose_nodes(layout, camera, budget_voxels=300_000, node_size=NODE, max_nodes=14, halo=1)
    assert _keys(nodes) == [(1, 0, 0, 0), (1, 0, 0, 1), (1, 0, 1, 0), (1, 0, 1, 1),
                            (1, 1, 0, 0), (1, 1, 0, 1), (1, 1, 1, 0), (1, 1, 1, 1)]


def _cube128():
    """A 128-voxel cube (whole nodes at every level), seen from a distance
    where every node's voxels look much larger than a pixel: the budget alone
    decides how far the blocks are refined."""
    layout = _layout((128, 128, 128))
    eye = np.array((64.0, 64.0, -200.0))
    axis = (np.array((110.0, 110.0, 30.0)) - eye)
    axis /= np.linalg.norm(axis)
    camera = Camera(position=tuple(eye), viewport_height_px=1000, view_angle=20,
                    direction=tuple(axis))
    return layout, camera, axis


def test_a_clip_box_spends_the_budget_inside_it():
    layout, camera, _ = _cube128()
    budget = 600_000
    free = choose_nodes(layout, camera, budget_voxels=budget, node_size=NODE)
    box = (0.0, 40.0, 0.0, 40.0, 0.0, 40.0)           # a corner of the cube
    clipped = choose_nodes(layout, camera, budget_voxels=budget, node_size=NODE, clip_box=box)
    assert sum(_node_voxels(layout, NODE, n) for n in clipped) <= budget
    for n in clipped:                                   # every block meets the box
        lo, hi = node_box(layout, NODE, n)
        assert all(hi[i] - 0.5 > box[2 * i] and lo[i] - 0.5 < box[2 * i + 1] for i in range(3))
    # Without the box the budget leaves the cube in two levels; the crop gets level 0.
    assert {n.level for n in free} == {0, 1}
    assert {n.level for n in clipped} == {0} and len(clipped) < len(free)
    # A box away from the cube leaves nothing.
    assert choose_nodes(layout, camera, budget_voxels=budget, node_size=NODE,
                        clip_box=(500, 600, 500, 600, 500, 600)) == []


def test_a_node_is_in_view_when_either_frustum_has_it():
    layout = _layout()
    nz, ny, nx = layout.shapes[0]
    left = [(1, 0, 0, -90), (-1, 0, 0, 120), (0, 1, 0, 1000), (0, -1, 0, 1000),
            (0, 0, 1, 1000), (0, 0, -1, 1000)]          # x in [90, 120]
    right = [(1, 0, 0, 0), (-1, 0, 0, 30), (0, 1, 0, 1000), (0, -1, 0, 1000),
             (0, 0, 1, 1000), (0, 0, -1, 1000)]         # x in [0, 30]
    base = dict(position=(70.0, 60.0, -5.0), viewport_height_px=4000)
    one = choose_nodes(layout, Camera(**base, planes=left), budget_voxels=10 ** 9, node_size=NODE)
    both = choose_nodes(layout, Camera(**base, planes=left, more_planes=(right,)),
                        budget_voxels=10 ** 9, node_size=NODE)
    xs = lambda nodes: {int(node_box(layout, NODE, n)[0][0]) for n in nodes}   # noqa: E731
    assert max(xs(one)) >= 90 and min(xs(one)) >= 64
    assert min(xs(both)) == 0 and max(xs(both)) >= 90 and len(both) > len(one)


def test_the_focus_refines_the_view_centre_first():
    layout, camera, axis = _cube128()
    budget = 600_000
    eye = np.asarray(camera.position)
    plain = choose_nodes(layout, camera, budget_voxels=budget, node_size=NODE)
    centred = choose_nodes(layout, camera, budget_voxels=budget, node_size=NODE,
                           focus=Focus(axis=tuple(axis), sigma_deg=5.0, floor=0.05))

    def mean_angle_of_finest(nodes):
        finest = [n for n in nodes if n.level == min(m.level for m in nodes)]
        out = []
        for n in finest:
            lo, hi = node_box(layout, NODE, n)
            d = (lo + hi) / 2 - eye
            out.append(np.degrees(np.arccos(np.dot(d, axis) / np.linalg.norm(d))))
        return float(np.mean(out))

    assert sum(_node_voxels(layout, NODE, n) for n in centred) <= budget
    assert (_covered(layout, centred) == 1).all()             # still a complete cover
    # The same number of finest blocks, but around the view axis (measured:
    # 27 degrees from it without a focus, 6 with).
    assert min(n.level for n in centred) == min(n.level for n in plain) == 0
    assert mean_angle_of_finest(centred) < 0.5 * mean_angle_of_finest(plain)


def test_the_focus_weight_falls_with_the_angle_and_counts_a_covering_node_whole():
    layout = _layout()
    camera = Camera(position=(-60.0, 60.0, 50.0), viewport_height_px=700, direction=(1.0, 0.0, 0.0))
    focus = Focus(axis=(1.0, 0.0, 0.0), sigma_deg=10.0, floor=0.1)
    on_axis = focus_weight(layout, NODE, Node(0, 2, 1, 1), camera, focus)       # x 64..96, y 32..64, z 32..64
    off_axis = focus_weight(layout, NODE, Node(0, 2, 3, 0), camera, focus)      # y 96..120
    assert on_axis == pytest.approx(1.0) and 0.1 <= off_axis < 0.5
    inside = Camera(position=(70.0, 40.0, 40.0), viewport_height_px=700, direction=(0.0, 1.0, 0.0))
    assert focus_weight(layout, NODE, Node(0, 2, 1, 1), inside, focus) == 1.0


def test_the_focus_does_not_refine_a_node_that_is_already_fine_enough():
    layout = _layout()
    far = Camera(position=(70.0, 60.0, -1e6), viewport_height_px=1000, direction=(0.0, 0.0, 1.0))
    focus = Focus(axis=(0.0, 0.0, 1.0))
    nodes = choose_nodes(layout, far, budget_voxels=10 ** 9, node_size=NODE, focus=focus)
    assert min(n.level for n in nodes) == len(layout.shapes) - 1


def _emission_layout(bright_bricks, faint=0.12):
    """A 112-voxel-long strip (nodes of 32 along x, the last of 16: half the
    cost) whose level-0 brick maxima are ``faint`` (just above a 0.1
    threshold) except in ``bright_bricks`` (x brick indices), which hold 1."""
    shapes = level_shapes((32, 32, 112), BRICK)
    g0 = np.full(tuple(-(-n // BRICK) for n in shapes[0]), faint, dtype=np.float32)
    for bx in bright_bricks:
        g0[:, :, bx] = 1.0
    maxima = [g0]
    for level in range(1, len(shapes)):
        maxima.append(_pool_max(maxima[-1], tuple(-(-n // BRICK) for n in shapes[level])))
    return PyramidLayout(BRICK, shapes, maxima)


def test_a_cheap_faint_node_does_not_take_the_level_0_slot_of_a_costlier_bright_one():
    """The sparse-cube case of #926: the camera is next to the small edge node
    (x 96..112, which holds a bit above the threshold), the emission is in the
    first one (x 0..32, twice the voxels), and the budget holds two level-0
    nodes of either kind but not both. Plain, the near one is refined first."""
    layout = _emission_layout(bright_bricks=(0, 1))
    camera = Camera(position=(112.0, 16.0, -5.0), viewport_height_px=4000)
    kwargs = dict(budget_voxels=80_000, node_size=NODE, threshold=0.1)
    plain = choose_nodes(layout, camera, **kwargs)
    weighted = choose_nodes(layout, camera, content=Content(0.1, 1.0, split=False), **kwargs)
    assert {(n.level, n.ix) for n in plain if n.level == 0} == {(0, 2), (0, 3)}
    assert Node(0, 0, 0, 0) in weighted
    assert not [n for n in weighted if n.level == 0 and n.ix >= 2]
    assert sum(_node_voxels(layout, NODE, n) for n in weighted) <= 80_000
    assert (_covered(layout, weighted) == 1).all()


def test_a_node_with_nothing_above_the_ramp_stays_at_its_level():
    """The faint nodes are above the threshold (kept) but below where the ramp
    starts: they are drawn, not refined, however much budget there is."""
    layout = _emission_layout(bright_bricks=(0, 1))
    camera = Camera(position=(112.0, 16.0, -5.0), viewport_height_px=4000)
    nodes = choose_nodes(layout, camera, budget_voxels=10 ** 9, node_size=NODE, threshold=0.1,
                         content=Content(0.5, 1.0, split=False))
    assert {n.level for n in nodes if n.ix < 2 and n.level == 0} == {0}       # the emission: level 0
    assert [n.level for n in nodes if n.level != 0] == [1]                     # the rest: one level-1 node
    assert min(n.ix for n in nodes if n.level == 1) == 1                       # x 64..112
    # Plain, with room, everything is level 0.
    assert {n.level for n in choose_nodes(layout, camera, budget_voxels=10 ** 9, node_size=NODE,
                                          threshold=0.1)} == {0}


def test_content_is_the_mean_excess_of_the_bricks_not_the_peak():
    """One hot brick makes a node's peak but a small part of its content."""
    shapes = level_shapes((32, 32, 128), BRICK)
    g0 = np.full(tuple(-(-n // BRICK) for n in shapes[0]), 0.0, dtype=np.float32)
    g0[:, :, 0] = 1.0                       # node 0: 4 of its 8 bricks saturate the ramp
    g0[0, 0, 4] = 1.0                       # node 2: one brick of 8
    maxima = [g0]
    for level in range(1, len(shapes)):
        maxima.append(_pool_max(maxima[-1], tuple(-(-n // BRICK) for n in shapes[level])))
    layout = PyramidLayout(BRICK, shapes, maxima)
    content = Content(0.1, 1.0)
    assert _node_content(layout, NODE, Node(0, 0, 0, 0), content) == pytest.approx(0.5)
    assert _node_content(layout, NODE, Node(0, 2, 0, 0), content) == pytest.approx(1 / 8)
    assert _node_content(layout, NODE, Node(0, 1, 0, 0), content) == 0.0
    # A new ramp is read again, not served from the last one.
    assert _node_content(layout, NODE, Node(0, 0, 0, 0), Content(0.1, 0.1)) == pytest.approx(0.5)
    assert _node_content(layout, NODE, Node(0, 0, 0, 0), Content(2.0, 3.0)) == 0.0


def test_the_content_weight_leaves_a_uniform_cube_and_the_desktop_choice_alone():
    """Everything equally bright: every weight is 1 and the choice is the plain
    one; ``content=None`` (the default) is the plain one by construction."""
    layout = _layout(maxima=True, fill=1.0)
    camera = _near(layout)
    plain = choose_nodes(layout, camera, budget_voxels=120_000, node_size=NODE, threshold=0.5)
    assert choose_nodes(layout, camera, budget_voxels=120_000, node_size=NODE, threshold=0.5,
                        content=None) == plain
    assert choose_nodes(layout, camera, budget_voxels=120_000, node_size=NODE, threshold=0.5,
                        content=Content(0.5, 1.0, split=False)) == plain
    # A pyramid without maxima has nothing to weigh by: the option is ignored.
    bare = _layout()
    assert (choose_nodes(bare, _near(bare), budget_voxels=120_000, node_size=NODE,
                         content=Content(0.5, 1.0))
            == choose_nodes(bare, _near(bare), budget_voxels=120_000, node_size=NODE))


def test_blank_bricks_count_zero_and_a_log_ramp_is_measured_in_decades():
    shapes = level_shapes((32, 32, 64), BRICK)
    g0 = np.full(tuple(-(-n // BRICK) for n in shapes[0]), np.nan, dtype=np.float32)
    g0[0, 0, 0] = 1.0                       # node 0: one saturating brick, seven blank
    g0[:, :, 2:] = 1e-4                     # node 1: every brick at 1e-4
    maxima = [g0]
    for level in range(1, len(shapes)):
        maxima.append(_pool_max(maxima[-1], tuple(-(-n // BRICK) for n in shapes[level])))
    layout = PyramidLayout(BRICK, shapes, maxima)
    assert _node_content(layout, NODE, Node(0, 0, 0, 0), Content(1e-6, 1.0)) == pytest.approx(1 / 8)
    # 1e-4 on a ramp from 1e-6 to 1: a third of the way in decades, 1e-4 of the way linearly.
    assert _node_content(layout, NODE, Node(0, 1, 0, 0), Content(1e-6, 1.0, log=True)) == pytest.approx(1 / 3)
    assert _node_content(layout, NODE, Node(0, 1, 0, 0), Content(1e-6, 1.0)) == pytest.approx(1e-4, rel=0.01)
    # A brick at the floor is content for a step ramp, as the threshold test keeps its node.
    assert _node_content(layout, NODE, Node(0, 1, 0, 0), Content(1e-4, 1e-4)) == 1.0


def _split_case(budget, split, max_nodes=None):
    layout = _emission_layout(bright_bricks=(0, 1))
    camera = Camera(position=(112.0, 16.0, -5.0), viewport_height_px=4000)
    nodes = choose_nodes(layout, camera, budget_voxels=budget, node_size=NODE, threshold=0.1,
                         max_nodes=max_nodes, content=Content(0.1, 1.0, split=split))
    return layout, nodes


def test_a_split_that_does_not_fit_refines_the_children_with_content_and_keeps_the_rest_as_parts():
    """The first level-1 node (x 0..64) has two children (x 0..32 and 32..64),
    only the first holds the emission; both level-0 children together do not
    fit 50 000 voxels, the bright one and the other's part do. Without the
    partial split the node stays whole at level 1."""
    layout, whole = _split_case(50_000, split=False)
    assert [(n.level, n.ix, n.part) for n in whole] == [(1, 0, -1), (1, 1, -1)]
    layout, nodes = _split_case(50_000, split=True)
    assert [(n.level, n.ix, n.part) for n in nodes] == [(0, 0, -1), (1, 0, 1), (1, 1, -1)]
    assert sum(_node_voxels(layout, NODE, n) for n in nodes) <= 50_000
    assert (_covered(layout, nodes) == 1).all()               # a complete cover, no overlap


def test_a_part_is_one_childs_box_at_the_nodes_level_and_nothing_overlaps():
    layout = _emission_layout(bright_bricks=(0, 1))
    kids = {k.ix: k for k in (Node(0, 0, 0, 0), Node(0, 1, 0, 0))}
    for ix, kid in kids.items():
        part = Node(1, 0, 0, 0, ix)
        lo, hi = node_box(layout, NODE, part)
        klo, khi = node_box(layout, NODE, kid)
        assert (lo == klo).all() and (hi == khi).all()
        zs, ys, xs = node_region(layout, NODE, part)
        assert (xs.start * 2, xs.stop * 2) == (klo[0], khi[0])      # the node's level: half the samples
        assert (zs.stop - zs.start, ys.stop - ys.start) == (16, 16)


def test_a_partial_split_keeps_the_block_count_and_the_budget():
    for budget, limit in ((30_000, None), (60_000, 4), (60_000, 3), (50_000, 3)):
        layout, nodes = _split_case(budget, split=True, max_nodes=limit)
        assert sum(_node_voxels(layout, NODE, n) for n in nodes) <= budget
        if limit is not None:
            assert len(nodes) <= limit
        assert (_covered(layout, nodes) == 1).all()


def test_the_partial_split_is_off_without_content_or_with_split_false_or_one_brick_nodes():
    layout, nodes = _split_case(50_000, split=False)
    assert all(n.part < 0 for n in nodes)
    camera = Camera(position=(112.0, 16.0, -5.0), viewport_height_px=4000)
    plain = choose_nodes(layout, camera, budget_voxels=50_000, node_size=NODE, threshold=0.1)
    assert all(n.part < 0 for n in plain)
    # Nodes of one brick cannot be halved into whole bricks.
    one = choose_nodes(layout, camera, budget_voxels=50_000, node_size=BRICK, threshold=0.1,
                       content=Content(0.1, 1.0))
    assert all(n.part < 0 for n in one)


def test_with_room_the_partial_split_ends_where_the_plain_choice_does_and_unrefined_parts_merge_back():
    layout = _layout(maxima=True, fill=1.0)
    camera = _near(layout)
    plain = choose_nodes(layout, camera, budget_voxels=10 ** 9, node_size=NODE, threshold=0.5)
    split = choose_nodes(layout, camera, budget_voxels=10 ** 9, node_size=NODE, threshold=0.5,
                         content=Content(0.5, 1.0))
    assert split == plain and all(n.part < 0 for n in split)
    # Tight: nothing could be refined, so no node is left cut into parts.
    layout, nodes = _split_case(20_000, split=True)
    assert [(n.level, n.ix, n.part) for n in nodes] == [(1, 0, -1), (1, 1, -1)]


def test_a_clipped_view_never_merges_parts_back_into_a_node_that_costs_more():
    """Children outside the crop are not parts: the parts of a node cover less
    than the node, and merging them back would spend voxels nobody accounted
    for (a regression found by review: 129 576 voxels for a 114 000 budget)."""
    shapes = level_shapes((64, 64, 128), BRICK)
    layout = PyramidLayout(BRICK, shapes, [np.ones(tuple(-(-n // BRICK) for n in s), np.float32) for s in shapes])
    camera = Camera(position=(0.0, 0.0, -5.0), viewport_height_px=4000)
    nodes = choose_nodes(layout, camera, budget_voxels=114_000, node_size=NODE, halo=1,
                         clip_box=(0, 112, 0, 64, 12, 20), content=Content(0.1, 1.0))
    assert sum(_node_voxels(layout, NODE, n, 1) for n in nodes) <= 114_000


def test_a_part_is_refined_when_its_node_was_even_if_its_own_box_is_farther_than_a_pixel():
    """The split is taken because the node's voxels look larger than a pixel at
    its nearest point; a part's box starts farther away, and must not be asked
    again: with room, the partial split ends where the plain choice does at
    every distance (a regression found by measuring the multiscale cube)."""
    layout = _layout((128, 128, 128), maxima=True, fill=1.0)
    # A level-1 node's voxels look a pixel across at about 5680 voxels.
    for distance in range(5500, 5800, 3):
        camera = Camera(position=(64.0, 64.0, -float(distance)), viewport_height_px=1000, view_angle=20,
                        direction=(0.0, 0.0, 1.0))
        kwargs = dict(budget_voxels=10 ** 9, node_size=NODE, threshold=0.5)
        assert (choose_nodes(layout, camera, content=Content(0.5, 1.0), **kwargs)
                == choose_nodes(layout, camera, **kwargs)), distance
