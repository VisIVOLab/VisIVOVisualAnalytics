# Ray-traced particles

Ray-traced particles draw a table of points as a continuous medium: each
particle is a Gaussian cloud of light as wide as its smoothing length, and the
light along each line of sight is summed in floating point, then graded into a
picture by a tone curve. Use it for figures, talks and movies of a simulation
snapshot or a catalogue; the analysis view of the 3-D catalogue viewer stays as
it is. Turn it on with the *Ray-traced light* check under *SOURCE
REPRESENTATION ▸ Shape* in a point table's window (a VBT point table, a
Cartesian or sky catalogue).

## In the window

*Ray-traced light* replaces the 3-D view with the ray-traced one, drawn from
every row of the table on this machine's GPU, and shows its settings in a
*RAY-TRACED* card. The shape, scale, render budget, size column, labels and
scene card are greyed out until the check is cleared.

- Drag to turn, Shift-drag or the right button to move, scroll to zoom. `r`
  (no click on the view needed) fits the data again, keeping the direction you look in.
- The camera starts from the 3-D view's, and the 3-D view takes it back when
  the check is cleared.
- The *VISUAL ENCODING* colour column and map, and the *FILTERS*, set the
  particles' colours and which rows are drawn. A colour value that is blank
  (NaN) is drawn in the map's NaN colour, dark red, as on saved stills. The
  light of overlapping particles adds up, and dark red is faint, so blank
  particles mixed in among coloured ones only tint the picture; a region of
  blank particles alone shows dark red.
  Changing the map, range or scale recolours the particles already on the GPU
  without loading them again.
- While the particles are prepared for the first time, a panel covers the
  view. Later changes that need new particles (size, filters, light) keep the
  current picture on screen and turnable, with a small badge in the top-right
  corner until the new particles arrive. If preparing fails, the panel or the
  badge says why. The long part of preparing a big table is the search for each
  particle's neighbours, which sets its size: it is kept for the same rows, so
  switching between *Ray-traced light* and *Projected map* does not search again
  (only the first of the two takes the full time).
- Above 8 million rows an even sample is sent to the desktop, each particle
  carrying the light of those it stands for. With a distant backend and a
  large table, *View ▸ Rendering ▸ Remote (GPU on backend)* is the better
  choice.
- Without a GPU view on this machine, the backend draws a frame each time the
  view stops moving.
- A backend older than the client has no ray-traced views: the check clears
  itself and the status bar says the backend needs updating.

## Settings

The card shows the main settings; *More settings* opens the rest.

