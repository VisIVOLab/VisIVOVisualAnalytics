# VR headset: technical reference

The page's settings, what the reduced cube keeps, how refinement works, the
routes the page calls, and everything measured so far, with the checks still
to run on a Quest 3.

## The settings on the page

- **Spatial bin, Spectral bin**: the binning factors; *auto* is the smallest
  factor that brings every axis to at most *Max side* voxels (256 by default:
  HCG 44's 700 × 700 × 158 becomes 3 × 3 × 1, 234 × 234 × 158).
- **Binning**: *mean* (the default) or *max*; see [Fidelity](#fidelity-of-the-reduced-cube).
- **Texture**: 8-bit (default, half the memory) or 16-bit float. The 8-bit
  codes span the reduced cube's whole range, so a cube with a very bright peak
  gets coarse steps near the noise (one peak at 1000 σ makes a code about
  1.3 σ wide): choose 16-bit there, which keeps three significant digits at
  every level.
- **Scale**: *auto* (the default), *log* or *linear*: whether the texture
  holds the values or their base-10 logarithm
  ([#317](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/317)).
  *auto* takes the log for a simulation volume whose values are all
  positive and span more than three decades (a density), and the values for
  every other cube (a radio cube, masked or moment-derived ones included,
  even when all positive); *log* applies to any cube. On a log scale every decade gets
  the same number of codes (about 36 a decade for seven decades in 8 bits,
  values within 3.2 %), and values at or below zero are blank. See
  [Simulation volumes](../../user/reference/vr.md#simulation-volumes).
- **Threshold from**: *for this binning* or *full cube* (the threshold the
  desktop's 3-D view starts from). Every cube from the backend starts from the
  *full cube*'s threshold, as the desktop does
  ([#257](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/257)); a
  synthetic cube, which has no full cube, from its own. A choice made here
  applies to the cube on show; it is kept in this browser but used for the
  next cubes only with `?debug` in the address, where the hand menu shows the
  setting too (More → *Technical settings*). Until #257 a cube started from
  the threshold *for this binning* when refinement was off on a small cube.
  The refined frames are drawn on the full cube, where the threshold for a
  coarse binning lets the cube's noise through as fog (see
  [Large cubes](#large-cubes-from-the-brick-pyramid)).
  For mean binning *for this
  binning* is the [default-threshold rule](../../user/reference/cube-viewer.md#the-default-threshold)
  applied to the reduced cube, whose noise is lower than the cube's; for max
  binning it is the full cube's threshold, since a block maximum is above it
  exactly when one of the block's voxels is (the noise rule, read from the
  lower tail, would set too low a cut on block maxima and draw noise).
- **Samples / voxel**: samples per reduced voxel along each ray (1 by default).
  With *hold the frame rate* on (the default; it can be turned off in the
  headset too, see [Controls](../../user/reference/vr.md)), the page lowers it when frames
  are missed and raises it back
  slowly, never above this value; while you hold the cube it drops to 60 %.
  Samples per voxel are given up first, all the way to the governor's floor
  (0.25). Only when they are at that floor and more than 10 % of the frames are
  still missed over 3 s does the page make the **eye buffer** smaller, as a
  last resort: one step at a time through the scale factors 1.25, 1 and 0.85
  (absolute values of *Resolution*, starting below the one chosen; **never
  below 0.85**). It raises it again one step at a time, never above the
  chosen scale, after 9 s of clean frames (at most 3 % missed in each 3 s
  window), issue #295: lowered by heavy splats, it used to stay lowered for a
  cube that holds the rate at 1×. Each change costs a hitch, so a step up
  taken back within two windows doubles the clean time the next one needs (up
  to 2 min), and showing something else (another cube, points, a style)
  resets that wait. The next *Enter VR* starts from the chosen resolution. The menu and the
  [numbers on the wrist](../methods/vr.md#the-numbers-on-the-wrist) say so, and the
  diagnostics' *quality* line and the measurement record's *xr-start* event
  name the policy (*72 Hz; samples/voxel first (1 down to 0.25), then the eye
  buffer as a last resort (1× down to 0.85× at most)*); the page's log writes
  *xr-rate* and *quality-policy* once the session's display rate has settled
  (issue #295: logged at the start it said 90 Hz for a session running at 72). Until #226 the eye
  buffer went down to 0.7× from 0.5 samples per voxel on: on the first Quest 3
  session that made the text and the cube blurry for about 89 fps at 90 Hz.
- **Memory budget**: before the reduced cube is read, the page checks that it
  fits: the GPU's 3-D texture side, and what the cube holds on the GPU
  against what this device gives one cube (a headset: 256 MiB with 8 GB of
  memory, 128 MiB with 4 GB; a computer's browser: 1 GiB). On the GPU a cube
  holds its texture (1 byte a voxel at 8 bits, 2 at 16 bits), the selection
  mask's storage over the same grid (1 byte a voxel, allocated with the cube:
  see [GPU context loss](troubleshooting.md#gpu-context-loss-at-the-first-lasso-on-a-quest-3))
  and the empty-space grid (4 bytes per 512 voxels). A cube over it is
  refused with the reason (*… needs 300 MiB of GPU memory (200 MiB of
  texture, 100 MiB for the selection mask; 500 MiB while loading); this
  headset allows 256 MiB for one cube*): choose a larger binning. The
  headset's limit is a conservative figure, not yet measured on a Quest 3.
  The same share holds the room kept for cubes in VR (issue #235): two
  cubes of *Max side* voxels per axis and one mask, allocated before VR, into
  which a cube that fits is written (it then needs no memory of its own); a
  larger cube is held in storage of its own beside it, or, when both would
  not fit, alone (and then waits for the end of a VR session).
  The backend's own caps (64 Mi voxels, 64 MiB of texture) keep any cube it
  serves under 129 MiB on the GPU.
- **Resolution**: the headset's eye-buffer scale (`framebufferScaleFactor`),
  **Foveation**: the Quest's fixed foveated rendering, **Refresh**: the display
  rate asked of the headset (**72 Hz by default**, or 90 or 120 Hz, if it
  offers it: 72 Hz leaves 13.9 ms a frame, so the cube keeps more samples per
  voxel). Set them before entering VR.
- **Text in the headset**: the hand menu, the wrist cards and the toast, the
  cursor readout, the result windows, the numbers on the wrist (`?debug`) and
  the message card
  are WebXR composition layers (quad layers) where the browser has them (Quest
  Browser does): the headset's compositor draws them at the display's own
  resolution, so they stay sharp whatever eye-buffer scale the governor
  chose. Each is the same canvas, at the same place and size, as the panel the
  page would draw itself, so pointing at them works the same way. The Quest
  Browser draws a quad layer from minus to plus its `width` and `height`
  about its centre, so there the page gives it half the panel's size (the
  diagnostics line ends in *±width*); elsewhere it gives the full size, as
  the specification words it. Until #267 the Quest got the full size too and
  every overlay showed at twice its size, a window's title bar inside its
  content. `?layerhalf=1` or `?layerhalf=0` forces half or full size, should
  a browser read them the other way (a panel then looks twice or half the
  size of where the ray presses). Where the
  browser has no layers, or a layer fails, the page draws them in the scene as
  before (the diagnostics' *text in the headset* line says which);
  `?nolayers` in the address forces that, `?layerflip=0` draws the layers'
  text without flipping it (should a browser show it upside down). Layers are
  drawn over the scene: where a hand or a ray passes in front of a panel, the
  panel stays on top. A layer's pixels are copied only when its canvas
  changed; its place every frame. On the Mac, with a WebXR stand-in
  (`validation/vr_lifecycle.mjs --xrfake`), the page's CPU time for a stereo
  frame is about the same with layers and without (0.77–0.87 and 0.65–0.82
  ms mean over three runs).

The refinement's own settings are under
[Refinement](#refinement-full-quality-frames-from-the-backend); which settings
the browser keeps between visits is under
[Settings kept in this browser](../methods/vr.md#settings-kept-in-this-browser).

## Fidelity of the reduced cube

The headset draws the reduced cube, the analysis uses the full one, so what the
reduction hides was measured (`validation/vr_reduction_fidelity.py`, table in
`validation/out/vr_reduction_fidelity.md`): for each binning, the share of a
reference mask's voxels and flux that is still drawn above the threshold, and
the voxels drawn outside it. Flux kept, 8-bit texture, the page's default
threshold (for mean binning, with the full cube's threshold in brackets; max
binning uses the full cube's threshold):

| Binning | HCG 44 vs Serra+2013 | HCG 44 vs SoFiA-2 | WALLABY NGC 3137 vs SoFiA-2 |
|---|---|---|---|
| none | 56.7 % | 68.7 % | 69.7 % |
| 2×2×1 mean | 60.0 % (56.3) | 72.6 % (68.2) | 72.0 % (69.2) |
| 3×3×1 mean | 61.5 % (54.7) | 74.0 % (66.1) | 73.6 % (69.0) |
| 4×4×1 mean | 63.6 % (53.5) | 75.7 % (64.5) | 75.6 % (67.3) |
| 8×8×1 mean | 68.8 % (43.2) | 79.2 % (51.8) | 80.0 % (64.0) |
| 3×3×1 max | 67.1 % | 79.9 % | 75.9 % |
| 8×8×1 max | 76.2 % | 87.0 % | 83.5 % |

How to read it:

- With **mean** binning and the threshold set on the reduced cube, the reduced
  cube shows *more* of the faint emission than the full cube does at its own
  threshold, because averaging lowers the noise; with the full cube's
  threshold it shows a little less (the faint edges are diluted).
- **Max** binning keeps more flux and draws each detected voxel at its full
  brightness. With the full cube's threshold it draws little noise: 2 % of the
  drawn voxels on HCG 44 hold no voxel of the Serra et al. mask at 4×4×1, 6 %
  at 8×8×1 (5 % and 17 % with mean binning). With the noise rule applied to
  the reduced cube instead, the first version of the page, it was 16 % and
  48 %.
- Coarser binning draws each detected voxel as a larger block: the full-size
  voxels outside the SoFiA-2 mask covered by drawn blocks are 3 % of the mask's
  size at 3×3×1 mean, 6 % at 4×4×1 and 41 % at 8×8×1 (on HCG 44; 6 %, 11 %
  and 64 % with max binning). The shapes are blurred, not lost.
- The 8-bit texture changes the flux kept by about half a percentage point
  against the 16-bit one (56.7 against 57.1 % unbinned on HCG 44).

The defaults (mean binning, 3×3×1 on HCG 44) keep much of the faint emission
for little noise and blur; max binning is the choice for compact sources that
mean binning dilutes. These fractions were measured with the threshold *for
this binning*; with refinement on, the page now starts from the *full cube*'s
threshold (see *Threshold from* above), the bracketed figures. A selection made
in the headset is computed on the full cube, not on what is drawn.

## Large cubes: from the brick pyramid

A cube larger than the backend's in-core limit (`VISIVO_RENDER_OUT_OF_CORE_BYTES`,
6 GiB as 32-bit floats; `VISIVO_VR_PYRAMID_BYTES` sets the page's own limit)
gets its reduced cube and its refined frames from its
[brick pyramid](../design/brick-pyramid.md), the same file the desktop's out-of-core
view uses, not from a pass over the whole cube. The whole cube is still read
in three cases: max binning, *Read from: whole cube*, and a pyramid the
backend cannot build (a directory it cannot write, a failed build: the status
line then says so, and the whole cube is read in bounded pieces).

**The first time.** When the cube has no pyramid yet, the backend builds it
in a process of its own and the page shows *Preparing the cube… N %* for the
whole build, however long: on the status line, in the headset app's room in
VR, and on the notice (in VR, the toast) of a cube sent from the desktop.
Every view of the cube shares that build (the desktop's too), and it is done
once per cube (a changed file gets a new one). The status line then says
*brick pyramid built in N s*. The page asks for the progress every second.
A request that gets no answer (a slow or dropped connection) is sent again;
after 10 s without an answer the page says *The computer has not answered for
N s: still waiting*. It gives up only when the backend has stayed silent for
3 minutes, and then says to check the computer. A build whose progress does
not move for 5 minutes, or that takes over 2 hours, is also given up by the
page, which then says to choose *Read from: whole cube*. To skip the wait,
build it beforehand (`python -m app.brick_pyramid build cube.fits`, see
[Building](../design/brick-pyramid.md#building)).

**The reduced cube.** Level K of the pyramid is the cube averaged over blocks
of 2^K pixels on every axis. The page's binning is read from the coarsest
level that gives it exactly, binned further by integer factors. When that
level is larger than 1 GiB (`VISIVO_VR_PYRAMID_READ_BYTES`):

- automatic factors are read from the finest level within 1 GiB, rounded up
  to its blocks, but never more than twice what was asked on any axis: past
  that, a finer level is read, in pieces of at most 128 MiB, up to 16 GiB
  (`VISIVO_VR_PYRAMID_MAX_READ_BYTES`). Only when even that level is larger
  is the coarse level kept, and the spectral axis may then be binned up to
  2^K times more than asked (`pyramid.asked_factors` in `reduced_info`
  gives both). A 2400 × 2400 × 520 cube asks 10 × 10 × 3 and gets
  12 × 12 × 4 from level 2; a 20000 × 20000 × 300 cube asks 79 × 79 × 2 and
  gets 80 × 80 × 4 from level 2 (7.5 GB read in pieces), not 80 × 80 × 8 from
  level 3;
- factors you give are kept exactly, from a level they are multiples of; when
  that level is larger than 1 GiB they are refused, with the nearest factors
  that would fit (for example *factor_xy 32* for 33).

The label says where the cube came from: *binned 12×12×4 (mean, pyramid
level 2)*. What this changes:

- The voxels cover exactly the blocks of the factors shown, as a reduction of
  the whole cube does, so picking, the lasso seed, the box and the green mask
  map to the same full-cube pixels and channels (tested on odd sizes and
  partial last blocks, `backend/tests/test_vr_reduced_pyramid.py`).
- Their values are the full cube's block means. A level voxel is a mean of
  means (each of its sub-blocks counts alike, whatever it holds), so the level
  is weighted by the pixels under each voxel, and every level voxel next to a
  blank one, which may hold only a few finite pixels, is recomputed from
  level 0 (its exact sum and count). The repair is all or none: the
  level-0 reads it needs are counted from the border voxels' positions
  before any is made, and when they exceed 1 GiB per cube
  (`VISIVO_VR_PYRAMID_REPAIR_BYTES`) none is repaired (the header
  `X-Visivo-Border-Voxels` gives the border voxels and how many were
  repaired: all of them, or 0). On noise cut by a circle of blanks this gives the whole cube's block
  means to float precision; without it, voxels on the cut were up to 8.6 times
  the reduced noise, and the noise up to 1.45 times higher. Not recomputed: blank
  pixels with no blank level voxel next to them (isolated blanks), and the
  sub-blocks of a partial last level voxel, which keep equal weights; when
  the repair is over its budget, every border voxel keeps the level's value.
- Max binning is not available from the pyramid (its levels are means):
  *auto* then reads the whole cube.
- The threshold *of the full cube* is the default (see *Threshold from*),
  taken from a sample of full-resolution bricks, as the desktop's
  out-of-core view takes it. The threshold *for this binning* sits far inside
  the full cube's noise with coarse binning, and the refined frames would
  show that noise as fog.

**Refinement.** The backend draws the headset's eyes from blocks of the
pyramid chosen by the head's pose ([issue #895](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/895)),
within its GPU budget (`VISIVO_RENDER_OOC_BUDGET_BYTES`, 2 GiB; the GPU's
largest 3-D texture side holds on every axis). The first pose shows the whole
level that fits the budget, the finest one (level 1, 1200 × 1200 × 260, of the
2400 × 2400 × 520 cube), read once (0.4 to 0.7 s here); it stays on show while
a finer set is read, a time budget per frame, and the set replaces it only when
every block has arrived, so a frame never has holes. The set is what the
desktop's out-of-core view chooses (`brick_lod.choose_nodes`: blocks by
projected voxel size, the budget, at most `VISIVO_XR_MAX_BLOCKS` = 8 blocks),
with three additions for the headset (the last, partial splits, is the third bullet):

- the **crop** (the clipping box, which also carries the velocity range) culls
  every block outside it, so the budget goes inside the crop; a small crop
  reaches level 0;
- the **centre of the view** refines first: a block's priority is its projected
  voxel size times a weight that falls with the angle from the view axis (the
  middle of the head's view, a Gaussian of 20°). A Quest 3 has no eye tracking, so this
  is view-dependent, not gaze-contingent. The blocks are chosen in the union of
  the two eyes' frusta, padded by a quarter of the cube's side so that a turn
  of the head does not show a hole before the set is chosen again;
- the **content above the look** weighs the priority too ([issue #926](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/926),
  `brick_lod.Content`): a node's content is the mean, over the bricks it covers, of
  `clip((brick max - low) / (top - low), 0, 1)`, with `low` the opacity floor (where the ramp
  leaves zero) and `top` where it saturates (the colour range's top, or an explicit transfer
  function's first point at its largest opacity). A node with no content (nothing above `low`) is drawn at its
  level, never refined; the others are ordered by `max(content, 0.02)`. Without it, a budget that holds one level-0
  block gave it to the cheapest node nearest the view centre, empty or not. The mean over
  bricks and not the node's peak, because one hot noise voxel makes a peak but not a mean:
  against each level-0 node's opacity mass (HCG 44, the thin disc, the Apertif cube, the multiscale cube) the mean
  ranks the nodes with a Spearman correlation of 0.80, 0.97, 0.82 and 0.44 where the peak gets 0.67,
  0.86, 0.42 and 0.44, and the node it puts first is the one with the most mass on all four (the
  peak's is not on the multiscale cube: 1 % of the mass against 35 %). Composite blocks only: MIP and MinIP draw one
  region and the desktop's choice does not look at content. The opacity top is part of the key a set is chosen again by.
  A node is **split into parts**, not into all its children or none (`Node.part`, `Content.split`,
  `VISIVO_XR_PARTIAL_SPLIT=0` turns it off): a part is the box of one child drawn from the node's own level, so a
  node whose children the budget cannot all refine keeps its faint children coarse and refines the ones with content
  (the octree's all-or-none split needed the budget of every sibling: on HCG 44 the four children of the node with the
  emission cost 163 MiB of voxels against a 64 MiB budget, though the one child with the emission costs 41 MiB). The parts are
  queued with their child's priority and refined one by one while the budget holds the difference; a node none of
  whose parts was refined is drawn whole again (unless children left out by the crop or the threshold would make it cost
  more than its parts). The parts and the refined children tile the node's box without overlap, so the depth
  (the minimum over the blocks) and the colour (near over far by the octree order of the child's cell, which a part
  shares with the child it stands for) stay what they are for any set of blocks, and each part has its own ghost
  sample and crop box like any block. A carve-out (the coarse node drawn whole with holes where its children are
  refined) was not used: the mapper's cropping can leave out one box, not several, and the blocks would overlap in
  space, which the compositing assumes they never do. A part costs its voxels and ghosts, and counts as one block
  against `VISIVO_XR_MAX_BLOCKS`.

A set is chosen again only when the view is still (less than 1° and 1 % of the
cube's side since the previous pose, or a pose that comes 0.4 s or more after the previous one: the page sends a pose only when the head changes, so a page that does not ask again still gets its set) and has moved more than 4° or 3 % of the
cube's side since the last choice (or a frustum plane turned by more than 4°: a roll), or when the crop or the opacity floor
changed: head jitter reads nothing. While a choice waits for the head to be still, and while blocks load, the frame says `refining`. If the blocks on show would leave the new view or crop empty or with holes, the whole level is shown until the new set is read. The page asks for another frame of the same
view while a frame says `refining`, at most 40 times in a row, the count starting over when the head moves to a new pose. A set chosen is
used only when it reaches a level finer than the whole level; otherwise the
whole level stays. In **MIP and MinIP** the set is one block: the crop at the
finest level that fits the budget (`region_level.finest_box_level`, the rule
the page's crop detail and `POST /v1/cube/region_level_bin` use), or the whole
level without a crop. With a clipping plane (#369) the whole level is drawn,
because its section is drawn from one block's samples.

**Depth from several blocks.** Each block has its own render-to-image colour
and depth. The blocks do not overlap, so per pixel the colour is the nearer
block's over the farther's (back to front for each eye, by the octree order),
and the depth is the minimum of the blocks' window depths (the nearest first
hit); the ray step is in voxels of each block's own level. The renderer's frustum
cullers are taken off for the eyes: a block out of one eye's view would not be
rendered for it, and its buffers would keep the other eye's picture and depth
(measured with VTK on the Mac's GL); every block is rendered for every eye, an
empty picture where it is out of view. On two blocks side
by side against one block of the same samples both are identical in every pixel
(`tests/test_render_stereo_blocks.py`). Where a block's depth cannot be read the
frame goes without depth, as before (the rule of
[Colour-only frames](../backend-api/render.md#stereo-frames-for-a-headset)).

The frame header's `volume` says what a frame was drawn from: `level` (the
finest level among the blocks), `level_range`, `blocks`, `bytes_read` (block
data read from the pyramid for this frame, ghost samples included) and
`refining`; the HUD's *server* line shows them (*pyramid level 0-2, 6 blocks,
read 13.4 MB (loading)*) and the measurement recorder logs them
(`out_of_core`). `VISIVO_XR_BLOCKS=0` draws the eyes from one whole level, as
before. The placement, threshold, colours, spatial crop, velocity range and
depth image are those of an in-core cube.

*Measured* on a synthetic 400³ cube (a Gaussian blob and a compact clump, node
64, a budget of 3.5 M voxels, whose finest whole level is level 2; 1024 pixels
per eye, M5 Max, one frame after the other): the whole level drew a pose in 18
ms (first pose 32 ms, with its read). With a crop of 15 % × 15 % × 15 % of the
cube, 8 blocks at level 0 were read (13.4 MB) and a pose took 74 ms (first
pose, with the read, 127 ms); without a crop, 15 blocks of levels 1 and 2
(16 blocks allowed) took 145 ms. A block costs one render and two image
readbacks per eye, so the frame time grows with the block count and the eye
size: this is why the default is 8 blocks. On a synthetic sphere (64³, budget
120 k voxels) the depth in the middle of the picture was within 0.41 voxel of
the surface (median; 95th percentile 1.03) with blocks reaching level 0, against
0.96 and 1.54 from the whole level 1.

**Selections** run on the full cube through the same routes. Their memory
does not grow with the cube: the lasso works in a window of at most 513³
voxels around the seed by default (`compute/selection.py`), which bounds it
(about 2.5 GB more resident memory measured below); the statistics of a mask
or a box read their box one channel at a time, and a box over 64 Mi voxels is
refused.

## Refinement: full-quality frames from the backend

The headset always draws its reduced cube, every frame, so turning your head
or moving the cube never waits for the network. When the view is **still or
moving slowly**, the page also asks the backend to render the **full cube**
for the headset's current eye poses (both eyes, on the Mac's GPU, issue
[#170](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/170); the
protocol is [Stereo frames for a headset](../backend-api/render.md#stereo-frames-for-a-headset)),
and blends the frame that comes back over its own picture. When you move
again, the refined frame fades out within 60 ms and the reduced cube carries
the motion alone.

**What is refined.** The backend draws with the page's own look: the colour
map, threshold, colour maximum, stretch, opacity, emission or maximum
intensity, the spatial crop and the velocity range, and the velocity stretch.
The page sends them as the session's transfer function and crop on the full
cube's values (`set_transfer_functions`, `set_crop`), so a refined frame
differs from the headset's only by what the binning and the headset's ray
step take away. The opacity is matched per path length: a full-resolution
voxel absorbs 1/f of a reduced one, f the geometric mean of the binning
factors. Any change of the look makes the refined frames in flight and on show
stale: they are dropped, and the next still pose is rendered with the new
look.

**When it asks.** The page measures how fast the eye moves *relative to the
cube* (head motion and moving the cube with the controllers count alike),
smoothed over 35 ms:

| State | Angular speed | Speed | Refinement |
|---|---|---|---|
| moving | above 30 °/s, or | above 0.15 m/s | none asked; the refined frame fades out |
| slow | below 15 °/s and (for 60 ms) | below 0.06 m/s | asked for the current pose, at most two in flight |
| still | below 3 °/s and (for 60 ms) | below 1 cm/s | asked once the pose has changed by 0.2° or 1.5 mm |

Head tracking held still jitters at a few degrees per second at most; slow
looking around is 5–20 °/s; a turn of the head is 50–300 °/s. Between 15 and
30 °/s the previous state is kept (hysteresis), so the image does not flicker
at the boundary. When the view is still and its refined frame is on show, no
new pose is sent and the backend renders nothing.

**How it is drawn.** Each frame from the backend carries the pose it was
rendered for and a small depth image (the first sample above the threshold
along each ray, one value per 4 × 4 pixels). The page reprojects it to the
current eye pose: a mesh with a vertex per depth sample is unprojected
through the frame's projection, moved by the change of the eye relative to
the cube since the frame's pose, and projected again; rays with no sample
take the depth of the cube's centre. A pure head turn needs no depth (any
depth gives the same picture); a head translation does, because the near and
far parts of the cube shift by different amounts (parallax: 1 cm sideways at
0.75 m moves the front of a 0.6 m cube about 0.7° more than its back, about 12
pixels on the headset). A frame is shown while the eye is within 6° and 4 cm
of the frame's pose; beyond that it fades out until a new one arrives. The
measured gain of depth over a plane is under
[Refined frames on the Mac](#refined-frames-on-the-mac-desktop-browser-local-backend).
Frames that come without depth are described under
[Frames without depth](../deployment/vr-cluster.md#frames-without-depth).

The backend composites its frame over black (over the page's own background
colour in a desktop browser). Where the reprojected frame lands, it
**replaces** the headset's picture of the volume, with a weight that fades in
over 120 ms (out over 60 ms): `w · refined + (1 − w) · reduced`. It is a
replacement, not an additive blend, because both are pictures of the same
emission; where the backend saw no emission (fog of the binning, noise drawn
by the reduced cube) the refined frame shows none. Outside the frame (after
a head turn, at the edges) the headset's own picture shows.

**Not in passthrough.** In *Enter passthrough* the page shows its own
rendering only (the menu says *paused in passthrough*). The backend's
frame has no transparency (it is composited over black), so over the room it
would either darken the room where the headset draws emission that the full
cube does not have, or glow where only the full cube has emission. Refinement
is also off while the headset benchmark runs. In both cases the page **closes
its render session** (so it holds no render slot or GPU memory on the backend
meanwhile) and opens a new one when you leave passthrough or the benchmark
ends.

**Selections stay visible.** The backend's frame has no selection in it: the
box outline, the axes, the labels, the controller rays, the hand menu and the
result windows are drawn after it. While a refined frame is on show (fading
included), the selection mask (green) is left out of the headset's own volume
and drawn once, by the headset, on top of the refined frame (only the selected
voxels). The mask shown over a refined frame is therefore not hidden by
emission in front of it, as it is in the reduced rendering.

**The render session.** The page opens a render session of its own for the
cube (`POST /v1/render/create_session`, waiting in the queue if every slot
is busy), on one WebSocket; the desktop's render sessions are not used (the
page shares the desktop's *backend* session, its datasets, when opened from
the desktop). It is closed, and its render slot freed, when another cube is
loaded, when refinement is turned off (turning it on again opens a new one),
in passthrough and during the benchmark, and when the page is closed
or left (it is opened again when the browser brings the page back); otherwise
the backend's idle timeout closes it. A synthetic cube has no session
(*refine unavailable: no backend cube*). A cube the backend draws out of core
(larger than its in-core limit, `VISIVO_RENDER_OUT_OF_CORE_BYTES`) is refined
too, from blocks of its brick pyramid: see [Large cubes](#large-cubes-from-the-brick-pyramid).
A crop the backend would refuse is not sent (nor any
pose with it), and the menu says why.

**Settings** (on the page, section above *Selection tool*; with `?debug` also
on the hand menu's More → *Technical settings*; all kept in this browser):

- **refine with the backend's full cube**: on by default (`?refine=0` in the
  address turns it off for that visit; `?refine=0` or `?refine=1` overrides
  the stored setting for that visit).
- **Refined size**: the size of each refined eye image relative to the eye
  buffer (headset) or the window (desktop browser): 1× by default, the eye
  buffer's own resolution (about 1680 × 1760 per eye on a Quest 3 at
  resolution 1×), at most 2560 pixels a side. A smaller frame comes sooner
  and lets the backend follow slow motion at a higher rate (the Mac renders
  1024 × 1024 per eye at about 45 frames per second on HCG 44,
  [#169](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/169)), but it
  is blurred when stretched over the eye: at 0.6× the refined image is
  *less* similar to the full-quality reference than the headset's own
  rendering in SSIM (see the [measurements](#refined-frames-on-the-mac-desktop-browser-local-backend)),
  so 0.6× is for slow networks or large cubes only.
- **JPEG**: 95 by default.
- **reproject with depth**: on by default; off moves the frame as a plane
  through the cube's centre (for comparisons).

In a desktop browser the same path runs with the mouse camera as both eyes
(the left eye's image is shown), so all of this can be checked without a
headset.

**On the numbers on the wrist** (the line starting *refine*; see
[The numbers on the wrist](../methods/vr.md#the-numbers-on-the-wrist)):

- the state: *off*, *connecting*, *waiting* (no usable refined frame),
  *refined NN %* (the fade weight), or *unavailable* with the reason; then
  the motion state (*moving*, *slow*, *still*);
- **age**: time since the pose of the frame on show was sent, in ms;
- **remote**: refined frames received per second;
- **pose->frame**: from sending a pose to its frame decoded, median and 95th
  percentile;
- **stop->refined**: from the view leaving *moving* to the first refined frame
  of a pose sent after that moment shown, and to it fully faded in (*full*);
- **server**: the backend's render and total time for the last frame, its
  size, and the page's texture upload time.
- **via**: how the refined colour travels: *via JPEG* with the median network
  time of the JPEG frames (and the threshold above which the video is tried),
  *via JPEG (WebRTC: reason)* after the video failed, or *via WebRTC* with the
  video's bit rate, its decode time and the frames paired so far.

Over a cluster backend the page also keeps more poses in flight: see
[Refined frames over the tunnel](../deployment/vr-cluster.md#refined-frames-over-the-tunnel).

### The ray-traced inset (tier 2)

Two tiers of backend frames precede it: the headset's reduced copy (tier 0) and
the GPU's stereo frames drawn from view-dependent pyramid blocks (tier 1, above).
When the view has been **still for 0.6 s** and the tier-1 frame is on show at full
weight (and its blocks are not still loading), the page asks the backend for a
**ray-traced inset** of the centre of the view, about 36° wide, drawn from level-0
data of the part of the cube the view sees and the crop keeps (issue
[#896](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/896), epic #897).
It asks once for that pose, with the same pose again, `inset` (its angle and the
encoding, [WebP or JPEG](#the-ray-traced-inset-tier-2)) and
`frame_color: "jpeg"` ([protocol](../backend-api/render.md#stereo-frames-for-a-headset)).
The backend ray-traces both eyes on the CPU, so level 0 needs no GPU texture and
no GPU memory, however large the cube (the session itself still needs a render
window, as every render session does; on a node without a GPU that is Mesa's llvmpipe, measured in
[A node without a GPU](#a-node-without-a-gpu-software-opengl)). The page draws the inset only inside its
rectangle, the edge feathered over 15 % of its side, over the tier-1 frame,
reprojected from its own pose, within the same validity window, fading out when
the head moves exactly as tier 1 does.

- **What it draws.** The colour and opacity the session holds (the page's look), in
  every look the GPU frame has (issue [#939](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/939)),
  each with the depth rule of the frame it lies over, so the inset blends without
  a seam:
  - *Composite* (emission-absorption) and the crop; depth at the first sample
    above 0.02 opacity.
  - *MIP and MinIP*: the largest (smallest) value along the ray, through the
    colour and opacity tables once, with no step correction, as the mapper's blends
    do. The mapper writes no depth in these blends, so the inset has none
    (`depth_unavailable: "no first-hit depth in MIP"`) and the page warps both
    frames by the pose alone.
  - *Clipping plane* (the page's, a plane or a slab): the rays start and end at the
    planes, as the mapper's clipping does; in composite blending the section is
    composited in front with its opacity, and the depth is the nearer of the
    section's and the first hit's. In MIP and MinIP no section is drawn, as at tier 1.
  - *Isosurface*: the first crossing of the iso value along the ray, from either
    side, found between two samples and bisected, opaque, in the colour table's
    colour at the iso value, times the headlight's diffuse term on a two-sided
    surface (the gradient's component along the eye's axis); depth at the
    crossing (`"source": "raytrace-surface"`). The surface actor is neither cropped
    nor clipped at tier 1, so the inset applies neither. Tier 1 makes its surface
    from one image of the whole cube: the cube itself in core, the pyramid's
    coarse proxy (the finest level of at most 256³ voxels) out of core. The inset is
    drawn only where it is finer than that, so a cube of up to 256³ voxels, or a
    region the budget reads only at the proxy's level, is answered by the tier-1
    frame with `inset_unavailable: "the isosurface is at full resolution"`
    (the page asks no more insets until the look changes). Drawn at the same sampling the
    marcher is no better than the mesh: it has one normal per pixel where the GPU
    interpolates vertex normals, and on noise-level structure it scored 28 to 37 dB
    against tier 1's 41 to 45 on a 256³ cube (on a smooth sphere the lighting is
    exact, brightness ratio 1.000 and 51 dB). On a 384³ synthetic cube (proxy at
    every second voxel) it gains 1.7 to 2.6 dB in the rectangle and brings the
    depth error from about 1 voxel (p95 7 to 95) to 0.1 voxel (p95 3.5 to 5.1).

  Not drawn, and the answer is the ordinary tier-1 frame with `inset_unavailable`:
  no volume or surface on show, no transfer function yet, no region within the
  memory budget, an isosurface that is already at full resolution. The page then asks no more insets until the look changes.
  Against a level-0 GPU frame of the same pose the lit pixels of the rectangle differ
  by 1 to 2 grey levels on average on smooth data in every look (`validation/vr_refinement_tiers.py run --modes`
  and `tests/test_render_stereo_inset.py`); an isosurface of noise-level structure
  is the weakest case, since the GPU interpolates normals over triangles and the
  marcher takes one per pixel.
- **Memory.** An out-of-core cube is read at the finest pyramid level whose region
  fits `VISIVO_VR_RAYTRACE_BYTES` (4 GiB by default, float32, ghost samples
  included); the HUD says *full resolution (level 0)* or *level N (CPU budget)*.
  The region is kept for the next inset of the same box and look, one at a time,
  and released when stereo stops and when the cube closes.
- **Cancelling.** A newer pose or command in the render process's pipe drops the
  inset (the pose keeps it, to be drawn by the next poll, unless the command was a
  change of look: then the page asks again). The pipe is looked at between slabs of
  up to 256 MB (at most an eighth of the budget) while the region is read (log and line mask applied slab by slab, so no
  second copy of the region is made) and between bands of rows while marching, so
  a pose waits for at most one slab read (tens to hundreds of milliseconds on a
  warm file, longer from a cold disk) or one band (a few milliseconds to tens of them). The
  marcher's first compile is started on the first pose of the session, in the
  background. An inset that fails (a read error, memory) is answered by the GPU
  frame with `inset_unavailable: "the inset failed: ..."`, never by closing the
  headset's link; a region, with the two slabs of its read, is also bounded to 60 % of the
  memory the process may still allocate (a full node allows no inset).
- **Transport and encoding.** The inset always comes over the WebSocket, also when the tier-1
  colour travels as H.264 video: it is a still, and the video carries the GPU frames. The two
  eyes' colour is a **WebP** at quality 95 when the browser decodes it (the Quest browser does:
  the page tests a canvas, `?inset_format=jpeg` forces JPEG, `webp` forces WebP) and a JPEG at
  quality 95 otherwise (issue [#938](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/938));
  the header's `color.format` says which. A message is the colour plus the depth image (u16, zlib).
  The depth image is sampled every `depth.scale` pixels: the page asks for 4, the validation
  harness for 1, and the sizes below say which. At the page's scale 4 the depth is a median 6 KB
  at 1024 px per eye (32 KB at 1680 px) next to a WebP of a median 10 KB (47 KB), so a message is
  a median 16 KB at 1024 px; at scale 1 (the harness) it is 13 to 409 KB at 1024 px (up to 1057 KB at
  1680 px, Quest 3), of which the depth is a median 67 % (76 % at 1680 px). The colour alone was 5
  to 63 KB as a JPEG at 1024 px and 20 to 156 KB at 1680 px.
  Measurements (48 insets: hcg44, Apertif, the thin disc, the 1024³ multiscale and the 2000² × 520
  cubes, three poses, whole view and crop, `validation/vr_refinement_tiers.py run --encodings`; the
  pictures decoded and compared with the level-0 GPU frame in the inset's rectangle):

  | | JPEG 95 | WebP 95 | WebP lossless |
  |---|---|---|---|
  | colour bytes, 1024 px (30 insets) | median 15 KB (5 to 63) | median 10 KB, 41 % fewer (24 to 73 %) | 1.25 times the JPEG (21 of 48 smaller) |
  | colour bytes, 1680 px (18 insets) | median 76 KB (20 to 156) | median 47 KB, 40 % fewer (19 to 64 %) | |
  | PSNR against the reference | | median +0.9 dB at 1024 px, +0.3 dB at 1680 px (worst -1.1) | median -1.0 dB (the JPEG's smoothing of the marcher's noise is closer to a JPEG reference) |
  | message (colour and depth) | | 4 to 31 % fewer at 1024 px, 4 to 27 % at 1680 px, median 12 and 8 % | |
  | encode, both eyes | 0.3 to 0.5 ms (1.2 ms at 1680 px) | 5 to 13 ms at 1024 px, 14 to 34 ms at 1680 px (median 12 % of the march, at most 72 %) | 5 to 230 ms (16 to 860 ms at 1680 px) |

  WebP lossy is chosen because it saves at least 19 % of the colour bytes (median 40 %) at the PSNR of
  the JPEG, for 5 to 34 ms of encoding against marches of 9 to 820 ms; lossless WebP is
  larger than the JPEG for noisy cubes and much slower, so the page never asks for it (the
  backend offers it, and the validation uses it for exact pixels). Because the depth image is two thirds of a scale-1 message, that message is
  a median 8 to 12 % smaller, not 40 %; at the page's scale 4 the colour is about 60 % of it. The machine was an Apple M5 Max with a load average of
  3 to 5 during the runs; the times are the median of three encodes of the same picture.
- **Depth payload (issue [#953](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/953)).**
  The depth of a tier-1 frame and of an inset is `u16-zlib`: both eyes' distances quantised to 16
  bits between the frame's own nearest and farthest sample (0 is no sample) and deflated at level 1.
  Lossless variants that a page decodes with `DecompressionStream` and a few lines of JavaScript
  (a left, up or median-edge predictor with the residual zigzag-mapped, the high and the low bytes
  as two planes, or both) were measured against it on 42 tier-1 frames and 42 insets (the five
  cubes above, three poses, whole view and crop; 1024 and 1680 px per eye; Apple M5 Max, load average
  4 to 9; the page's decode timed in Node with the page's own `refine.js`, V8 on the same machine, so a
  headset's CPU is slower; every layout decoded bit for bit, 2016 payloads):

  | depth bytes against `u16-zlib` | scale 1, tier 1 | scale 1, inset | scale 4 (the page), tier 1 | scale 4, inset |
  |---|---|---|---|---|
  | `u16-zlib`, median image | 126 KB | 86 KB | 17 KB | 11 KB |
  | high and low byte planes | 0.87 of all bytes, median 1.01 | 0.86, 0.92 | 0.94, 1.05 | 0.96, 1.04 |
  | up or left predictor and planes | 0.81 of all bytes, median 1.00 (0.66 to 1.9) | 0.81, 0.95 (0.45 to 1.9) | 0.97 to 0.98, median 1.11 | 0.98, 1.09 |
  | median-edge predictor and planes | 0.81, median 1.00 (0.66 to 2.1) | 0.84, 0.96 | 0.98, 1.13 | 1.00, 1.11 |

  The median tier-1 frame at scale 1 and 1024 px takes 5.7 ms to encode as `u16-zlib` and 5.2 ms to
  decode on the page (inflate, layout, metres) against 8.3 and 9.6 ms with the up predictor and planes
  (1680 px: 18 and 15 ms against 26 and 26 ms); the inset 1.0 and 1.0 ms against 1.4 and 1.2 ms (1680 px:
  7.0 and 2.7 against 7.2 and 3.7 ms). At scale 4 every layout costs under 2 ms.

  The first-hit depth of a ray marcher is noise at the 16-bit scale (neighbouring samples differ by a
  median 20 to 35 of 65534 levels, about 0.1 of a level-0 voxel), so after a predictor the low byte is
  still several random bits per sample, which deflate cannot take; where the surface is sparse
  and sharp (Apertif, hcg44) a predictor is worse than the plain samples, up to 2.1 times. No
  lossless layout reaches 20 % of the bytes of a typical frame, and none at the page's scale 4, so the
  format is **not changed**: the header still says `u16-zlib`, and the layouts stay in the validation
  (`run --encodings`, `--depth-only`, `--keep-corpus DIR`) for a future payload.

  A lossy depth was measured too (not used): the 2, 4 or 6 low bits of each sample replaced by the middle of
  their bin, which the existing decoder reads with no change (an old page included). Dropping 4 bits is
  at most 0.17 level-0 voxel off (median 0.03; 232 levels per voxel) and saves 26 to 28 % of all depth bytes at scale 1
  (21 to 22 % at scale 4; a median image 9 to 21 % smaller), 6 bits is at most 0.67 voxel off and saves 44 to 46 % (35 to 38 %). The error in
  the page's reprojection of a 5 cm sideways head move (a point at depth z shifts f t / z pixels; f = half
  the eye width) is a median 0.001 px and a 99th percentile 0.003 px for 4 bits, 0.005 and 0.012 px for 6 bits
  (computed from the samples, not the page's WebGL pass, which needs a GPU). At the page's scale 4 that is
  1 to 2 KB less per tier-1 frame at 1024 px (a median 8 KB), which does not justify coarser distances.
- **Recorder.** `refine.inset` in the samples (`on`, `off` (why not), `pending`,
  `weight`, `tier`, size, `level`, `region_mb`, `march_ms`, `server_ms`, `kb`,
  `stop_inset`); the events `inset-asked` and `refined-raytraced` (stop → inset on
  show, with its size, level, region bytes and times).

Measured on a synthetic 1024³ float32 cube (4.3 GB, five pyramid levels) of 250
Gaussian blobs in noise, on an 18-core Apple M-series Mac (CPU only, numba); region
read from the OS cache, not a cold disk. Per inset, both eyes:

| Eye buffer | Inset per eye | Region | Read | March (left, right) | Server total |
|---|---|---|---|---|---|
| 1024 px | 333 px | level 0, 4.06 GB (1026 × 963 × 1026) | 0.9 s | 60 + 54 ms | 1.1 s first, 0.12 s the same region again |
| 1680 px (Quest 3) | 546 px | level 0, 4.06 GB | 0.9 s | 140 + 121 ms | 1.3 s first, 0.29 s again |
| 1680 px | 546 px | level 1, 543 MB (budget 4 GiB, cube too big at level 0) | 0.12 s | 65 + 66 ms | 0.37 s first |

The same inset at level 1 against level 0 has a PSNR of 29.9 dB. The march time
depends on the opacity: a mostly transparent cube with a few features is the
slowest case measured (no empty-space skipping is done); a nearly opaque cube
stops each ray early and takes 6 to 30 ms per eye.

### Over Wi-Fi: refined frames as video (WebRTC)

Over a slow link the JPEG frames limit how soon and how often a refined frame
arrives. The page can then receive the colour of the refined frames as H.264
video over WebRTC instead
([#189](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/189); the
protocol is [Stereo frames as WebRTC video](../backend-api/render.md#stereo-frames-as-webrtc-video)):
both eyes side by side in one video frame, encoded by the backend's render
process, while the frame's pose and depth image still come over the
WebSocket. Each video frame carries its pose id in a thin stripe of black and
white cells under the eyes; the page reads it after decoding and shows the
frame only with the pose it was rendered for (a stripe that does not read is
dropped), so the reprojection is the same as with JPEG frames.

**When.** By default (*auto*) the page starts with JPEG and measures the
network time of its frames (pose sent to frame received, less the backend's
own time). When the median of the last eight is above **40 ms** it offers the
backend a WebRTC link, and stays on video while it works. It falls back to
JPEG when the browser or the backend has no WebRTC (the backend needs the
optional `aiortc` package), when the link does not connect within 5 s, when it
fails, when the backend's encoder fails, when 3 s pass after a frame's header
arrived with no video frame paired since (however many headers came in
between), or after 10 video frames in a row whose stripe
does not read (or 5 that fail to be read at all); it tries again a
minute later. On falling back, a still view asks for its pose again, now as
JPEG, so the refined frame does not stay missing. `?refine_transport=webrtc` in the address uses the video at
once, `?refine_transport=jpeg` never. The video goes over UDP straight
between the headset and the Mac, so it needs the Mac reachable on the local
network: through `adb reverse` alone (USB, no Wi-Fi) it cannot connect, and the
page stays on JPEG.

What it costs and gains is under
[Refined frames as video](#refined-frames-as-video-webrtc).

## Routes the page uses

The page calls the same backend routes as the desktop; the ones written for
it, and those it shares, are:

- the reduced cube: [`POST /v1/cube/reduced_info` and `POST /v1/cube/reduced_bin`](../backend-api/cube.md#post-v1cubereduced_info-and-post-v1cubereduced_bin);
- the page, its builds and its lifecycle: [The VR page](../backend-api/meta-files.md#the-vr-page)
  ([`GET /v1/vr/info`](../backend-api/meta-files.md#get-v1vrinfo),
  [`POST /v1/vr/log`](../backend-api/meta-files.md#post-v1vrlog),
  [`POST /v1/vr/measurements`](../backend-api/meta-files.md#post-v1vrmeasurements),
  [the render WebSocket's token](../backend-api/meta-files.md#the-render-websockets-token-the-vr-page)),
  and the desktop dialog's [`GET /v1/vr/backend_check`](../backend-api/meta-files.md#get-v1vrbackend_check);
- refinement: [`POST /v1/render/create_session`](../backend-api/render.md#post-v1rendercreate_session),
  the render [WebSocket](../backend-api/render.md#websocket),
  [Stereo frames for a headset](../backend-api/render.md#stereo-frames-for-a-headset)
  and [Stereo frames as WebRTC video](../backend-api/render.md#stereo-frames-as-webrtc-video);
- selections and analysis: [`POST /v1/spectral/probe`](../backend-api/spectral.md#post-v1spectralprobe),
  [`POST /v1/cube/kinematic_select_bin`](../backend-api/cube.md#post-v1cubekinematic_select_bin),
  [`POST /v1/cube/mask_stats_bin`](../backend-api/cube.md#post-v1cubemask_stats_bin),
  [`POST /v1/cube/mask_apply_bin`](../backend-api/cube.md#post-v1cubemask_apply_bin),
  [`POST /v1/products/moment`](../backend-api/products.md#post-v1productsmoment),
  [`POST /v1/cube/pv`](../backend-api/cube.md#post-v1cubepv),
  [`POST /v1/datasets/pixel_to_sky`](../backend-api/datasets.md#post-v1datasetspixel_to_sky);
- selections shared with the desktop: [Shared selections](../backend-api/share.md);
- the page's presence, the desktop's commands to it and its activity for the
  desktop: [Headset hub](../backend-api/headset-hub.md)
  ([`POST /v1/vr/headset/hello`](../backend-api/headset-hub.md#post-v1vrheadsethello),
  [`POST /v1/vr/headset/state`](../backend-api/headset-hub.md#post-v1vrheadsetstate),
  [`GET /v1/vr/headset`](../backend-api/headset-hub.md#get-v1vrheadset),
  [`DELETE /v1/vr/headset`](../backend-api/headset-hub.md#delete-v1vrheadsetclient),
  [`POST /v1/vr/headset/command`](../backend-api/headset-hub.md#post-v1vrheadsetcommand),
  [`GET /v1/vr/headset/commands`](../backend-api/headset-hub.md#get-v1vrheadsetcommandsclientafterwait),
  [`POST /v1/vr/activity`](../backend-api/headset-hub.md#post-v1vractivity),
  [`GET /v1/vr/activity`](../backend-api/headset-hub.md#get-v1vractivityafterwait)),
  and the products it saves for the desktop:
  [`POST /v1/products/moment_fits`](../backend-api/products.md#post-v1productsmoment_fits),
  [`POST /v1/products/pv_fits`](../backend-api/products.md#post-v1productspv_fits),
  [`POST /v1/products/spectrum_table`](../backend-api/products.md#post-v1productsspectrum_table);
- point tables, catalogues and velocity fields:
  [Points, catalogues and flows for the headset](../backend-api/vr-layers.md).

## Measuring the headset: the benchmark

**Prepare the headset benchmark** makes generated cubes of 128³, 256³, 384³
and 512³ voxels and puts them on the GPU on the page (about 210 MB of
texture; a size that would take the four over this device's
[memory budget](#the-settings-on-the-page) is left out, and the page says
so); the same button, now **Start the headset benchmark**, enters VR. No
cube is made in VR: see
[GPU context loss](troubleshooting.md#gpu-context-loss-at-the-first-lasso-on-a-quest-3).
It draws each cube at 0.5, 1 and 2 samples per voxel (and the
loaded cube, if there is one), turning slowly 0.75 m in front of you,
0.75 s to settle and 3 s measured each, with the governor off. It ends by
itself (about a minute) and leaves VR; the page then shows a table (FPS, frame
mean and 95th percentile, missed frames, GPU and CPU time, display rate, eye
buffer, foveation) and *Copy benchmark results*. Keep your head still while it
runs.

For reference, the same page on a Mac (Apple M5 Max, Chrome, two
1680 × 1760 eye buffers, 90° field of view; GPU time of a stereo frame):

| Cube | Samples/voxel | Skipping on | Skipping off | Mean steps per ray (on / off) |
|---|---|---|---|---|
| 128³ | 1 | 0.3 ms | 1.0 ms | 17 / 70 |
| 256³ | 1 | 0.6 ms | 2.0 ms | 31 / 138 |
| 256³ | 2 | 0.7 ms | 4.1 ms | 36 / 277 |
| 384³ | 1 | 0.8 ms | 3.0 ms | 43 / 198 |
| 512³ | 1 | 1.0 ms | 4.5 ms | 56 / 262 |
| 512³ | 2 | 1.3 ms | 8.8 ms | 63 / 524 |

A Quest 3 is several times slower than this GPU; its own numbers come from the
benchmark above. (`?bench` on the page URL reruns this desktop measurement;
`&stretch=linear|log|sqrt|square|power` measures it with that colour stretch,
and `?stretch=` alone starts the page with it.)

Colour stretches (#258), M5 Max, ANGLE Metal, two 1680×1760 eyes, 1
sample/voxel, stereo frame ms, the worst case without empty-space skipping
(all samples shaded): 256³ linear 2.85–2.96, log 2.93–2.95, sqrt 2.90, square
3.07, power 2.95; 512³ linear 6.13–6.14, log 5.98–6.13, sqrt 6.17, square
6.46, power 6.42. The stretch costs nothing measurable here (run-to-run
spread about 5 %); the Quest's number is still to be measured (the check list
below).

## Recording measurements

The benchmark measures the GPU on generated cubes; a **record** keeps a real
session: one sample a second and the session's events, each with its time,
stored by the backend as one file per record (issue
[#224](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/224)). Two
records made with the same cube and settings can be compared line by line,
and `validation/vr_measure_report.py` turns them into tables and a plot.

**Starting and stopping.** Any of:

- on the page: tick *record measurements* (under *Controls guide* and *Copy
  diagnostics*); untick to stop;
- in the headset: the hand menu's **Settings** tab, *Record measurements*;
- `?record` in the page's address starts a record as soon as the page opens.

The line under the switch says what is recorded (*Recording
20261113-142233-a1b2c3d4: 95 samples, 31 events, 120 lines stored*) and the
file's name once the backend has written it. Recording works over USB, over
the network and paired through the public loader alike (its batches go
through the same link as every other request).

**Where the files land.** On the computer that runs the backend, in
`VISIVO_VR_MEASURE_DIR` (set it in the backend's environment), by default
`~/.visivo/vr-measurements/`, as `vr-measure-<record>.jsonl`: one JSON object
per line. A record holds at most 64 MiB (about 18 hours) and no new record is
started once the directory holds 2 GiB. When the backend cannot write (a full
disk, a directory it may not write, a record over its size), the line under
the switch says *not stored: …* and the session goes on unchanged.

**What a record holds.** Three kinds of line (`"k"`), each with `"q"`, the
number of the batch it came in (the batch's last line also has `"qn"`, its
number of lines):

- the **header** (`"k": "h"`), first: the format (`visivo-vr-measure/1`), the
  record's id and start time (UTC), the page build and API, the backend's
  version, the device (user agent, GPU name, its 3-D texture limit, timer
  query, device memory), the link by kind only (`direct` over `loopback`,
  `lan` or `remote`, or `paired`), VR's display rate, eye buffer, scale and
  foveation when the record starts in VR, the settings, the cube (dataset id,
  dimensions, encoding, binning, full shape, brick-pyramid level), and the
  **units and definitions** of every field below;
- a **sample** (`"k": "s"`) a second: `t` (ms since the record started) and
  `dur` (ms its window covers); `frames`: `n`, `fps`, `mean`, `p50`, `p95`
  (frame interval, ms), `missed_pct`, `cpu_mean`, `gpu_mean` (with `cpu_n`,
`gpu_n`, how many values each is over), `target_hz`; `iv`:
  the window's frame intervals themselves; `wrist`: the numbers on the wrist at
  that moment; `display` (display rate, eye buffer, scale, foveation);
  `render` (samples per voxel used and chosen, governor, steps per ray);
  `refine` (on, status, motion, weight, `via` `jpeg` or `webrtc`, the
  transport asked for, refined size, JPEG quality, depth, remote fps,
  `pose_frame` n/p50/p95 as on the wrist, `pf`: the pose→frame times of the
  frames that arrived in the window, the last stop→refined first and full,
  server time and frame size); `video` (the WebRTC video's kbit/s, decode and
  jitter ms, round trip and ICE candidate types); `pair` (the pairing data
  channel's state, ICE, round trip, resumes, bytes in and out); `cube`; `look`
  (a short hash of the transfer function and crop: equal hashes, equal look);
  `ui` (menu open, card on show, numbers on the wrist); `gpu` (below);
  `proto` during a run; `rec_ms` (the time the page took to build the
  previous sample);
- an **event** (`"k": "e"`) with its own `t`, `name` and `data`: `record-start`,
  `record-stop`, `xr-start` (mode, display rate, eye buffer, foveation, the
  rates offered), `xr-end`, `xr-enter-failed` (`kind`: offer-conflict,
  offer-raced, busy, stuck, permission, activation, unsupported, paused, failed; and the
  browser's error `name`, #291), `load-start` and `load-end` (ms, MB, reduction,
  transfer and upload ms, dimensions, binning), `refined-first` and
  `refined-full` (stop→refined, ms), `inset-asked` and `refined-raytraced` (stop→ray-traced inset, ms; [above](#the-ray-traced-inset-tier-2)), `change` (transport, refinement on or
  off, refined size, JPEG quality, binning, eye buffer or display rate:
  `from`, `to`), `link` (the pairing's link down, up, lost), `log` (the
  page's own diagnostic events: backend unreachable and back, render socket
  closed and reconnected, eye buffer lowered…), and the run's `protocol-start`,
  `condition`, `phase`, `cue`, `condition-degraded`, `condition-skipped` and
  `protocol-end`.

```json
{"k":"h","format":"visivo-vr-measure/1","record":"20261113-142233-a1b2c3d4","started":"2026-11-13T14:22:33.120Z","sample_ms":1000,"page":{"build":"53b7389ff5d5","api":1},"backend":{"version":"1.0.12","build":"53b7389ff5d5","vr_api":1},"device":{"user_agent":"Mozilla/5.0 (X11; Linux x86_64; Quest 3) … OculusBrowser/40.0 …","gpu":"Adreno (TM) 740","max_tex3d":2048,"timer_query":true,"device_memory_gb":8,"headset":true},"link":{"kind":"direct","host":"loopback"},"xr":{"mode":"vr","display_hz":72,"eye":[3360,1760],"scale":1,"chosen_scale":1,"foveation":1},"cube":{"dataset":"…","dims":[234,234,158],"encoding":"uint8","factors":[3,3,1],"binning":"mean"},"units":{…},"definitions":{…},"q":0}
{"k":"s","t":12003.4,"dur":1000.2,"proto":{"condition":"jpeg","phase":"still","part":"measure"},"xr":"vr","mode":"explore","frames":{"n":72,"fps":71.95,"mean":13.9,"p50":13.89,"p95":14.2,"missed_pct":0,"cpu_mean":2.1,"gpu_mean":6.4,"target_hz":72},"iv":[13.89,13.9,…],"refine":{"on":true,"status":"refined","motion":"still","via":"jpeg","pose_frame":{"n":120,"p50":96,"p95":141},"pf":[95.2,101.7],…},"look":"9f2c41d0","rec_ms":0.3,"q":2}
{"k":"e","t":12210.5,"name":"refined-first","data":{"ms":150},"proto":{"condition":"jpeg","phase":"stops","part":"measure"},"q":3}
```

Every figure is computed by the code that computes what the page shows, not
by a second definition: the frame figures are volume.js `FrameStats` (the
wrist's FPS, frame mean and 95th percentile, missed %, CPU and GPU time) over
the sample's own one-second window instead of the wrist's last 240 frames;
FPS is 1000 / the mean frame interval; a frame is **missed** when its interval
is above 1.5 × the display's frame time (none is counted in a desktop
browser, which has no display rate: `missed_pct` is `null` there);
`p50`, `p95` of frame intervals are `sorted[floor(q (n − 1))]`. pose→frame
(from the pose sent to the refined frame decoded and ready to show) and
stop→refined (from the end of a motion to the first refined frame shown, and
to the frame at full weight) are the refiner's own, as on the wrist; their
quantiles are `sorted[min(n − 1, floor(q n))]`. GPU time is the GL timer
query's latest result at each frame, so it may repeat a value while the next
query is pending.

**GPU memory** (`gpu`, issue
[#894](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/894)). The
page counts every texture, renderbuffer and buffer it allocates on its WebGL
context in one place (`js/gpu-mem.js`, which wraps the context's allocating
and deleting calls; nothing about the calls changes). Each sample carries:

- `bytes`: what the page holds at the sample's time;
- `peak`: the most since the record started, at any allocation, not only
  at the samples; `window_peak`: the most since the previous sample (the
  record's start for the first), at any allocation, so a phase's own peak
  is the most over its samples; `page_peak`: the most since the page was
  loaded. All three
  count requested bytes: an allocation the GPU refuses (out of memory)
  without an exception is in them. The capacity and overlay storages check
  for that and log a `gpu-alloc-failed` event (`kind`, `bytes` requested,
  `dims`) before giving the storage back, so the report can flag such a peak;
- `kinds`: `bytes` by kind, the kinds holding none left out: `volume` (the
  cube's storage: capacity banks, their skip grids, a storage of its own),
  `overlay`, `mask`, `refine_colour`, `refine_depth`, `points` (tables,
  splats, catalogue lines), `isosurface`, `flow`, `ui` (panels, text, lines,
  controller models), `spectator`, `other` (colour tables, fixed geometry);
- `objects` (textures, renderbuffers and buffers holding storage) and
  `resets` (WebGL context losses since the page was loaded; each empties
  the count, the peaks are kept). The record's header carries `gpu`
  (`bytes`, `resets`) at its start, so the losses within a record are the
  last sample's `resets` less the header's.

Bytes are as allocated (width × height × depth × bytes per texel over every
level; a buffer's size), not as the driver may pad them. The WebXR eye
buffers and composition layers are the compositor's and are not counted
(the eye buffer's size is in `display.eye`). Records made before #894 have
no `gpu`. The `?debug` HUD's memory line starts with the same total and
peak (*GPU all … MB (peak …, … objects)*). In a desktop browser with the
synthetic 256³ capacity (validation/vr_lifecycle.mjs `--measure`) a sample
held 84.6 MB: volume 33.8, mask 16.8, isosurface 13.2, ui 11.0, refine
colour 7.5 and depth 0.5, other 1.8.

When the volume bytes stay fixed. The page plans its capacity (#235) from
the Max side and the device's share for cubes (`quality.textureLimitBytes`:
on a headset 256 MiB, 128 MiB with 4 GB or less). With automatic binning
the backend brings every axis of the reduced cube under the Max side,
whatever the full cube's size, from a pass over the cube or from its brick
pyramid (whose factors are only rounded up). So whenever two banks and the
mask of the Max side fit the share, every cube is written into the
capacity and `volume` and `mask` hold exactly the capacity, for a cube of
any size. On a Quest 3 (8 GB) that is 8-bit Max side 128, 256 (50.6 MB) or
384 (170.8 MB), and 16-bit 128 or 256 (84.1 MB). Outside that condition:

- 8-bit Max side 512 (404.8 MB) and 16-bit 384 (284.0 MB) do not fit
  256 MiB: the capacity shrinks (440 and 376 per side), a cube at the full
  Max side does not fit it, and when the two together exceed the share the
  page gives the capacity back and holds the cube in storage of its own
  (`setVolume`, outside VR only; the cube shown before in storage of its
  own is given back before the new one is allocated, so the two are never
  held together). `volume` is then that cube's texture and
  skip grid, and varies with the reduced cube's shape (it is not constant),
  but stays bounded: the page refuses a cube whose texture, mask and skip
  grid exceed the share (`cubeBudget`), and the backend one past the
  headset texture limits (`cube_reduce.check_size`). A cube of 512³ 8-bit
  is refused on a Quest 3. Without a capacity, a cube that arrives during a
  VR session waits for its end (no 3-D allocation in VR, #229).
- Bins given by hand (Spatial bin, Spectral bin) can leave an axis above
  the Max side: the capacity grows to the cube when two banks of it fit the
  share, else the cube takes storage of its own as above.

The bound for every case is the device's share; the stronger statement,
volume bytes independent of the cube, holds with automatic binning at a Max
side whose capacity fits the share (the default, 256, on every headset).
Tested in `backend/tests/vr/gpu-mem.test.mjs` (both paths) and
`backend/tests/test_vr_reduced_pyramid.py` (pyramid factors).

The record holds **no token, no path and no personal data**: the cube is
named by its dataset id, never its file; the link by its kind, never its
address; the page's log events lose their paths; and the backend scrubs
every string again with the [log's rules](../backend-api/meta-files.md#post-v1vrlog)
before writing.

**What recording costs.** Measured in a desktop browser on the Mac
(validation/vr_lifecycle.mjs `--measure`, 3 × 5 s off and 3 × 5 s on,
alternated): frame interval 16.666 ms with recording off and on, CPU per frame
0.21 ms off and on (within ±0.01 ms between runs), and 0.3 ms (at most
0.4 ms) to build a sample once a second, outside the frame's own timing. On
the Quest 3 each sample's `rec_ms` says the same for the headset.

### The guided measurement run

*Run measurement protocol* (on the page next to the switch, or the hand
menu's **Settings** → *Run protocol*, on the *Record measurements* row) takes
the loaded cube through fixed **conditions**, each through the same timed
**phases**; a record is started for the run if none is on (and stopped at
its end). Tick *also at 0.6× refined size* on the page (or add
`?measure_second`) for the two optional conditions.

| Condition | What it is |
|---|---|
| `local` | the reduced cube on the headset only, refinement off |
| `jpeg` | refinement over JPEG frames on the WebSocket |
| `webrtc` | refinement over WebRTC (H.264) video |
| `jpeg-small`, `webrtc-small` (optional) | the same two with refined frames at 0.6× |

| Phase | Lead-in (prompt in front) | Measured | Asked of you |
|---|---|---|---|
| settle | 5 s | none | the condition is set up; hold still and look at the cube |
| still | 3 s | 15 s | keep your head still, looking at the cube |
| turn | 3 s | 15 s | turn your head slowly left and right, keeping the cube in view |
| stops | 3 s | 20 s | at each long pulse turn, at each short pulse stop (2 s each, five times) |

A condition takes 64 s, the three of them 3 min 12 s (5 min 20 s with the
optional two), plus the time a refined condition needs to connect: its
settle phase starts once the refined frames come over the condition's
transport, and a condition not ready within 20 s (WebRTC blocked by a
firewall, no render sessions for a synthetic cube) is skipped with its
reason in the record. A refined condition that stops holding during its steps
(WebRTC given up for JPEG, the render session gone for good) is skipped from
there, so nothing is measured under its name over the other transport; a
moment's gap (a socket reconnecting) is recorded once per step as
`condition-degraded`.

Each step's prompt appears on the message card in front of you during its
lead-in, then moves aside (left and lower) for the measured part, and a
pulse on both controllers marks the start of each measured part. Every
sample and event carries `proto` (condition, phase, and `part`: `lead` or
`measure`), so only the measured parts are compared. **Cancel** on the card
stops the run at once (leaving VR, or loading another cube, cancels it too);
what was measured stays in the record.

Within a run nothing changes but the condition: the transfer function, the
crop, the binning and the threshold are left as they are; the **governor is
held off** for the whole run (it would lower the samples per voxel or the eye
buffer under one condition and keep them lowered for the next); each refined
condition starts from a new render session; and the prompt's text changes
only when a step starts. When it ends, refinement, its transport and refined
size, and the governor are set back as they were. The report says, for each
condition and phase, whether the look, binning, eye buffer, display rate and
samples per voxel were held equal and, for a refined condition, whether
every sample came over its transport.

### The report

```sh
python validation/vr_measure_report.py ~/.visivo/vr-measurements/vr-measure-<record>.jsonl [more records] --out DIR
```

writes `report.md` (per record: device, link, cube; per condition and phase:
seconds, frames, FPS, frame mean, p50 and p95, missed %, display rate, CPU
and GPU ms, pose→frame p50/p95 and count, stop→refined first and full p50/p95
and count, the share of samples via JPEG and via WebRTC, whether the
conditions were held equal (look, binning, eye buffer, display rate,
samples per voxel, and the transport for a refined condition); then loads, link drops and resumes, render socket
reconnections and skipped conditions), `per_phase.csv` (the same rows) and
`frame_time.png` (every frame interval over time, one colour per condition,
with the display's frame time and the missed-frame limit), and for records
with GPU figures a *GPU memory* line per record (the peak, the range at the
samples, by kind the most at any sample and the last), `gpu_by_kind.csv`
(per record and kind: bytes at the last sample and the most; a `total` row
with the record's peak), the context losses within the record and the
allocations the GPU refused (their requests are in the peak), the
`gpu_bytes_max` (the most at the phase's samples) and `gpu_peak_bytes`
columns of `per_phase.csv` (the phase's own peak: the most `window_peak`
of its samples, `gpu_peak_from` `window`; for records without
`window_peak` a lower bound, `gpu_peak_from` `lower bound`: the most at its
samples, and the record's peak when it rose within one of the phase's
sample windows, so a transient below a peak reached earlier in the record
is not seen), and `gpu_memory.png` (the page's GPU bytes over time). It pools the raw
values of a phase's measured samples with the same definitions as the page
(CPU and GPU means weighted by `cpu_n`, `gpu_n`).
Samples recorded outside a run are grouped as `session:local`,
`session:refine-jpeg` or `session:refine-webrtc`.

## Measurements

Everything here was measured in a desktop browser (or by script) on the Mac,
or on a cluster node from the Mac; the headset's own figures come from the
[checks](#what-to-check-on-the-quest-3).

### Refinement tiers against a level-0 reference (headless, local backend)

What tiers 1 and 2 add to the quality of a still view, measured through the
backend's own render session with the poses a headset sends (no browser, no
headset): `validation/vr_refinement_tiers.py` (driver and report),
`validation/vr_tiers_metrics.py` (pose, the page's feathered composite, PSNR,
SSIM, depth error), `validation/vr_refinement_cubes.py` (synthetic cubes and
their pyramids, built with the app's writer), `validation/figure_vr_refinement_tiers.py`
(figures at print width). The full table, every pose and variant, is
`validation/out/vr_refinement_tiers.md` (and `.csv`); the images and raw numbers
stay in the git-ignored `validation/out/local/`.

For each of three poses (cube centred, 0.2 m off the line of sight, close-up) with
and without a clipping box, the frames of the whole level (`VISIVO_XR_BLOCKS=0`),
of the blocks, and of the inset are compared with a **level-0 frame of the same
pose, look and crop**: the backend's whole-level frame with the GPU budget raised
until level 0 fits as one block, so only the level differs. Eyes 1024 px, 90 degree
field of view, JPEG 95 (reference 100); the *floor* row is the reference itself at
JPEG 95, the score of a perfect tier (not a strict bound: another JPEG encoding can land a little higher). PSNR is inside the inset's rectangle
(36 degrees around the view axis) and on the whole frame, SSIM likewise, depth error
in level-0 voxels. The inset is also composited over the tier-1 frame as the page
draws it. Each pose is drawn by fresh sessions (nothing cached by the session; the
OS file cache is warm).

Apple M5 Max, 18 cores, 64 GiB, the backend's defaults (2 GiB GPU budget unless noted, 8 blocks of 256-voxel
nodes, 1024 px eyes). PSNR (dB) in the inset rectangle, absolute, the mean of the three poses; the full
views and the crops have their own baselines, so a gain is the difference of two cells of one row. *Inset*
is what the page shows (the feathered inset over the tier-1 frame); the hard-edged inset alone is in the
full table. The floor is the level-0 frame itself at JPEG 95, the score of a perfect tier. Only poses whose inset
was served (all of them here) enter a row:

| Cube | View | Whole level | Blocks | Inset (composited) | Floor |
|---|---|---|---|---|---|
| multiscale 1024³ (noise and blobs of 1.5 to 128 voxels) | full | 37.0 | 37.0 | 40.5 | 44.9 |
| | crop | 43.0 | 48.5 | 48.4 | 48.7 |
| HI-like thin disc 1024² × 256, 256 MiB budget | full | 41.9 | 42.5 | 45.4 | 46.3 |
| | crop | 42.8 | 46.0 | 47.0 | 47.8 |
| discs in noise 2000² × 520 (7.8 GiB) | full | 42.9 | 42.9 | 47.9 | 53.5 |
| | crop | 44.4 | 44.7 | 52.6 | 54.8 |
| Apertif DR1 cube 661² × 1218 (noise-dominated), 512 MiB budget | full | 37.3 | 37.8 | 41.2 | 46.1 |
| | crop | 47.3 | 48.8 | 50.7 | 53.7 |
| HCG 44 700² × 158 (real emission), 64 MiB budget | full | 47.8 | 54.6 | 55.8 | 56.2 |
| | crop | 51.3 | 58.9 | 58.8 | 59.7 |

Every inset was served as tier 2 (30 of 30, and again with the region kept). What the numbers say:

- **Blocks help where the budget can hold them, and most with a crop.** With a crop they reach level 0 and come within
  0.2 dB of the floor on the multiscale cube (48.5 against 48.7), 1.8 dB on the thin disc, 4.9 dB on the
  Apertif cube, 0.8 dB on HCG 44. On the 2000² cube a crop needs more than 8 level-0 blocks, so the blocks are the whole level
  except in the close-up (+0.3 dB on average). **Without a crop they mostly do not beat the whole level**
  (HCG 44 +6.8 dB, the thin disc +0.6, Apertif +0.5, the others +0.0): when the whole level already uses the block count or the
  budget (a 1024³ cube in 256³ nodes is eight blocks at level 1) no node can be refined and the frame *is* the whole
  level (the full table shows one block at the same level). More blocks help a little: 16 on the multiscale cube gain 1.6
  dB in the full view, 32 on the 2000² cube gain 3.3 dB with a crop and 0.4 dB without; smaller nodes (128³, up to 24
  blocks) lose 2.7 dB against 256³ with a crop on the multiscale cube.
- **HCG 44 at 64 MiB: the blocks were the whole level, and now reach the emission**
  ([issue #926](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/926)). The one level-0 block the budget
  held went to an empty corner node (x 512 to 700, y 512 to 700: peak 0.0012, the threshold 0.0009, 0.4 % of the
  opacity mass) while the node with 90 % of the mass (x 256 to 512, y 256 to 512, peak 0.0093) stayed at level 1,
  so the frame was the whole level's (mean difference 0.001/255). Two causes. The priority order ignored what a node
  holds (fixed by the content weight), and the octree split a node into all its children or none: the level-1 node
  that holds the emission has four children with emission, each 10.65 M voxels with ghosts, 42.6 M voxels (163 MiB)
  against the 16.7 M (64 MiB) budget, though the child with the emission alone is 41 MiB. The weight alone leaves the
  choice unchanged on this cube at every budget measured (64, 96, 128, 160 MiB), and from 192 MiB the emission gets
  level 0 either way. With the weight and the partial split the emission child is level 0 at 64 MiB, its three
  siblings level 1 and the other level-1 nodes level 1 or 2 (7 blocks of 8). Mean PSNR in the inset's rectangle
  against the level-0 frame: full views 47.8 (whole level) to 54.6, crops 51.3 to 58.9, the floor being 56.2 and 59.7;
  frame PSNR of the crops 60.9 to 68.5 (whole frame, level-0 reference). The price is regions coarser than the whole level (level 2 for the
  faint nodes that the budget left no room for): the close-up in full view loses 0.4 dB over the whole frame
  (52.0 to 51.6) while its rectangle gains 10.4 dB (44.8 to 55.2).
- **The content weight and the partial split on the other cubes.** Against the choice before #926 (same poses, same cubes) the
  mean PSNR in the inset's rectangle, blocks column: the thin disc 41.9 to 42.5 (full) and 45.3 to 46.0 (crop, 256 MiB;
  weight alone 45.7); with 16 blocks 41.9 to 43.7 and 45.3 to 46.0; the Apertif cube's crops 48.6 to 48.8 (16 blocks:
  49.1 to 49.8); the 2000² cube with 32 blocks 42.9 to 43.3; the multiscale cube with 16 blocks 37.4 to 38.6 (full)
  and with 128³ nodes 45.6 to 45.8 (crop); the rest (the multiscale and 2000² cubes at the defaults, Apertif full, the
  1680 px runs) is unchanged. Per pose it is not always better (measured on an otherwise quiet machine):
  the thin disc's close-up with a crop loses 1.3 dB in the rectangle and 1.4 over the whole frame (45.2 to 43.9; the
  other two poses gain 0.7 and 1.7), and the multiscale cube's close-up with 16 blocks loses 2.0 dB over the whole frame
  (37.6 to 35.6) while its rectangle holds (39.8 to 39.6): the weight sends the budget to the bright regions, which are not
  always where the view centre is. The cost is blocks: the mean count over the six views goes from 3.5 to 6.2 on HCG 44, 2.3 to 5.5 on the
  thin disc and 6.2 to 6.7 on the Apertif cube, and the data read from 91 to 104 MB, 246 to 383 MB and 528 to 552 MB
  (the multiscale and 2000² cubes: no change). The median time from the pose to the settled block frame, on a machine at load 1 to 12:
  HCG 44 387 ms (368 ms before), thin disc 546 ms (379), Apertif 928 ms (642), multiscale 715 ms (825), 2000² 890 ms (904).
- **The inset is the larger and steadier gain**: +3.4 to +8.2 dB over the whole level, 0.3 to 5.6 dB under the floor,
  and it needs no GPU. It is **no better than the whole level when level 0 does not fit
  `VISIVO_VR_RAYTRACE_BYTES`** (4 GiB): the centred full views of the 2000² cube (7.8 GiB) and of the multiscale cube
  (whose region, the whole cube with its ghosts, is 4.3 GB) are drawn from level 1 (`inset.level` 1: 39.9 dB
  against 39.9 for the whole level, 35.2 against 35.1). The feathered edge lets some of the coarse frame back in:
  the composite is between 2.4 dB under and 2.1 dB over the inset alone (per pose).
- **Depth.** For each pose, the median and the 95th percentile of |depth error| against the level-0 depth, in
  level-0 voxels, where both frames have a first hit, and the share of the reference's samples the frame lacks;
  the cells are the median over the six poses of each pose's median and of its 95th percentile, and the range of
  the missing share.
  "No depth" where fewer than 200 samples were compared or over half are missing.

  | Cube | Whole level | Blocks | Inset alone |
  |---|---|---|---|
  | multiscale | 0.65 / 16.7, 8 to 24 % missing | 0.48 / 13.9, 1 to 24 % | 0.25 / 1.8, 1 to 9 % |
  | thin disc | 0.35 / 1.1, 2 to 8 % | 0.19 / 1.0, 1 to 7 % | 0.17 / 0.5, 0 to 1 % |
  | 2000² | 0.65 / 3.7, 11 to 30 % | 0.66 / 3.7, 11 to 30 % | 0.23 / 0.7, 1 to 12 % |
  | HCG 44 | 0.32 / 1.0, 18 to 40 % | 0.06 / 0.18, 0 to 13 % | 0.18 / 0.5, 1 to 2 % |
  | Apertif | no depth, 100 % missing | 0.21 / 0.6 in 1 of 6 poses, 32 to 100 % missing | 0.22 / 38, 27 to 32 % |

  (The table is `depth_summary` of `validation/vr_refinement_tiers.py`, in the report's "Depth error" section.)

  The Apertif cube is nearly all noise, and its whole level has almost no first hit (one pixel in six frames): the
  pyramid's level 1 lowers the noise's standard deviation (0.0018 to 0.0011 in a middle slab) and only 2.5 × 10⁻⁶ of its
  voxels exceed the 3.4 σ threshold the look starts at (1.7 × 10⁻⁴ at level 0), so there is next to nothing to hit. The frames carry valid depth (`depth_unavailable` is null, no readback failure); there is just
  nothing to hit. The blocks hit only in the level-0 nodes they drew (HCG 44: the node with the emission is level 0 since #926, and its depth error falls from 0.32 to 0.06 voxel). The inset's 95th percentile of 38 voxels is
  where one renderer hits a noise speckle and the other does not.
- **Time from the still pose** (OS cache warm, fresh sessions, 1024 px eyes, five cubes, six views each, with
  the content weight and the partial split (#926), on an otherwise idle machine: load average 1.5 to 2.4): whole
  level 0.31 to 1.16 s (median 0.43 s, the read of the level included); blocks 0.35 to 1.01 s (median 0.59 s; two
  frames in 1 of 30 views, where the first shows the whole level while the blocks load), and 0.05 to 0.28 s when the
  session has the blocks cached; inset 0.02 to 2.2 s the first time (median 0.18 s, the region read) and 0.02 to
  0.31 s for the same region again. The page waits 600 ms of stillness before it asks, so the backend has answered with
  the inset 0.62 to 3.1 s (median 0.92 s) after the view stopped (transport, decoding and the page's fade-in not
  included); the slowest is the 2000 × 2000 × 520 cube's off-centre full view, which
  reads a 3.7 GB region. (Before #926 the blocks' median was 0.63 s: more blocks to draw, see above.)
- **Bytes**: a tier-1 JPEG with depth is 51 to 1480 KB (the structure of the cube sets it), an inset 13 to 409 KB;
  the first frames of a pose read 38 to 1528 MB of blocks from a fresh session.

At 1680 px per eye (Quest 3) on the multiscale cube the crops' blocks come within 0.4 dB of the floor and the
composited inset within 0.8 dB (full views: 2.7 to 10.7 dB under); the tier-1 frame is 0.2 to 3.7 MB, settles
in 0.64 to 1.22 s (whole level 0.61 to 0.72 s), the inset takes 0.11 to 1.16 s (answered 0.97 to 1.8 s after the
view stopped, same caveat).

Not measured here: a cold disk (every run reads the OS file cache; `purge` needs root), a node with an NVIDIA GPU,
an x86 CPU node (the software-OpenGL runs below are on the Mac's own cores, in an arm64 container), the headset's
own decode and reprojection (the Quest checks of #185), and cubes of 2048 samples or more on a side (the level-0
reference is one GPU texture of at most 2048 samples per side, so a 2400-pixel cube has no GPU reference).

### A node without a GPU (software OpenGL)

Issue [#940](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/940): the render session needs an OpenGL
context even though the inset marches on the CPU, and a node without a GPU (many HPC partitions, SRC nodes) has none
unless Mesa provides one. The PyPI VTK wheel carries `vtkEGLRenderWindow`; with Mesa's EGL as the vendor
(`EGL_KHR_surfaceless_context`, no display, no `/dev/dri`) it draws on the CPU through llvmpipe, so the same render
process serves tier-1 stereo frames and the inset. The image is the CPU image plus Mesa:

```
docker build -f docker/Dockerfile --target software-gl -t visivo-backend:software-gl .
```

`server_side_rendering_available()` is true in it, and the session logs `egl window, OpenGL renderer llvmpipe`.
Measured with `validation/vr_refinement_tiers.py run` (the same poses, look and 1024 px eyes as above) inside that
image on the Mac itself: Docker Desktop, linux/arm64, 18 vCPUs and 16 GiB of an M5 Max, Mesa 22.3.6 with LLVM 15,
VTK 9.7.2, the cubes and their pyramids on the container's own disk. **What works.** Tier-1 frames come as
whole level and as view-dependent blocks (levels 0 and 1 as on the Mac), the inset is served at tier 2 in all 24
poses, at level 0 whenever the region fits the 4 GiB CPU budget (else the finest level that does), with depth, and
nothing crashes. The images agree with the GPU's: on the HI-like thin disc the PSNR against
the level-0 frame is the Mac's to 0.1 dB in every column (whole level 41.9, blocks 42.5, composited inset 45.4,
floor 46.3 dB, full views; 42.8, 46.0, 47.0, 47.8 with a crop). The backend suite (`tests/test_render_*.py`,
`test_volume_raytrace.py`, `test_volume_render.py`) passes in the image with `VISIVO_TEST_EGL_RENDER=1`: 413 tests,
2 skipped (macOS only).

Times (the six poses, minimum to maximum, median in brackets; the Mac's numbers for the same cube, from
`validation/out/vr_refinement_tiers.md`, in italics):

| Cube | Tier 1, whole level | Tier 1, blocks, settled | Inset, first | Inset, same region again |
|---|---|---|---|---|
| thin disc 1024² × 256 | 0.51 to 0.99 s (0.58) *0.33 to 0.35 s (0.34)* | 0.76 to 1.40 s (0.98) *0.47 to 0.57 s (0.52)* | 0.03 to 1.2 s (0.20) *0.03 to 0.34 s (0.12)* | 0.02 to 0.13 s (0.06) *0.02 to 0.10 s (0.05)* |
| multiscale 1024³ | 1.2 to 2.6 s (1.6) *0.57 to 0.65 s (0.59)* | 1.2 to 4.4 s (2.4) *0.58 to 0.84 s (0.72)* | 0.07 to 1.7 s (0.37) *0.06 to 0.91 s (0.25)* | 0.05 to 0.33 s (0.12) *0.04 to 0.25 s (0.10)* |
| discs in noise 2000² × 520 (7.8 GiB) | 1.4 to 2.5 s (1.8) | 1.4 to 3.9 s (1.9) | 0.10 to 2.7 s (0.67) | 0.04 to 0.25 s (0.13) |

The median time from the pose to the settled block frame plus the inset (the 600 ms stillness included) is 1.2 s on
the thin disc, 3.2 s on the multiscale cube and 3.1 s on the 2000² cube (0.9 to 4.4 s over the 18 poses). The inset
costs about what it does on the Mac, because it marches on the same cores (the region read and the march are the
same code; a 3.4 GiB region in 2.7 s); **tier 1 is 1.7 to 3.3 times slower** than a Mac GPU, and
at the Quest 3's 1680 px per eye the thin disc's blocks settle in 0.8 to 2.7 s (median 1.3 s), the inset in 0.06 to
0.46 s (median 0.20 s). A tier-1 frame at the rate a GPU gives (a new one every few hundred milliseconds while the head moves) is not
possible on this software renderer, where the headset's own tier-0 copy carries the motion; the still views the tiers
exist for (a frame when the head stops, then the inset) are served in a few seconds. A CPU node's own cores
decide the rest. At 1024 px, tier-1 frames are 58 to 1470 KB with depth and the insets 15 to 410 KB (up to 2.2 MB
and 1.1 MB at 1680 px).

**What broke, and the fix.** llvmpipe (Mesa 22.3) cannot allocate a 3-D float texture of about 1.8 GiB or more
(1026² × 440 floats, 1.7 GiB, draws; 1026² × 480, 1.9 GiB, does not): VTK logs `Capabilities check via proxy
texture 3D allocation failed`, the volume mapper gives no image, and the frame is black, without a depth
(`depth_unavailable`), with no error. The backend's default 2 GiB GPU budget could choose such a level: level 0 of an
800³ cube (1.9 GiB with ghosts) drew black. The render session now lowers its budget to 1.5 GiB when its context's
renderer is llvmpipe, softpipe or swrast (`_ooc.limit_budget_for_renderer`, one warning in the log per session), so
that the level that fits is chosen (the 800³ cube then draws level 1, 22 % of its pixels lit); the image sets
`VISIVO_RENDER_OUT_OF_CORE_BYTES` to 1.5 GiB, so that a cube between that and 6 GiB, which would otherwise be loaded
whole as one texture, goes through its pyramid (on another host with llvmpipe, set that variable to 1610612736 yourself: the
cap lives in the render process, after the choice of in-core or out-of-core is made). A GPU keeps its budget. A consequence for the validation: the level-0
reference of `vr_refinement_tiers.py` is one texture, so cubes whose level 0 is above 1.5 GiB (the 1024³ and 2000²
cubes here) are run with `--no-reference`: the times and the inset's own numbers, no image comparison (the thin disc's
1.1 GiB level 0 fits and has its reference).

### Refined frames on the Mac (desktop browser, local backend)

HCG 44 (700 × 700 × 158), headless Chrome on an M5 Max (ANGLE Metal), a
1600 × 913 window, the backend on the same Mac
(`validation/vr_refinement.mjs`, metrics by `validation/vr_refinement.py`,
images and numbers in `validation/out/vr_refinement/` and
`validation/out/vr_refinement.md`).

**Image quality** at one still view, against the backend's own reference of
the full cube (full window size, JPEG 100, rays sampled every quarter voxel),
on the pixels of the emission:

| Page draws | Shown | PSNR | SSIM |
|---|---|---|---|
| 3 × 3 × 1 (auto, 234 × 234 × 158) | page alone | 33.0 dB | 0.965 |
| | refined, 1×, JPEG 95 (default) | **46.0 dB** | **0.988** |
| | refined, 0.6×, JPEG 85 | 37.8 dB | 0.957 |
| 2 × 2 × 1 (350 × 350 × 158) | page alone | 36.7 dB | 0.982 |
| | refined, 1×, JPEG 95 (default) | **45.0 dB** | **0.986** |
| | refined, 0.6×, JPEG 85 | 36.6 dB | 0.950 |

At 0.6× the refined image has a better PSNR than the page's but a worse SSIM:
stretched over the window, it loses fine structure.

**Reprojection**: a refined frame for one pose drawn at another, against the
backend's frame for the second pose (PSNR on the emission, 3 × 3 × 1). An
*orbit* turns the eye about the cube's centre at 1 m (1.7 cm of translation
per degree); a *turn* turns the head in place.

| Motion | Frame as it was | Moved as a plane | Moved with depth | Page alone |
|---|---|---|---|---|
| orbit 0.5° | 37.6 dB | 36.6 dB | **42.6 dB** | 31.5 dB |
| orbit 1° | 32.4 | 31.4 | **38.8** | 31.4 |
| orbit 2° (3.5 cm) | 27.8 | 26.7 | **34.8** | 31.7 |
| orbit 4° (7 cm) | 24.3 | 23.3 | 30.4 | **32.0** |
| head turn 2° | 19.4 | **46.0** | 45.9 | 33.7 |
| head turn 5° | 19.9 | **46.1** | 46.0 | 34.0 |

A head turn needs no depth; a translation does: with depth the reprojected
frame stays better than the page's own picture up to about 3.5 cm of eye
motion relative to the cube, and is worse at 7 cm, hence the 4 cm limit.
(With 2 × 2 × 1 the page's own picture is better than the reprojected frame
from 2° of orbit on: 35.5 against 37.7 dB at 2°, 35.7 against 33.2 at 4°.)

**Times** (15 turns of the view at 90 °/s for 0.6 s, then still):

- camera stopped to the refined frame first shown: **268 ms** median
  (270 ms 95th percentile), fully faded in **383 ms**; of this, the page takes
  about 185 ms to decide the view has stopped (smoothing and hold), and the
  frame about 80 ms (the *stop->refined* on the numbers counts from the
  decision: 83 ms and 200 ms). A second run, with the Mac busier (server
  108 ms render instead of 37 ms), gave 408 ms and 516 ms;
- pose sent to frame decoded: 72 ms median, 83 ms 95th percentile (two eyes
  of 1600 × 913: render 37 ms, depth 5 ms, JPEG 18 ms on the backend; 65 KB a
  frame); JPEG and depth decode in the browser 4.4 ms (off the frame loop),
  texture upload 1.3 ms in the frame;
- the page's own frame: GPU 1.31 ms without, 1.47 ms with the refined frame
  composited (+0.16 ms for a 400 × 229 mesh per eye), CPU 0.10 ms either way:
  compositing does not slow the headset's own rendering measurably here.

On the Quest 3 the eye buffer at resolution 1× is 1680 × 1760, about twice
the pixels of this window for both eyes: expect the backend to take about
twice as long per frame (pose to frame around 130 ms over USB), and the
upload and the mesh (420 × 440 per eye) to cost more on the headset's GPU;
the numbers on the wrist show both.

### Refined frames as video (WebRTC)

HCG 44, auto binning, headless Chrome on the M5 Max against a local backend,
`validation/vr_refine_webrtc.mjs`; the view turning slowly at 2.5 °/s, so a
new pose is asked continuously. *15 Mbit/s (WebSocket only)* throttles the
page's network through the DevTools protocol
(`Network.emulateNetworkConditions`). That slows the WebSocket (poses, the
JPEG frames, the video frames' headers and depth images) but **not** the WebRTC
video, which goes over UDP: it is not a Wi-Fi link, and it favours the video.
On real Wi-Fi both share the link; the 3–4 Mbit/s of the video would fit a
15 Mbit/s link, but its latency there is not measured yet (see the
[check](#refinement-with-the-headset)). The 1600 × 913 rows were measured on
2026-11-12; the Quest-size rows on 2026-11-11 with the same page code for
reading and drawing the video (a run on 2026-11-12 was not usable: the Mac
was busy with other GPU work, and the backend's render took 58–177 ms instead
of 37).

| Eye size | Link | Path | pose->frame p50 / p95 | refined fps | Mbit/s | kB per frame | stop->refined p50 | PSNR on emission |
|---|---|---|---|---|---|---|---|---|
| 1600 × 913 | local | JPEG 95 | 48 / 51 ms | 19.8 | 10.8 | 67 | 251 ms | 41.9 dB |
| | | WebRTC | 43 / 53 ms | 19.6 | 2.9 | 18 | 250 ms | 39.2 dB |
| | 15 Mbit/s (WebSocket only) | JPEG 95 | 90 / 95 ms | 19.6 | 10.7 | 67 | 317 ms | 41.9 dB |
| | | WebRTC | 51 / 62 ms | 19.8 | 2.9 | 18 | 267 ms | 39.0 dB |
| | | auto (chose WebRTC) | 62 / 77 ms | 19.6 | 2.9 | 18 | 285 ms | 39.1 dB |
| 1700 × 1813 (a Quest 3 eye) | local | JPEG 95 | 149 / 157 ms | 13.3 | 14.9 | 136 | 304 ms | 44.7 dB |
| | | WebRTC | 153 / 167 ms | 13.0 | 4.0 | 37 | 300 ms | 41.7 dB |
| | 15 Mbit/s (WebSocket only) | JPEG 95 | 176 / 182 ms | 11.2 | 12.5 | 136 | 405 ms | 44.7 dB |
| | | WebRTC | 142 / 153 ms | 13.1 | 4.0 | 37 | 316 ms | 41.6 dB |
| | | auto (chose WebRTC) | 149 / 162 ms | 13.6 | 4.1 | 37 | 367 ms | 41.7 dB |

The page's own picture is 26 dB on the same pixels: either refined frame is far
closer to the full cube. The video takes a quarter of the bandwidth of the
JPEG frames (most of what is left is the depth image, on the WebSocket) and
costs about 3 dB of PSNR on the emission (4:2:0 chroma on small coloured
structures; x264 at constant quality 14). On an unthrottled link
pose->frame is the same within a few milliseconds either way: the page reads
the stripe in 1.2–1.7 ms by copying two rows of the decoded frame's visible
rectangle (`VideoFrame.copyTo`; Chrome on the Mac decodes to NV12) and draws
the frame itself, no copy. Where a decoder's frames cannot be copied (a
headset's hardware decoder may give frames without a format, or refuse the
copy) the page reads the stripe through an image instead: 5.6 ms at Quest
size, pose->frame 156 against 153 ms (`--stripe-fallback` in the harness).
With the WebSocket throttled the video arrives sooner than the JPEG, but see
above for what that throttle does and does not slow. In every run each video frame was shown
with the header of its own pose: every stripe read (none unreadable, none
dropped), and, checked independently of the stripe, the shown frame is
38–42 dB from a JPEG the backend rendered for the same pose and 17–20 dB from
one of the pose before (3° away). The backend's render and the wait for the
frame before it remain the largest part of pose->frame.

### Cluster backend: PLEIADI and a path prefix

**Measured on PLEIADI (2026-11-11, by hand).** Backend in a SLURM job on a
V100 node, image `backend-egl.sif` (EGL, VTK 9.3.1) with a `--backend-src`
overlay of the then current `backend/app`; HCG 44; poses at 72 Hz from the Mac
through the SSH tunnel with `benchmark/remote_render/stereo_pose_latency.py`
(two frames in flight, before the window followed the round trip). Colour
**and** depth read back through the volume mapper on that EGL path: the
colour-only fallback is a safety net there, not the normal case.

| Eye size | Stereo frames/s | Pose→frame, client p50 / p90 | Server p50 | Render | Depth | JPEG | Frame size |
|---|---|---|---|---|---|---|---|
| 1024² | 9.1 | 175 / 196 ms | 115 ms | 80 ms | 7.9 ms | 19 ms | 37 kB |
| 512² | 16.4 | 122 / 154 ms | 41 ms | 28 ms | 2.2 ms | 4.5 ms | 11 kB |

About 80 ms of each latency is the tunnel's round trip; with two frames in
flight the rate was capped at about window / round trip. A Quest 3 eye at the
default *Refined size* (1×) is about 2064 × 2208 px, four times the pixels of
1024²: expect a render near 300 ms there, so a stop→refined of roughly half a
second over the tunnel, until measured.

**Measured on the Mac (headless Chrome, HCG 44, the backend behind a
prefix-stripping proxy on localhost, 2026-11-11).** Paired with the desktop's
link code under the prefix `/portal/visivo`; cube drawn and *refined* 7.6 to
11 s after the page opened (cold page and a 0.6 to 0.8 s reduction).
Measured from the motion detector's stop:

| Link | Depth | Pose→frame p50 / p95 | Stop→refined p50 | Window |
|---|---|---|---|---|
| loopback | yes | 77 / 616 ms (n 7) | 83 ms | 2 |
| loopback | off (`VISIVO_XR_DEPTH=0`) | 53 / 68 ms | 50 ms | 2 |
| +80 ms on the uplink | yes | 141 / 160 ms | 150 ms | 3 (far) |

### Selections and analysis

**Identity with the desktop.** `validation/vr_selection_identity.py` runs the
page's own picking code (under node) on the reduced cube of HCG 44 and the
requests it builds, and compares them with the desktop's two paths for
NGC 3187 (the level field the Reach slider thresholds, and its recipe's grow).
Result (`validation/out/vr_selection_identity.md`): for rays along the
spectral axis and from the page's default view, with either seed rule, the VR
selection is the desktop's (Dice 1.000 against both, 13 216 voxels, the same
as from the paper's seed at the source's peak); the spectrum is the desktop's
and the cube's own line of sight; against the references the selection scores
Dice 0.610 with the published mask of Serra et al. (2013) and 0.844 with our
SoFiA-2 run, the paper's values for this source; flux 6.061 Jy km/s.

**The same numbers as the desktop.** `validation/vr_analysis_identity.py`
places the seeds and the path's points with the page's own pick (node runs
its modules) on HCG 44 and compares every call with the desktop's
(`validation/out/vr_analysis_identity.md`; the requests against the keys the
desktop's C++ sends, read from its source, the PV rows against a port of its
row ordering and the page's own drawn pixels against those rows): seed on NGC 3187, 13 216 voxels,
6.061 Jy km/s; add NGC 3190, 23 891 voxels, 9.191 Jy km/s; carve inside
NGC 3187, 10 675 voxels, 3.131 Jy km/s; each the desktop's displayed and
replayed selection (Dice 1.000) and the desktop's request. Isolate and Remove
make the desktop's cubes, voxel for voxel. M0, M1, M2 are the desktop's maps
bit for bit; the sum of M0 over the map divided by the beam (30.66 pixels) is
the selection's flux (6.0607 = 6.0607 Jy km/s), and the M0-weighted M1 is its
spectrum's flux-weighted velocity (1572.44 km/s both). The PV diagram along a
three-point path across NGC 3187 is the desktop's, its emission at
1515 km/s, and the same path on a copy of the cube with the spectral axis
reversed (CDELT3 < 0) gives the same picture row for row.

**Timings of the selections** (backend on an Apple M5 Max, page in Chrome on
the same Mac, HCG 44 binned 3 × 3 × 1): pick and seed 40 ms (the ray pick
itself takes under 0.1 ms, so the cross follows the ray every other frame),
spectrum 45-85 ms, lasso 570-710 ms plus 40-80 ms of statistics, box over 158
channels 22 ms. The green overlay costs GPU time: 0.64 ms without it, 0.84 ms
with it, for one 1600 × 1000 view on that Mac; the headset's own numbers are
on its [numbers on the wrist](../methods/vr.md#the-numbers-on-the-wrist).

**Timings of the analysis** (Apple M5 Max, Chrome, HCG 44, the mouse on the
page): a grow with seeds 0.6-0.7 s as before, Isolate 0.18 s, Remove 0.12 s, a
moment 0.13-0.38 s (isolate reused), a PV of 50 samples × 158 channels 0.06 s.
The drawing cost of the menu and the result windows is under
[Menu and panel drawing cost](#menu-and-panel-drawing-cost).

### Shared selections

Backend on an Apple M5 Max, the page in headless Chrome on the same Mac,
HCG 44, `validation/vr_share_e2e.mjs`: NGC 3187's lasso made in the
page (13 216 voxels, 6.061 Jy km/s) reaches a client waiting on the hub
48-98 ms after the page's lasso ended (three runs; the publish with the
backend's statistics is 45-94 ms of it), with the same voxels, the same flux, the same mask
(Dice 1.000 with a regrow of the recorded request) and the page's request as
its record; a desktop lasso of 10 684 voxels is drawn by the page 53 ms after
the desktop starts sending it, and the page adds no recipe; a 56 × 43 × 158
box made in the page reaches the desktop with the same 380 464 voxels and
flux. The desktop's own client (`SharedSelectionLink`) receives a selection
another client of the session publishes in about 100 ms.

### Points, catalogues, flows

Chrome headless with ANGLE Metal on an M5 Max, one view of 1680 × 1673 pixels
(about one Quest 3 eye at 1×), GPU time from the timer query; synthetic data
in the scratch area (a VBT of 10 000 000 rows with five columns, a 96³
velocity field, a GLON-CAR cube), HCG 44 with its SoFiA-2 catalogue.

**Point table, 10⁷ rows**, all sampled rows drawn (*hold the frame rate*
off), GPU ms for one view (two runs; the second's numbers, the first's within
0.8 ms):

| Rows drawn | points | splats | sample | request (local) |
|---|---|---|---|---|
| 0.5 M | 3.3 | 4.0 | 4 MB | 50 ms |
| 1 M | 4.0 | 4.2 | 8 MB | 97 ms |
| 2 M | 4.2 | 4.4 | 16 MB | 160 ms |
| 5 M | 6.2 | 8.1 | 40 MB | 480 ms |
| 10 M | 13.6 | 18.5 | 80 MB | 1030 ms |

With *hold the frame rate* on and all 10 M rows sampled, the page settled at
3.4 to 6.0 M rows drawn, 9.2 to 10.1 ms of GPU per frame (0.6 of a 60 Hz
frame) and 60.0 FPS with no missed frame. The cost is per point (2 px squares
cost little more than 1 px ones: 4.4 against 3.7 ms for 2 M rows), not per
pixel. Refinement: the first refined frame of all 10 M rows came 1.6 s after
loading (the render session is made then), fully blended at 1.75 s; the
backend drew both eyes in 141 ms, pose to frame 203 ms.

**Catalogue over a cube.** HCG 44 (`VELO-HEL` read as optical velocity) and
its SoFiA-2 catalogue (VOTable, `ra`, `dec`, `v_app` in m/s): all 18 sources
placed, within 0.0022 px in x and y and 10⁻¹³ channel in z of the pixel
SoFiA itself reports, and drawn on the galaxies' emission. A synthetic
GLON-CAR cube with 12 Gaussian sources whose catalogue gives `glon`, `glat`
and `vlsr` (km/s): every source within 3 × 10⁻⁶ px of its true voxel. The
placement took 23 ms; the overlay costs 0.2 to 0.4 ms of GPU.

**Velocity field**, 96³ with a box of 200 Mpc: 400 streamlines of 407 758
points and 50 000 arrows, 7.7 MB, traced and sent in 0.24 to 0.29 s, 2.0 to
3.1 ms of GPU for one view of 1600 × 913. The streamlines are point for point
those of the desktop's pipeline on the same grid (a test runs the desktop's
filters, written from its C++, with the same seeds on the grid placed by the
spacing and origin the grid route reports: identical within 10⁻⁴ Mpc), on the
full grid and on a block-averaged one. Opened from a pairing link: 0.42 s to
the lines drawn.

### Recovery from failures

Checked so far in a desktop Chrome (headless, ANGLE Metal on an M5 Max,
and SwiftShader) against a local backend, with each failure driven by
`validation/vr_lifecycle.mjs`: the backend killed (the notice within 0–5 s,
retries every 1–5 s, the cube opened again about 10 s after the backend is
back), the token changed under the page, the cube's dataset deleted, the
render session deleted (the page's own rendering at once, refined again
about 8 s later), the WebGL context lost and restored with
`WEBGL_lose_context` (the cube drawn again 0.6 s later), a stale page build
and API, the guide's buttons pressed through a ray. Not yet on a Quest 3: see
[Recovery and diagnostics, with the headset](#recovery-and-diagnostics-with-the-headset).

### Repeated selections and GPU memory (#226)

On the Quest 3 the WebGL context was lost after about ten Kinematic Lasso
picks and spectra in about five seconds and a mask statistics request, and
was not given back. The same pattern on the Mac (headless Chrome, ANGLE Metal,
M5 Max; `validation/vr_lifecycle.mjs --alloc`, a 350 × 350 × 158 synthetic
cube binned 2 × 2 × 1; four bursts of 20 alternating lasso picks and spectra in
5 s, each ending with a lasso and its statistics; WebGL counted by a wrapper
installed before the page's scripts):

| | before #226 | after |
|---|---|---|
| live textures after each burst | 14, 14, 14, 14 | 14, 14, 14, 14 |
| texture bytes held | 15.2 MB, constant | 15.6 MB, constant |
| texture storage re-specified (`texImage2D/3D`) during bursts 2–4 | 244 times, 661 MB | 0 |
| GPU process footprint (macOS `footprint`, noisy) | 316–532 MB | 335–386 MB |

No texture or buffer was made per action and not freed: the selection mask,
the result window, the readout and label cards, the menu and the product
planes each have one texture. What did grow with the pace of actions was the
churn: every redraw of a panel (the menu up to 30 times a second, the readout
15, the result window at each state of a pick) and every new selection mask
gave its texture new storage, about 45 MB a second here, which a driver may
hold until the frames in flight are done. Now a panel's storage is allocated
once per canvas size and each redraw writes into it; the mask texture is
allocated once with the cube, over its whole grid (issue #229: no 3-D
texture is allocated in VR), and each selection is written into it; the label atlas reuses one canvas and one storage; the
controllers' lines reuse their buffer; and a newer pick, a change of tool or
Clear cancels the requests of the one before (the lasso's mask, its
statistics, the seed's sub-volume), so fast picks do not pile up downloads.
The check that later bursts re-specify (almost) no storage, and add no live
WebGL object, runs with `--regressions`. Whether this was the Quest's cause
can only be told on the headset ([the check](#the-first-quest-3-session-226)).
When the browser does not give the context back within 10 s, the card says
*The graphics did not come back* with *Reload page*, which now reopens the
cube on show by its path.

### Menu and panel drawing cost

These were measured on the earlier panel in the headset, whose drawing code
the hand menu reuses. The panel was redrawn only when what it showed changed,
at most 30 times a second. On the Mac (M5 Max, headless Chrome) a redraw of
its 1024 × 832 canvas takes 0.10 ms (0.20 ms 95th percentile) and its upload
as a texture under 0.1 ms on the CPU; redraw, upload and drawing it, waited
for on the GPU, 0.8 ms (1.2 ms). A frame with the panel shown costs 0.03 ms
more CPU and no measurable GPU time than without it. Redrawing the analysis
panel takes 0.4 ms and a product plane (a moment map or PV diagram) 0.15 ms of
CPU, only when they change; with the panels and both planes shown the page
holds 60 fps (Apple M5 Max, Chrome, HCG 44).

**The hand menu (issue #201)**, measured on the Mac (M5 Max, headless Chrome,
Metal; `validation/vr_lifecycle.mjs --menu`, 40 forced redraws per page, the
timer's resolution is 0.1 ms): a redraw of the 1024 × 928 menu canvas takes
0.1 ms median (0.2-0.3 ms 95th percentile) on every page (Mode, Look,
Analysis, Settings, Help), its upload under 0.1 ms, and redraw, upload and
drawing it, waited for on the GPU, 0.5-0.8 ms median (0.8-1.6 ms 95th
percentile). Like the panel, the menu is redrawn only when what it shows
changes, at most 30 times a second, and only while it is open. The cursor
readout's text costs 4 µs a call (2000 calls); its card is redrawn at most 15
times a second, when its text changes. The Quest 3's own figures are on its
[numbers on the wrist](../methods/vr.md#the-numbers-on-the-wrist) (*menu redraw … ms
+ upload … ms* and *readout redraw … ms*).

### Large cube, out of core

A synthetic 2400 × 2400 × 520 cube (11.2 GiB, noise with six rotating discs,
`validation/vr_large_cube_make.py`), headless Chrome on an M5 Max, a
1600 × 1000 window, the backend on the same Mac, the threshold of the full
cube (`validation/vr_large_cube.mjs`; HCG 44 in core in the same run for
comparison; `validation/vr_large_cube_selection.py` for the selections):

| | Large cube, out of core | HCG 44, in core |
|---|---|---|
| Brick pyramid built (first open only) | 9–18 s (15.9 GB file) | none |
| Open → first reduced frame, with the build (three runs) | 10.8–18.9 s | |
| Open → first reduced frame, pyramid ready | 1.46–1.77 s | 1.16–1.24 s |
| of which the reduction | 1.17–1.46 s (level 2, 5.2 MB; 135 MB of level 0 read to recompute 434 400 border voxels) | 0.65–0.78 s (whole cube, 8.7 MB) |
| The same reduction from the whole cube | 10.9 s | |
| Open → first refined frame (new render session) | 5.8–6.7 s | 4.8–5.6 s |
| pose→frame, median / 95th percentile | 135–149 / 178–199 ms | 88–93 / 149–151 ms |
| backend render of both eyes | 47 ms | 23 ms |
| stop→refined, first frame / fully faded in (median) | 83 / 200 ms | 83 / 200 ms |
| Lasso on a disc (375 353 voxels) | 10–15 s, +2.5 GB | 0.6 s |
| Statistics of that mask / of a 400³ box | 0.17 s / 2.9 s | |

pose→frame here is measured in a desktop browser while the view turns
slowly (poses stream), so it includes waiting for the frame before; the
backend draws level 1 (374 M voxels) about twice as long as HCG 44. With the
threshold *for this binning* (12 × 12 × 4) instead, the refined frames were
full of the full cube's noise: 405 KB JPEGs, 64 ms to encode, pose→frame
236 ms. The memory figures are the backend's resident size, which counts the
pages of the memory-mapped cube. The lasso is slow on a large cube because
its window (513³ voxels) is larger than all of HCG 44: it is bounded, but not
yet fast.

### The headset's view on the desktop (#281)

Measured on 2026-11-14 on a Quest 3 over USB (`adb reverse`), in the
immersive development app (`it.inaf.oact.visivo.vr.dev`, a real WebXR
session at 72 Hz, eye buffer at scale 1, quad layers on). The cube was
HCG 44, reduced 3×3×1 to 234×234×158. The headset lay on a table, so the
view was still. "Frame CPU" is the page's JavaScript time per XR frame,
averaged over 12–15 s (FrameStats, 180-frame window).

| | not watched | watched, 15 fps, 512 px | not watched again |
|---|---|---|---|
| Frame CPU, mean / p95 | 1.36 / 2.20 ms | 1.26 / 2.17 ms | 1.22 / 2.12 ms |
| Missed frames | 0.07 % | 0 % | 0 % |

- **Capture, in the frame that captures:** blit, panels, `readPixels`
  into a PBO and a fence: 0.19 ms mean, 0.3 ms max. The frame rate never
  changed (72.0 fps).
- **Read back, after that frame:** 1.8 ms mean, 2.6 ms max, for
  512×536 px (1.1 MB). This is a task of its own between two XR frames, and
  the next frame does not wait for it. Read inside the frame instead, the
  same copy cost 2.5 ms of the frame (frame CPU 1.42 → 1.74 ms mean, p95
  2.36 → 3.82 ms). Read in 64 KB pieces it still cost about 2.1 ms a
  piece, because each copy first waits for the GPU process to work through
  the frame's own commands. Read at the start of the next frame (before it
  draws), the frame CPU rose by 0.3 ms. Hence the default: right after the
  frame (`?debug&specread=idle|start|frame` picks another, for
  measurements).
- **Encode in a worker:** 9–12 ms per JPEG of 5.6 KB, off the page's
  thread.
- **Post:** 4.3 ms mean.
- **Delivered:** 14.3–14.4 frames a second, against 15 asked, to the
  backend and to a reader that polls as the desktop does. None was dropped
  by the rate cap.
- **At 30 fps and 960 px asked:** 960×1006 px, 14 KB per frame,
  17.8 frames a second delivered (read 5.5 ms, encode 20 ms, post 8 ms, one
  capture at a time). Frame CPU 1.29 → 1.25 ms, 0.07 % missed.
- The menu (a quad layer) shows in the frames, drawn into the copy. No
  3-D texture was allocated in VR. The snapshot PNG was written.
- Headless Chrome on the Mac (M5 Max, ANGLE Metal, WebXR stand-in):
  issue 0.23 ms mean, read 0.30 ms, encode 1.6 ms, 15.0 fps; frame CPU
  0.75 → 0.76 ms.
- Not measured: GPU time (the Quest Browser has no timer query), and
  pose-to-photon latency of the copy. The copy is for watching, not for
  interaction.

## What to check on the Quest 3

These checks need the headset; the page shows the numbers to read. Note each
value and whether each step behaves as described. How to work the hand menu,
the modes and the tools is in [Controls and the hand menu](../../user/reference/vr.md).

### The first Quest 3 session (#226)

The first session on a Quest 3 (Quest Browser 154, Adreno 740, HCG 44 binned
3 × 3 × 1, over USB) found eight things to fix. Check each again, with
*record measurements* on (with `?debug`: More → *Technical settings* →
*Record measurements*) so the numbers
come back with the record.

1. **Frame rate and quality.** Enter VR with HCG 44 at the default settings.
   The numbers on the wrist must read *display 72 Hz*; the eye buffer
   *3360×1760 scale 1* (or, after a long struggle, *2856×1496 scale 0.85*,
   never smaller); note FPS, *missed %* and *samples/voxel* while still and
   while turning the cube. Does the volume look less grainy than at 90 Hz?
   **Copy diagnostics**: the *quality* line names the policy (*72 Hz;
   samples/voxel first … then the eye buffer as a last resort*).
2. **Sharp text.** The diagnostics' *text in the headset* line must say
   *quad layers*. Open the menu, point at the cube for the readout, take a
   spectrum: menu, labels, readout, numbers and the result window must be
   crisp (compare with `?nolayers` in the address, which draws them in the
   scene as before). All text must be upright and not mirrored (if it is
   upside down, report it and try `?layerflip=0`). The ray must still press
   the menu's buttons and move a window by its title bar.
3. **Labels fixed to the cube.** Walk around the cube and turn your head: the
   tick labels and axis titles must not turn towards you; they move only when
   you turn the cube (grip). From the start position the RA and Dec labels
   read on the front face, the velocity labels at 45° on the right-hand edge.
   From behind, the labels read the right way round, not mirrored.
4. **The readout.** Point at the source at arm's length and at 2 m: can you
   read every line of the card without leaning in? (Its body text is at least
   0.9° high from 30 cm to 4 m, white on near-black.)
5. **One window.** With the page open in the Quest Browser, press *Open on
   Headset* on the Mac again (or open the page a second time): the older
   window must show *Open in another window*, its *Enter VR* greyed out; the
   new one works. *Use this window* in the old one gives it back (and the
   other one stands down). The same with two windows of the public loader.
6. **The guide.** Clear the page's data (or a fresh browser profile) and open
   the page: the guide is on the 2-D page with *Got it*, and Enter VR does not
   show it. In VR, More → Guide: the card stands beside the cube on the
   primary hand's side, never in front of the cube, the menu or the labels
   (open the menu next to it: the menu is drawn over it).
7. **Controllers and hands.** With controllers: two solid controllers
   (orange primary, blue secondary) with a ring, a stick and a trigger that
   lights while pulled. Put them down: both hands drawn as joints and bones,
   the thumb and index tips yellow while pinching.
8. **No lost context.** Lasso tool: ten picks and spectra as fast as you can
   (about 5 s), then a lasso and its statistics; repeat three times. The
   graphics must not reset. The wrist's *GPU textures* line must stay the same
   after the first burst (note its MB). If the graphics do reset: wait 10 s;
   the card says *The graphics did not come back* with *Reload page*; after
   *Reload page* the cube must open again by itself.

### Recording measurements, with the headset (#224)

A record replaces copying numbers by hand for the checks below; it is what
the [report](#the-report) is made from.

1. Start the backend (or the desktop application) on the Mac; to choose where
   the records go, set `VISIVO_VR_MEASURE_DIR` before starting it (else
   `~/.visivo/vr-measurements/`). Connect the headset over USB (`adb reverse
   tcp:8000 tcp:8000`) and open the page with `?record` added to its address
   (or tick *record measurements*), load HCG 44 with auto binning, leave
   *Refresh* at 72 Hz, *Resolution* 1 and *Foveation* as it is, and note them.
2. Enter VR. Open the hand menu's **More → Technical settings ▸** (the page
   needs `?debug` in its address): *Record measurements* is on. Press **Run
   protocol** on the same row. Follow the card: hold still, turn
   slowly, turn and stop at the pulses; read each prompt during its 3 s
   lead-in (the card then moves aside). The run takes about 3 min 12 s plus
   the refined conditions' connection; don't open the menu during it. If a
   condition is skipped, the record says why; note it.
3. At the end the card says *Measurement run complete* with the record's
   file. Leave VR; the line under *record measurements* gives the record's id,
   its samples and the lines stored (*0 dropped* expected). Untick it.
4. Repeat 1–3 over Wi-Fi (`adb connect`, or the page opened by the Mac's
   address), and once paired by code through the public loader, each giving
   a record of its own.
5. On the Mac:
   `python validation/vr_measure_report.py ~/.visivo/vr-measurements/vr-measure-*.jsonl --out report`,
   and send `report/report.md`, `report/per_phase.csv`, `report/frame_time.png`
   and the `.jsonl` files. Check in the report that every row says *held
   equal: yes*, that the `webrtc` rows are 100 % *via WebRTC* and the `jpeg`
   rows 100 % *via JPEG*, and read FPS, missed % and frame p95 for `local` vs
   `jpeg` vs `webrtc` in the *turn* phase (they must be the same within the
   noise: refinement never holds a frame back), pose→frame p50/p95 in *still*
   and stop→refined in *stops*.
6. The cost of recording itself: each sample's `rec_ms` (time to build the
   previous sample, once a second) should stay under 1 ms on the Quest; the
   report's FPS and missed % with a record running should equal what the
   wrist shows without one.

### Simulation controls (#259)

Over USB, a numbered series of VBT snapshots (`run_001.bin`, `run_002.bin`,
... with a smoothing-length column such as `hsml`), opened from the middle one.

1. **Snapshots.** Display → *Data ▸* → *Next ▸*: the next file opens (a toast
   names it); the view, the colour column, the X/Y/Z columns and the crop
   stay. *◂ Previous* goes back; at either end the button is greyed with
   *The first/last snapshot.* Note how long a step takes.
2. **Columns.** *X ▸*: the particles are laid out along the next column, the
   box and ticks follow; *Default axes* goes back.
3. **Sizes.** Display → *Splats*, then Data → *By hsml*: dense regions (small
   h) get small, bright splats and the outskirts large, faint ones; *Uniform*
   goes back. Compare with the desktop's ray-traced still of the same
   snapshot: the structure must look alike. With `?debug`, FPS and GPU ms with
   *Uniform* and with *By hsml* (report both).
4. **Colour bar.** Beside the box's lower corner: the map, ticks and the column
   with its unit when the file has one (a catalogue with units), or *(no unit
   in the file)* for a VBT. It must be readable at arm's length and turn to
   you as you walk around.
5. **Box select.** Select tab (the *Box select* lit): drag with the trigger
   across the particles: a green box. Its dots move faces, its inside moves it.
   *Show inside*: only the particles inside; *Hide inside*: all but those;
   *Show all*. Stand still: the refined frame shows the same particles.
   *Undo*, *Clear*.

### Threshold in σ, info line, Levels (#258)

Over USB, HCG 44 (then a VBT density volume or any cube without noise for
step 6). Run the desktop's *Estimate Noise* on the same cube with the dialog's
default region (the whole cube) and note σ.

1. **σ is the desktop's.** Menu → Display: the threshold's line reads
   *… Jy/beam = n σ (σ …)*. That σ must equal the desktop's to 3 significant
   figures (HCG 44 is read whole, so it is the same number).
2. **3σ and 5σ.** Press *3σ*: the threshold's value is 3 × σ and the line says
   *= 3.0 σ*; the noise fog thins. *5σ*: thinner. *Undo* goes back one press.
3. **Info line.** Under the Display rows: *HI rest 1420.406 MHz · channel
   … km/s · beam …″ × …″, PA …°*. Compare with the header (RESTFRQ, BMAJ/BMIN
   in arcsec, BPA) and the desktop's channel width.
4. **Levels.** *Levels ▸*: the histogram has a peak (the noise) left of the
   3σ line, yellow lines at 1/3/5/10 σ, white lines at the threshold and the
   colour max. Drag on it: the threshold follows the ray, as its slider does.
5. **Stretches.** Press *Linear*, *Log*, *Sqrt*, *Square*, *Power* in turn: the
   faint emission is brightest with Log, dimmest with Square; with Power,
   *γ −* lifts it. Stand still: the refined frame (the Mac's) matches the
   headset's own picture at each stretch (no jump in brightness when it
   fades in).
6. **Percentiles.** On a cube with no measurable noise the σ buttons are
   greyed with *No noise σ: …*; *99%* puts the threshold where 1 % of the
   values are above it (the line under Percentile says so).
7. **Cost.** With `?debug`, FPS and GPU ms with *Linear* and with *Log*
   (the log adds one logarithm a sample): they must not differ by more than
   a frame's noise. Report both numbers.

### A spatial crop you can see and grab (#277)

Over USB, HCG 44 or WALLABY, then a VBT snapshot and a velocity field.

1. **The box.** Menu → Range → *Spatial crop* (or A → *Crop*). A toast says
   *Crop: drag a dot to move a face, …*. The crop box must be drawn: blue
   edges, a faint fill, six dots, one on each face.
2. **The dot lights up.** Point the right ray at a dot without pulling the
   trigger: it turns yellow and grows. Bring the right controller near a dot
   (within a hand's width): it lights up too.
3. **A face.** Pull the trigger on the right dot and swing the ray outwards
   and inwards: only that face moves, smoothly, and the emission outside
   disappears at once. It never passes the opposite face.
4. **The whole crop.** Point inside the crop (away from the dots): the edges
   turn yellow. Pull and drag: the crop moves, keeping its size; it stops at
   the cube's edge.
5. **A new crop.** Point at the part cropped away, pull, drag diagonally,
   let go: a new crop with those two corners, the depth along your view kept
   (the velocity range when you look along it). A pull without a drag does
   nothing.
6. **The tools see it.** Clear any selection, Measure → *M0*: the window says
   *Moment 0 of the cropped field* with its x and y range, and shows only
   that part. A probe or a lasso seed on emission outside the crop does
   nothing.
7. **The desktop.** With the cube from the desktop and *Follow the headset's
   look* on, the desktop's 3-D view crops to the same box half a second after
   you let go.
8. **Snapshot and field.** The same dots and drags on a VBT point table and a
   velocity field: the points and lines outside disappear.
9. **Cost.** With `?debug`, FPS and missed % with the tool on and while
   dragging: the box must not cost frames.

### X toggles the menu, and every text fits (#276)

Over USB (`adb reverse`), HCG 44 or WALLABY, then a VBT snapshot for step 5.

1. **X opens it above the left controller.** Hold the left controller at the
   chest, a little to the left, and press X once (let go at once). The menu
   must open just above and beyond the controller, about a metre from your
   eyes, facing you, with a pulse in the left controller. Let go of
   everything: it stays. Turn your head, move the left hand: it does not
   move. Report whether the place is comfortable (too high, too far to the
   left).
2. **X again, and ×.** Press X: the menu closes (a pulse). Press X: it opens
   again where the controller is now. Point the right ray at the × at the
   right of its title bar and pull the trigger: it closes. The title bar
   still moves it (hold the trigger on *⠿ drag to move*).
3. **Palm up.** Put the controllers down. Turn the left palm up: the menu
   opens after a short moment (0.15 s); keep the palm up for 5 s: it must not
   flicker or close. Turn the palm down, then up again: it closes.
4. **Texts.** On the first-run guide (More → *Show the guide*): the hint line
   *Controls guide: …* stands on its own row above *Back*, *Next*, *Skip*,
   never over them; no line runs past the card's edge. Measure tab: the
   moment buttons read *M0*, *M1*, *M2*; point at each: *Intensity (M0)*,
   *Velocity (M1)*, *Dispersion (M2)* in blue under the row. No text on any
   tab, the palette (A), a wrist card, a toast or a result window is cut in
   the middle of a word, runs past its box or overlaps another.
5. **Snapshot.** Display tab: the column chips, *Splats* (pointed at:
   *Smooth (splats)…*), *Size −*, *Size +*: all inside their buttons.
6. **The wrist legend** (right wrist turned to the eyes): *X* *menu: open,
   close* (with hands: *Palm up* *menu: open, close*).

Headless, the same is checked for every canvas, tab, data kind and state by
`node validation/vr_text_fit.mjs` (a few seconds; also part of the CI smoke);
`--font Roboto` tries another installed font, `--snap REGEX` writes the
matching canvases as PNG files.

### The menu in front of you, organised by task (#257)

Over USB (`adb reverse`) or Wi-Fi, with the HCG 44 cube and then a simulation
snapshot (a VBT point table), the page opened **without** `?debug`, then with
it for the last step. Count the presses from opening the menu (the press of X
does not count). The menu asks for 0.77 × 0.72 m at 0.95 m (about 44° wide);
the work on [#267](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/267)
suspects the Quest Browser draws composition layers twice as large as asked,
so note in step 1 how wide the menu looks (about half the view's width is as
asked; wider than the view means doubled) and whether #267's fix is in.

1. **Where it opens.** Look at the cube and press X. The menu must stand
   about a metre from your eyes, just above and beyond the left controller
   (see [#276](#x-toggles-the-menu-and-every-text-fits-276)), facing you,
   with its text as easy to read as the old menu by the wrist (about 1°
   high). Turn your head and move your left hand: the menu must not move.
   Report whether the distance is comfortable for the ray (too far, too near).
2. **Moving it.** Point at the title bar (top strip), hold the trigger and
   swing the ray: the menu follows at the same distance, turned to you. Let
   go: it stays.
3. **Closing.** Press X again, or pull the trigger on the × at the right of
   the title bar: the menu closes.
4. **The tabs.** Display, Range, Select, Measure, More, and the footer (Undo,
   Reset view) under every tab. No Help tab, no Mode page, no
   refinement, governor, recording or threshold-source row anywhere.
5. **The Done list, HCG 44** (each at most two presses): faint emission
   (Display → a colour map swatch; Display → drag Threshold, its value in
   Jy/beam under it); lasso a galaxy (Select → *Kinematic Lasso*, trigger on
   the galaxy) and *Isolate* it (Select → *Isolate*, shown only now that
   something is selected); the moment of the selection (Measure →
   *Intensity (M0)*); a PV slice (Measure → *Draw*, then trigger points); a
   velocity range (Range → drag *Velocity range*: km/s, convention and
   channels under it). Note any task that took more presses or a search.
6. **The Done list, simulation**: colour by velocity (Display → the *VX*
   chip, or *more ▸* first if the column is on the next page) and crop
   (Range → drag *Crop x*): the points outside disappear at once.
7. **Greyed controls.** With the snapshot: Select and Measure greyed, each
   with its reason under it; Range → *Velocity range* greyed. Nothing moves
   when you switch between the cube and the snapshot.
8. **Whole-field moment.** Clear the selection, Measure → *Intensity (M0)*:
   the moment of the whole field over the velocity range, in its window.
   Compare it with the desktop's moment dialog at its defaults over the same
   channels.
9. **Pin spectrum.** Select → *Spectrum probe*, take a spectrum, Measure →
   *Pin spectrum*, take another one elsewhere: both in the Selection window,
   the pinned one in gold.
10. **Threshold.** The initial threshold must be the desktop's for the same
    cube (compare the value under Threshold with the desktop's 3-D view).
11. **Costs.** With `?debug`, read FPS and missed % with the menu closed and
    open (and while dragging a slider): the menu must not cost frames. More
    → *Technical settings ▸* must be there, and only with `?debug`.
12. **The tool palette.** Press A: the palette must stand about 0.8 m in
    front of the right hand, a little above it, facing you, its icons easy to
    tell apart (about 3.5° each). Point at each icon: the line under them
    names it and says what it does; the tool in use is lit. Pick *Kinematic
    Lasso* with the trigger: the palette closes, a toast and the right wrist
    say *SELECT · Kinematic Lasso*, and the next trigger on a galaxy grows a
    lasso. Press A twice: it opens and closes without a change; × does the
    same. With the snapshot loaded, all but Explore are greyed, with the
    reason under the icons. Push the left stick ←/→ (held a moment): the tool
    steps Explore → Lasso → Probe → Box → Velocity → Crop → Moment (computed) → PV slice. Report whether the
    distance from the hand is comfortable to point at, and FPS with the
    palette open (`?debug`).

### Controls and the hand menu (#201)

These checks began with #201; they are written here with the controls and
names in use since #257 and #276 (the old names are in the table in
[The hand menu](../../user/reference/vr.md#the-hand-menu)).

Over USB (`adb reverse`), the cube of your choice (HCG 44 if you have it), the
settings left at their defaults the first time.

1. **First entry.** Clear the page's storage first (or use a new browser
   profile) and open the page: the guide must be on the 2-D page with four
   parts (*Your two hands*, *The menu*, *What the trigger does*, *Hands
   without controllers*) and *Got it*. Enter VR: nothing stands in view but
   the cube (no cards above the controllers). Report whether you understood
   what to do without this page.
2. **The wrist legend.** Turn the right wrist towards your eyes, as to read a
   watch: the card must read *EXPLORE*, then *Trigger: pin the readout*,
   *Stick ↕: threshold*, *Stick ↔: opacity*, *A: tools*, *B: undo*, *X: menu:
   open, close*, *L stick ↔: next tool*, *L stick ↕: colour max*. Is it
   readable? Does it cover anything you need to see?
3. **The menu.** Press **X**: the menu opens above and beyond the left
   controller, facing you, with a pulse in the left controller. Point the
   right ray at it: the yellow cross follows; pull the trigger on each tab
   (Display, Range, Select, Measure, More): a short pulse in the right
   controller each time. Press X again: it closes. Is the text sharp enough
   (the smallest is about 1° high)? With `?debug`, note the numbers' **menu
   redraw … ms + upload … ms**.
4. **Tools.** Press **A**: the tool palette opens; pick *Kinematic Lasso*,
   then *Velocity range*, then *Explore*, each with the trigger. The mode on
   the wrist cards, in the toast and in the readout follows (*SELECT ·
   Kinematic Lasso*, *RANGE · Velocity range*, *EXPLORE*), and so does the
   legend. In each mode check what the legend says against what happens:
   - Explore: right stick up/down changes the threshold, left/right the
     opacity; left stick up/down the colour max. Trigger on the emission
     pins a readout (amber background) there.
   - Select: the left stick pushed left or right and held a moment steps to
     the next tool, in the palette's order; the trigger takes a lasso, a
     spectrum, two box corners. Results open in the selection window right
     of the cube.
   - Range, *Velocity range*: right stick up/down moves the range along the
     velocity axis, left/right widens or narrows it; the trigger on emission
     outside the range centres it on that emission. Range, *Spatial crop*:
     see [#277](#a-spatial-crop-you-can-see-and-grab-277).
5. **Undo and reset.** After a few threshold, colour map and velocity range
   changes, press **B** repeatedly: each press takes back one change (a whole
   stick push is one change); with nothing left, a double pulse. Grab the
   cube and carry it away, then press **Y**: it comes back in front of you at
   its first size, the windows with it.
6. **The cursor readout.** Point the right ray at the emission: a card above
   the point shows the mode, *RA hh:mm:ss.ss Dec ±dd:mm:ss.s*, *v … km/s
   (convention) ch …* and the value with its unit (and the binning). Compare
   one position with the desktop's cube viewer at the same pixel: RA, Dec and
   velocity must agree to the binning's precision. Does the frame rate change
   while the readout follows the ray (FPS, missed %)?
7. **Result windows.** Take a spectrum, then (Measure tab) *M0* and a PV
   slice: three windows. Each title bar is above its window, never over the
   text, and names it (*Spectrum probe*, *Moment 0*, *PV diagram*); the
   velocity line wraps inside the window
   ([#267](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/267)).
   Point the ray at the far edge of a menu button or window: the cursor dot
   must sit on the drawn edge (panel and layer the same size). Point at a
   window's title bar, hold the trigger and
   move: it follows and turns to face you. × closes it; a new result opens it
   again. Leave VR and enter again: the windows are where you left them.
8. **Haptics.** A short pulse on every press (menu, trigger on the cube),
   a stronger one when a spectrum, lasso or box result arrives, two pulses on
   an error (for example a trigger in Select mode pointing at empty space).
9. **Left-handed.** More → *Handedness* → *Left-handed*: the roles swap at
   once: the button legend is now on the left wrist (*X: tools*, *Y: undo*,
   *A: menu: open, close*), the cube card on the right wrist; the left ray
   acts. Reload the page and enter again: still left-handed. Turn it back.
10. **Wrist cards ([#256](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/256)).**
    Without `?debug`, nothing stands in view but the cube (no numbers, no
    card above the controllers, no selection window before a result). Raise
    the left forearm in front of the chest, the back of the wrist towards
    your eyes, as to read a watch: the cube card fades in on the wrist (cube,
    size, mode, the selection's numbers) and is readable. Turn the wrist
    away: it fades out. Hold the wrist at the edge of the gesture and turn it
    slowly: does the card flicker (report how often)? Point at the cube with
    the arm out and grab it: does a card appear by accident? With tracked
    hands, turn the left palm up: the menu opens and no card shows. More →
    *Button labels* and *Wrist readout* off: the cards no longer show. Take a
    spectrum: a toast low in the view says its numbers and goes after about
    2 s; pick another tool: a toast names it.
11. **Hands.** Put the controllers down. Pinch with the right hand on the
    cube with the Spectrum probe: a spectrum. Turn the left palm up: the menu
    opens; pinch with the right on a tab; turn the palm down and up again:
    it closes. Make a fist with either hand: the cube is grabbed; both fists:
    turn and scale. Does the palm-up gesture open the menu by accident while
    you grab or point (report how often)?
12. **Nothing lost.** From the menu alone, check that you can reach:
    Emission or MIP, the threshold's *Reset*, *Full band*, *Reset crop*,
    *Wrist readout*, the guide, and the Display tab's controls with a point
    table and with a catalogue over a cube. With `?debug`, More →
    *Technical settings ▸*: refinement on and off, *Hold the frame rate*,
    *Threshold from*.

### Refinement, with the headset

1. Start the backend on the Mac and connect the headset over USB
   (`adb reverse tcp:8000 tcp:8000`), open `http://localhost:8000/vr/?debug`
   (the numbers on the wrist need `?debug` since #256) with the token, load HCG 44 (auto binning) and check that *refine with the
   backend's full cube* is ticked. Enter VR.
2. Hold your head still for a second: the numbers on the wrist must go from
   *waiting* to *refined 100 %*. Read **stop->refined** (both values),
   **pose->frame** (median, p95), **remote** fps, **server** render ms and
   **upload** ms. Do this five times and note the values.
3. Look at the cube while it refines: the image should get sharper (finer
   structure, no binning blocks) **without jumping**: if it shifts or doubles
   when it fades in, note in which direction and how much (that is a pose or
   axis mismatch).
4. Turn your head quickly left and right: there must be **no lag and no
   smearing** of the cube: the refined frame must disappear at once and the
   reduced cube follow your head. Read **FPS** and **missed %** on the numbers
   while turning, with refinement on and off (untick it on the page, or
   compare with `?refine=0`): they must be the same.
5. Move your head slowly sideways (a few cm per second) while looking at the
   cube: the refined frame should stay and follow the cube without visible
   swimming; untick *reproject with depth* on the page and repeat, and note
   which looks steadier.
6. Make a Kinematic Lasso selection, then hold still: the green mask must
   stay visible over the refined frame; the box outline and labels too.
7. Move the velocity range (the Range tab, or the Range mode, see
   [Modes](../../user/reference/vr.md#modes)), then hold still: the refined frame must show
   the same range (no emission outside it).
8. Repeat 2 and 4 over Wi-Fi (adb connected wirelessly) and note
   **pose->frame** and **stop->refined**.
9. Over Wi-Fi, compare JPEG and video: open the page with
   `?refine_transport=jpeg`, then with `?refine_transport=webrtc` (and once
   with neither, *auto*). Each time, hold still five times and move your head
   slowly for ten seconds, and note from the numbers **pose->frame** (median,
   p95), **stop->refined**, **remote** fps and the *via* line (*via WebRTC N
   Mbit/s*, decode ms, paired; or *via JPEG* and why). With *webrtc* the line
   must read *via WebRTC* within a few seconds; if it says *via JPEG (WebRTC:
   …)*, note the reason (a Mac firewall that blocks incoming UDP for Python is
   the likely one). Look at the refined image with video: it must sit exactly
   where the JPEG one did (no jump when it fades in) and show no blocks or
   smearing; note any colour difference. With *auto*, note which path it
   chose (the *via* line).

### From the desktop to the headset

1. **Pairing over USB.** On the Mac, open HCG 44 in the desktop application.
   Connect the Quest 3 with a USB-C cable, choose *Tools → Views → Open in VR
   Headset…*: the dialog must say *Ready* with the headset's model. Press
   *Open in Browser* (with the VisIVO VR app, *Open on Headset* starts the
   app instead: see [The headset app](../methods/vr.md#what-to-check-on-the-quest-3))
   and put the headset on. Within about 10 s the Quest
   Browser must show the page with the cube loaded and the status ending in
   *in the desktop's session*, without typing anything. Note the time from
   the press to the cube drawn.
2. **Nothing left in the address.** Tap the Quest Browser's address bar: it
   must read `http://localhost:<port>/vr/` with nothing after `#`. Open the
   browser's history: the entry must not contain `token=` or `session=`.
3. **Enter VR.** Open the hand menu. Read its text at a comfortable distance
   (0.5 to 1 m): note whether every line is readable without leaning in, and
   which is not.
4. **Pointing.** Point the primary controller at the menu: a yellow cross must
   follow the ray on it and the widget under it must light up; the cube's
   white pick cross must disappear meanwhile. On the Display tab press a
   colour map swatch, *MIP* then *Emission*, the threshold's *Reset*; drag
   the *Threshold* and *Opacity* sliders, then on the Range tab the two ends
   of *Velocity range*: the cube must change at once, the slider follow the
   controller without visible lag, and the velocities under *Velocity range*
   match the range on the cube's axis. Note the numbers' **FPS**, **missed %** and **menu redraw
   … ms + upload … ms** while dragging a slider, and FPS with the menu closed:
   they should be the same.
5. **Selections.** Choose *Spectrum probe* (Select tab) and pull the trigger
   on NGC 3187: the spectrum must appear in the results window. Choose
   *Kinematic Lasso* and select the galaxy: the green mask and the numbers must appear;
   *Clear* must remove them. A trigger pulled on the menu must never start a
   selection on the cube behind it.
6. **Same session.** Back on the Mac (headset still on, or after), *Download
   recipes (.json)* on the page or copy the last recipe: its `dataset.path` is
   the desktop's file, and its `backend_session_id` the desktop's session (do
   not paste it anywhere public).
7. **Kept settings.** Leave VR, enter again: the colour map and the tool must
   be the last ones used. Reload the page (it loads the same cube again) and
   check the same.
8. **Passthrough.** Enter passthrough: the menu must say *paused in
   passthrough*; leave it and enter VR: within a few seconds the refinement
   must work again (*refined (still view)* when you hold still).
9. **Wi-Fi.** Repeat 1 and 4 with adb connected over Wi-Fi; note the time to
   load and the refinement's **pose->frame** on the numbers.
10. **A cluster backend** (if you use one): follow
    [On a cluster backend](#on-a-cluster-backend).

### Pairing by code, with the headset (#210)

Pairing by code has been checked only in Chrome on the Mac, against a local
pairing service and the in-repository fake
([Checking it without a headset](../deployment/vr-public-loader.md#checking-it-without-a-headset)).
On the Quest 3, with the pairing service and the loader hosted as in
[Hosting headset pairing](../deployment/vr-pairing.md), and the desktop's
**Settings ▸ Backends ▸ Headset Pairing** pointing at them (the INAF
server by default), check the following. After
each step that connects, copy the page's diagnostics (*Copy diagnostics*) and
keep the `transport:` line.

1. **Pair by typing the code.** Open HCG 44 on the desktop, then *Open in VR
   Headset…*. On the Quest, open the loader's address in the Quest Browser,
   type the code and press *Connect*. The dialog must go from *Waiting for the
   headset* to *The code was entered* to **Headset connected**, and the cube
   must load with *in the desktop's session*. Note the time from *Connect* to
   the cube drawn, and whether the headset's keyboard made the code easy to
   type.
2. **Pair by QR code.** *New Code* in the dialog, then scan its QR code with
   the headset. Note whether the Quest offers to scan it, whether it opens the
   Quest Browser on the loader with the code filled in, and whether the
   pairing then starts without typing anything. The address bar must not keep
   `#pair=` after the page has read it.
3. **Enter VR inside the loader's frame (the main risk).** Press **Enter VR**
   on the paired page: the immersive session must start, from inside the
   loader's iframe, with both controllers and the hand menu working. Note
   anything the Quest Browser asks or refuses. Try *Enter passthrough* as
   well.
4. **The link on Wi-Fi.** From the `transport:` line, note the ICE types (for
   example `host/host udp`, `srflx/host udp`) and the round trip, with the
   headset and the Mac on the same Wi-Fi. `relay` must not appear on a network
   that lets devices talk.
5. **Frame rate and refinement over the pairing.** In VR, read the wrist
   numbers: **FPS** and **missed %** with the menu closed and open; hold still
   and note **pose->frame** (p50 and p95), **stop->refined** and the *via* line
   (*via WebRTC* or *via JPEG*). Compare with the same cube over the USB cable
   in the same session.
6. **Wi-Fi off and on.** In VR, turn the headset's Wi-Fi off for about 20 s,
   then on (or move out of the access point's range and back). The card must
   say *Backend not reachable*, then clear by itself without a new code and
   without reloading; note how many seconds. The `transport:` line must then
   read `link up` with `resumed 1×`, and the events list `pair-link-down` then
   `pair-link-up`. A spectrum must work afterwards.
7. **Large transfers.** Load a large cube (*Max side* 512, 16-bit) over the
   pairing, and a large point table if you have one. Note whether the Quest
   Browser drops the link during the download (Chrome on the Mac sometimes
   does): if it does, the `transport:` line shows a resume and the cube must
   still finish loading. Note the load time against the USB cable.
8. **Install as an app.** From the Quest Browser's menu, install the loader as
   an app. Close the browser, start *VisIVO VR* from the app library: it must
   open on the code form without the address bar. Pair with a new code, enter
   VR, leave it, quit the app and start it again: it must ask for a code again
   (or resume, if the same tab is restored), and pair again.
9. **A network that isolates devices.** On a guest Wi-Fi or a hotspot with
   client isolation (the headset on it, the Mac on another network or isolated
   too): without TURN on the service, pairing must fail with *No network path
   to the computer was found* or *The computer did not answer in time*, and
   the dialog say *The code was used, but no headset connected*. With TURN
   configured, it must connect, the `transport:` line read `relay`, and the
   cube load; note its load time, **FPS** and **stop->refined**.
10. **Disconnect and close.** Press **Disconnect** in the dialog: the headset
    must show *The computer disconnected this headset* with *Enter a new code*.
    Pair again, then quit the desktop application: *VisIVO Visual Analytics on
    the computer was closed*.

### Recovery and diagnostics, with the headset

1. Open the page for the first time: the controls guide is on the 2-D page
   with *Got it*; Enter VR does not show it. In VR, the hand menu's More →
   Guide shows it beside the cube (see [#226](#the-first-quest-3-session-226));
   *Next*, *Back* and *Close* work with the primary trigger.
2. In VR, unplug the USB cable: within 5 s the card says *Backend not
   reachable* and names *adb reverse* and *Open on Headset*, while the cube
   still moves with your hands. Plug it back and press *Open on Headset* on
   the Mac: the card goes by itself (how many seconds?).
3. Quit and restart the desktop application while in VR: *The backend
   restarted*, the cube stays, a spectrum works afterwards; refinement comes
   back (the *refine* line of the numbers, with `?debug`).
4. Press the Quest's system button and quit the VR session: the 2-D page says
   *The VR session ended* with *Enter VR*.
5. Load a large cube (*Max side* 512, 16-bit) and stay still, then move:
   does the menu say *Quality lowered to hold … Hz*? Read the numbers on the
   wrist: FPS, samples/voxel, eye buffer size before and after.
6. **Copy diagnostics** on the 2-D page: does the clipboard work over
   `localhost` (paste the text in the report)?

### Analysis and hands (#191)

1. Load HCG 44 and enter VR. Kinematic Lasso, Select tab, *Lasso* row → *New*: pull the trigger
   on NGC 3187. The results window says 13 216 voxels and 6.06 Jy km/s.
2. Select tab, *Lasso* row → *Add*, trigger on
   NGC 3190 (the source left of NGC 3187 at the same velocity): about 23 900
   voxels, a green cross at the added seed. *Subtract*, trigger inside NGC 3187:
   the count drops, a red cross. Report the counts and the lasso ms on the
   numbers on the wrist.
3. *Isolate*, then Measure → *M0*: a map appears above the cube's right
   side. Read its title, colour bar and unit (JY/BEAM km/s): are the labels
   readable from where you stand? *M1*, *M2*. Then *Show result cube*: the
   isolated cube replaces the cube.
4. *Draw*, then trigger at three places across NGC 3187: the orange path on
   the cube and the PV diagram above the cube's left side, velocity up
   (888 at the bottom, 2183 at the top for HCG 44). *PV width +* twice, *Undo*.
5. *Download recipes* afterwards (on the page, out of VR): one record per
   seed press, Isolate, moment and PV path.
6. Hands (see [Hand tracking](../../user/reference/vr.md#hand-tracking)): put the
   controllers down. Pinch with the primary hand while pointing at the
   Select tab's buttons: does one pinch press once, and only once? Drag the
   threshold slider on the Display tab with a held pinch. Point at the cube and
   pinch: does the cross stay where you pointed? Close a hand on the cube and
   move it; close both hands and pull them apart. Pick a controller up again
   mid-way: the ray and grip go on without reloading. Report any missed or
   double press, and the FPS while a hand grabs the cube.
7. With the moment and PV windows shown, the FPS and GPU ms on the numbers
   on the wrist, against the same view without them (*Hide*).

### Selections shared with the desktop, with the headset

Desktop and headset together:

1. On the Mac, open HCG 44, *Tools → Views → Open in VR Headset…*, *Open on
   Headset*, and enter VR.
2. In the headset, choose the Kinematic Lasso and select NGC 3187. Note the
   voxels and the flux in the results window. On the Mac (ask someone, or look
   after taking the headset off), the cube window must show the selection
   within about a second without any click, and the status bar and the
   lasso's panel must say *Kinematic Lasso from the headset: … voxels, flux …
   Jy km/s* with the same two numbers.
3. In the headset, make a box (two corners). The desktop must show it as a
   selection with the same voxel count as the results window's *voxels …
   valid / …*.
4. On the Mac, double-click another galaxy of HCG 44, wait for the selection,
   press *Show in VR Headset*. In the headset the green mask must move to that
   galaxy within about a second and the results window must say *voxels from
   the desktop*. *Download recipes (.json)* on the page must not have a new
   entry for it.
5. Back on the Mac, press *Isolate → new cube* on a headset lasso: a new cube
   must be made, and its product's Provenance must say *Made in: VR headset*
   and list the headset's seed; do the same on a headset box: its Provenance
   gives the box's pixels and channels. Note the **share** line on the numbers
   on the wrist (sent, received, publish and receive ms), and the times of
   steps 2 and 4.
6. Repeat 2 and 4 over Wi-Fi.

### Points, catalogues, flows, with the headset

1. **A point table from the desktop.** Open a large VBT (at least 10⁷ rows,
   for example the snapshot under DemoData converted to VBT) in the desktop,
   *Tools → Open in VR Headset…*, put the headset on: the table must load
   with nothing typed. Enter VR; on the numbers (`?debug`) note **FPS**,
   **missed %**, **GPU ms** and the line *points … drawn of … sampled*, at
   *quest-low*, *quest* and *quest-high* (the menu's Display tab →
   *Particles shown*), with *hold the frame rate* on and then off (on the
   page before entering VR). Move your head quickly: the points must never
   lag.
2. **Splats.** Display tab → *Style*: *Splats*, then *Ray-traced*: note the
   same numbers.
3. **Refinement of a point table.** Hold still: within about a second the
   denser image of every row must fade in, on the same place as the headset's
   points; note **pose->frame** and **stop->refined**.
4. **A catalogue.** Open HCG 44 from the desktop; on the page (before entering
   VR) place `sofia_hgc44_cat.xml` (catalogue file); in VR, check that every
   cross sits on a galaxy's emission at its velocity, and that *Overlay* and
   *Labels* under *Catalogue* on the Display tab work. If the VLKB is reachable, open a Hi-GAL
   or CHIMPS cutout and place *VLKB compact sources*: the ellipses must sit on
   the compact emission.
5. **A velocity field.** Open one in the desktop's velocity viewer, *Open in
   VR Headset…*: compare the streamlines in the headset with the desktop's at
   the same seeds count (they are drawn from another random set of seeds:
   compare the flow's structure, the attractors and the speeds' colours). Note
   FPS and GPU ms with streamlines and arrows on.

### The crop in more detail (#328)

A binned cube shows its crop in more detail. When the spatial crop (Range ▸
*Spatial crop*) has stayed still for 0.7 s, the page asks the backend for the
cropped region (`POST /v1/cube/region_level_bin`) at the finest level of
detail whose region fits the room kept for cubes (*Max side*, 256³ by
default). It codes the region on the whole cube's codes, so the scale,
threshold and colours stay continuous. It writes the region into the room's
spare half (in VR too: no new 3-D texture, #229) and draws it in the crop's
place. The label over the box adds *the crop binned 2× (level 1)*. Outside the
crop nothing is drawn, as before. Clearing the crop, or moving it out of the
region, shows the coarse cube again at once (it stays in its own half). A
crop that settles elsewhere brings its own region.

Measured on the 2048³ PLUTO density (binned 8× as 256³), loopback, M-series
Mac: a quarter of each axis comes from pyramid level 1 (2× binning, four times
finer than the cube) as 256³. That is 67 MB of float32 read in 74 to 101 ms,
coded in 160 ms (in slices, the frames drawn in between) and written in
140 ms, about 0.4 s after the crop settles.

While the crop's region is on show, a selection and a mask layer are kept
but not drawn: they are on the coarse cube's grid, and they come back with
it. The region comes from the cube's brick pyramid. Without a ready pyramid
only level 0, the cube's own voxels, is used, because a strided level is a
sample, not a block mean. The detail is offered for a cube binned by the mean
(the pyramid's levels are means), and never at a level coarser than the cube
on any axis. A request that fails is not repeated until the crop changes.
*?nodetail* turns the detail off.

**Max side 384.** For a cube read from its brick pyramid, the binning is a
power of two: 2048³ at Max side 384 still arrives as 256³ (8×), while the
room for cubes grows from 51 MB to 171 MB (two 384³ banks and the mask). Keep
256 for such cubes and let the crop bring the detail. 384 pays only when the
cube's own binning is not a power of two, or for a crop of up to 3/8 of each
axis at the finer level.

### Large cube (out of core), with the headset

1. Open a cube above 6 GiB on the desktop (or make one with
   `validation/vr_large_cube_make.py` in a scratch directory) and *Open on
   Headset*. Without a pyramid, the page must show *Building the cube's brick
   pyramid… N %* rising, then the cube; note the build time and the time to
   the cube drawn. Close and open it again: note the time (no build now).
2. The status line and the binning label over the box must say *pyramid level
   K*.
   Note the headset's **FPS** and **missed %** with the reduced cube.
3. With the threshold from the full cube (the default), hold still:
   the menu must show *refined* and the wrist numbers' *server* line must
   say *pyramid level 1* (or the level the backend can hold). Note
   **pose->frame** (p50 and p95) and **stop->refined** over USB and over
   Wi-Fi, and compare with HCG 44 in the same session.
4. Move the spatial crop and the velocity range: the refined frame must clip
   where the headset's own picture does. Lean into the cube: the refined
   image must stay aligned with the reduced one (no shift while you hold still).
5. Pick a spectrum and run the lasso on a source: the results must arrive
   (the lasso can take 10-15 s on a large cube); note the times shown.

### A simulation volume, with the headset (#317)

1. Open a simulation's density on the desktop (a VBT volume's field or, with
   the PLUTO reader, `rho`) and *Open on Headset*, or type its field
   reference on the page. The status line must say *log scale* on the info
   line (Display or Levels) with the values' range (for the Palermo 2048³
   density 1.83e-12 to 2.12e-5), and no channel, velocity, beam or rest line.
2. The box's proportions must be the grid's (a cubic grid: a cube). The
   colour bar stands beside the box's lower corner, its ticks at the
   decades, its title the field and its unit with *log scale*.
3. Display: the threshold and colour max read as values (scientific
   notation), *90%* and *99%* where a radio cube has *3σ* and *5σ*. Press
   *90%*, then *99%*; set the threshold near 1.6e-6 (Orlando's palette
   1.63e-6 to 7.29e-5): the dense ring must be visible.
4. Select: only *Box region* is offered; Measure: everything greyed with
   *A simulation volume has no spectral axis*. Range: *Crop z* works as x and
   y; the palette (A) offers Explore, Box and Crop only.
5. Hold still: the refined frame must lie on the headset's own picture (the
   same box, no stretch along any axis) and its colours must follow the
   headset's (the page sends the colours spread over log10 of the values; a
   faint part darker in the refined frame than in the headset's own picture
   is worth a note). Note **FPS**, **missed %**, **pose->frame** and
   **stop->refined** over USB and over Wi-Fi.
6. With a file of several variables (a PLUTO output with `rho`, `vx1`,
   `prs` on disk, or a VBT volume of several fields): Display's last row is
   *Variable*. In VR press another variable. It must appear within about a
   second, with the same crop, without leaving VR and without a *The new
   cube is shown when you leave VR* notice. Change its colour map and
   threshold, go back to the first one, and check that it comes back as it
   was left (and on its own scale, *log* for a density). On the desktop,
   *Headset Activity* lists *Variable … of …*.
7. Overlay (#357), with the same file of three variables or more (a PLUTO
   output with `rho`, `prs`, `vx1`, or the synthetic VBT that
   `validation/vr_overlay.mjs` writes): on the 2-D page, before entering VR,
   the debug HUD (`?debug`) or *GPU memory* lists the overlay storage
   (3 channels). In VR open *Display ▸ Overlay ▸* and press *Off* so it reads
   *On*. Within about a second the three fields must appear in red, green
   and blue, with three colour bars beside the box, and no *The new cube is
   shown when you leave VR* notice. Check:
   - *Edit 2*, *Hidden*: the green field goes, the other two stay.
   - *Edit 1*, colour map *grey*, threshold and colour max sliders: only the
     first field changes, and its bar follows.
   - *Log* on a velocity field: it loads again on a log scale (values ≤ 0
     blank).
   - *MIP*: the brightest field wins each pixel, in its own colours.
   - The readout lists `rho … prs … vx1 …`.
   - Display ▸ *Variable*: another variable alone; the overlay is off;
     *Overlay ▸ On* brings it back.

   Note **FPS** and **missed %** in the HUD with the single variable and
   with the three fields (Sum and MIP), at the same distance and with the box
   filling about half the view; and **samples/voxel** (the governor lowers
   it first). A drop larger than the single variable's at the same settings
   is the overlay's cost. On the desktop, *Headset Activity* must read
   *Overlay (emission): …*.
8. Exploded view (#371), with the same file and the overlay on: open
   *Display ▸ Explode ▸*, choose *Fields*, *Row*, and press *Explode*. The
   three fields must slide apart in about 0.6 s, each in its own colours and
   at about 58 % of the cube's size, with three colour bars. Check:
   - Grip inside the middle piece and move and turn the hand: only that
     piece follows. Grip outside every piece: the whole model moves.
   - The piece's chip on *Shown*: it goes; pressed again, it comes back.
   - *Value ranges*, *4*, *Ring*: four nested shells of the density in blue,
     green, orange and red; the chips read the ranges in data values.
   - *Assemble*: the pieces slide back and the overlay (or the single
     variable) is drawn as before; *Reset* after moving pieces puts them back
     in the layout.
   - No *The new cube is shown when you leave VR* notice, no black frame.

   Note **FPS**, **missed %** and **samples/voxel** in the HUD with the
   overlay assembled and exploded (Fields, then 4 value ranges), at the same
   distance; the HUD's `exploded …` line says how many pieces were drawn.
9. Isosurfaces (#370), with the 2048³ PLUTO density (`rho.0000.flt`, its
   brick pyramid built): *Display ▸ Surfaces ▸*, *+ Add*. The status line
   under the rows must say *extracting n %*, then within about 3 s (at once
   for a level made before) *150 k triangles of 0.7 M, 512×512×512 pyramid
   level 2* for 1e-6, and the orange surface must appear in the box with no stall of the
   head motion while it is made (the HUD's **missed %** stays as it was).
   Check:
   - **Level** slider: the value under it moves in decades (log scale); on
     release the surface is made again (1–5 s); moved back, it comes back at
     once. Put it at 1e-6 and 2e-6 (the run's code units; the dense shell
     of the remnant) and compare with the desktop's *Isosurface* at the
     same value: the same shape in the same place (on the Mac the two
     surfaces' vertices lie a median 2.4 cube voxels apart, within the
     desktop's 8-voxel sampling of this cube).
   - *+ Add* twice more (cyan, magenta), *Opacity* about 0.5 on one: the
     others show through it; *Surfaces only*: the volume goes.
   - Walk into a surface and around it: both sides lit, no white or black
     patches (fp16 normals), no flicker between the surfaces.
   - *Range* crop, and the clipping plane (*Range*, *Clipping plane* on,
     *Slab* too): the surfaces are cut where the volume is, and the cut
     edge follows the plane while it moves.
   - *Export ▸ PLY*: a toast, and the file in the desktop's workspace
     exports under `isosurfaces/` (open it in any mesh viewer: it is in the
     run's code units, centred on 0).

   With the debug HUD (`?debug`) read **FPS**, **missed %**, **GPU ms** and
   the HUD's `surfaces …: … k triangles drawn` line with the volume alone,
   with one opaque surface, and with three surfaces (one translucent), the
   box filling about half the view. Report them: the budget (150 000
   triangles a surface, 600 000 at most) is chosen for 72 Hz and is to be
   lowered (`?isotris=`) if the three surfaces miss frames.

### The headset's view on the desktop, with the headset (#281)

The frame cost was measured on the Quest without wearing it (see
[the measurements](#the-headsets-view-on-the-desktop-281)). These checks
need a person in the headset and the desktop application:

1. Open a cube on the desktop, send it to the headset, enter VR. In the cube
   window open **Tools → Views → Headset Activity** and press **Watch the
   Headset**. A window must open and show your view within 2 s. In the
   headset, a small **Desktop watching** badge must appear at the upper left.
2. Turn your head and move a controller: the window must follow at about
   15 frames a second, a fraction of a second late. Its status line gives
   the rate seen, the size, the age and the headset's capture cost. Note
   the numbers.
3. Open the hand menu, raise the wrist card, open a result window (a
   spectrum): each must appear in the window where you see it, with the ray
   and its cursor.
4. With the debug numbers on (`?debug` in the page's address), note **FPS**
   and **missed %**, then the same with the window closed: they should be
   the same. The numbers show a `spectator` line while you are watched.
5. Press **Snapshot**: the status bar must name a
   `headset_quest_3_<date-time>.png`, and the Data Hub's Workspace Exports
   must list it. Open it: it must be the view in the window.
6. Close the window: within a second the badge must go.
7. Start watching again, then unplug the USB cable for about 15 s and plug it
   back in (or turn Wi-Fi off and on). The window must resume by itself,
   with no new press. The page pauses for 5 s after five failed frames, and
   the desktop sends the watch again after 10 s without a frame.

### On a cluster backend

What to measure on PLEIADI (or another site), with the headset paired as in
[Headset with a cluster backend](../deployment/vr-cluster.md):

1. Note the dialog's first two lines (remote, the tunnel's port, the page
   build) and any warning.
2. In VR, hold still on the cube and read the numbers on the wrist: the line
   `refine refined … remote … fps`, **pose->frame** p50 and p95, **stop->refined**
   (and *full*), `server … ms render … total`, and `link far rtt … ms
   window …`. Turn your head slowly and stop five times; note stop->refined
   each time.
3. Check that no `reprojection: pose only` line appears (depth works on the
   V100 EGL path); if it does, note its reason.
4. Repeat with adb over Wi-Fi.
5. From the job log, copy the `[startup] VR page …` line.
