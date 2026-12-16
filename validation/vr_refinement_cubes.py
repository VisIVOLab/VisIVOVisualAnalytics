"""Synthetic cubes for the VR refinement-tier validation (epic #897), written
plane by plane through a memory map (the cube never sits in memory), then the
app's own brick pyramid is built next to them (``app.brick_pyramid.build_pyramid``,
the call the backend makes):

    VISIVO_TOKEN=test python validation/vr_refinement_cubes.py multiscale OUTDIR [--n 1024]
    VISIVO_TOKEN=test python validation/vr_refinement_cubes.py hidisc     OUTDIR [--n 1024 --nz 256]
    VISIVO_TOKEN=test python validation/vr_refinement_cubes.py pyramid    OUTDIR --cube ANY.fits    # only the pyramid

``multiscale``: n^3 voxels of Gaussian blobs whose radii run log-uniformly from
1.5 voxels to n/8 with a steep number law (many small, few large) on noise of
sigma 0.02; a threshold of 0.1 shows structure at every scale, so a coarser
pyramid level loses the small blobs. ``hidisc``: an HI-like thin rotating disc
in position-position-velocity (a tilted-ring surface: one velocity per sky
pixel, a Gaussian line of 8 km/s dispersion), with spiral arms, holes and
clumps, n x n x nz, same noise. For the 2400 x 2400 x 520 shape use
``vr_large_cube_make.py`` (noise sigma 1, rotating discs).
"""
from __future__ import annotations

import argparse
import math
import os
import time
from pathlib import Path

import numpy as np

from vr_large_cube_make import open_cube

NOISE = 0.02


def blobs(n: int, rng, count: int = 9000):
    """Centres, radii (voxels) and amplitudes of the multiscale cube's blobs."""
    r = np.exp(rng.uniform(math.log(1.5), math.log(n / 8), count))
    keep = rng.uniform(size=count) < (r / 1.5) ** -1.6       # number law ~ r^-1.6
    r = r[keep]
    c = rng.uniform(0.03 * n, 0.97 * n, (len(r), 3))
    amp = rng.uniform(0.4, 1.0, len(r)) * (r / 1.5) ** -0.25
    return c, r, amp


def fill_multiscale(cube, n: int, seed: int = 897) -> None:
    rng = np.random.default_rng(seed)
    c, r, amp = blobs(n, rng)
    order = np.argsort(c[:, 2])
    c, r, amp = c[order], r[order], amp[order]
    # Separable: exp(-(dx^2 + dy^2 + dz^2) / 2 r^2) = gx * gy * gz.
    ext = np.ceil(3.5 * r).astype(int)
    for z in range(cube.shape[0]):
        plane = rng.standard_normal((n, n), dtype=np.float32) * NOISE
        for i in np.nonzero(np.abs(c[:, 2] - z) < 3.5 * r)[0]:
            e = ext[i]
            x0, x1 = max(0, int(c[i, 0]) - e), min(n, int(c[i, 0]) + e + 1)
            y0, y1 = max(0, int(c[i, 1]) - e), min(n, int(c[i, 1]) + e + 1)
            gx = np.exp(-0.5 * ((np.arange(x0, x1) - c[i, 0]) / r[i]) ** 2)
            gy = np.exp(-0.5 * ((np.arange(y0, y1) - c[i, 1]) / r[i]) ** 2)
            gz = math.exp(-0.5 * ((z - c[i, 2]) / r[i]) ** 2)
            plane[y0:y1, x0:x1] += (amp[i] * gz * gy[:, None] * gx[None, :]).astype(np.float32)
        cube[z] = plane
        if z % 128 == 0:
            print(f"plane {z}/{cube.shape[0]}", flush=True)