| Setting | What it does |
|---|---|
| *Mode* | *3-D light*: particles emit (and optionally absorb) light, in perspective. *Projected map*: the column of density along each line of sight, without perspective, as cosmological simulations are usually shown. |
| *Light* | The column a particle's brightness comes from; *log* when the column holds a logarithm (LogMass, LogD). *Same for all*: every particle alike. Rows with no usable value (blank, zero or negative, or a logarithm of −∞) are not drawn. When the column holds two populations tens of decades apart, as gas and stars in one table, the larger one sets the brightness and the other is capped at its brightest; filter by type to see either one on its own. The view says how many rows were dropped or clipped, in a note at its bottom left (hover it for why), and in the status bar and a still's summary. When the table has a type column (`type`, `ptype`, `PartType`) and the clipped rows come from two populations, the note offers *Show type 0 only* (gas, in Gadget's numbering). It adds type = 0 to the filters the view is drawn with, in place of any other condition on that column; edits to the filter list not yet applied stay there, with the new condition, for their own *Apply*. |
| *Contrast* | The light raised to this power. Above 1, diffuse particles fade and dense structure stands out; try 1.5 when a gas looks foggy. |
| *Exposure* | Stops over the automatic exposure (the 99.5th percentile of the lit pixels); +1 doubles the light. |
| *Colour by*, *Map* | A projected map's colour: *Density*, *View's colours* (the colour column averaged along each ray) or *Velocity dispersion* (needs VX, VY, VZ columns). The colour chosen in the points window colours the ray-traced view too; *Speed |v|* (offered when the table has VX, VY, VZ) is √(VX² + VY² + VZ²) in the table's velocity unit, as in the points window, and its colour bar names that unit ("Speed |v| (km/s)"), in *3-D light* and in a projected map alike. |
| *Size* | Each particle's width: a smoothing-length column (*hsml (smoothing length)*), or *From neighbours (visual smoothing)*, half the distance to its N-th nearest particle (N = 32 by default); *×* scales it. The gas of a Gadget snapshot starts with its smoothing lengths: they are the simulation's own and need no search, which takes minutes on a large snapshot. The neighbours stay available, and the search is kept in the workspace for the next view (up to 2 GB, `VISIVO_NEIGHBOUR_CACHE_GB`). Any other column called smoothing length (the stars', a catalogue's, another format's) is available in the list but not chosen for you, because what it means (the kernel's support or h) is not verified. In *3-D light* a particle sized by smoothing lengths is the Gaussian that has the same projected width as the SPH *Kernel*, not the kernel's whole support, and the point view's splats of smoothing lengths are the same widths. **Set the *Kernel* to the one the simulation used**: a snapshot's header does not say, and *Automatic* takes it from the run's parameters or compile options only when they name a Wendland kernel, otherwise it assumes the cubic spline. A run that used Wendland C6 drawn as the cubic spline has Gaussians about 1.3 times too wide. The kernel and where it comes from are written in a projected map's FITS header (`KERNEL`, `KERNSRC`). The neighbours come from the whole table, beyond the faces of a box, sphere or coordinate filter, and across the faces of a periodic simulation box (a cosmological Gadget snapshot's), so the particles at a cut's edge are not drawn larger than the others. A filter on any other column chooses which particles count as neighbours. *Periodic box* (under *More settings*, for a snapshot whose box is periodic, on by default) lets the neighbour search wrap across the box's faces; off, the faces are edges. |
| *Measures* | *Per particle* (a mass, a luminosity): a particle sends the same total light however wide it is. *Density*: a ray sees the column it crosses. A density read as *Per particle* often gives the clearer picture, because large particles in voids stay dim. |
| *Absorption* | Grey absorption, as the optical depth reached where the light is brightest. 0 is emission only; 1 or more lets dense regions hide what is behind them. Only in stills and movies; the GPU view shows emission only. |
| *Slab*, *Range* | A projected map's thickness around the focal plane, in the table's units (*Everything* by default), and the decades of density its brightness spans (*Automatic* by default). A projected still whose *Size* is an SPH smoothing length (a Gadget gas's HSML) draws each particle with the cubic spline integrated along the line of sight, as SPH codes do. Its support is the smoothing length. Other sizes keep the Gaussian of the 3-D view. |
| *Curve*, *Stretch*, *Gamma*, *Saturation* | The tone curve of a 3-D render. *Asinh* and *Logarithmic* lift faint light (more with a higher stretch), *Exponential* compresses the bright, *Linear* does neither. |

The analysis view's Gaussian splats keep the same brightness whatever the
number of particles, but they are a picture, not a measurement: use a
*Projected map* for numbers.

## Visual smoothing and SPH reconstruction

The particle views draw a particle in three ways, and only the last gives
numbers.

| View | Each particle is | What it is |
|---|---|---|
| *Points* | a point | the discrete particles |
| *Gaussian splats* of the 3-D catalogue window | a Gaussian: *Splat width* *Uniform* (the mean spacing), *Smoothing length* (the table's HSML) or *From neighbours* | visual smoothing (Gaussian, uniform or adaptive width) |
| *Ray-traced light*, 3-D render with *Size* From neighbours or another column | a Gaussian as wide as half the distance to its N-th neighbour, or as the column says | visual smoothing (Gaussian, adaptive width) |
| *Ray-traced light*, 3-D render with *Size* a smoothing-length column (HSML) | the Gaussian of the same projected width as the SPH kernel | SPH reconstruction (kernel width, 3-D light) |
| *Ray-traced light*, projected map with *Size* a smoothing-length column (HSML) | a cubic spline integrated along the line of sight, support the smoothing length | SPH reconstruction (kernel, physical units) |

The caption under the colour bar follows the *Size* alone, not the view's mode
or colouring: smoothing lengths read *SPH reconstruction*, anything else *visual
smoothing*. For a view sized by smoothing lengths it also names the kernel and
where it comes from, for example *kernel: cubic spline M4 (assumed)* when the
snapshot states no kernel, or *kernel: Wendland C6 (from the run)*. A kernel you
choose in the panel is named at once (*kernel: Wendland C4*); the automatic one is
named when the backend answers. The caption stands under the colour bar's title,
in the strip beside the picture, as soon as the sizes are known and before any
still is rendered. With *Colour by* *Single colour* there is no bar, and the same
caption stands alone in that strip, in the live view and in the saved still, in
two rows (how the particles are drawn, then the kernel). In a narrow pane (two or
four panes side by side) the strip takes at most a quarter of the pane: the caption
wraps into shorter rows, then the colour bar keeps only its strip and three labels,
and in a very narrow pane nothing is shown. When the strip changes width, for
example when a pane's colour changes to *Single colour*, the picture is drawn again
for the new size. It is never drawn over the picture. The *Colour bar* check hides it with the bar.

A visual smoothing spreads each particle over a Gaussian so that a few
million points read as a continuous medium. Its brightness is the number of
particles, weighted so that it does not depend on how many are drawn; it is
not a density in any unit. An SPH reconstruction estimates the field itself,

ρ(x) = Σᵢ mᵢ W(x − xᵢ, hᵢ),

with W a normalised kernel of support hᵢ, the particle's smoothing length. The
projected map integrates it along the line of sight, so its two planes are a
surface density in M☉/kpc² and a mass-weighted mean in physical units (see
*Save Light…* under Output). Only these are quantitative. Smoothed slices and
gridded cubes of the same estimate are planned. Neither the splats nor the 3-D
render are measurements, whatever their widths.

The colour bar says which one a view is: its second line reads *visual
smoothing (Gaussian, uniform width)*, *visual smoothing (Gaussian, adaptive
width)* or *SPH reconstruction (kernel, physical units)*; a table without
physical units (a generic table, whose densities stay relative) reads *SPH
reconstruction (kernel, relative units)*. A saved FITS carries the same words
in its `SMOOTH` keyword.

### Splat width

With *Gaussian splats*, *Splat width* in *VISUAL ENCODING* chooses the widths:

- *Uniform*: one width for all, the mean particle spacing times the size
  slider. The spacing is that of the volume the particles occupy, so a
  clustered table (a zoom-in) starts with splats as small as its particles.
- *Smoothing length*: each particle's own HSML (a Gadget gas's), the same
  widths as the ray-traced view's *Size* column. It needs a table with a
  smoothing-length column.
- *From neighbours*: half the distance to the N-th nearest particle (N = 32
  by default, *Periodic box* wrapping the search across a periodic box's
  faces), as the ray-traced view's *From neighbours*.

The size slider scales the widths: at 100 they are the ray-traced view's. The
widths come from the whole table, however many rows are loaded, so a sample
and *Load all* show the same particle with the same width (a sample's splats
are wider by the cube root of the rows left out, as the uniform ones are). A
particle more than about 65,000 times narrower than the widest is drawn at
that limit, a little wider than it is, because the splat's weight has 8 bits
of range. Each
splat is given the weight of a uniform splat's light, so a pixel's brightness
should stay the projected number of particles whatever their widths or how many
are drawn. Adaptive widths follow the clumps: the light
of a dense clump falls on fewer pixels, so its core is brighter, and may
saturate, where *Uniform* spread it out. A larger size slider widens the splats
and brings it back down. Wherever the light of the splats adds up past white,
the pixel is white, in every mode and at any size.

The light was measured once, in an offscreen run of the viewer's own splat
setup (a throwaway program, not part of the test suite), reading the float
target the splats are drawn into. A splat
narrower than a pixel, sampled at the pixel centre, keeps its light on average:
isolated Gaussians of 0.1 to 4 pixels radius at random positions gave 97 to 99.5
% of the light they should, and a clumpy cloud of 200,000 particles gave
*From neighbours* within 2 % of *Uniform* at every size of the slider. Below
about 0.05 pixel a splat is seen in too few pixels to average (the light of the
cloud is right, a single splat flickers), and the 8-bit image rounds away about 5
% of a very faint picture in both modes. A choice the table cannot give (*Smoothing length*
without an HSML column, or a table not open on the backend) is greyed in the
list, with the reason in its tooltip. The
choice needs the table to be open on the backend (the widths are worked out
there, by the code that sizes the ray-traced view); it is also what *Remote
(GPU on backend)* draws, and it follows the panes' *Match rendering*.

*Box* draws the data's bounding box and *Colour bar* the colour scale (the
colour column in a 3-D render; the relative column density, or the hue's
quantity, in a projected map). The box is drawn over the picture; the bar stands
in a strip beside it, never over the data, and a saved still or frame has the
same strip added on its right.

