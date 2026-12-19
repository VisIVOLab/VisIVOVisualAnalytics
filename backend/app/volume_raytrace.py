"""Ray-traced volume rendering (issue #106): a still of a 3-D grid as a medium
that emits and absorbs light, graded afterwards, as the particles of #101 are.

A grid holds an emissivity ``e`` per voxel (light per unit length) and, for
the colour, an index ``c`` in [0, 1] into a colour table: brightness from one
quantity, colour from another (a two-field colour table). Each ray is marched
front to back through the grid, sampled trilinearly every ``step`` (half a
voxel by default); a grey absorption ``k = kappa e`` dims what lies behind, so
along the ray

    dI = T rgb(c) e dl,        dT = -T k dl,

integrated exactly over each step for a constant sample (``(1 - exp(-k dl)) /
k``, ``dl`` without absorption). The light is accumulated in floating point,
without a ceiling, and turned into a picture by the particles' tone curves
(app/particle_raytrace.py, ``tone_map``).

The grid's points span ``box`` (x0, x1, y0, y1, z0, z1) in world coordinates,
point-centred as a vtkImageData of origin ``x0`` whose extent fills the box:
the desktop's 3-D view places a cube (or its decimated preview) at voxel
coordinates, and a grid of any resolution laid over the same box draws the
same view through the same camera.

The projected map integrates the emissivity, taken as a density, and the
density-weighted mean of a second quantity along each line of sight, without
perspective and optionally within a slab around the focal plane: the
particles' projected map for a grid.

Transfer-function mode (issue #896). The headset's still view is refined at
full resolution by this marcher, and must look like the GPU frame beside it
(the volume mapper of the render session), so it does not use the emissivity
model above. :func:`render_transfer` draws a scalar grid the way the mapper
draws the session's volume: the value at each sample, trilinear in the grid,
is looked up in the session's colour and opacity transfer functions
(:func:`transfer_tables`), the opacity is corrected for the step
(``1 - (1 - a)^(step / unit)``, the unit distance being one voxel, as the
session sets it) and the samples are composited front to back, stopping at an
opacity of 0.99. The first sample whose opacity is above zero is the pixel's
depth, the same definition as the mapper's render-to-image depth. The rays
come from an off-axis pinhole (:class:`RayFan`), so any eye of a headset, or a
rectangle of it, is drawn. It runs in bands of rows, so a caller can drop it
between two of them.

The same marcher draws the session's other looks (issue #939, ``MODES``): the
mapper's maximum and minimum intensity blends, the clipping planes (the rays
start and end at them) and the isosurface actor's surface, each with the
depth rule of the GPU frame it lies over.
"""
from __future__ import annotations

import logging
import math
import threading
from dataclasses import dataclass

import numpy as np

from .numba_parallel import LOCK as PARALLEL
from .particle_raytrace import Camera, parallel_camera

try:   # numba is a backend dependency; the fallback only keeps imports working
    from numba import njit, prange
except ImportError:   # pragma: no cover
    njit = None
    prange = range

# Light below this transmittance is not worth marching on for.
_OPAQUE = 1e-4
# The opacity at which a transfer-function ray stops (the volume mapper's).
_STOP = 0.99
# The opacity at which a sample counts as the first hit of its ray (the pixel's
# depth). The volume mapper's depth image puts it at the first sample above
# zero opacity, but its opacity (a texture lookup, corrected for the step) is
# measurably higher than the ramp's tail: on a volume with a soft edge the hits
# match in number and depth (within 2 voxels at the median) from 0.02, on a
# sharp one (a threshold step) within 0.2 voxel at any value up to 0.02.
HIT_OPACITY = 0.02
# A pixel with no sample above zero opacity: a number, not inf (the kernels are
# compiled with fastmath, which assumes there are no infinities).
_NONE = 1e30
#: The looks of the transfer-function marcher (issue #939), the kernel's
#: ``mode``: the volume mapper's blend modes and the isosurface actor.
MODES = {"composite": 0, "mip": 1, "minip": 2, "iso": 3}


def _basis(camera: Camera):
    pos = np.asarray(camera.position, dtype=np.float64)
    fp = np.asarray(camera.focal_point, dtype=np.float64)
    forward = fp - pos
    forward /= np.linalg.norm(forward) or 1.0
    up = np.asarray(camera.view_up, dtype=np.float64)
    right = np.cross(forward, up)
    right /= np.linalg.norm(right) or 1.0
    up = np.cross(right, forward)
    return pos, fp, forward, right, up


def _rays(camera: Camera, width: int, height: int):
    """The rays' frame: origin, forward, right, up, and pixels per world unit
    (parallel) or the focal length in pixels (perspective)."""
    pos, _fp, forward, right, up = _basis(camera)
    if camera.parallel:
        scale = height / (2.0 * max(camera.parallel_scale, 1e-30))
    else:
        scale = (height / 2.0) / math.tan(math.radians(camera.view_angle) / 2.0)
    return pos, forward, right, up, scale


