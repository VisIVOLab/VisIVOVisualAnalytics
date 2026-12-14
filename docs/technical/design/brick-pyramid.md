# Brick pyramid

A brick pyramid holds a cube as fixed-size bricks at several resolutions, so
that a renderer can read only the bricks a view needs at the resolution it
needs. It is step 0 of the plan for rendering cubes larger than a GPU or a
node's memory ([#73](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/73)):
the server-side out-of-core renderer
([#70](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/70)) and the
client-side bricked renderer
([#15](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/15)) read the
same file. The code is `backend/app/brick_pyramid.py`.

A 2-D image larger than memory has one too
([#85](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/85)): the
same file, for a cube one plane deep, from which the image viewer's tiles are
served averaged (see [Images](#images) below).

## Format

One HDF5 file per cube (version 1):

| Item | Content |
|---|---|
| root attributes | `format` (`visivo-brick-pyramid`), `version`, `brick` (voxels per side, a power of two, 64 by default), `levels`, `shape` of level 0, `axis_order` (`zyx`), and the source: `source_path`, `source_hdu`, `source_size`, `source_mtime_ns` |
| `levelK/data` | the cube at level K, float32, axes z, y, x, chunked by the brick, NaN for a blank voxel |
| `levelK/min`, `levelK/max` | one value per brick: the minimum and maximum of its finite voxels, NaN for a brick with none |

### Which axes are the cube

A FITS array can have more than three axes. The cube is the axes longer than
one, wherever they sit (`fits_dataset.cube_axes`), the same rule as the
dataset's, the render session's and the volume source's: a CASA export, RA,
DEC, STOKES (size 1), FREQ, numpy shape `(FREQ, 1, Y, X)`, is a FREQ cube, and
so is `(1, FREQ, Y, X)`. With more than three axes longer than one, the last
three are the cube and the others keep their first plane (a warning says so).
Before issue #506 a pyramid took the last three numpy axes, which for the CASA
order was one plane. A file whose cube is not its last three axes records that
(`source_layout`, `axes=0,2,3`), which gives it another pyramid name and makes
a pyramid built the old way `StalePyramid`, so it is rebuilt. A file the two
rules read alike keeps its pyramid.

Level 0 is the cube. Level K+1 is level K halved on every axis (rounded up):
each voxel is the mean of a 2x2x2 block of level K over its finite voxels, NaN
when none is finite, so blank regions stay blank instead of pulling averages
towards zero. The last level fits in one brick. The per-brick extremes let a
renderer skip empty bricks and bricks entirely below the threshold without
reading them.

### Images

An image is stored as a cube one plane deep (`shape` is `1, height, width`).
Its levels are halved in y and x only, each pixel the mean of a 2x2 block of
the level below over its finite pixels, and its bricks are larger: 256 pixels
by default (`brick` records it; a 512-pixel tile of the desktop reads four).
Tile-compressed and scaled images are read tile by tile, as cubes are.

Bricks are stored without a border. A reader that interpolates across brick
edges asks for a ghost border, which is read from the neighbouring bricks and
padded with NaN outside the cube (`BrickPyramid.read_brick(level, bz, by, bx,
ghost=1)` returns `brick + 2*ghost` voxels per axis).

The pyramid records the file it was built from. Opening it with the source
(`BrickPyramid(path, source=...)`) checks the path, size and modification time,
and a changed or different file raises `StalePyramid`. Unless told otherwise,
pyramids go to a hidden directory of the workspace (`<exports>/.pyramids`, or
`VISIVO_PYRAMID_DIR`), named from the source's path, HDU, size and
modification time, so a changed file gets a new pyramid.

## Building

A pyramid is built in one of two ways: **automatically**, the first time a
remote 3-D view needs it (see [Rendering from the
pyramid](#rendering-from-the-pyramid): the view shows the progress and then
switches to it), or **by hand**, beforehand, so that nobody waits for it.

### By hand

```bash
cd backend
python -m app.brick_pyramid build cube.fits [out.pyr.h5] [--hdu N] [--brick N] [--max-block-mb 256] [--workers N]
python -m app.brick_pyramid info out.pyr.h5
```

- **Where it goes.** Without `out.pyr.h5` the pyramid goes where the backend
  looks for it: `VISIVO_PYRAMID_DIR`, or else `.pyramids` in the backend's
  workspace exports (`<exports>/.pyramids`). The name comes from the cube's
  path, HDU, size and modification time. Build it with the **same**
  `VISIVO_PYRAMID_DIR` the backend will have, or the backend will not find it
  and build its own. A cube changed afterwards gets a new pyramid; the old one
  is no longer used.
- **Images.** The same command builds an image's pyramid (`--brick` defaults to
  64 for a cube and 256 for an image).
- **Which HDU.** Without `--hdu`, the first HDU with an image, the one the
  viewer opens.
- **How many processes.** `--workers`, by default the CPUs available up to 8
  (see *Several processes* below).

On a cluster, run it in a job of its own with the backend's image, so it does
not take the backend's CPUs. For example, on PLEIADI-GPU:

```bash
srun -p gpu --gres=gpu:1 -c 8 --mem=32G --time=00:30:00 \
    apptainer exec --bind /scratch \
    --env PYTHONPATH=<clone>/backend,VISIVO_PYRAMID_DIR=<workspace>/exports/.pyramids \
    <dir>/backend-egl.sif python3 -m app.brick_pyramid build <data>/cube.fits
```

(`<workspace>` as given to the launcher with `--workspace`; the job needs no
GPU, but a partition may require one.) With the desktop's local backend, the
same command from `backend/` writes to `~/.visivo/exports/.pyramids` unless
`VISIVO_PYRAMID_DIR` is set.

### How it is built

The builder never holds the cube. It reads level 0 from the FITS file in
brick-aligned blocks of at most `--max-block-mb` and builds each level from
the one below, block by block, so the memory it uses is a small multiple of
the block size whatever the size of the cube. The FITS data is read without
astropy's whole-array scaling: uncompressed data is memory-mapped raw and
scaled block by block (BLANK to NaN, then BSCALE and BZERO, unsigned integers
restored exactly), and tile-compressed images are decompressed one tile at a
time. Every other reader of a FITS image (slices, spectra, moments, PV, regions,
the 3-D load, SODA cutouts, velocity fields) opens it through
`fits_dataset.open_image_data`, which keeps a scaled-integer file memory-mapped
the same way and returns a `ScaledArray`: it scales and blanks what is read
(float32, BLANK as NaN) and shares `fits_scaling`/`apply_scaling` with the
builder; a file that is not scaled is astropy's own memory map. Two inputs cannot be read in bounded memory and are refused: a FITS file
compressed as a whole (`.fits.gz`, `.bz2`, `.zip`) and a tile-compressed image
whose tiles are larger than the block size. A compressed FITS opened in the
application is first decompressed into the backend's cache
(`VISIVO_DECOMPRESS_CACHE_DIR`, see [Configuration](../configuration.md)), and its
pyramid is built from that uncompressed copy; the refusal applies when the
builder is given the compressed file itself.

**Several processes.** With `--workers N`, by default the CPUs available up
to 8, N processes read the cube and compute the averages and per-brick
statistics, while one process writes the file. The blocks pass between them
through shared memory, about twice `--max-block-mb` in all, and the result is
the same as with one process; with the workers' own temporaries a build with
8 processes uses about four times `--max-block-mb`. A tile-compressed cube is
built by one process, and so is any build when `/dev/shm` cannot hold the
buffers (Docker gives it 64 MiB unless `shm_size` is set). Builds of several
cubes at the same time each check the free space on their own, so give a
container's `/dev/shm` room for more than one build. On
PLEIADI-GPU (POWER9) a 23.4 GiB cube is built in 78 s with one process and in
45 s with four or more. Past four, writing the file is the limit, at about
600 MB/s to BeeGFS: more processes do not shorten it. The background builds
of the remote view use the same default.

The file is written under a temporary name and renamed when complete, so a
reader never finds a partial pyramid. A build that is stopped removes the
partial file; one killed outright leaves it, and a later build removes it. In float32, the levels add up to about 8/7 of the cube for a
cube with axes of comparable size (each level is about an eighth of the one
below), and HDF5 stores the edge chunks whole even
where the cube does not fill them, so the file is larger by an amount that
depends on how the cube's sizes fit the brick: 1.25 times the cube for the
1586 x 1586 x 793 test cube, 1.48 times for the 794 x 794 x 397 one.

On a shared filesystem that does not support HDF5's file locking, set
`HDF5_USE_FILE_LOCKING=FALSE` for the processes that read pyramids.

## Rendering from the pyramid

A remote 3-D view of a cube larger than `VISIVO_RENDER_OUT_OF_CORE_BYTES`
(6 GiB of float32 by default) does not load the cube: it draws it from the
pyramid (`backend/app/render_session/_ooc.py`, block choice in
`backend/app/brick_lod.py`). Smaller cubes, and every view on a local backend,
keep the paths they had.

The headset's stereo frames use the same block choice with two optional inputs, off for the desktop: `clip_box` (the crop, culling blocks outside it) and `focus` (the view axis, which orders the refinements by projected voxel size times a weight that falls with the angle from it), and a camera that holds the frusta of both eyes; see the [VR reference](../vr/reference.md#large-cubes-from-the-brick-pyramid).

- **Pyramid, built automatically.** The view uses the cube's pyramid from the
  default location. When it is missing or out of date (the cube changed), the
  backend builds it there in a process of its own (`backend/app/pyramid_builds.py`),
  with the same several processes as by hand. Meanwhile the remote view
  answers HTTP 202 with the fraction done, and the desktop keeps its preview
  and shows "Preparing the cube for full resolution… N%". The view switches
  to the pyramid when the build ends.
  - Every view of the same cube shares one build, also across backends sharing
    `VISIVO_PYRAMID_DIR` (a lock file next to the pyramid decides which builds;
    the others show its progress).
  - A failed build is reported with its reason and not retried for a minute.
  - A build stopped with the backend removes its partial file; one killed
    outright leaves it, and the next build removes it once nobody has written
    to it for ten minutes.
  On PLEIADI-GPU the build of a 23.4 GiB cube takes about 45 s. To skip the
  wait, build it beforehand with the command above, with `VISIVO_PYRAMID_DIR`
  set as the backend will have it.
- **Blocks.** For each view the session picks blocks of 256 voxels per side
  at the level each part of the view needs: fine near the camera, coarse far
  away or outside the window. The choice keeps within
  `VISIVO_RENDER_OOC_BUDGET_BYTES` of GPU data and `VISIVO_RENDER_OOC_MAX_BLOCKS`
  blocks; each block is one ray-casting pass, about 5 ms per frame on a V100.
  Blocks are chosen again when the view stops moving; the new ones are read a
  few at a time between frames, and they replace the old set only once all
  have arrived, so a frame never shows a hole. While you drag, the set stays
  and only its drawing order changes.
- **No seams.** Each block carries one extra sample on every side and is
  cropped to the region it owns, so blocks of different levels meet exactly.
  They are drawn back to front, which composites correctly in Composite mode.
- **MIP and MinIP.** An extremum along the whole ray cannot be assembled from
  separate passes, so in these modes the view draws the finest level that fits
  the budget as one block.
- **Threshold.** In Composite mode, blocks whose values are all below the
  transparent end of the opacity ramp are not read. The default threshold
  (from the noise, see [The default threshold](../../user/reference/cube-viewer.md#the-default-threshold))
  and the cutting plane's colour range come from a sample of full-resolution
  bricks.
- **Everything else.** The outline, the isosurface and the percentiles use a
  coarse copy (at most 256³ voxels) placed over the cube. The cutting plane is
  read from the FITS file at full resolution.

| Variable | Default | Effect |
|---|---|---|
| `VISIVO_RENDER_OUT_OF_CORE_BYTES` | 6 GiB | Cubes larger than this (as float32) are drawn from their pyramid. |
| `VISIVO_RENDER_OOC_BUDGET_BYTES` | 2 GiB | GPU data of the blocks drawn at once, extra samples included. |
| `VISIVO_RENDER_OOC_MAX_BLOCKS` | `12` | Blocks drawn at once. |
| `VISIVO_RENDER_OOC_NODE` | `256` | Voxels per side of a block; a multiple of the pyramid's brick. |

## The desktop preview from the pyramid

The desktop opens a large cube as a preview, `/v1/cube/preview`, every `s`
voxels along each axis. When the cube's pyramid already exists, complete and
built from the file as it is now, the preview is read from it
(`backend/app/preview_pyramid.py`): each preview voxel is the mean of the
`s x s x s` cell of the cube it stands for, so a thin or noisy structure does
not alias, and the cube's file is not read. Without such a pyramid the preview
stays every `s`-th voxel; previewing never starts a build, so the pyramid comes
from an earlier remote 3-D view or headset session, or from the command above.

- **Level.** The coarsest level whose block, `2^k` voxels, is at most `s`. For
  `s = 2^k` the preview is that level itself. For any other `s` each cell is
  the mean of the level voxels it overlaps, each weighted by the cube voxels it
  shares with the cell, over the finite ones. That is the cube's block mean
  where the cell's edges fall on level voxels, the block holds no blank voxel
  and no level voxel is the partial last one of an odd-length axis (the level
  averages it with its full neighbour as an equal); otherwise a level voxel
  cut by a cell's edge gives its own mean.
- **Shape.** `ceil(n / s)` per axis, as the strided preview, so the desktop
  sizes and places it as before. Voxel `i` is the cell starting at cube voxel
  `i * s`; the answer's `voxel_offset`, `(s - 1) / 2`, is its centre.
- **Blanks.** Level voxels are means of their finite voxels, level after
  level; next to blank regions they are not corrected from level 0 as the
  headset's reduced cube is.
- **Threshold.** The default threshold comes from a sample of level-0 bricks,
  as for the out-of-core view (block means have less noise than the cube).

The answer's `source` says which preview it is (`pyramid` or `strided`), with
the `level` read; `"source": "strided"` in the request asks for the strided
one whatever exists ([Cube API](../backend-api/cube.md#post-v1cubepreview)).

Measured on an Apple M5 Max laptop (64 GB, files in the page cache after the
first read), the time of `worker_cube_preview` and the RMS difference from the
cube's exact block mean, over the block mean's standard deviation:

| Cube | `s` | Pyramid | Strided | Pyramid vs block mean | Strided vs block mean |
|---|---|---|---|---|---|
| PLUTO density 2048³ float32 (32 GiB) | 8 | 1.0 s (level 3) | 1.5 s (4.1 s cold) | 0 | 0.88 |
| same | 7 | 2.8 s (level 2) | 1.9 s | 0.11 | 0.83 |
| Radio cube 1586² x 793 (8 GB, noise) | 4 | 2.6 s (level 2) | 2.6 s | 0 | 4.1 |
| same | 5 | 1.6 s (level 2) | 1.7 s | 0.31 | 4.4 |

`s = 7` is what the desktop asks for the 2048³ cube with its default 100 MB
preview. A stride that is no power of two reads the finer level (512³ voxels
here) and combines it in three passes, which costs about a second more than a
cached strided read; a cold strided read of a file that is not in memory pays
the full sparse pass over the file instead.

## Levels of detail for the desktop

The desktop's progressive view of a large cube (issue #321) draws the coarse
preview everywhere and finer blocks where the camera looks. Two routes serve
it ([Cube API](../backend-api/cube.md#post-v1cuberegion_level_bin)):

- `/v1/cube/region_level_bin` returns one box of one level with a one-sample
  ghost, repeating the edge sample at the cube's border
  (`backend/app/region_level.py`).
  - Level 0 is read from the cube's file and needs no pyramid.
  - A higher level comes from the pyramid
    (`BrickPyramid.read_region`, which the server's out-of-core renderer also
    uses for its blocks). When there is no current pyramid, it is a strided
    read of the cube: every `2^l`-th voxel, a sample rather than a block mean.
  - It never starts a build.
- `/v1/cube/pyramid_status` reports the pyramid's state and the shapes of its
  levels. It starts a build only when asked.

A pyramid level voxel `i` stands for cube voxel `i * 2^l + (2^l - 1) / 2`, the
centre of its block. A strided one stands for `i * 2^l`. The answer's
`X-Visivo-Voxel-Offset` header carries that offset.

Measured on an Apple M5 Max laptop (64 GB) on the PLUTO density 2048³ float32,
with the worker called in-process, for a 256³ box at the centre of the level
plus a one-sample ghost (258³, 66 MiB). Cold is the first read, warm is the
same box again.

| Level | Source | Cold | Warm |
|---|---|---|---|
| 0 | cube | 0.60 s | 0.05 s |
| 1 | pyramid | 0.07 s | 0.03 s |
| 1 | strided | 0.81 s | 0.07 s |
| 2 | pyramid | 0.06 s | 0.03 s |
| 2 | strided | 2.41 s | 0.07 s |

`pyramid_status` took 0.17 s on the first call (opening the 39 GB pyramid and
checking it against the source) and 1 ms afterwards. Each request opens
the pyramid again (the warm times above include it), so no handle is kept
between requests.

## Measurements

`benchmark/brick_pyramid/pyramid_bench.py` builds the pyramid of a cube and
times random brick reads per level; its README gives the commands, including a
build in a container whose memory limit is smaller than the cube.

`benchmark/remote_render/out_of_core_views.py` measures the view drawn from
the pyramid. On PLEIADI-GPU (one V100 16 GB), a 23.4 GiB cube opened in 2.6 s
with its pyramid already built, the views settled within 1.3 s, the view
turned at 54 frames per second while dragged, and the render process peaked
at 2.5 GB. On a 1.8 GB cube drawn both ways, the frames differ from the
in-core ones by 1.4 to 2.1 (of 255, on average) in the overall and MIP views;
zoomed in, the coarser blocks in front of the cutting plane show less noise. The
recorded runs are in `benchmark/remote_render/results`. Building the pyramid of
the 23.4 GiB cube took 253 s then; it takes about 45 s since issue #89 (see
Building).
