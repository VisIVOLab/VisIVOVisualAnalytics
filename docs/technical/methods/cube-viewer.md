# Cube viewer: methods and implementation

User reference: [Spectral cube viewer](../../user/reference/cube-viewer.md).

## The default threshold

The 3-D view, local or remote, starts from a threshold computed by the backend
from the cube's noise, so that the first view shows the emission and not a
fog of noise voxels. Blank voxels (NaN or infinite) are left out of the
threshold, the colour range and the default mask on every load path, so Local
and Remote read the same values; they are filled only to draw the volume (the
cube's minimum, or 0 in a cube streamed in).

- The threshold is the value above which about 100 noise voxels of the whole
  cube are expected. A fixed number of standard deviations would not do: 3σ
  lets through 0.13 % of the noise voxels, about 100 000 in a cube of 77 million
  voxels. So the cut rises with the size of the cube: about 4.2σ on a
  6-million-voxel cube, 4.7σ on 77 million (4.8σ on HCG 44, whose tails are a
  little heavier). In a small cube at most 0.01 % of the voxels are let
  through (at least 3.7σ).
- The noise is read from the negative side of the cube. Emission is
  positive, so the values below the median are noise alone; the threshold
  mirrors their tail. Where the noise has heavier tails than a Gaussian, the cut
  rises by itself (7.3σ on an APERTIF cube whose tails reach that far), up to
  1.6 times the Gaussian value, so that negative artefacts (absorption,
  sidelobes) cannot raise it without bound.
- Data that is not noise around a median (a constant cube, a skewed positive
  distribution such as a simulation's density) starts at
  `noise_threshold.structure_threshold`: `STRUCTURE_FRACTION` (a quarter) of the
  way from the median to the maximum, along the logarithm for a positive field
  of three decades or more (the client's `fields::prefersLog`, which also picks
  the Log scale the view opens on), else along the values. The cut is where the
  opacity ramp starts, and a ramp that starts at the 99th percentile left a
  stratified density of six decades (Inferno, Log, Composite) a 1 % slab at one
  end of the box; at a quarter of the way it keeps about two fifths of the voxels
  and the structure inside shows (offscreen renders of the view's own ramp;
  `test_noise_threshold.py` checks the share on a synthetic field). The bulk (the median) is the floor of the cut, so a
  vacuum with a numerical ripple around a blob does not become a fog. A
  constant field gives its value. A signed field (values on both sides of
  zero, a velocity component: bulk at zero, structure in a sparse tail) starts
  at the value above which 0.5 % of its voxels lie (`SIGNED_SHARE`; rendered on
  the three velocity components of a jet, 0.5 % shows the jet with the bulk left
  out on all three, 1 % fills the box on one of them (a boundary layer of one
  plane is 0.3 to 0.7 % of the voxels), 3 % on two and 10 % on all). The rule applies to a cube known to be a simulation's field
  (a VBT, PLUTO, raw-grid or other reader's field reference, or a FITS cube
  whose axes are X, Y and Z: `physical_units.is_simulation_path`) whatever its
  histogram looks like, in the preview, the render session and the headset's
  reduced cube alike; the noise rule is not tried first.

On HCG 44 and WALLABY, about 70 % of the flux inside their SoFiA-2 source
masks stays above this threshold and 99 to 100 % of what is drawn lies inside
the masks; at 3σ only 17 % of what is drawn on HCG 44 does
(`validation/threshold_from_noise.py`).

The remote view starts with the backend's threshold, computed from a sample of
the full-resolution data (out of core, of its bricks). The Threshold field and
slider show it, and their range covers the cube's full-resolution values. A
cube still being read into the backend shows a threshold once the volume
appears and a final one when it is complete. Once the user moves the slider or
edits the field, that threshold is used and kept across Local and Remote.
Until then the desktop's own starting value is not sent to the backend.

## The default line mask

The default 3-D view of a cube with a declared spectral axis
(`declares_spectral_axis`) is drawn through a mask, not a cut (issue #755).
On faint line cubes the default cut of the two sections below can sit at about
7σ with the line emission entirely under it; a lower cut shows a fog (at 3σ about 0.1 % of the noise voxels pass), so no
single threshold on the raw cube can serve. What tells a line from noise is
what SoFiA uses, and `app/line_mask.py` does the same on the array the view is
built from (the preview, the render session's cube):

0. **Scale**: each pixel's spectrum is centred and divided by its own median and
   1.4826 x MAD (`pixel_noise`, from about 48 channels spread over the spectrum,
   the σ map averaged over 3 x 3 pixels; skipped under 24 channels). Without it
   the stripes of raised noise along a map's edge, which real maps have, light up whole columns of any global cut. It is the role of SoFiA's
   noise scaling.
1. **Clip** at ±3.5σ, so an isolated spike weighs no more than a faint line voxel
   and cannot pass once it is averaged with its neighbours.
2. **Smooth** with a 3-channel boxcar along the spectrum and a 3 x 3 boxcar in
   the sky, in slabs of 32 channels (temporaries a few channels deep).
3. **Cut** at 3.5σ of the smoothed cube's own noise (median and lower-side σ,
   `noise_threshold.lower_side_noise`: no symmetry test, so a cube whose
   emission fills much of the field still has a measure).
4. **Link**: label the 6-connected components (`scipy.ndimage.label`; only the
   voxels set are read afterwards) and keep those big enough to be emission.
   How big depends on the cube. Smoothing turns a noise peak into a blob:
   independent voxels make blobs of a few voxels, noise that is smooth over an
   interferometer's beam makes blobs of dozens, and a fixed 24-voxel cut keeps
   hundreds of them (on a synthetic cube of pure noise correlated over a beam of
   about 5 voxels, 10 of 12 cubes got a mask; on a public 1.5 GB ATCA HI cube read
   at full resolution 467 components passed, the largest component of its
   negative mirror image having 242 voxels). The size is read from the cube: the
   same cut applied to the mirror image (the voxels below the median by the same
   amount) finds the noise's own components, as emission is not symmetric, and
   `reliable_size` takes the smallest size from which the noise makes at most
   10 % as many components of half that size as the cube has of that size (and
   at least 5 of them, or one 5 times the noise's largest). Where the noise makes
   under 60 components (a small cube, or a decimated preview) its tail says
   nothing about how big a noise blob can be (a tiny cube of correlated noise has
   one blob of a third of its voxels), the size cut gives nothing and only the
   height of a component decides (below). The size is never below 24 voxels. It
   is data driven, with no beam in the header.

   Two things keep the noise reference honest. A negative component whose
   deepest voxel goes further than `sqrt(2 ln N) + 1.5` sigma (N the voxels of
   the cube, what that many independent Gaussian voxels reach) is structure, not
   noise (absorption against a continuum source, the bowl round a source of a
   cube without short spacings), and is left out of the noise's components; one
   absorption feature, bigger than any noise blob, would otherwise veto the
   emission beside it. A positive component that deep is emission by its height
   alone, at any size from 24 voxels up, if it is also twice as deep as the
   deepest negative component (noise is symmetric: a heavy-tailed one reaches as
   far on both sides). Both read only voxels away from the
   cube's faces (the boxcar repeats the end voxels, which raises the noise
   there). In unit noise the deepest interior voxel of the smoothed cube stays
   within 0.7 sigma of `sqrt(2 ln N)` (correlated noise included).
5. **Scales**: steps 2 to 4 are repeated with boxcars of (spectral x sky) 3 x 3,
   5 x 5 and 9 x 7 and the mask is the union. A faint extended line is lost in
   the noise of a 3 x 3 x 3 average and stands out in a wider one; a wider
   average also draws a fringe of noise along a source's edge, so a voxel found
   only at a wider scale must also be 1.5σ of the base scale's noise above its
   median there.

The mask is on the grid of that array. The kept voxels are drawn with their
own, unsmoothed values; the view starts at the 5th percentile of the kept
voxels (never below the noise's median: the mask selects, not a cut), and the
colour range runs from there to the 99.9th percentile of the kept voxels, each
limited to the larger of its two spectral neighbours so a spike that lands on a
line does not stretch it. On a faint line the bulk of the kept voxels sits at a
few σ, and a range that starts at the median leaves it at the dark, transparent
end of the colour map; on a bright line the 5th percentile is under the median
and the start is unchanged. Nothing is returned (the plain view stays) for a
cube with fewer than 8 channels, no measurable noise, or no connected emission
that clears the size cut.

Measured on public cubes (Local preview or the cube as is):

| cube | kept voxels before, after | components before, after |
|---|---|---|
| HCG 44 HI (700 x 700 x 158) | 22,098, 37,494 | 117, 11 |
| WALLABY HI (196 x 280 x 109) | 52,676, 80,843 | 13, 9 |
| ATCA HI at full resolution (1046 x 952 x 398) | 44,890, 30,368 | 467, 7 |
| ATCA HI, the preview (every 3rd voxel) | 1,954, 1,715 | 20, 2 |

HCG 44 against the SoFiA-2 mask of the same cube: recall 0.44 to 0.76,
precision 0.84 to 0.85 (Dice 0.58 to 0.80); against the published mask of Serra
et al. (2013), recall 0.19 to 0.36 and precision 0.86 to 0.98. In the ATCA cube
the negative and the positive components below about 130 voxels (preview) are as
many as each other, so the preview of that cube holds one or two sources clear of the
noise (one of them most of the voxels), and the mask shows those; the view is
not empty because the cut is strict but because the cube is. Local and Remote
reach the same decision on HCG 44, WALLABY and ATCA at every preview stride
from 2 to 5 (a mask in both); a decimated preview is smoothed on its own coarser
grid, so its mask covers more extended faint emission than the full-resolution
one at the same voxels (28 % to 78 % of its voxels fall in the full mask, 66 % to
100 % of the full mask's decimation is found).

Synthetic checks (`tests/test_line_mask.py`): a line of 2σ peak under 9000
spikes of 5 to 60σ is the whole mask and no spike is in it; Gaussian and
heavy-tailed (Student t, 3 degrees) noise give none, and so does noise smooth
over a beam of up to 7 voxels (200 cubes of 2 M voxels, 144 correlated
Student-t cubes and 2,000 cubes of 2 k to 300 k voxels, none with a mask);
absorption beside an 8 sigma source does not remove the source; a 2 sigma source
kept in every 3rd and 5th voxel of its cube; a 0.9σ line 12 channels by 25 pixels wide is
missed by the 3 x 3 x 3 scale and found by the wider ones; a compact source of 200σ
is kept; for a 9σ line the mask holds 97 % or more of what the plain threshold
shows and more voxels; a stripe of 4x noise stays dark.
On real cubes of 40 to 77 M voxels it costs 2 to 3 s in one thread (three scales
and the mirror image; the preview's read and compression cost several seconds),
14 s on the 396 M voxels of the ATCA cube; the stripes of raised
noise at a map's edge that fill a plain threshold's view are absent from it.

Limits: smoothing three channels and three pixels dilutes lines narrower than
that, and a source one voxel wide (a bright unresolved point in one channel) is
clipped and then removed by the link. A decimated preview is smoothed on its
own, coarser grid. Negative structure that is not noise (the bowl round a source
of an interferometer cube without short spacings) enlarges the noise's own
components and so raises the size cut, which is the safe side. In a decimated preview, where the noise makes under 60
components, a deep absorption feature of the size of a noise blob (a compact,
strong one) is not told from a heavy-tailed field's patch and raises the height
the emission beside it must reach: a 2 sigma source with a -4 sigma absorption of
4 voxels' width has a mask in the full cube (Remote) and none in the preview at
every 3rd voxel (Local). Absorption big enough to be told from noise, and a
preview with too few noise components to tell anything (every 5th voxel), do not
have this. The *Default mask* switch and the threshold are then the user's. The mask is a default view, not a source finder
(SoFiA's reliability and its own tools are in Sources & Kinematics).

Through the mask the opacity ramp starts from a floor of 0.4 at the threshold
instead of 0.25 (`MASKED_OPACITY_FLOOR` in `render_session/_common.py`,
`kMaskedOpacityFloor` in `DefaultMask.h`; a test on each side holds the two
together), and the range's top is the 99th percentile of the kept voxels
(`_RANGE_HIGH_QUANTILE` in `line_mask.py`). The excluded voxels hold a value
the ramp keeps closed: a threshold at the minimum, where they sit (Composite,
MIP), is taken a millionth of the span above it, and in a minimum-intensity
projection the opacity is closed above the data as before. With the mask on and
a threshold the user has not typed (or carried from a fixed range or a
surface level of another output), the threshold is the mask's start value in
every blend mode; a threshold the user set is never replaced.

Local and Remote use the same function: the preview answer carries the mask
(`default_mask` of [`POST /v1/cube/preview`](../backend-api/cube.md#post-v1cubepreview)),
the render session computes it on the cube it holds in memory and draws the
volume through it (the voxels outside the mask take the cube's minimum in the
volume's own array; the slices read the cube). A cube streamed in by the
shared-memory reader (chunked, 256 MB to 6 GB) gets its mask once it is
complete, from every `stride`-th voxel (`line_mask.preview_stride`: the
desktop's preview rule for its 100 MB target), by the same function and on the
same grid as the local preview, so both decide alike (blanks are -0.0 in the
shared cube, drawn as 0, and NaN again in the copy the search reads). It runs on its own thread while `levels` stays pending,
once per session. The mask stays on that coarse grid (`StridedMask`) and is
written a slab of channels at a time, each voxel taking the nearest sample, so
no cube-sized mask exists. The shared cube is the volume's array and the slices
read it, so while the mask is on the volume is drawn from a copy through the
mask, and the copy is released when it is switched off.

A cube above 6 GB is drawn from its brick pyramid and gets the same mask. The
search runs once per session on a strided read of the pyramid's level 0 (every
`stride`-th voxel along each axis, read a tile of bricks at a time, so the file
is traversed once and a few tens of MB are held beyond the 100 MB result): the
grid of the local preview, so both decide alike. A coarse level is not used: it
is the mean of `2**level` voxels per side, with less noise than the preview's
samples. The mask stays on the preview grid (`StridedMask`). Each block of the
view is masked when it is uploaded, in a copy of the block (the block cache
stays unmasked, so switching reads nothing from disk): a block's voxel *i* is
centred at `origin + i * spacing` in level-0 voxels, and takes the mask of the
nearest cube voxel, the ghost samples included. The coarse proxy (outline,
isosurface) is masked the same way. In a minimum-intensity projection and on the
log scale the excluded voxels take the same values as in core (above the data
with the opacity closed there; the log10 floor). The copies live while the mask
is on and the block is shown; no cube-sized array is made. Switching the mask,
the scale or the blend mode makes the shown blocks again from the cache.

What a client does with it: asks the preview with `default_mask: true`; draws the
volume through the mask (the voxels outside it transparent, whatever the
threshold) with the view's threshold and colour range from the answer's
`default_mask`; offers one *Default mask* switch among the 3-D controls; on
switching off, takes `plain_threshold` and `plain_range` and draws the cube
as before; keeps a threshold or range the user typed, whichever view is shown.
A remote view sends `set_default_mask` and reads the new `levels`. After a
full-resolution fetch the mask of the preview is repeated over the cube's voxels
(each preview voxel stands for `factors` cube voxels).

The desktop (`DefaultMask.h`, `vtkWindowCube_DefaultMask.cpp`) draws the local
volume from a copy of the displayed cube in which every voxel outside the mask
has the value the NaN blanks have (transparent in the opacity function); the
copy is for the volume mapper only, the 2-D panes, the picker and the
statistics read the cube, and the copy is released when the switch is off, the
view is Remote or the data are replaced. The Local isosurface is of the same
voxels (issue #1101): its request carries the preview's mask and grid
(`mask` of [`/v1/products/isosurface`](../backend-api/products.md)), and a
surface computed on the client from a loaded region masks its copy of the cube. The mask is mapped to the displayed
grid per axis by the nearest preview sample (`Sampling::index`), so it is also
repeated over a full-resolution cube or a region. Blocks refined from a finer
pyramid level (automatic refinement and Refine Selected Box) go through the same
mask: each block sample takes the mask voxel its cube position falls in
(`applyMaskToBlock`), the pieces of the preview around the box are cut from the
masked copy, and the blocks are masked copies, so the block cache keeps what the
backend sent and a view without the mask reuses it. Turning the switch makes the
set on screen again from the cache (`refreshLodMask`).
In MinIP the ray takes the smallest value before the opacity, so a voxel outside
the mask holds a value just above the data instead (the opacity is closed
there): a value below the data would win every ray that crosses an excluded
voxel. Composite and MIP keep the value below the data. Back in Local, a started
(not typed) threshold and colour range are taken again from the preview's mask.
The colour range the mask or the plain view started is remembered as a default
(not typed) so the switch can replace it; a range typed in the LUT editor never
is replaced.

A switch of the unit shown (*Show as*, or a simulation's physical units) also
reads the preview again, but derives nothing from it: the threshold, the colour
range and the stretch on screen are multiplied by the unit's factor and kept, so
the volume looks the same (`previewRange` in `DefaultMask.h`).

**The scale it opens on.** The kept voxels are mostly faint: on HCG 44,
WALLABY, a polarimetry demo and a CHIMPS 13CO cutout the median kept voxel sits
at 0.06 to 0.29 of the Linear colour range (Inferno nearly black), at 0.25 to
0.54 under a Sqrt stretch (the colour at a fraction t of the range is the map's
at sqrt(t)). A cube that opens through its mask (Local, and a remote session
that has the mask, whenever it arrives) opens its 3-D scale on Sqrt:
`fields::defaultScale(min, max, throughMask)` in `FieldOverlay.h`, the rule
that takes Log for a positive field of three decades, called by
`chooseDefaultScale`; the colour range and the opacity floor are those of the
mask: the new stretch is built over the range on the view (`restretchRange`),
so Local, which takes the range first, and Remote, which takes the scale first,
open alike. A scale already set (typed in the LUT editor, carried by a series, set by
a linked view) is kept, and a cube without a mask keeps Linear (its colour range
is the data's own, and its median emission voxel is at 0.23 to 0.34 there). A
remote session whose mask turns up after the first answer takes Sqrt then
(`adoptMaskedDefaultScale`), unless the scale was set meanwhile.

## Spikes against emission

Some cubes have noise made of isolated single-channel spikes. The cut above
is a number of noise voxels, and the colour range is the data's minimum and
maximum, so on such a cube the first view is a fog of dots and the colour map
is spent on the spikes. The backend (`app/noise_threshold.py`,
`structured_defaults`) tells emission from a spike by the voxel's neighbours
along the spectral axis: a line fills several channels, a spike has none.

- It reads small 3-D pieces of the cube, because the flat samples above have
  no neighbours: the level-0 bricks (pyramid and out-of-core sessions), or
  triples of consecutive channels spread over the spectrum with a stride in
  the sky (`array_pieces`, about 8 million voxels, read from the file in part).
  The threshold of the previous section is still measured on the flat sample,
  so a cube without spikes gets exactly the value it always had.
- A voxel is connected when a spectral neighbour stands 2σ above the median
  and at least a quarter of the voxel's own height there. The cut is raised
  only when more than 40 % of the voxels above it are isolated and they are
  more than five times the noise voxels it expects; it becomes the lowest cut
  (steps of 0.25σ) at which at most 40 % of the voxels above it are isolated
  and at least ten connected ones remain. Spikes as frequent below the median
  as above leave nothing to protect (the connected voxels must outnumber
  their mirror image twice over), and the cut stays. A cube whose connected
  voxels are too few to survive a higher cut keeps its cut as well.
- The colour range (`default_range`, in the preview and in the `levels` of a
  render session) is given only where isolated voxels above the cut are many
  times the noise voxels it expects and the brightest of them is above the
  brightest connected one: from the median less 5σ to the 99.9th percentile of
  the connected voxels, never wider than the data's range. A compact bright
  source, or Gaussian noise, gives no range of its own: the data's minimum and
  maximum stand, so a source is never saturated. The desktop applies it as the
  Min and Max of the volume's colour map, unless one was typed.
- The rule applies to cubes whose third axis is declared spectral by its CTYPE
  (FREQ, VRAD, VELO, WAVE...; `declares_spectral_axis`), never to a simulation
  volume, a velocity field, AMR or a VBT table, where neighbours along that axis
  are not channels; and only with at least three channels. The search for the
  cut runs over a grid that grows geometrically above a few σ, so it is bounded
  whatever the amplitudes. The pieces read are always bounded (a cube with fewer
  than three channels is not read for structure).
- The same rule gives the preview of the desktop, the threshold and range of a
  render session, and the `default_threshold` of the VR page's reduced cube.
  Bricks differ from channel triples, so the values agree to a few per cent,
  not to the digit, from different samples.

Limits: a pair of adjacent spikes, or a spike on top of a line, counts as
connected; spikes whose amplitude reaches the line's leave no cut that shows
the line and not them, and the cut stays; bright pixels along the edge of the
field (all channels high) are connected and are not told from emission.

## Preview sampling

A preview is normally every N-th voxel along each axis (N = 4 by default).
When the cube already has a [brick pyramid](../design/brick-pyramid.md#the-desktop-preview-from-the-pyramid),
the preview is read from it instead: each voxel is the mean of the N × N × N
block it stands for, so thin or noisy structures do not flicker or vanish
between preview sizes, and the cube's file is not read. Opening a cube never
builds a pyramid just for the preview. With a pyramid the preview stride is
rounded up to a power of two (8 rather than 7). Picks, the lasso, regions, the
headset clip and the kinematic model are placed with the preview's own
sampling: a block mean stands for the centre of its block, half a block from
where every N-th voxel would put it.

## Level-of-detail refinement

About 200 ms after the camera stops moving (a drag paused with the button held
counts as stopped only after 3 s), the viewer works out the part of the cube in
view, how many cube voxels one screen pixel covers at the focal point, and the
pyramid level that matches. When the budget cannot hold everything in view,
the part around the focal point is refined. Blocks are read in the background
and the view changes only once all have arrived. Blocks already read stay in
memory, up to twice the detail budget, until another cube (a new preview, a
region, the full resolution) is shown or the window closes. Picks on a refined
part land on the finer voxel drawn there.

A refined box (*Refine Selected Box…*) is the chosen box rounded outward only
to the level's samples (at level 2, multiples of 4 voxels). A box larger than
the budget allows at any level finer than the preview is refined around its
centre. Level 0 is read from the cube's file and needs no pyramid; coarser
levels come from the pyramid when it is ready, otherwise from every 2^l-th
voxel. Box and preview share one colour map, threshold, scale and opacity and
meet without seams in perspective; in a parallel projection along an axis, a
face exactly on a pixel column can show as a faint line.

Measurements: rotating a refined view costs one ray-casting pass per block. In
an offscreen 2200 × 1400 view on an Apple M5 Max it ran at 64 frames/s with 7
volumes (one fine block), 29 with 14 and 23 with 17. On the 2048³ PLUTO
density, a settled view of seven 256³ blocks was read by a local backend in
0.4 to 1.3 s, and a level-0 box of 512 × 512 × 256 voxels (275 MB) took 2.9 s
from the click to the refined view.

## Whole-cube statistics

The *3D cube* rows in *Inspector ▸ Properties* come from a background scan of
the file by the backend, without loading it into the viewer. For a cube shown
as a preview, Min and Max come from its brick pyramid when one exists (exact
for single-precision data), the Mean from a coarse level, and the other rows
from a sample of about 4 million voxels; without a pyramid every row comes
from that sample. Until the scan lands, the rows show what the grid on screen
measured when that grid is the whole cube.

## Isosurface

The surface is extracted on the backend (`vtkFlyingEdges3D`) from a sampled
grid of at most 256³ voxels (each axis sampled on its own, so a cube with few
channels keeps them all) and coarsened while it has more than 4 million
triangles: a 512³ simulation field takes 1 to 2 s. See
[Isosurface API](../backend-api/isosurface.md).

## Remote rendering

The dataset-open response carries `server_side_rendering_available`; a
CPU-only backend, or a macOS backend with no window server, reports false and
the desktop disables the mode. Up to 6 GiB (`VISIVO_RENDER_OUT_OF_CORE_BYTES`)
the backend loads the whole cube; a larger one is drawn out of core from its
[brick pyramid](../design/brick-pyramid.md#rendering-from-the-pyramid). Building
the pyramid the first time took about 45 s for a 23 GB cube on PLEIADI-GPU.

With the JPEG transport the backend sends a frame whenever the view changes, a
few frames ahead of the client's acknowledgements, and lowers the volume's
quality while the camera moves, aiming at about 25 ms of GPU time a frame; on
release it sends a full-resolution frame. Each remote view renders in its own
process, spread over the machine's GPUs in turn. A 2 GB cube on a V100 node
behind an SSH tunnel rotated at about 28 frames/s.

At most `VISIVO_RENDER_MAX_SESSIONS` views (8 by default) render at once,
cubes and 3-D catalogues together. Further requests queue first come first
served (a user with no remote view goes first); the queue's wait limit is
10 minutes unless the operator changes it. A view switched to Local keeps its
session, but while others wait the backend may give that slot away.

Regions on the cutting plane are drawn by the backend on its own plane, placed
by the same rule as on the desktop (cube pixel *i* of the slice is where the
volume shows that pixel, on a strided or block-mean preview as at full
resolution), against the volume with the backend's depth buffer, labels on
top, and hidden while the view is dragged. See
[Server-side rendering](../backend-api/render.md).

## Picking a spectrum in 3-D

The pick follows the blend mode. MIP and MinIP return the brightest and
faintest voxel on the ray; the renderer interpolates linearly, so the extremum
of the interpolated ray can differ from that of the voxels it crosses in
marginal cases. Composite has no single producing voxel, so by convention the
pick returns the first voxel at or above the opacity threshold (the front
surface). The isosurface returns where the ray meets it; the cutting plane, the
voxel under the click. With the 3-D rendering layer off, or a click on empty
space in isosurface mode, nothing is returned.

The plotted spectrum is the full profile at the hit sky position; the status
bar names the channel the ray hit. Looking down the spectral axis the ray
crosses channels and the maximum is the line peak; looking side-on it crosses
sky positions at roughly fixed velocity.

## Live probe on a preview

On a cube shown as a decimated preview the probe asks the backend for the
line of sight at full resolution (`POST /v1/spectral/probe`). One request is in
flight at a time; only the last pixel the cursor reached is asked next, and a
reply for a pixel the cursor has left is dropped.

## Several fields of a simulation in one view

User reference: [Several variables in one view](../../user/reference/pluto-output.md#several-variables-in-one-view).

A PLUTO output or a VBT volume opens one variable per window, each its own
backend dataset. *Add Field…* opens a sibling as another dataset in the window's
session (refused unless its grid is the same) and draws it with the window's own
field.

- **Slice.** The window reads one plane of each added field with the same route
  and the same longest side as its own (`/v1/cube/slice`, along the slice axis),
  keeps six per field, maps each through its own lookup table (clamped to the
  table's range first) and combines the colours on the slice's grid with
  `FieldOverlay.h`: "over" weighted by opacity for *Layered* (a field above the
  first is made transparent where it is at or below its lower limit, or below
  a typed threshold: `clearBelowLimit`), the image
  viewer's own sum (`LayerBlend.h`, the *Blend* mode there) for *Additive*. *Split* and *Mirrored* map
  output columns to a field and a slice column (`splitLayout`, `splitSource`):
  mirrored about an axis at column *s* the picture is twice as wide as the part
  right of the axis, and its right half sits at the slice's own pixels, so
  everything placed in plane pixels still lands; the pane is framed on the
  picture. The picture is one RGBA image in the slice's image stack above the
  window's slice, which it hides while it is on.
- **Panes with another variable.** A pane that shows another variable of the run (a
  `Pane2DView`) takes added fields too, each pane with a list of its own
  (`PaneFields.h`: which pane Add Field goes to, what it offers, which variables the lists
  keep read, the layout tokens). The same layout carries each field's look by name, in a
  separate `viewLooks` token per slot (`NamedLook`: name;colourMap;scale name;gamma;opacity,
  the pane's own variable first; a missing token is an older layout and an unknown map falls
  back to the default). Min/Max are not saved. The pane's own variable's look goes into the
  by-name look store (`m_variableLooks`) that applies it when the pane is mounted; the added
  fields take theirs when they are made. The window's own view (slice and 3-D box) is saved
  with the same tokens in two keys of its own (#837): `mainFields` (the names, in the
  compositing order, `m_fields`) and `mainLooks` (`encodeMainLooks`: the slice's colour map
  and stretch under the reserved name `@main`, then the fields' looks). Both wait in
  `m_pendingMainFields` / `m_pendingMainLooks` until the run's list is here
  (`resolvePendingMainFields`, called from `resolvePendingPaneFields`); the slice's look is
  applied at once and pins its stretch (`m_sliceScaleSaved`) so the volume's default log does
  not replace it. Its cards are `movable` like a pane's, and `reorderMainFields` reorders
  `m_fields` (`reorderNamed`, shared with the panes), then redraws the composite, the 3-D
  cast and the bars. A series carries the same tokens through its layout. The picture is
  made by the same code as the slice's
  (`FieldComposite.h`: `composeLayers`, one table per field, one `VolumeColorbar` per layer
  stacked beside the picture by `showLayerBars`), over the pane's plane through the pane's
  own table, and handed to the pane (`Pane2DView::setComposite`), which hides its own bar
  and frames the picture. The pane keeps only the look of each added field
  (`PaneFieldState.h`, a `FieldLook`); the field's dataset and planes are the window's
  record of that variable (`SimField`), read once for however many panes use it and let
  go with the last (`PaneVariables.h` `reconcile`, which counts the lists). The 3-D box
  is not touched. The cards are dragged to reorder like the image window's layer list
  (`FieldCardModel`: `beginMoveRows`, so the selection stays on the card; `canMoveCard` keeps
  every card with `movable == false`, the pane's own variable, on its row). A move reaches
  the window as `onOrderChanged` -> `reorderPaneFields` (`PaneFieldState::reorderTo`, the same
  sort a restored layout uses), which redoes the composite and saves the layout. Selecting a
  card waits for the mouse release (a press that rebuilt the section would delete the list
  under the drag); after a drag, dropped or cancelled, `FieldCardListView::onDragFinished`
  selects the card that was dragged.
- **3-D box.** Each field's voxels are read once with the route the cube was
  read with: the preview at the stride in use, or the box of the full-resolution
  cube. The result must have the dimensions of the cube drawn, or the field is
  refused (a preview sampled another way, a cropped region); it takes the cube's
  origin and spacing. The fields are volumes of one `vtkMultiVolume` and one
  `vtkGPUVolumeRayCastMapper` with a port each, the window's own cube on port 0
  with its property shared, so the window's threshold and colour map still apply.
  VTK's multi-input cast composites front to back with each input's functions;
  it has no MIP and no cropping, so the box shows a sum only. A field's opacity
  curve is the window's (`fillRampOn`: the same knots, on the field's scale),
  starting at the 95th percentile of its voxels, scaled by its opacity. When the
  window's cube is replaced (preview to full grid) every field is read again on
  the new grid. The headset, the refined box and the remote renderer keep the
  window's own field only.
- **Memory.** At most three fields in a view; planes are a few per field, voxels
  one cube of the displayed size per field.