def default_step(shape: tuple[int, int, int], box) -> float:
    """Half the smallest voxel side, in world units."""
    nz, ny, nx = shape
    sides = [(box[1] - box[0]) / max(nx - 1, 1), (box[3] - box[2]) / max(ny - 1, 1),
             (box[5] - box[4]) / max(nz - 1, 1)]
    positive = [s for s in sides if s > 0]
    return 0.5 * (min(positive) if positive else 1.0)


if njit is not None:
    @njit(cache=True, nogil=True, fastmath=True)
    def _sample(grid, gx, gy, gz):
        nz, ny, nx = grid.shape
        if gx < 0.0 or gy < 0.0 or gz < 0.0 or gx > nx - 1 or gy > ny - 1 or gz > nz - 1:
            return 0.0
        x0 = min(int(gx), nx - 2) if nx > 1 else 0
        y0 = min(int(gy), ny - 2) if ny > 1 else 0
        z0 = min(int(gz), nz - 2) if nz > 1 else 0
        fx, fy, fz = gx - x0, gy - y0, gz - z0
        x1 = x0 + 1 if nx > 1 else 0
        y1 = y0 + 1 if ny > 1 else 0
        z1 = z0 + 1 if nz > 1 else 0
        c00 = grid[z0, y0, x0] * (1.0 - fx) + grid[z0, y0, x1] * fx
        c10 = grid[z0, y1, x0] * (1.0 - fx) + grid[z0, y1, x1] * fx
        c01 = grid[z1, y0, x0] * (1.0 - fx) + grid[z1, y0, x1] * fx
        c11 = grid[z1, y1, x0] * (1.0 - fx) + grid[z1, y1, x1] * fx
        return ((c00 * (1.0 - fy) + c10 * fy) * (1.0 - fz)
                + (c01 * (1.0 - fy) + c11 * fy) * fz)

    @njit(cache=True, nogil=True, fastmath=True)
    def _sample_nearest(grid, gx, gy, gz):
        """The voxel nearest to the point: a minimum-intensity projection reads the
        voxels as they are, as the mapper's nearest interpolation does (a blend of a
        voxel and a blank or excluded neighbour is a value that exists nowhere)."""
        nz, ny, nx = grid.shape
        if gx < 0.0 or gy < 0.0 or gz < 0.0 or gx > nx - 1 or gy > ny - 1 or gz > nz - 1:
            return 0.0
        return grid[min(int(gz + 0.5), nz - 1), min(int(gy + 0.5), ny - 1),
                    min(int(gx + 0.5), nx - 1)]

    @njit(cache=True, nogil=True, fastmath=True)
    def _span(ox, oy, oz, dx, dy, dz, box):
        """The ray's parameter range inside the box (t0 > t1: it misses)."""
        t0, t1 = -1e300, 1e300
        o = (ox, oy, oz)
        d = (dx, dy, dz)
        for a in range(3):
            lo, hi = box[2 * a], box[2 * a + 1]
            if abs(d[a]) < 1e-30:
                if o[a] < lo or o[a] > hi:
                    return 1.0, 0.0
                continue
            ta, tb = (lo - o[a]) / d[a], (hi - o[a]) / d[a]
            if ta > tb:
                ta, tb = tb, ta
            t0, t1 = max(t0, ta), min(t1, tb)
        return t0, t1

    @njit(parallel=True, cache=True, nogil=True, fastmath=True)
    def _march(emission, colour, lut, kappa, box, origin, forward, right, up, scale,
               parallel, width, height, step, slab_lo, slab_hi, fp_depth, moments):
        """The light of each pixel, ``(height, width, 3)``. ``moments``: the
        first channel integrates ``e``, the second ``e c`` (the projected
        map's density and weighted sum), without absorption."""
        image = np.zeros((height, width, 3), dtype=np.float32)
        nz, ny, nx = emission.shape
        sx = (nx - 1) / (box[1] - box[0]) if box[1] > box[0] else 0.0
        sy = (ny - 1) / (box[3] - box[2]) if box[3] > box[2] else 0.0
        sz = (nz - 1) / (box[5] - box[4]) if box[5] > box[4] else 0.0
        n_lut = lut.shape[0]
        for py in prange(height):
            for px in range(width):
                u = px + 0.5 - width / 2.0
                v = height / 2.0 - (py + 0.5)
                if parallel:
                    ox = origin[0] + (u * right[0] + v * up[0]) / scale
                    oy = origin[1] + (u * right[1] + v * up[1]) / scale
                    oz = origin[2] + (u * right[2] + v * up[2]) / scale
                    dx, dy, dz = forward[0], forward[1], forward[2]
                else:
                    ox, oy, oz = origin[0], origin[1], origin[2]
                    dx = forward[0] + (u * right[0] + v * up[0]) / scale
                    dy = forward[1] + (u * right[1] + v * up[1]) / scale
                    dz = forward[2] + (u * right[2] + v * up[2]) / scale
                    norm = math.sqrt(dx * dx + dy * dy + dz * dz)
                    dx, dy, dz = dx / norm, dy / norm, dz / norm
                t0, t1 = _span(ox, oy, oz, dx, dy, dz, box)
                t0 = max(t0, 0.0)
                # The slab, along the line of sight: depth = t * cos where cos
                # is the ray's component along forward.
                cos = dx * forward[0] + dy * forward[1] + dz * forward[2]
                if slab_hi > slab_lo and cos > 1e-12:
                    t0 = max(t0, (fp_depth + slab_lo) / cos)
                    t1 = min(t1, (fp_depth + slab_hi) / cos)
                if not t1 > t0:
                    continue
                # Each step's sample at an offset of its own per pixel, so the
                # steps do not band; each sample stands for its whole step. A
                # map is a measurement: its samples at the steps' middles,
                # exact for a field linear along the ray.
                jitter = 0.5 if moments else (
                    (((px * 73856093) ^ (py * 19349663)) & 1023) / 1024.0)
                seg = t0
                r, g, b, trans = 0.0, 0.0, 0.0, 1.0
                while seg < t1:
                    dl = min(step, t1 - seg)
                    t = seg + jitter * dl
                    seg += step
                    wx, wy, wz = ox + t * dx, oy + t * dy, oz + t * dz
                    gx = (wx - box[0]) * sx
                    gy = (wy - box[2]) * sy
                    gz = (wz - box[4]) * sz
                    e = _sample(emission, gx, gy, gz)
                    if e > 0.0:
                        c = _sample(colour, gx, gy, gz)
                        if moments:
                            r += e * dl
                            g += e * c * dl
                        else:
                            k = kappa * e
                            if k > 0.0:
                                lost = -math.expm1(-k * dl)
                                f = trans * e * lost / k
                                trans *= 1.0 - lost
                            else:
                                f = trans * e * dl
                            i = int(c * (n_lut - 1) + 0.5)
                            i = 0 if i < 0 else (n_lut - 1 if i >= n_lut else i)
                            r += f * lut[i, 0]
                            g += f * lut[i, 1]
                            b += f * lut[i, 2]
                            if trans < _OPAQUE:
                                break
                image[py, px, 0] = r
                image[py, px, 1] = g
                image[py, px, 2] = b
        return image

    @njit(cache=True, nogil=True, fastmath=True)
    def _sample_c(grid, gx, gy, gz):
        """:func:`_sample` with the coordinates held inside the grid: a sample
        on the face of the box a ray ends at must read the face (rounding puts
        it a hair outside, where ``_sample`` reads 0), or a surface is found
        where the volume only ends."""
        nz, ny, nx = grid.shape
        return _sample(grid, min(max(gx, 0.0), nx - 1.0), min(max(gy, 0.0), ny - 1.0),
                       min(max(gz, 0.0), nz - 1.0))

    @njit(cache=True, nogil=True, fastmath=True)
    def _tf_at(val, tlo, tscale, alpha, rgb):
        """``(opacity, r, g, b)`` of the transfer tables at ``val`` (linear
        between the samples, the ends held)."""
        n_tab = alpha.shape[0]
        f = (val - tlo) * tscale
        if f <= 0.0:
            i0, fr = 0, 0.0
        elif f >= n_tab - 1:
            i0, fr = n_tab - 2, 1.0
        else:
            i0 = int(f)
            fr = f - i0
        return (alpha[i0] + fr * (alpha[i0 + 1] - alpha[i0]),
                rgb[i0, 0] + fr * (rgb[i0 + 1, 0] - rgb[i0, 0]),
                rgb[i0, 1] + fr * (rgb[i0 + 1, 1] - rgb[i0, 1]),
                rgb[i0, 2] + fr * (rgb[i0 + 1, 2] - rgb[i0, 2]))

    @njit(cache=True, nogil=True, fastmath=True)
    def _grad(vol, gx, gy, gz):
        """The field's gradient at grid coordinates, by central differences
        one voxel either side (one-sided at the faces), as the isosurface
        filter takes its normals."""
        nz, ny, nx = vol.shape
        xp, xm = min(gx + 1.0, nx - 1.0), max(gx - 1.0, 0.0)
        yp, ym = min(gy + 1.0, ny - 1.0), max(gy - 1.0, 0.0)
        zp, zm = min(gz + 1.0, nz - 1.0), max(gz - 1.0, 0.0)
        ax = (_sample(vol, xp, gy, gz) - _sample(vol, xm, gy, gz)) / (xp - xm) if xp > xm else 0.0
        ay = (_sample(vol, gx, yp, gz) - _sample(vol, gx, ym, gz)) / (yp - ym) if yp > ym else 0.0
        az = (_sample(vol, gx, gy, zp) - _sample(vol, gx, gy, zm)) / (zp - zm) if zp > zm else 0.0
        return ax, ay, az

    @njit(parallel=True, cache=True, nogil=True, fastmath=True)
    def _march_tf(vol, rgb, alpha, tlo, tscale, thr, grid_o, inv_sp, box, eye, d00, ddx, ddy,
                  t_near, t_far, step, hit_acc, row0, row1, width, height, out, first,
                  mode, planes, iso, iso_rgb, nmat):
        """Rows ``row0..row1`` of the transfer-function picture (see
        :func:`render_transfer`). Pixel (u, v) looks along ``d00 + u ddx + v
        ddy`` (v down from the top row), whose depth along the eye's axis is
        1, so the ray's parameter t is the depth of its points and a step of
        ``step`` voxels is ``step / |d|`` of it. ``out`` and ``first`` are
        written with their rows bottom first, as the GPU frames are.
        ``mode`` is :data:`MODES`; ``planes`` (k, 4): each ``n . x >= c`` keeps
        its side, the ray starts and ends at them; ``iso``, ``iso_rgb`` and
        ``nmat`` (voxel normals to the eye's) serve the isosurface."""
        n_tab = alpha.shape[0]
        for py in prange(row0, row1):
            orow = height - 1 - py
            for px in range(width):
                u = px + 0.5
                v = py + 0.5
                dx = d00[0] + u * ddx[0] + v * ddy[0]
                dy = d00[1] + u * ddx[1] + v * ddy[1]
                dz = d00[2] + u * ddx[2] + v * ddy[2]
                norm = math.sqrt(dx * dx + dy * dy + dz * dz)
                t0, t1 = _span(eye[0], eye[1], eye[2], dx, dy, dz, box)
                t0 = max(t0, t_near)
                t1 = min(t1, t_far)
                for k in range(planes.shape[0]):
                    s0 = planes[k, 0] * eye[0] + planes[k, 1] * eye[1] + planes[k, 2] * eye[2] - planes[k, 3]
                    sd = planes[k, 0] * dx + planes[k, 1] * dy + planes[k, 2] * dz
                    if abs(sd) < 1e-30:
                        if s0 < 0.0:
                            t1 = t0 - 1.0
                    elif sd > 0.0:
                        t0 = max(t0, -s0 / sd)
                    else:
                        t1 = min(t1, -s0 / sd)
                out[orow, px, 0] = 0.0
                out[orow, px, 1] = 0.0
                out[orow, px, 2] = 0.0
                out[orow, px, 3] = 0.0
                first[orow, px] = _NONE
                if not t1 > t0:
                    continue
                dt = step / norm
                # Each ray's samples at an offset of their own (a hash of the
                # pixel, fixed from frame to frame): no banding, and the
                # mapper jitters its rays too.
                jitter = (((px * 73856093) ^ (py * 19349663)) & 1023) / 1024.0
                t = t0 + jitter * dt
                r, g, b, acc = 0.0, 0.0, 0.0, 0.0
                hit = _NONE
                if mode == 3:
                    # The first crossing of the iso value, from either side:
                    # bisected between the two samples that straddle it, lit by
                    # the headlight (the eye's axis) on a two-sided surface.
                    tp = t
                    above = _sample_c(vol, (eye[0] + tp * dx - grid_o[0]) * inv_sp,
                                    (eye[1] + tp * dy - grid_o[1]) * inv_sp,
                                    (eye[2] + tp * dz - grid_o[2]) * inv_sp) >= iso
                    while t < t1:
                        t += dt
                        if t > t1:
                            t = t1
                        now = _sample_c(vol, (eye[0] + t * dx - grid_o[0]) * inv_sp,
                                      (eye[1] + t * dy - grid_o[1]) * inv_sp,
                                      (eye[2] + t * dz - grid_o[2]) * inv_sp) >= iso
                        if now != above:
                            lo_t, hi_t = tp, t
                            for _ in range(8):
                                mid = 0.5 * (lo_t + hi_t)
                                m = _sample_c(vol, (eye[0] + mid * dx - grid_o[0]) * inv_sp,
                                            (eye[1] + mid * dy - grid_o[1]) * inv_sp,
                                            (eye[2] + mid * dz - grid_o[2]) * inv_sp) >= iso
                                if m == above:
                                    lo_t = mid
                                else:
                                    hi_t = mid
                            hit = 0.5 * (lo_t + hi_t)
                            gx = (eye[0] + hit * dx - grid_o[0]) * inv_sp
                            gy = (eye[1] + hit * dy - grid_o[1]) * inv_sp
                            gz = (eye[2] + hit * dz - grid_o[2]) * inv_sp
                            ax, ay, az = _grad(vol, gx, gy, gz)
                            nx_ = nmat[0, 0] * ax + nmat[0, 1] * ay + nmat[0, 2] * az
                            ny_ = nmat[1, 0] * ax + nmat[1, 1] * ay + nmat[1, 2] * az
                            nz_ = nmat[2, 0] * ax + nmat[2, 1] * ay + nmat[2, 2] * az
                            nl = math.sqrt(nx_ * nx_ + ny_ * ny_ + nz_ * nz_)
                            lit = abs(nz_) / nl if nl > 1e-30 else 0.0
                            r, g, b, acc = lit * iso_rgb[0], lit * iso_rgb[1], lit * iso_rgb[2], 1.0
                            break
                        tp = t
                    out[orow, px, 0] = r
                    out[orow, px, 1] = g
                    out[orow, px, 2] = b
                    out[orow, px, 3] = acc
                    first[orow, px] = hit
                    continue
                if mode != 0:
                    # Maximum or minimum intensity: the extreme of all the
                    # ray's samples, through the tables once, at the end (the
                    # mapper's: no step correction, no depth).
                    best = -_NONE if mode == 1 else _NONE
                    seen = False
                    while t < t1:
                        sx = (eye[0] + t * dx - grid_o[0]) * inv_sp
                        sy = (eye[1] + t * dy - grid_o[1]) * inv_sp
                        sz = (eye[2] + t * dz - grid_o[2]) * inv_sp
                        # MinIP reads the voxels as they are, as the mapper does.
                        val = _sample_nearest(vol, sx, sy, sz) if mode == 2 else _sample(vol, sx, sy, sz)
                        t += dt
                        if (val > best) if mode == 1 else (val < best):
                            best = val
                            seen = True
                    if not seen:
                        # A span shorter than the jittered first sample (the
                        # silhouette of the box): its middle stands for it,
                        # as the mapper draws that edge in full.
                        tm = 0.5 * (t0 + t1)
                        mx = (eye[0] + tm * dx - grid_o[0]) * inv_sp
                        my = (eye[1] + tm * dy - grid_o[1]) * inv_sp
                        mz = (eye[2] + tm * dz - grid_o[2]) * inv_sp
                        best = _sample_nearest(vol, mx, my, mz) if mode == 2 else _sample(vol, mx, my, mz)
                        seen = True
                    if seen:
                        a, cr, cg, cb = _tf_at(best, tlo, tscale, alpha, rgb)
                        a = min(max(a, 0.0), 1.0)
                        out[orow, px, 0] = cr * a
                        out[orow, px, 1] = cg * a
                        out[orow, px, 2] = cb * a
                        out[orow, px, 3] = a
                    continue
                while t < t1:
                    gx = (eye[0] + t * dx - grid_o[0]) * inv_sp
                    gy = (eye[1] + t * dy - grid_o[1]) * inv_sp
                    gz = (eye[2] + t * dz - grid_o[2]) * inv_sp
                    t += dt
                    val = _sample(vol, gx, gy, gz)
                    if val < thr:
                        continue
                    f = (val - tlo) * tscale
                    if f <= 0.0:
                        i0, fr = 0, 0.0
                    elif f >= n_tab - 1:
                        i0, fr = n_tab - 2, 1.0
                    else:
                        i0 = int(f)
                        fr = f - i0
                    a = alpha[i0] + fr * (alpha[i0 + 1] - alpha[i0])
                    if not a > 0.0:
                        continue
                    # The opacity of this step, from the opacity of one voxel.
                    ac = 1.0 if a >= 1.0 else 1.0 - math.exp(step * math.log1p(-a))
                    w = (1.0 - acc) * ac
                    if hit == _NONE and a > hit_acc:
                        hit = t - dt
                    r += w * (rgb[i0, 0] + fr * (rgb[i0 + 1, 0] - rgb[i0, 0]))
                    g += w * (rgb[i0, 1] + fr * (rgb[i0 + 1, 1] - rgb[i0, 1]))
                    b += w * (rgb[i0, 2] + fr * (rgb[i0 + 1, 2] - rgb[i0, 2]))
                    acc += w
                    if acc >= _STOP:
                        break
                out[orow, px, 0] = r
                out[orow, px, 1] = g
                out[orow, px, 2] = b
                out[orow, px, 3] = acc
                first[orow, px] = hit