## Output

The *Output* section renders the view as it is on screen, with its camera,
settings, box and colour bar. It is the last part of the ray-traced section in
the left column, which scrolls: with the *Catalogue* table open under the
window there is less room, and the column is scrolled to reach it. The product
list at the top of the column takes at most two fifths of its height and
scrolls on its own beyond that, so the controls always keep most of the room.

- *Size*: 720p, 1080p, 4K, 8K, a 2048 × 2048 square, *The view's shape*
  (the default in the points window and its panes, 1920 pixels wide), or
  *Custom…* for a width and height.
- *Render Still*: rendered by the backend from all particles, including
  absorption. It replaces the view until the view is turned; tone changes
  regrade it without rendering again. The still is shown whole: in the view's
  shape it fills the pane's picture area, in another size (1080p in a narrow
  pane) it leaves black bands, and the line under the buttons says so.
- *Save Image…*: the still as graded, as PNG.
- *Save Light…*: the light before the tone curve, as a floating-point FITS
  (red, green and blue planes). A projected map is saved as its density and
  its weighted mean. For a Gadget snapshot they are in physical units: the
  surface density in M☉/kpc² (the particles' mass, unless *Light* names
  another column), the mean in its own unit (K for the temperature, keV cm²
  for the entropy, km/s for a velocity dispersion), and the pixels in
  physical kpc. The header also gives the comoving pixel size, the redshift,
  h, a, the line of sight and the slab's depth. Other tables have no stated
  units, so their maps are relative.