def fill_hidisc(cube, n: int, seed: int = 898) -> None:
    rng = np.random.default_rng(seed)
    nz = cube.shape[0]
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32)
    inc = math.radians(62.0)
    cx = cy = n / 2.0
    # Disc coordinates of each sky pixel (rotate by the position angle, deproject).
    dx, dy = xx - cx, yy - cy
    pa = math.radians(35.0)
    major = dx * math.cos(pa) + dy * math.sin(pa)
    minor = (-dx * math.sin(pa) + dy * math.cos(pa)) / math.cos(inc)
    R = np.hypot(major, minor)
    phi = np.arctan2(minor, major)
    rd = 0.16 * n
    sigma = np.exp(-R / rd) * (R < 0.46 * n)
    # Two spiral arms, holes and clumps: the small scales.
    arms = 1.0 + 0.55 * np.cos(2 * (phi - 2.2 * np.log1p(R / (0.05 * n))))
    sigma = sigma * arms
    for _ in range(140):                                          # holes
        hx, hy, hr = rng.uniform(0.1 * n, 0.9 * n, 2).tolist() + [rng.uniform(0.004, 0.03) * n]
        sigma *= 1 - 0.85 * np.exp(-0.5 * ((xx - hx) ** 2 + (yy - hy) ** 2) / hr ** 2)
    for _ in range(900):                                          # clumps
        hx, hy, hr = rng.uniform(0.1 * n, 0.9 * n, 2).tolist() + [rng.uniform(1.2, 5.0)]
        x0, x1, y0, y1 = int(hx - 4 * hr), int(hx + 4 * hr) + 1, int(hy - 4 * hr), int(hy + 4 * hr) + 1
        x0, y0 = max(0, x0), max(0, y0)
        sigma[y0:y1, x0:x1] += (rng.uniform(0.3, 1.2) * np.exp(
            -0.5 * ((xx[y0:y1, x0:x1] - hx) ** 2 + (yy[y0:y1, x0:x1] - hy) ** 2) / hr ** 2)
            * np.exp(-R[y0:y1, x0:x1] / (2 * rd)))
    sigma = np.clip(sigma, 0, None).astype(np.float32)
    vrot = 190.0 * np.tanh(R / (0.05 * n))                        # km/s
    vlos = vrot * math.sin(inc) * np.cos(phi)
    chan = 2.5                                                    # km/s per channel
    v0 = -(nz / 2.0) * chan
    disp = 8.0
    for z in range(nz):
        v = v0 + z * chan
        plane = sigma * np.exp(-0.5 * ((v - vlos) / disp) ** 2).astype(np.float32)
        plane += rng.standard_normal((n, n), dtype=np.float32) * NOISE
        cube[z] = plane
        if z % 64 == 0:
            print(f"plane {z}/{nz}", flush=True)


def build(path: Path, pyramid_dir: Path) -> None:
    """The app's own pyramid writer, as the backend calls it, into ``pyramid_dir``
    (where the render session finds it with ``VISIVO_PYRAMID_DIR`` set to it)."""
    os.environ["VISIVO_PYRAMID_DIR"] = str(pyramid_dir)
    from app.brick_pyramid import build_pyramid, default_pyramid_path, default_workers
    t1 = time.time()
    pyr = default_pyramid_path(path)
    build_pyramid(path, pyr, workers=default_workers())
    print(f"pyramid {pyr} in {time.time() - t1:.0f} s", flush=True)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("kind", choices=["multiscale", "hidisc", "pyramid"])
    ap.add_argument("--cube", default=None, help="pyramid: the FITS cube to build the pyramid of")
    ap.add_argument("outdir")
    ap.add_argument("--n", type=int, default=1024)
    ap.add_argument("--nz", type=int, default=None, help="channels (default n for multiscale, 256 for hidisc)")
    ap.add_argument("--no-pyramid", action="store_true")
    ap.add_argument("--invert", action="store_true",
                    help="dim bodies in a bright field (1 - 0.8 v, v clipped to 0..1): a cube whose "
                         "minimum-intensity projection shows something")
    a = ap.parse_args()
    out = Path(a.outdir)
    out.mkdir(parents=True, exist_ok=True)
    if a.kind == "pyramid":
        build(Path(a.cube), out)
        return
    nz = a.nz or (a.n if a.kind == "multiscale" else 256)
    path = out / f"{a.kind}{'_inverse' if a.invert else ''}_{a.n}x{a.n}x{nz}.fits"
    t0 = time.time()
    cube = open_cube(str(path), a.n, a.n, nz, f"synthetic {a.kind}")
    (fill_multiscale if a.kind == "multiscale" else fill_hidisc)(cube, a.n)
    if a.invert:
        for z in range(cube.shape[0]):
            cube[z] = 1.0 - 0.8 * np.clip(cube[z], 0.0, 1.0)
    cube.flush()
    del cube
    print(f"wrote {path} in {time.time() - t0:.0f} s", flush=True)
    if not a.no_pyramid:
        build(path, out / "pyramids")


if __name__ == "__main__":
    main()