def _call(emission, colour, lut, kappa, box, camera, width, height, step, slab, moments):
    if njit is None:   # pragma: no cover
        raise RuntimeError("Ray-traced volume rendering needs numba.")
    emission = np.ascontiguousarray(emission, dtype=np.float32)
    if colour is None:
        # One colour: any grid of the right shape indexes a one-entry table.
        colour = emission
        lut = np.asarray(lut, dtype=np.float32)[:1]
    colour = np.ascontiguousarray(colour, dtype=np.float32)
    if colour.shape != emission.shape:
        raise ValueError(f"The colour grid {colour.shape} is not the emission's "
                         f"{emission.shape}.")
    box = np.asarray(box, dtype=np.float64)
    if box.shape != (6,):
        raise ValueError("box: x0, x1, y0, y1, z0, z1.")
    origin, forward, right, up, scale = _rays(camera, width, height)
    step = float(step) if step else default_step(emission.shape, box)
    slab_lo = slab_hi = 0.0
    fp_depth = 0.0
    if slab:
        fp_depth = float((np.asarray(camera.focal_point, dtype=np.float64) - origin) @ forward)
        slab_lo, slab_hi = -slab / 2.0, slab / 2.0
    lut = np.ascontiguousarray(lut, dtype=np.float32)
    with PARALLEL:   # one parallel kernel at a time (app/numba_parallel.py)
        return _march(emission, colour, lut, float(kappa), box, origin, forward, right, up,
                      float(scale), bool(camera.parallel), int(width), int(height), step,
                      slab_lo, slab_hi, fp_depth, bool(moments))