- *Save Maps…*: the projected maps of the panes of a comparison (surface
  density, mass-weighted temperature and entropy for
  [Object maps](gadget-snapshots.md#maps-of-one-object-density-temperature-entropy)),
  rendered by the backend on this view's camera and depth, in physical units:
  one FITS per map and one PNG of the row with colour bars in their units, the
  redshift and a scale bar. It needs the style *Projected map*. If the backend
  cannot make them (it lacks numba, say), a message with its own words says so;
  a render, a still or a save that fails does the same.
- *Movie…*: the camera turns about the view, passes through keyframes, flies to
  the picked object or stays (see [Movies of a simulation](#movies-of-a-simulation)),
  with the still's exposure so frames do not flicker. The frames are rendered on the
  backend at the *Size* chosen (720p, 1080p, 4K, 8K, square, the view's shape, or
  a *Custom* width and height), whatever the size of the window, and the window
  stays usable. Encoded as MP4 (H.264) when `ffmpeg` is installed, otherwise saved
  as numbered PNG frames. It is the same size list and encoder as the cube viewer's
  [Export Movie](publication-output.md#export-movie).
- *Add keyframe (n)*: puts the view as it is now on the camera path of the next
  movie (Gadget snapshots).
- *Cancel*: stops a render in progress. Quitting the application also stops it
  on the backend.

### Movies of a simulation

*Movie…* asks how the camera moves:

| Camera | What it does |
|---|---|
| *Turn about the view* | An orbit about the view's up axis through its focal point (*Turn*, in degrees). A whole number of turns stops one step short of the start, so a loop does not repeat a frame. |
| *Pass through the keyframes* | The views put on the path with *Add keyframe*, in order, with a smooth path (a Catmull-Rom spline through the focal points; the view direction and roll turn together as one rotation, so two views with opposite up directions roll through a quarter turn rather than flipping; the camera's distance moves in its logarithm, so a fly-in feels the same at any scale; the movie starts and ends slowly). The dialog lists the keyframes and moves up, moves down or deletes them; *Add this view* adds the view as it is. Two are needed. Keyframes more than half a turn apart need one between them. |
| *Fly to the picked object* | From this view to the SubFind object picked in a catalogue of the session, framed by its radius as a double-click frames it (the first radius the catalogue has: R_200, R_500, …). |
| *Stay on the view* | The camera does not move; with the run's outputs and *The camera follows …* it follows the object. |

*Length* and *Rate* give the number of frames. Each frame can carry a *Title*,
the **redshift** of its snapshot (or, for an isolated run with no redshift, its
time) and a **scale bar in physical kpc**, a round length (1, 2 or 5 times a power
of ten) that is at most a quarter of the picture's height. The bar is measured at
the focal plane, so it is true for what is at the focus; the lengths are the
snapshot's own (kpc per code unit, with the factors a and h of that output), so it
changes from frame to frame as the run expands. A table that does not declare its
lengths in kpc has no scale bar. The box and colour bar shown on the view are drawn
on the frames too.

For a run with several outputs (the Snapshot Timeline card is showing) the dialog
also offers **The run's outputs**: one frame or more of each output, from one
output number to another, *Seconds per output* each, in the order of the run.
Only outputs that are whole and open with the particle type shown are used, so a
run still being written is filmed up to its newest complete output. Each output is
opened on the backend for its frame and closed again, one at a time, so a hundred
outputs do not stay in memory; the window is never held up and *Cancel* stops the
movie and removes the render.

**Following an object.** Pick a SubFind subhalo or group in a catalogue window of
the same session (one of this run's outputs) and tick *The camera follows …*. The
camera keeps its direction and distance and moves to the object of each output.
The object is found in each output, walking out from the output it was picked in
(up the run, then down it), and the movie says at its end which rule found it each
time:

1. **Most bound particle**: the subhalo of that output's catalogue that carries the
   same most-bound particle ID (the name of an object across outputs); refused if it
   lies more than ten search reaches from where the object is expected.
2. **Nearest object**: the catalogue object nearest to where the object is
   expected, within three of its radii, of a mass within a factor of four.
3. **Density peak**: the shrinking-sphere centre of the particles near where the
   object is expected, found on the backend (the same search as the profile
   centre), used when it lies within the search reach. It needs no catalogue.
4. **Coasting**: nothing found it, and the camera stays where it expected the
   object; the frames say nothing of it, the summary counts it.

Where the object is expected is its last place plus its last step, never more than
the search reach, so an object that moves across the view is followed. The
catalogue of each output is the one with the same number in the series of the
catalogue the object was picked in. A periodic box is handled (a position across
the box face is close), and the camera is aimed inside the snapshot's own range of coordinates, also for a box kept centred on the origin (coordinates from minus half the box). Most bound particle IDs are compared as whole numbers, so IDs beyond 2^53 are told apart. An object that merges is followed by its most bound
particle until the catalogue loses that ID, and then as the nearest object or the
density peak; this is a tracker, not a merger tree, and a merger tree is not read.

A 3.7-million-particle frame at 1920 × 1080 takes about a second on an Apple
M-series laptop.

The same renderer draws a point table in the headset when its style is
*Ray-traced* (see [VR](vr.md)).

## Starting points

- Gas coloured by temperature: *VISUAL ENCODING* colour the temperature column,
  Log scale, Min 10⁴, Max 3 × 10⁸ K, map *Glow*; *Mode* *3-D light*, *Light*
  the density, *Contrast* 1.5, *Size* N = 16 × 0.8, *Measures* *Per particle*,
  *Absorption* 1.5, *Curve* *Asinh*, *Stretch* 10.
- Cosmic web: *Mode* *Projected map*, *Colour by* *Density* with *Magma* (or
  *Velocity dispersion*), a *Slab* of a few tens of the data's units and a
  *Range* of 3 to 4 decades.

To draw several particle types of a snapshot at once, each with its own colour
map (gas, dark matter, stars, black holes), use **Several components** instead
of this view: [Several components in one picture](gadget-snapshots.md#several-components-in-one-picture).

Details: [Ray-traced particles: methods and implementation](../../technical/methods/raytraced-particles.md)
and the [rendering API](../../technical/backend-api/particle-render.md).