def render(emission: np.ndarray, colour: np.ndarray | None, lut: np.ndarray, camera: Camera,
           width: int, height: int, *, box, absorption: float = 0.0,
           step: float | None = None) -> np.ndarray:
    """The light reaching each pixel, ``(height, width, 3)`` float32.

    ``emission``: (nz, ny, nx) light per unit length, >= 0; ``colour``: the
    same shape, indices in [0, 1] into ``lut`` ((K, 3) RGB; None: its first
    entry, a one-colour table); ``absorption``: the optical depth reached
    where the emitted light is brightest (0: emission only), measured on an
    emission-only pass at a quarter of the size, as for particles."""
    kappa = 0.0
    if absorption > 0:
        qw, qh = max(16, width // 4), max(16, height // 4)
        grey = np.ones((1, 3), dtype=np.float32)
        column = _call(emission, None, grey, 0.0, box, camera, qw, qh, step, None, False)[..., 0]
        lit = column[column > 0]
        ref = float(np.percentile(lit, 99.5)) if lit.size else 0.0
        kappa = float(absorption) / ref if ref > 0 else 0.0
    return _call(emission, colour, lut, kappa, box, camera, width, height, step, None, False)


def projected_maps(density: np.ndarray, value: np.ndarray | None, camera: Camera,
                   width: int, height: int, *, box, slab: float | None = None,
                   step: float | None = None) -> np.ndarray:
    """``(height, width, 2)``: the column of ``density`` along each line of
    sight, without perspective (within ``slab`` of the focal plane), and the
    density-weighted mean of ``value`` (NaN where nothing lies); as
    particle_raytrace.projected_maps for particles."""
    cam = parallel_camera(camera)
    v = None if value is None else np.nan_to_num(np.asarray(value, dtype=np.float32))
    light = _call(density, v, np.ones((1, 3), dtype=np.float32), 0.0, box, cam, width, height,
                  step, slab, True)
    column = light[..., 0]
    with np.errstate(divide="ignore", invalid="ignore"):
        mean = np.where(column > 0, light[..., 1] / column, np.nan)
    return np.stack([column, mean], axis=-1).astype(np.float32)


# ── The session's look, drawn as the volume mapper draws it (issue #896) ─────


@dataclass(frozen=True)
class RayFan:
    """The rays of an off-axis pinhole through a ``width`` x ``height`` image,
    in the grid's coordinates. Pixel (u, v) (centres at half integers, v down
    from the top row) looks from ``eye`` along ``d00 + u ddx + v ddy``, a
    direction whose depth along the eye's axis is 1: a point ``eye + t d`` is
    ``t`` deep, in the grid's units, so the depths and the near and far planes
    (``t_near``, ``t_far``) are in them. ``stereo._stereo_inset.eye_fan`` makes
    one from a headset's eye."""
    eye: np.ndarray
    d00: np.ndarray
    ddx: np.ndarray
    ddy: np.ndarray
    t_near: float
    t_far: float
    width: int
    height: int


@dataclass(frozen=True)
class TransferTables:
    """A colour and an opacity transfer function sampled at ``len(alpha)``
    values evenly spread over ``lo..hi`` (linear between the samples, the ends
    held beyond, as VTK's functions are): ``rgb`` (n, 3), ``alpha`` (n,).
    ``thr``: the value below which the opacity is zero (``-_NONE``: there is
    none, ``_NONE``: it is zero everywhere)."""
    lo: float
    hi: float
    rgb: np.ndarray
    alpha: np.ndarray
    thr: float

    @property
    def scale(self) -> float:
        return (len(self.alpha) - 1) / (self.hi - self.lo)


def transfer_tables(color_tf, opacity_tf, n: int = 4096) -> TransferTables:
    """The session's ``vtkColorTransferFunction`` and ``vtkPiecewiseFunction``
    (the volume property's, whatever set them: the page's points or a colour
    map and a threshold) as :class:`TransferTables` over the range their
    points span. 4096 samples: the mapper's own tables have 1024, so a step in
    the opacity (the threshold's) is at least as sharp."""
    lo = float(min(color_tf.GetRange()[0], opacity_tf.GetRange()[0]))
    hi = float(max(color_tf.GetRange()[1], opacity_tf.GetRange()[1]))
    if not hi > lo:
        hi = lo + 1.0
    rgb = np.zeros(3 * n, dtype=np.float64)
    alpha = np.zeros(n, dtype=np.float64)
    color_tf.GetTable(lo, hi, n, rgb)
    opacity_tf.GetTable(lo, hi, n, alpha)
    alpha = np.clip(alpha, 0.0, 1.0).astype(np.float32)
    seen = np.flatnonzero(alpha > 0)
    scale = (n - 1) / (hi - lo)
    # One sample below the first drawn: a value between the two interpolates.
    # Finite whatever happens: the kernels are compiled with fastmath.
    if not seen.size:
        thr = _NONE                       # nothing is ever drawn
    elif seen[0] == 0:
        thr = -_NONE                      # everything is
    else:
        thr = lo + (int(seen[0]) - 1) / scale
    return TransferTables(lo, hi, np.clip(rgb.reshape(n, 3), 0.0, 1.0).astype(np.float32), alpha,
                          float(thr))


def render_transfer(volume: np.ndarray, tables: TransferTables, fan: RayFan, *, grid_origin,
                    spacing: float, box, step: float, hit_opacity: float = HIT_OPACITY,
                    band_rows: int | None = None, abort=None, mode: str = "composite",
                    clip_planes=(), iso: float | None = None, iso_rgb=(1.0, 1.0, 1.0),
                    normal_matrix=None):
    """``(rgba, first)`` of ``volume`` seen through ``fan``, or None when
    ``abort()`` said so between two bands of rows.

    ``volume``: (nz, ny, nx) values (any strides: a window of a larger array
    is not copied), sample ``(i, j, k)`` at ``grid_origin + spacing * (k, j, i)``
    in the fan's coordinates; ``box``: the faces ``(x0, x1, y0, y1, z0, z1)``
    the picture is limited to (a crop; also limited to the samples). ``step``:
    the distance between samples, in the fan's units, which is also the
    opacity's unit: the opacity of a sample is that of one unit of length
    corrected to ``step``. ``rgba`` (height, width, 4) float32, the colour
    premultiplied by the opacity, rows bottom first; ``first`` (height,
    width): the depth ``t`` of the first sample above zero opacity (inf: none),
    rows bottom first. Held under :data:`PARALLEL` for each band.

    ``mode`` (:data:`MODES`), the looks of the GPU frame this one lies over:

    * ``"composite"``: as above.
    * ``"mip"``, ``"minip"``: the largest (smallest) value of the ray's
      samples, through the tables once: its colour, its opacity, with no step
      correction, as the mapper's maximum and minimum intensity blends. The
      mapper writes no depth in them, so ``first`` is inf everywhere.
    * ``"iso"``: the first crossing of ``iso`` along the ray, from either
      side, opaque, in ``iso_rgb`` (the colour table at the iso value, as the
      surface's scalars give it) times the headlight's diffuse term
      ``|n . axis|`` on a two-sided surface: ``normal_matrix`` (3 x 3) takes a
      gradient of the volume to the eye's space, so the eye's axis is its z.
      ``first`` is the crossing's depth.

    ``clip_planes``: ``[(normal, c), ...]``, each keeping ``normal . x >= c``
    in the fan's coordinates (a slab is two): the rays start and end at the
    planes (the render session passes none for ``"iso"``: its surface actor is
    not clipped by the volume mapper's planes)."""
    if njit is None:   # pragma: no cover
        raise RuntimeError("Ray-traced volume rendering needs numba.")
    nz, ny, nx = volume.shape
    org = np.asarray(grid_origin, dtype=np.float64)
    far = org + float(spacing) * np.array([nx - 1, ny - 1, nz - 1], dtype=np.float64)
    b = np.asarray(box, dtype=np.float64)
    drawn = np.array([max(b[0], org[0]), min(b[1], far[0]), max(b[2], org[1]), min(b[3], far[1]),
                      max(b[4], org[2]), min(b[5], far[2])], dtype=np.float64)
    h, w = int(fan.height), int(fan.width)
    out = np.zeros((h, w, 4), dtype=np.float32)
    first = np.full((h, w), _NONE, dtype=np.float32)
    rows = int(band_rows or max(8, h // 12))
    args = (volume, tables.rgb, tables.alpha, float(tables.lo), float(tables.scale),
            float(tables.thr), org, 1.0 / float(spacing), drawn,
            np.asarray(fan.eye, dtype=np.float64), np.asarray(fan.d00, dtype=np.float64),
            np.asarray(fan.ddx, dtype=np.float64), np.asarray(fan.ddy, dtype=np.float64),
            float(fan.t_near), float(fan.t_far), float(step), float(hit_opacity))
    if mode not in MODES:
        raise ValueError(f"mode must be one of {sorted(MODES)}.")
    planes = np.array([[*np.asarray(n, dtype=np.float64), float(c)] for n, c in clip_planes],
                      dtype=np.float64).reshape(-1, 4)
    if mode == "iso" and iso is None:
        raise ValueError("The isosurface needs its value.")
    extra = (MODES[mode], planes, float(iso if iso is not None else 0.0),
             np.asarray(iso_rgb, dtype=np.float64),
             np.eye(3) if normal_matrix is None else np.asarray(normal_matrix, dtype=np.float64))
    for r0 in range(0, h, rows):
        if abort is not None and abort():
            return None
        with PARALLEL:   # one parallel kernel at a time (app/numba_parallel.py)
            _march_tf(*args, r0, min(h, r0 + rows), w, h, out, first, *extra)
    first[first >= _NONE] = np.inf
    return out, first


def emission_from(field: np.ndarray, *, log10: bool = False, power: float = 1.0,
                  floor: float | None = None) -> np.ndarray:
    """An emissivity from a quantity: ``10**field`` when it holds a logarithm,
    raised to ``power`` (the particles' contrast), blanks and values at or
    below ``floor`` (default 0) dark; scaled so its 99.5th percentile over
    the lit voxels is 1, so the tone's automatic exposure starts sensibly
    whatever the units."""
    f = np.asarray(field, dtype=np.float32)
    if log10:
        # Scaled in the logarithm: 10 to a log luminosity (44 for erg/s)
        # does not fit a float, 10 to its distance from the reference does.
        logs = f[np.isfinite(f)]
        stride = max(1, logs.size // 2_000_000)
        ref = float(np.percentile(logs[::stride], 99.5)) if logs.size else 0.0
        with np.errstate(over="ignore", invalid="ignore"):
            e = np.power(np.float32(10.0), f - np.float32(ref), dtype=np.float32)
        # The floor on the logarithms themselves: compared after the power,
        # rounding lit some at it, and 10 to a far floor overflowed.
        keep = np.isfinite(e) & (e > 0)
        if floor is not None:
            keep &= f > np.float32(floor)
        e = np.where(keep, e, 0.0).astype(np.float32, copy=False)
        if power != 1.0:
            np.power(e, np.float32(power), out=e)
        return e
    # Light is never negative: a floor below 0 still darkens what is.
    e = np.where(np.isfinite(f) & (f > max(floor or 0.0, 0.0)), f, 0.0)
    e = e.astype(np.float32, copy=False)
    lit = e[e > 0]
    if lit.size:
        # A sample: the percentile of a 512³ grid in full is slow.
        stride = max(1, lit.size // 2_000_000)
        ref = float(np.percentile(lit[::stride], 99.5))
        if ref > 0:
            e /= np.float32(ref)
    if power != 1.0:
        np.power(e, np.float32(power), out=e)
    return e


def colour_index(field: np.ndarray, *, lo: float | None = None, hi: float | None = None,
                 log: bool = False, lit: np.ndarray | None = None
                 ) -> tuple[np.ndarray, float, float]:
    """Indices in [0, 1] into a colour table, from a quantity over [lo, hi];
    with the range used. An open end: the quantity's 1st or 99.9th
    percentile where ``lit`` (a mask: the voxels that emit; None: all) and
    the quantity is finite (positive, on a log scale), so the table spans
    the values that are seen, not an empty background's."""
    f = np.asarray(field, dtype=np.float32)
    seen = np.isfinite(f) if lit is None else (np.isfinite(f) & lit)
    values = f[seen]
    if log:
        values = values[values > 0]
    stride = max(1, values.size // 2_000_000)
    sample = values[::stride]
    if sample.size:
        dlo, dhi = (float(v) for v in np.percentile(sample, [1.0, 99.9]))
    else:
        dlo, dhi = 0.0, 1.0
    lo = dlo if lo is None else float(lo)
    hi = dhi if hi is None else float(hi)
    if log and not lo > 0:
        lo = dlo if dlo > 0 else 1e-30
    if not hi > lo:
        hi = lo + (abs(lo) or 1.0)
    if log:
        with np.errstate(divide="ignore", invalid="ignore"):
            idx = (np.log10(np.maximum(f, lo)) - math.log10(lo)) / (math.log10(hi) - math.log10(lo))
    else:
        idx = (f - lo) / (hi - lo)
    idx = np.clip(np.nan_to_num(idx, nan=0.0), 0.0, 1.0).astype(np.float32)
    return idx, lo, hi


def velocity_range(velocity: np.ndarray, emission: np.ndarray, *, lo: float | None = None,
                   hi: float | None = None, share: float = 0.01) -> tuple[float, float]:
    """The range a colour by velocity spans: ``velocity`` per plane of
    ``emission`` (its first axis), an open end the velocity below which (above
    which) lies ``share`` of the light. Weighted by the light, not counted by
    voxels: a few noise peaks above the floor, in every channel, would
    otherwise stretch it over the whole band."""
    v = np.asarray(velocity, dtype=np.float64).ravel()
    w = np.asarray(emission, dtype=np.float32).reshape(len(v), -1).sum(axis=1, dtype=np.float64)
    w = np.where(np.isfinite(v) & np.isfinite(w), w, 0.0)
    order = np.argsort(v)
    cum = np.cumsum(w[order])
    if cum.size and cum[-1] > 0:
        cum /= cum[-1]
        dlo = float(v[order][np.searchsorted(cum, share)])
        dhi = float(v[order][min(np.searchsorted(cum, 1.0 - share), cum.size - 1)])
    else:
        finite = v[np.isfinite(v)]
        dlo, dhi = (float(finite.min()), float(finite.max())) if finite.size else (0.0, 1.0)
    lo = dlo if lo is None else float(lo)
    hi = dhi if hi is None else float(hi)
    if not hi > lo:
        hi = lo + (abs(lo) or 1.0)
    return lo, hi


_WARM = threading.Lock()
_warmed = False


def warm_marcher() -> None:
    """Compile the transfer-function marcher in the background, once: the
    first compile of a kernel takes about a second (kept on disk afterwards,
    ``cache=True``), which an inset must not add to a pose that waits for
    it. A tiny picture under :data:`PARALLEL` like any other; never raises."""
    global _warmed
    if njit is None or _warmed:
        return
    with _WARM:
        if _warmed:
            return
        _warmed = True

    def run() -> None:
        try:
            tables = TransferTables(0.0, 1.0, np.ones((2, 3), np.float32), np.array([0.0, 1.0], np.float32), 0.0)
            fan = RayFan(np.array([1.5, 1.5, 10.0]), np.array([0.0, 0.0, -1.0]), np.zeros(3), np.zeros(3),
                         1.0, 100.0, 2, 2)
            render_transfer(np.ones((4, 4, 4), np.float32), tables, fan, grid_origin=(0, 0, 0), spacing=1.0,
                            box=(0, 3, 0, 3, 0, 3), step=0.5)
        except Exception:   # noqa: BLE001 - a warm-up only
            logging.getLogger("visivo.render").exception("marcher warm-up failed")

    threading.Thread(target=run, name="marcher-warmup", daemon=True).start()
