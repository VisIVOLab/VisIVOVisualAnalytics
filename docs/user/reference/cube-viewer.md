# Spectral cube viewer

The cube viewer shows a 3-D FITS cube, usually two sky axes and one spectral
axis (frequency, optical or radio velocity), as a volume and as 2-D channels,
and holds the tools that work on it. It opens by itself when you open a file
the backend recognises as a cube (*File ▸ Open…*, or *Open…* in the Data Hub).
A viewer window opens at most 1600 × 1000 points (80 % of the screen when that is smaller),
centred on the screen of the Data Hub, or where you last left a window of its kind when that
place is still on the screen; zoom or resize it as you like.

For a walk-through, see [First steps](../use-cases/01-first-steps.md); for
moments and PV diagrams, [Moment maps and PV diagrams](../use-cases/03-moments-and-pv.md);
for regions, [Regions](../use-cases/04-regions.md).

## Layout

- *Panes*: one, two or four, chosen with the pane toggle above them. The ▾
  menu in each pane header picks what it shows: *3D View*, *2D Slice*, a
  spectrum, a moment map or another product. With two panes the "2" shows the
  split: two columns when they are side by side, two rows when stacked. Click it
  again, or tick *View ▸ Stack Two Panes*, to switch; the choice is kept with the
  layout. While a pane is maximised (*⤢*) the toggle reads "1", the one pane on
  screen; clicking "1" keeps that pane as the window's single pane, "2" or "4"
  bring the panes back in that layout, and *⤡* or *Esc* restore the layout it
  was maximised from. The 3-D catalogue window and the image window's panels
  do the same; in the image window, "1" ends the panels with that panel's layer as the
  one on screen. When a pane changes shape (the split switched, the window or a dock
  resized) the 3-D view keeps the whole box in view with the framing it had, and
  a camera you turned or zoomed keeps its orientation and relative zoom; the
  particle window does the same. The box is framed in the part of the pane
  that is not under the channel slider, in the local and in the remote 3-D view.
  The channel slider runs the whole width of the 3-D pane, as it does on the 2-D slice, and
  the colour bars stay above it; its spectral value ("120.38 km/s LSRK") is written with the
  digits a channel needs, the same text in both panes, so it is not cut.
  A window opens with one pane, the 3-D view. When you open the same file
  again it comes back with the panes you left it with; another file starts
  with the one pane again (the widths of the docks are kept for every file).
- *Spectrum row*: spectra open in a full-width row under the panes, not in more
  panes (see [Spectrum row](#spectrum-row)). The panes above keep their layout
  and widths; they only give the row its height.
- *Left dock*: *Session Data* (the cube's views and the products made from it)
  above the display controls: *DISPLAY* (titled after the active pane, for
  example *DISPLAY, 3D*), *LAYERS*, *SLICE ANIMATION*. A
  simulation volume adds *SLICE* (axis and position), *UNITS* (physical units,
  time), *TIME SERIES* (when the run has several outputs), *FIELDS* and, for an AMR cube, *AMR MESH*, because they decide how the
  data look. Every section has a ▼/▶ header that collapses it, in the left dock
  and in the Inspector alike.
- *Inspector* (right): information and analysis. *Properties* (the statistics,
  units and WCS, as rows with the label on the left and the values in one
  column), *Analysis* (the tools), *Parameters* (the
  armed tool's settings and the selected product's provenance) and, when
  available, *Copilot*. *View ▸ Inspector Panel* shows or hides it. Drag its
  left edge to widen it when a value (the beam, the unit, a path) is cut; the
  full text is in the tooltip.
- *Command bar*: the dataset path (▼ for recent datasets), the ⌘K search
  field, the *CUBE · W×H×D* tag (click it for the FITS header; *Edit…* there
  writes a corrected copy) and the backend chip. In a narrow window the path and the
  search field shorten; the full path is in the tooltip,
  and right-click ▸ *Copy full path* copies it.
- *Pane row* (above the panes: *1 / 2 / 4*, *Linked*, the link chips and the cursor
  readout): what does not fit moves into a *⋯* menu at the end of the row.
  The link chips give way to the cursor readout, which keeps the position and
  the value; narrower still, it leaves out whole fields (the channel first, the
  value and its unit last). The tooltip has the whole line.
- *Pane header*: in a narrow pane the qualifier beside the title is left out
  and *Auto / Local / Remote* becomes a drop-down.
- *Status bar*: the data state (*Preview*, *Loading full resolution…*, *Full
  resolution*), the WCS status (OK, repaired, degraded) and the *Sanity* badge
  (NaN fraction and metadata consistency). While a map or the PV diagram is
  the active pane it also says how that product was made, for example
  *Moment 0 · channels 1–512 · mask off*; hover it for the full recipe
  (*Inspector ▸ Parameters* has the same).
  A message the window posts (for example *spectrum recomputed at full
  resolution*) takes the room it needs on the left; the readouts that are
  in its way fold away until it goes.

⌘W (Ctrl+W on Linux and Windows) closes the window.

### Session Data

- Click a row to inspect it: the Inspector follows it, and if a pane already
  shows it that pane becomes active. Nothing changes on screen, with one
  exception: when no pane shows the channels, a click on *2D Slice* brings them
  back into the active pane if that pane shows a map (or nothing). A 3-D view or
  a spectrum keeps its pane.
- Double-click a row to show it in a pane (a free one, or the layout grows). A
  spectrum goes to the [spectrum row](#spectrum-row) instead. A product with no pane view (a baseline-subtracted cube, a noise estimate)
  opens its own window.
- *Right-click ▸ Show in ▸* chooses the pane; each entry says what it replaces.
  A spectrum also lists *Spectrum row*; the pane entries put it in an ordinary
  pane, as before.
- The pane-number badge on a row says which pane shows it; click it to make
  that pane active.
- The *Regions* node lists the window's regions, grouped by the file they
  were imported from, each with a check box that shows or hides it; see
  [Regions in Session Data](region-pv-noise.md#regions-in-session-data).
- A product that has a window of its own (a power spectrum of a moment map, the
  numbers of a measurement) has the check box of a region row: untick closes the
  window and keeps the product, tick or double-click opens it again. Products
  shown in a pane have no box; *Remove from Session* deletes either.
- *Remove from Session* (right-click, or Delete or Backspace on the selected
  rows; Cmd/Ctrl or Shift click selects several): takes a moment map, a PV
  diagram, a spectrum, a channel-map grid or any other product out of the
  window. The panes showing it close (a pane popped out to its own window
  comes back first), its data is freed, and the layout saved for the next
  start no longer mentions it. A baseline-subtracted cube that sits in the
  backend's temporary directory on this machine is deleted with its row,
  unless another window has it open; a copy saved with *Save a Permanent
  Copy*, or anything in Workspace Exports, is never deleted. A product that
  is not saved permanently asks first. When other products were made from it
  (a residual map from its model), the question lists them and offers to
  remove them too. A product still running, or a live preview, cannot be
  removed until it ends. Regions keep their own Delete, in the region list
  and on the image. Removing a product also closes the cube or map the
  backend opened for it (a baseline or lasso cube, the moment map written for
  the map tools), and removing a field closes that field's cube, unless
  another window or dialog still uses it; closing the window closes the rest.
  *View ▸ Diagnostics ▸ Count datasets* shows how many datasets are open on
  the backend, to check that the number comes back down.

### Adding a 2-D map from another file

*Data ▸ Add 2-D Map to Session…* adds a FITS image of the same field (a radio
continuum image, another band or telescope) to the cube's Session Data. The
picker lists the backend's files, as *Add Image Layer* does in the image
viewer, and takes several files at once (Cmd/Ctrl or Shift click). Each file
becomes a *MAP* row.

The backend places the image on the sky grid of the cube, whatever the two
files' projections or pixel sizes, so the map has the cube's width and height
and its pixel (x, y) is the sky of the cube's pixel (x, y). An image with finer
pixels than the cube is averaged over each cube pixel (flux-conserving);
otherwise it is interpolated; *Resampling* in the row's Provenance says which.
The map is shown like a moment map, in a free pane or the one you pick from
the row's *Show in* menu, in its own unit, and pixels outside the file's sky
are blank. A file that covers none of the cube's field is refused with that
said; one that covers a small part says how much (*Covers* in Provenance).

Blank (NaN) pixels of the file, such as the outside of a masked moment map,
carry no weight: each cube pixel is the mean of the valid pixels it covers, and
stays blank only when less than half of its weight is valid, so the edge of the
valid area stays where it is instead of being eaten by the resampling. A
map with blank pixels is always resampled with a kernel that has no negative
weights (bilinear, or flux-conserving averaging), so no output pixel can lie
outside the range of the valid pixels it covers. The
status line, the log and *Blank pixels* in Provenance give the share of blank
pixels. A file that is a cube (more than one plane) is refused, with that
said, instead of being read at its first plane: save the moment or channel you
want as a single-plane FITS image and add that.

Because it is on the cube's grid:

- a region drawn on it is a region of the cube: it appears on the slice and
  the other maps, and gives the live spectrum and the statistics of the cube
  (see [Regions](region-pv-noise.md));
- a PV path drawn on it cuts the cube; the map is also what the slice tools
  draw on: click its pane to make it active, then arm *Extract PV Diagram…*, a
  region or the probe (see
  [Drawing on a moment map](region-pv-noise.md#drawing-on-a-moment-map), which
  holds for an added map too);
- its contours are a source of the Contours tool (see [Contours](#contours)):
  with *Tools ▸ Contours ▸ Show Contours* on, pick the map in the *Contours of*
  box of *Inspector ▸ Parameters*. They are drawn on the pane that shows the
  map, on the slice and on every other map on the cube's grid, such as a moment
  0, so a radio map can be laid over a far-infrared one. The panel is the same as
  for the slice's contours (levels by count, sigma, logarithm or list, smoothing,
  colour, line width); it starts at 3, 5, 10 and 20 sigma of the image's own
  noise for a radio unit, and at logarithmic levels for an image that is not
  noise around zero, one colour per map.

The row stays in Session Data until you remove it (*Remove from Session*,
above); its contours go with it. Adding the same file again replaces its row.
A map is not kept when the window closes: add it again with the picker. The
file has to be on the backend the cube is open on, which is also what makes it
work with a remote backend: the placement runs where the data are, and only a
plane of the cube's size comes back.

The *DISPLAY* section acts on the active pane, so check which pane is active
before changing a colour map.

## Preview and full resolution

A cube opens first as a preview (every 4th voxel on each axis, or block means
from the cube's brick pyramid if one exists), then the full resolution replaces
it in the background. You can rotate and change channel meanwhile. The status
line says which preview is shown (*Preview: every 8th voxel*, *Preview: block
means, pyramid level 3*).

A cube larger than the local limit (*Cube/local_full_threshold_mb* in
`Settings.ini`, default 256 MB) stays a preview. A small chip in the 3-D
pane's header, next to the *Auto / Local / Remote* switch, says so (*Preview ·
every 2nd voxel*); its tooltip gives the size and the reason, and its menu
offers *Load full resolution* and, when the backend can render, *Switch to
Remote*. *Hide this hint for this cube* stops the suggestion for that cube.
Nothing is drawn over the 3-D view. The chip is not there when the cube fits
or while the view is streaming.

- *View ▸ Load Full Resolution*: loads the whole cube into the viewer.
- *View ▸ Crop Full Resolution…*: loads only an X/Y/Z box at full resolution.
- *Camera ▸ Use Camera ROI*: limits the full-resolution load to the part in
  view (for cubes above about 2 GB).
- *Tools ▸ Views ▸ Refine Selected Box…*: shows one box at the finest level
  the detail budget allows, over the preview. The box starts from the selected
  region or the middle half of the cube and is drawn in amber while you edit
  it. It stays until *Tools ▸ Views ▸ Clear Refined Box*.

While a large cube is shown as a preview, the 3-D view also refines the part
in view when the camera stops. *Settings ▸ General ▸ Large
Cubes* holds *Level of detail*, *Refine automatically when the view settles*
and the *Detail budget* (memory for finer blocks; *Automatic* is the smaller of
512 MB and a sixteenth of the machine's memory). Loading the full resolution
or a region, MIP or MinIP, the isosurface, remote rendering and *Open in VR*
return to the plain preview.

The *3D cube* statistics in *Inspector ▸ Properties* describe the whole
cube, scanned by the backend; for a cube shown as a preview they come partly
from a sample, so Min and Max may lie inside the true range.

The *Frame* row of *Properties ▸ WCS* names the frame the axes and the readout are
drawn in, as the image viewer does: *FK5*, *ICRS* or *FK4-NO-E* for an equatorial
file (the one its `RADESYS` says), *Galactic* or *Ecliptic* for one in those
frames, and the frame you pick in *WCS* after that. A cube whose spatial axes are
not on the sky names its linear axes instead.

## Channels

- *Channel bar*: under the 2-D Slice and under the 3-D view. Shows the channel
  number and its spectral value; both bars move together.
- Wide channels: a channel wider than 2048 pixels arrives as every second,
  third… pixel, so it shows in a second or two even from a cluster. Zoom in and
  the part on screen fills in at full resolution once it is 2048 pixels or
  fewer across. The probe always shows the exact value of the pixel under the
  cursor: between samples it is read from the backend, and the readout shows
  "…" for the moment it takes. Statistics, the pixel histogram and region
  measurements on the slice use the samples, and say "sampled every N px"
  (a region's flux notes it as approximate).
- *Cutting plane*: the current channel drawn in the 3-D view. *View ▸ Cutting
  Plane Opacity*, or *Opacity* under *Cutting plane* in *LAYERS*, sets how much
  of the volume shows through. Its *Color map* (and *Edit*) under *Cutting plane*
  is the 2-D slice's own table: the plane and the slice change together, from
  either side, and the plane repaints at once for the map, the scale, the clip
  and the range.
- Regions are drawn on the cutting plane in their colours (the selected one
  thicker) and follow every edit made on the slice. They hide with the plane.
  With *Remote* rendering the backend draws them in its frames; a list of
  several thousand imported shapes is too large to send, and the status bar
  says so.
- *SLICE ANIMATION* (left dock), or *View ▸ Play Slices*, *View ▸ Animation
  Speed* and *View ▸ Animation Mode*: plays the channels as a movie at 2, 5,
  10, 15 or 30 fps, in *Loop*, *Bounce* or *Stop at End* mode.
- *TIME SERIES* (left dock, below *UNITS*; a simulation volume whose run has several outputs):
  a slider, *Previous*, *Play* and *Next* over the run's outputs, with each
  output's simulation time. The slice slider above stays for the position in
  space. See [PLUTO output](pluto-output.md#a-runs-outputs-as-a-time-series)
  for what a step keeps.

## 3-D view

### 3D WCS axes

*Layers ▸ 3D WCS axes* draws a labelled box round the cube. Each axis has five
labels, read like the 2-D axes read theirs: the sky axes through the file's own
projection, in the frame and the format (sexagesimal or degrees) chosen in *WCS*,
titled "RA (ICRS)" / "Dec (ICRS)" (or the Galactic or Ecliptic names). The spectral
axis is in the unit chosen in *WCS ▸ Spectral Axis*; a frequency in Hz is shown in
kHz, MHz or GHz, and its title says which. The title names the axis by what it measures
("Frequency", "Wavelength", ...), not by its raw CTYPE; a frequency axis that carries no CUNIT
(the SPECLNMF sub-band axis of an MFImage cube) is read as Hz when its values are plausible
frequencies in Hz, so a moment 0 of it is in Jy/beam Hz. An axis the view looks straight along
(the spectral axis in the default view) is left out until you rotate the cube, as
its labels would be squeezed into a streak. On a cube with sky axes the axes stay at
one corner of the box (the one the labels are read at, since the meridians of a SIN,
TAN or NCP field converge and the two sides of the box differ slightly); a cube
without sky axes keeps its axes on the edges nearest the view. A cube of one channel
prints its one spectral value once.

### Rendering modes

*Isosurface / Volume* in *DISPLAY, 3D*, or *View ▸ 3D Rendering*:

- *Volume*: semi-transparent rendering of the cube. *Blend* (or *View ▸
  Volume Rendering*): *Composite* (default), *MIP* (brightest sample along each
  line of sight, good for finding emission), *MinIP* (faintest sample, for
  absorption). Hover a button for what it shows. MinIP reads each voxel as it
  is (no blending between neighbours), so the edge of a blank area or of the
  default mask shows no bright rim; Composite and MIP blend as before. The price
  is that MinIP looks blockier than the others when you zoom in close. In MinIP
  the threshold is the other way round: the voxels *below* it are drawn, opaque
  at the faintest values and fading to transparent at the threshold, and those
  above it are transparent. With the threshold at the top of the range the whole
  cube shows, at the bottom nothing does. Switching to MinIP starts the threshold
  at the top of the range, so the first view is the whole cube (lower it to hide
  the bright voxels); a threshold you set in MinIP is remembered for the session,
  and going back to Composite or MIP restores the one you had there. The default
  mask's start value does not apply in MinIP; its excluded voxels stay
  transparent. The share under the slider reads
  *% of voxels below* and the colour-bar caption *threshold ≤ x*. A remote view
  draws the same ramp.
- *Cinematic lighting* (shading and ambient occlusion) acts in Composite and on
  the isosurface. In MIP and MinIP a ray has no surface to light, so the box is
  greyed out (*Acts in Composite only*); your choice is kept and applies again
  when you go back to Composite.
- *Isosurface*: a closed surface at the threshold, computed on the backend.
  A large cube is sampled to at most 256³ voxels, and further while the surface
  has too many triangles; a surface still too large is refused with a request
  for a higher threshold. While the surface on screen comes from a sampled copy,
  the status bar says so in place of the data's resolution (*Local · surface
  sampled every 2 voxels*, or the three steps as *2×2×1* along x, y and z);
  point at it for the reason.
- *Isosurface, several levels*: *Tools ▸ Views ▸ Isosurface Levels* switches on
  the levels editor, a block of *Inspector ▸ Parameters* (the tool is available
  while the 3-D view is on screen and drawn locally; switching it off keeps the
  surfaces). Give a count between two values, *Linear* or *Log* spaced (log
  suits a simulation's density over many decades; it needs both values above
  zero), or type the levels (`0.01, 0.1, 1`); at most 8. Each level has its
  own colour (by default the colour map's at that value) and opacity. The
  *Opacity* row picks how the opacities run from the lowest level to the
  highest: *Increasing* (the default: 30 % for the lowest level, the outermost
  shell of an emission peak, rising to 100 % for the highest, the innermost),
  *Decreasing* (for a density or pressure shell that should fade towards the
  inside) or *Constant*, between the two values *from* and *to* (editable;
  a constant ramp uses *to*). An opacity you typed in the table is kept when
  only the ramp changes; the others follow it. The nested shells read through
  each other (depth peeling). The table's columns and rows size themselves to
  the level values and the spin boxes. *Apply* draws them without closing the
  editor; changing only colours or opacities needs no new extraction. A legend
  in the colour-bar strip, left of the bars, lists each level highest first with its value and
  opacity; the unit is written once under the header. In a narrow pane the opacity column goes
  first and then the legend (the table in the Inspector has everything). It never covers a bar
  or the cutting plane's caption; like the bars, it stands over the picture's margin and moves
  aside from the data, or beside the view when the pane is too narrow for that. With levels in use the threshold no longer moves the surfaces (it
  still drives the volume); *One surface at the threshold* goes back. A level
  above the data's maximum has no surface and is named in the status bar; the
  surfaces together are bounded to 4 M triangles, sampling the cube as for one
  surface. Levels are drawn by the window's own 3-D view, so in a view rendered
  on the server (*Auto* on a GPU node, *Remote*) switch the 3-D view to local
  rendering; the backend can be local or remote.
- *Ray-traced light*: draws the cube as light graded by a tone curve, for
  figures and movies. See [Ray-traced volumes](raytraced-volumes.md).

*Camera* menu: *Front*, *Back*, *Top*, *Bottom*, *Left*, *Right* and *Use
Camera ROI*.

### Where the rendering happens: Auto / Local / Remote

The *Auto / Local / Remote* segment in the 3-D pane header, or *View ▸
Rendering*:

- *Local (CPU/GPU on this machine)*: the cube is drawn by this computer's GPU
  and must fit in its memory (about width × height × depth × 4 bytes).
- *Remote (GPU on backend)*: the backend renders and streams frames. Offered
  only when the backend can render (not a CPU-only backend, nor a macOS backend
  with nobody logged in). A cube larger than 6 GiB is drawn out of core from
  its brick pyramid; the first time, the header chip shows *Preparing the cube
  for full resolution on the backend… N%*. A backend renders a limited number
  of views at once (8 by default); when all are busy the view waits in a queue,
  the chip shows its place and its menu's *Give up place* leaves the queue.
- *Auto*: on a remote backend that can render, a cube above the local limit
  goes to Remote; otherwise the view is local.

The Local and the Remote view open with the same camera, facing the front of the
cube, and switching between them keeps the camera: rotation and zoom carry over
in both directions. The *Camera* presets (Front, Back, Left, Right, Top, Bottom)
turn the Remote and ray-traced views too, and `r` fits the cube again in all three,
keeping the direction you look in (the framing the window opens with). Turning on the ray-traced
view fits the cube the same way, unless you have zoomed or panned the view you come from
or the windows are linked. One notch of the mouse wheel
zooms by the same amount in every 3-D view, ray-traced included; a trackpad
zooms in proportion to the scroll. A Remote view on an older backend gets the
same factor but draws it with a slightly different perspective.

*Ray-traced light* is kept across the switch: a Remote view shows the backend's
own rendering, and going back to Local turns the ray-traced view on again.

If the Remote view loses its stream (the computer slept, the network or the
SSH tunnel dropped, the backend closed the view), it reconnects by itself: the
header chip shows the attempt and the wait before the next one, and the view
comes back with its colours, threshold, plane, regions and camera. After about
two minutes without success it stops and the chip's menu offers *Reconnect* and
*Switch to Local*. While the view streams, no chip is shown: the *Remote*
switch in the header already says where it is drawn.

Remote rendering pays off when the backend is on another machine, since only
frames travel. Details: [Server-side rendering](../../technical/backend-api/render.md).

### The default threshold

The 3-D view starts from a threshold computed by the backend from the cube's
noise: the value above which about 100 noise voxels of the whole cube are
expected (about 4 to 5σ on typical HI cubes, higher for heavy-tailed noise).
Data that is not noise around a median (a simulation's density) starts a
quarter of the way from its median to its maximum, along the log scale when the
field spans three decades or more (so a density of many decades opens with a
large part of its voxels above the threshold and its cavities and shocks inside,
not a thin band at the dense end). Lower the threshold to look for fainter
emission. A field of a simulation run whose values have both signs (a
velocity component) starts at its upper 0.5 %. Method
and validation: [Cube viewer: methods](../../technical/methods/cube-viewer.md).

A cube whose noise has isolated single-channel spikes would start as a fog of
dots, and its colour map would be spent on the spikes' maximum. The backend
tells emission from spikes by the channels next to a voxel (a line fills
several channels, a spike has none): when most voxels above the noise cut are
spikes and a higher cut leaves a connected set, the view starts at the lowest
such cut, and the colour range (*Min* and *Max* in the LUT editor) starts from
the noise floor to the brightest connected emission rather than to the cube's
maximum. A cube with Gaussian noise, or one whose brightest voxel is a real
source, starts as before. A threshold or a range you set yourself is never
replaced; *Reset* in the LUT editor puts Min or Max back on the data's
extreme.

#### The default mask of a line cube

On a cube with a spectral axis (a line cube: its third axis is named FREQ, VRAD,
VELO, WAVE...) a threshold is often the wrong start: the emission of a faint,
extended line lies entirely below the cut that keeps the noise out of the
picture, and a lower cut shows a fog. So the view starts through a *default
mask*, built by smooth-and-clip: the cube is smoothed at a few scales
(from three channels and three pixels up to nine channels and seven pixels), the
voxels above 3.5σ of the smoothed noise are kept, and only the groups of voxels
that are big enough to be emission are drawn. How big is read from the cube
itself, from the groups that the same cut finds in its noise: a cube whose noise
is smooth over its beam needs bigger groups than one whose voxels are
independent, and a cube of pure noise gets no mask. Isolated spikes, single
noisy pixels and the noisier stripes along the edge of a map do not pass. The
voxels it keeps are drawn with their own values; the threshold starts at the
faint end of the kept voxels (never below the cube's median) and the colour map
runs from there to the 99th percentile of the kept voxels, so the bulk of a
faint line is not at the dark end of the map. Through the mask the opacity
starts from 0.4 at the threshold (0.25 without the mask), so the faint kept
voxels are drawn clearly; the voxels outside the mask stay invisible. A cube
drawn through its mask opens on a *Sqrt* colour scale, not *Linear*: the kept
voxels pile up at the faint end (half of them lie in the lowest 6 to 15 % of
the range on the cubes measured), where a linear map is nearly black. The
colour range does not change; the *Scale* buttons of the colour map editor
switch back. A cube with no mask (continuum, a non-line cube) opens as before.
A faint cube may hold only a few
sources clear of its noise; the mask then shows those and nothing else.

A *Default mask* switch next to the threshold turns it off, and the view goes
back to the plain threshold and range described above. A threshold or a
colour range you set yourself is never replaced. Simulation volumes, velocity
fields, AMR and VBT data keep the plain view, as does a cube in which no
connected emission is found (pure noise). In *Remote*, the mask is applied to
cubes the server holds in memory and to cubes it loads in the background (up to
6 GB); on those the mask is ready a moment after the cube has loaded. Larger
cubes are drawn block by block from a pyramid, and the mask is applied to each
block as it is drawn: the mask is ready once the server has read the cube once,
coarsely, which takes longer than for a smaller cube, and the Default mask
switch appears then.

The mask is drawn on the cube the viewer holds, at the resolution it shows:
after *Load Full Resolution* or a region load each voxel of the mask is repeated
over the voxels it stands for, so the edge of the emission follows the mask's
grid. The 2-D panes, the pointer readout and the statistics always read the
cube. The isosurface is of the voxels the volume shows, in *Local* as in
*Remote*: with the switch on, the noise outside the mask has no surface; turn
it off for the surface of the whole cube. Blank voxels count as the lowest value
of the cube. The surface is smooth
shaded, from the data's gradient, and as bright in *Local* as in *Remote*. A box refined
at a finer level (*Refine Selected Box*, automatic refinement) is drawn through
the mask too, so the refined view shows no more noise than the preview; the
status line says "through the default mask". The mask has the preview's
resolution: at a finer level each of its voxels is repeated over the voxels it
stands for. Switching between *Local* and *Remote*
keeps the switch where it is, and a threshold or range you typed with it.

### Threshold, colour range and colour bar

- *Threshold* (slider and field in *DISPLAY, 3D*): voxels below it are
  transparent (in MinIP, voxels above it); the isosurface is drawn at it. The share of voxels above it is
  written underneath (*1.00 % of voxels above*); drawn through the default mask, it
  counts the voxels inside the mask above the threshold, of all the voxels. It applies in MIP and MinIP
  too.
- Colour range (*Min* and *Max* in the LUT editor): values below Min take the
  first colour, above Max the last. It is independent of the threshold, and
  picking another colour map leaves it as it is. In the LUT editor only a Min
  or Max you type, drag or reset makes the range yours: a colour map or a scale
  applied there keeps the range on the view, in *Log* too (a Min that is zero or
  negative is shown above zero there, and comes back on another scale).
- Colour bar (a strip of bars right of the box, on a plate over the 3-D view): spans Min
  to Max, titled with `BUNIT`, with a notch at the threshold and the part below
  it dimmed. In Isosurface mode the surface is one colour, so the bar shows the
  cutting plane instead (*Cutting plane* under the title: the slice's colour map
  and range, no threshold), for as long as the plane is on (in a local view; a streamed
  view's plane is coloured on the server and shows no bar); the isosurface levels
  have their own legend, in the same strip. *View ▸ Colour Bars* hides the 3-D
  view's bars with the others: those of the 2-D slice and of the maps and PV diagrams
  in the panes, which then take the bar's room (a saved PV figure keeps its bar). With several fields added, their bars stand side
  by side in the strip, each titled with its field and unit. The 3-D view
  keeps the whole pane; the bars stand over it on a plate (see below).

### Value fields

The *Threshold*, *Clip min* and *Clip max* fields, and *Min* and *Max* of the
colour-map editor (in the image viewer too), name their unit beside the
number. It follows *Show as*, and there is none when the file has no `BUNIT`.

A field shows four significant digits (scientific notation below 0.001 and
from 100000). The value in use keeps all its digits: the tooltip gives it in
full, and only what you type replaces it. Type as many digits as you need.

On the *Log* scale the *Clip* fields show the range the colours use. A 0 or a
negative value typed there is raised to the smallest positive level of the data,
as *Apply* does in the colour-map editor.

### The colour bar, everywhere

Every viewer draws the same bar, with the same width, type, five labelled
values and a title with the unit, in a column at the pane's right edge, clear of the
picture in the 2-D views (the 3-D view's plate can run over the box, see below): the cube's 3-D view (local, remote and ray-traced), its 2-D slice and
moment map, the panes, the image viewer, the particle and point viewers, the
volume and velocity-field viewers and the map windows. Several bars stand side
by side. The PV diagram and the channel maps keep theirs in a strip beside the
plot, in the same type and width. The labels are plain text, light on a dark
view and dark on a white one, with no outline or frame; the bars of one strip
start and end together; a range so narrow that three digits would write every
label alike gets the digits it needs. In a small window the bars give up their
lower rows (the threshold caption, then the note, then the title) rather than shrink
the colours to a dash; the labels thin out to the ends and the middle, and none
overprints another. *Save View As*, the PDF and SVG forms and
the movie frames add the same strip beside the picture, in the same font, so a
saved image reads like the screen.

A bar is as wide as its colour strip and labels need. A long title, note or
threshold caption (for instance "visual smoothing (Gaussian, uniform width)" under
"LogMass") breaks into short rows at that width instead of widening the column, so
the data beside it keeps the room. Only a single word wider than that widens the bar.

The bars stand at the pane's right edge in every pane, the same distance from it, and in the same vertical band: a fixed margin from the top down to just above the
channel bar (or to the bottom margin when none is shown). Two panes side by side
therefore have bars with the same top, bottom and height, whatever their pictures.
In the 2-D Slice, the moment map, the Product panes and the image viewer's panels
the image is centred in the room left of the bars, never under them, and with its
bottom axis labels it is centred vertically, so the margins above and below are
equal; they are measured to what is drawn (the x-axis title below, the half-height
of the top label above). With the channel bar shown, the image is centred in the pane
above it. A pane too narrow for its bars gets slim ones, then none. (The image
viewer's single view and the map windows keep their strip beside the view: their axes
run along the whole view, or they have none.)

In the 3-D view of the cube and of the particle window the view keeps the whole
pane and the mouse works everywhere on it. The bars stand on a plate in the colour
of the view's background, over the view, against the pane's right edge, as in the 2-D
panes, in every pane shape; the ray-traced view does the same, so its picture stands
where the local one does. A streamed page whose backend cannot give its camera has the
bars always beside the view, which stops at them, so they never cover data (as have the
ray-traced pages of the particle window). In a pane that is not much wider
than tall there is no room right of the box, so there the bars stand beside the view
instead, on every page; widening the pane brings the overlay back (the switch has a
margin so a resize near the line does not flip it). A saved picture, the movie frames
and Save View As still carry the strip beside the picture. The bars never cover the
axes. In the overlay the bars can cover data: after a zoom, a pan or a rotation the box
can run under the plate, which takes no clicks, so a click, a drag or the wheel on it goes
to the data under it. Only the beside-the-view arrangement keeps the bars off the data.

A bar keeps its width while the channels play: it reserves room for the widest
label the whole cube can need, so only the numbers and the colours change, and the
slice beside it keeps its position and scale. (A pane's bar keeps the widest labels
it has shown for its variable and scale.)

### Colour maps

- *Color map* in *DISPLAY* (Volume mode; in Isosurface mode the surface is one colour,
  *Surface color*, pink until you pick another, the same in *Local* and *Remote*
  at every level; the cutting plane's map is under *LAYERS*): Inferno, Viridis, Magma, Plasma, Cividis and
  others, among them the white-to-hue maps *Purples*, *Blues*, *Greens*, *Reds*,
  *Greys* and *Oranges* (each also reversed, `_r`).
- *Edit* (3-D view active): the 3-D LUT editor, with the cube's histogram,
  the colour range (drag the cyan Min and orange Max lines, or type them), the
  map and the scale (*Linear*, *Log*, *Sqrt*, *Square*, *Power*), which applies
  to colours, opacity and the threshold slider. *Apply* sends it to the volume,
  local or remote. A positive cube spanning three or more decades opens in
  *Log*.
- *Edit* (2-D pane active): the 2-D LUT editor. Both editors stay open while
  you change channel.
- *Colour Map Panel* (*View* menu, or the *Colour map* button at the right of the
  toolbar): the same editor as a panel under the panes, so no window covers the
  data. It edits what the active pane shows, as you change it and with no
  *Apply*: the 3-D volume when the 3-D view is active, the 2-D slice or the
  moment map, or the colour map of a product pane. Click another pane and the
  panel follows; its title names what it edits, and it is dimmed on a pane
  with no colour map (a spectrum, an empty pane). A colour map or scale choice
  applies at once, a Min or Max typed in applies when you leave the field, and a
  line dragged on the histogram applies when you let go. A Min above Max (or a
  Max below Min) is never silently ignored: on a simulation field, whose other end
  follows the data unless you typed it, the end you typed stands and the other moves;
  on anything else, or when you typed both ends in one edit, the two fields are
  outlined and the note under the histogram says why nothing was applied. *Close* or the toggle
  hides it; *Open in window* puts the editor back in its own window. Once you
  have opened the panel, the *Edit* and *Advanced…* buttons open the panel too,
  until you use *Open in window*. The choice is remembered and is the same as
  in the image viewer; a window always opens with the panel closed. A 3-D view drawn on the
  backend holds no voxels on your machine: its histogram is the distribution
  the backend sampled from the whole cube, and the plot reads "Loading the
  histogram..." until it arrives. It does not wait for the Local view.
- *Scale* (*Linear*, *Log*, *Sqrt*) in *DISPLAY* of the 2-D Slice and of
  every product pane: moment, line-width and Faraday maps, and the PV
  diagram. The colour bar follows it. Each pane keeps its own; the product
  remembers the last choice when it is shown again or recomputed. *Reset*, in
  the menu of the colour-map button in a map pane's header, brings back the
  colour map, range and scale the map was made with and turns *Invert* off.
  *Log* is refused, with a message, on an image with no positive values. Its lower end
  is the faint end of the positive values (their 1st percentile), but never
  more than twelve decades under the peak, so rounding residuals in an
  otherwise empty map do not flatten the display. The rule is relative to the
  data, so it also holds for physical units (a density of 1e-24 g/cm3).
- *Same range, all channels* (*DISPLAY* of the 2-D Slice): keeps one colour
  range across channels instead of stretching each channel to its own range.
  *Cube range* sets the range to the whole loaded cube. Choosing any range
  yourself turns the option on; *Reset* returns to per-channel ranges.
- Left-dragging on the 2-D Slice changes its colour range, as in the image
  viewer and the product panes: horizontally the width of the range,
  vertically its centre. The colour bar and the *Clip* fields follow, and the
  range stays across channels until *Reset*. With *Extract Spectrum* or a
  drawing tool armed, the drag belongs to the tool.
- *Clip min* and *Clip max* (*DISPLAY* of the 2-D Slice and of a map) show
  the range with the unit of the values beside it: the cube's brightness unit,
  or the map's own. See [Value fields](#value-fields).

## Tools

Every tool is in the *Tools* menu, one submenu per group, and in *Inspector ▸
Analysis*; both are the same action. ⌘K (Ctrl+K) finds any menu entry by name.
An unavailable tool is greyed out and its tooltip (and the status line on hover)
says why and what to do, for example *switch a pane to 2D Slice*. In *Inspector ▸
Analysis* a tool that is a setting or a mode (*Live Region Spectrum*, the region
shapes, *Headset Activity*) shows a check box, ☑ on and ☐ off; a command has none,
nor has a tool that only opens its parameters (*Compute Moment*, *Channel Maps*,
*Estimate Noise*).
*Live Region Spectrum* is on by default and needs a region: with none drawn, its
tooltip says so.

Rules that decide availability:

- Slice tools (*Extract Spectrum*, *Extract PV Diagram…*, the region shapes,
  *Import Region (CRTF/DS9)…*) need the *2D Slice* or a map of the cube's sky
  plane on screen in some pane. 3-D tools (*Kinematic Lasso*, *Pick Spectrum
  on Plane Click*) need the *3D View* on screen.
- The tools that take the pointer (the region shapes, *Extract Spectrum*, *Extract PV
  Diagram…*, *Kinematic Lasso* and *Pick Spectrum on Plane Click*) are one group: arming one
  turns off the one before, and clicking the armed one turns it off. A lasso selection survives
  another tool being armed (the lasso only stops listening; click it again to resume, or press *Esc* with nothing armed to close it). The
  lasso's *Refine on 2-D map…* is part of the group's rule too: it ends when another tool is
  armed, and arming it turns off the slice tool that was on.
- While a tool is armed, the pane it listens to has an amber border (drawn within the pane's
  frame: the picture does not move or shrink when you arm or disarm) and a short
  prompt just above the picture saying what to do (for example "drag a line on the image"
  or "click points, double-click to finish", then "Esc cancels"; the same wording as the
  2-D window; in a small pane it stays on one line, in smaller letters or a shorter
  wording, and covers the top of the picture only when there is no margin above it; it is
  shortened at the end of a word, never cut, and left out where not one word fits),
  and keeps taking clicks even if you select another pane. *Esc* disarms it (the refine first, then the
  armed tool); with nothing armed it closes a lasso that another tool paused (its selection
  and controls), and then restores a maximised pane.
- Some tools depend on state: *Export
  Region* needs a region, *Analyse Region* and *Delete Region*
  a selected region (*Region Properties…* is the right-click menu of a region and its
  double-click, not a tool), *Overlay Slice on an Open Image* an open image viewer.
- A tool that runs once (*Compute Moment*, *Estimate Noise*, *Channel Maps*, the line-width
  map, baseline subtraction, stacking, *Isosurface Levels*, *Angular Power Spectrum*, *Skeleton /
  Voids*, *Gaussian Components*, *CO Isotopologues (LTE)*) is lit only while its settings are
  open in *Inspector ▸ Parameters*: once it has produced its result its button goes off and its
  settings close, and *Estimate Noise* leaves its region outlined while the result window is
  open. A run that fails or is cancelled, and the tools whose settings hold the result
  (*Spectral Line Fit*), keep the settings open. *Extract PV Diagram* goes off when the path is
  finished and its diagram is up; the path stays on the image while its PV is selected, and
  *Edit path* in the diagram edits it. *Extract PV Diagram* again (or *New path*) starts another
  cut: a new PV in Session Data, with the previous one kept. Region shapes, the pixel probe and the Kinematic
  Lasso stay armed until you switch them off. *Show Contours* goes off when its
  last contour set (shown or hidden) is deleted, or its map removed, unless the box is on
  another source you are setting up. Only a run started from the settings on screen closes
  them: a copilot or recipe run, or a run that ends after you closed and reopened the tool,
  leaves them alone.
  Only one of these tools is open at a time (in the image viewer too): opening another switches the first off, so
  *Parameters* shows one tool's settings and, after a run, the result's own provenance. A tool
  that is running is not stopped when its settings close; its result still arrives. The region
  and pointer tools, and the tools that are a setting (*Contours*, *Spectral Line Fit*, *HI Mass*),
  stay as they are.
- While a tool runs, a progress bar with the time elapsed and a *Cancel* button takes the
  place of its *Compute* button, in the same block (a dialog tool shows it in the dialog; an
  action with no block, such as an archive query or opening a compressed file, shows it in the
  window's status bar). Nothing blocks the window: you can pan, switch tools or open another
  file meanwhile. A run shorter than a moment shows nothing. *Cancel* stops a backend task
  (the line-width map, moments); for a request that cannot be interrupted
  it stops waiting, discards the answer and says "Stopped: the result was discarded."
- Tools that need a spectral third axis (line-width map, baseline subtraction,
  stacking, polarimetry, source finding, kinematic model) are hidden when
  `CTYPE3` is spatial, as in a VBT volume. Catalogue tools are hidden without a
  celestial WCS.

### Spectral

- *Extract Spectrum*: the spectrum of the pixel under the cursor, as
  *Spectrum at the probe (live)* in the [spectrum row](#spectrum-row). Hover to follow the cursor; click to freeze it, click
  again to resume. Turning the tool off (or *Esc*) keeps a frozen spectrum as a
  *SPEC* product in Session Data; a curve still following the cursor is
  discarded. On a preview the spectrum is read from the full-resolution cube.
- *Pick Spectrum on Plane Click* (also in *Inspector ▸ Analysis*): click the 3-D rendering to get the spectrum at the voxel
  hit. Which voxel follows the blend: MIP the brightest on the ray, MinIP the
  faintest, Composite the first voxel above the threshold, the isosurface its
  surface, the cutting plane the voxel under the click. A sphere marks the hit
  and the status bar names the channel (*the ray hit channel 74 (…)*). The
  third axis is velocity, so what the ray crosses depends on the viewing
  direction.
  In the *Remote* 3-D view only the cutting plane can be picked (the picture
  is the backend's, with no volume of its own to read): show the plane, click
  on it, and the spectrum is that of the voxel under the click, as in Local.
- *Extract PV Diagram…*: position-velocity diagram along a path. See
  [Regions, PV diagrams, noise](region-pv-noise.md).
- *Line-width Map*, *Baseline Subtraction*, *Stack Cubes*,
  *CO Isotopologues (LTE)*: switch them on; their settings are in *Inspector ▸
  Parameters*. See [Spectral analysis tools](spectral-tools.md).

### Maps

- *Compute Moment*: see [Moment maps](moment-maps.md).
- *Channel Maps*: a grid of channels with one colour map and one data range. The grid is a
  *Channel maps* tab of the results row under the panes (a click on a panel still enlarges
  it in a window); its Session Data row shows it again, also after the tab was closed.
  Switch it on; its parameters are in *Inspector ▸ Parameters*. Set *Start
  channel*, *End channel* (default: the current channel and the 63 after it),
  *Stride*, *Columns* (default 8) and the colour map, then *Generate*; the
  block says how many panels that makes, and stays for the next mosaic. Every panel is titled with its channel and its value on the
  cube window's spectral axis (for example *CH 16* over *32.15 km/s LSRK*),
  keeps the pixel aspect of the image, and shows its axes only on the left and
  bottom edges; the window opens wide enough for the columns asked for.
  Double-click a panel to open it alone; *Save mosaic as PNG…* saves the grid. The mouse wheel
  and the trackpad scroll the mosaic wherever the pointer is, also over a panel.
- *Angular Power Spectrum of Moment Map*, *Skeleton / Voids of Moment Map*:
  need a moment map; see [Cosmology tools](cosmology.md).

### Statistics

- *Estimate Noise...*: see [Regions, PV diagrams, noise](region-pv-noise.md).
- *Gaussian Components*: fits elliptical Gaussians to the selected region of
  the 2D slice or of a moment map; see [Gaussian components of a
  region](region-pv-noise.md#gaussian-components-of-a-region).
- Every plot or table a tool produces opens in that row, one tab per product: the angular
  power spectrum of a moment map, the *CO Isotopologues (LTE)* results, the channel maps, the
  profile along a path, the table of a Gaussian-components fit and a region's spectrum when
  the Spectra row is not available. The power spectrum of a moment map replaces its tab when you
  run it again; the LTE results, the channel maps and a component fit add a tab per run, so two
  runs can be compared. The product's row in Session Data shows its tab again (also after its
  **✕**), and *Remove* closes it.
- *Pixel Histogram*: the histogram of what the active 2-D pane shows, a *Pixel histogram* tab
  of the results row under the panes (also in its *Results ▾* menu, with *Region statistics*),
  the image viewer's own widget. For the *2D Slice* it is the displayed channel; for a map
  pane (a moment map, or the slice showing a map under a slice tool) it is the map: its
  values, its unit on the axis as on the colour bar, its name above the plot. Drag the low
  and high markers to set that pane's colour range (letting go is the same as typing it in
  the Clip fields); the markers follow the range when the Clip fields, a percentile button or
  the colour-map editor change it. The tab follows the pane you activate, the product you put
  in it, a recompute and the channel. While a 3-D view or a spectrum is active it stays on
  the 2-D pane used before. An image with no finite pixels, or all the same value, has no
  histogram. Useful to tell apart the planes of a multi-plane product cube (RM, angle,
  error, fraction).

### Polarimetry

*Load Stokes Q/U/V Companions…*, *Polarised Intensity & Angle (current
channel)*, *Rotation Measure Synthesis…*: for full-Stokes data, including
surveys with one cube per Stokes. See [Polarimetry](polarimetry.md) and
[the polarimetry use case](../use-cases/07-polarimetry.md).

### Regions

*Box Region Analysis*, *Circle Region Analysis*, *Polygon Region Analysis*,
*Annulus Region Analysis*, *Mask 3-D Region…*,
*Analyse Region*, *Delete Region*, *Undo Region Edit*, *Redo Region Edit*,
*Import Region (CRTF/DS9)…*, *Export Region (CRTF/DS9)…*, *Send Selected Region
to Image…*, *Send All Regions to Image…* (to an open image viewer, placed on the same
sky). The window keeps an
editable list of regions, shown on the slice, on every moment or map pane of
the same sky grid and on the 3-D cutting plane. See
[Regions, PV diagrams, noise](region-pv-noise.md).

### Sources & Kinematics

- *Source Finding (SoFiA-2)…*: see [Source finding](source-finding.md).
- *Kinematic Lasso (click to select)*: double-click an object in the 3-D view
  to select it. See [Kinematic Lasso](kinematic-lasso.md).
- *Kinematic Model Overlay*: draws a tilted-ring model from parameters you
  give (it does not fit them), set in *Inspector ▸ Parameters*; *Fit from the
  lasso selection* fills them from a lasso selection. The tool switches itself
  off once the model is built, and the overlay is then a row of *Session Data*:
  right-click it ▸ *Remove* (or select it and press *Delete*) to take it away. In
  *Wireframe* (the default) the 3-D model is a cage of lines where planes along x, y
  and the channels cut it, so the data shows through; *Surface* draws it filled. The position angle points to the receding half, from the
  top of the image toward the left (north through east for a north-up cube);
  some catalogues quote the approaching side. See
  [Kinematic model](../../technical/design/kinematic-model.md).

### Catalogue

*Load Catalogue Overlay…*, *Show Catalogue Overlay*, *Show Catalogue Labels*,
*Clear Catalogue Overlay*: sources from a CSV/TSV table drawn on the slice and
on moment maps. Needs a celestial WCS. A `.reg` or `.crtf` file chosen here is
read as regions. See [Catalogues and HiPS](catalogues-hips.md).

The source you click on the slice is cyan there and its row in the Catalogue table is tinted cyan
and bold, however the table was last used; the choice follows a Cmd-click and a click on empty sky.

To keep only some sources on the slice, pick rows of the Catalogue table (Cmd-click, Ctrl on
Linux and Windows, or Shift-click) and right-click for *Show only selected (N)*, *Hide selected
(N)* or *Show all sources*; with one row picked the menu also has *Zoom to this source*. A hidden
source is not drawn, labelled, hovered or picked, on the slice or on a moment map. It stays in
the table, in grey italics with "(hidden)" after its name, so it can be brought back, and the
*Catalogue sources* box under Layers reads *(12 of 788 shown)*. Reading the same file again
keeps the same sources hidden; *Clear Catalogue Overlay* forgets them.

Cmd-click (Ctrl on Linux and Windows) a source on the slice or a moment map to add it to the
picked sources: its row joins the table's selection and every picked source gets the selection
ring, so a few sources can be chosen on the image and then kept with *Show only selected*. A
plain click goes back to one source. With a pointer tool armed (region, spectrum, PV path,
lasso) the click belongs to the tool.

The headset follows what is hidden. While a headset shows this cube, the hidden sources are
sent to it and dropped from the catalogue layer it loaded itself (it matches them by name and
position), and *Show all sources* or a new choice reaches it at once. A catalogue the headset
did not load from the same file is left as it is.

### Export

- *Export Selected View…*: exports what the focused pane shows; the entry
  renames itself to say what it will write:

  | Focused pane | Entry | Result |
  |---|---|---|
  | 3-D view | *Export Sub-Cube as FITS…* | a cropped cube (bounds start from the selected region), WCS kept |
  | 2-D Slice | *Export Current Channel as 2-D FITS…* | the channel as 2-D FITS |
  | A map product | *Export <map name> as FITS…* | the map as 2-D FITS, with its own `BUNIT`, the celestial WCS and its parameters as `HISTORY` |
  | A spectrum | *Export … as CSV…* | the spectrum as CSV |

  A moment map is recomputed at full precision for the export. Files go to the
  backend's Workspace Exports (default `~/.visivo/exports/`), browsable from
  the Data Hub; a name already taken gets a suffix (`cube_1.fits`).
- *Smooth / Regrid…*: Gaussian smoothing and/or integer binning of every
  plane on the backend, written as a new cube. Spatial only; the beam grows
  with the kernel. See [Image viewer](image-viewer.md).
- *Export Movie…*: an MP4 or PNG sequence. See
  [Figures, movies and linked views](publication-output.md).
- *Save View As…*: the 3-D view as a PNG (any size, optionally with a transparent
  background), PDF or SVG. See [Figures, movies and linked views](publication-output.md#save-view-as).

### Contours

- *Show Contours* turns the tool on. It is available while the 2-D slice, a
  2-D map (a moment, a channel map, a cropped map) or the PV diagram is shown in
  a pane, and it starts the contours of the pane you are working in: the map or
  the diagram there, else the slice. The slice's contours follow the channel on screen; this also holds for
  the slices of simulation cubes. Turning the tool off hides every set (they come
  back when it is turned on again).
- Everything else is in *Inspector ▸ Parameters* while the tool is on, in the
  same block as in the image viewer. The *Contours of* box lists the *2D Slice*,
  every map a pane shows, every map added from a file and the *PV diagram*;
  it is hidden while there is only one source. Pick a
  source and tick *Show contours* to start its contours (a map starts from 3, 5,
  10 and 20 σ of its own pixels, or logarithmic levels where σ says nothing, and
  the panel says so). Each source has its own set, with its own levels, colours
  and width, and the sets are drawn together: a map's on the pane that shows it
  and, when the map is on the slice's own pixel grid, on the 2-D slice too (an
  added map's also on the other maps' panes). A
  hidden set is listed as *(hidden)*, one whose map no pane shows as *(not on
  screen)*; *Delete* (next to *Show contours*) removes that set alone, and a map,
  an added map or a PV diagram taken out of Session Data takes its contours
  with it and frees them. The PV diagram's contours are drawn on the diagram,
  along its offset and spectral axes, and are in the PNG and PDF it saves; see
  [Region, PV and noise](region-pv-noise.md).
- The settings are levels by count, by n × σ of the noise (of the channel or map
  picked), logarithmic or a typed list; an optional Gaussian smoothing; one
  colour, a colour map or a colour per level; the line width; dashed negative
  levels. They are the same as for the image viewer's contours and are described
  with them in [Image viewer](image-viewer.md).
- *Tools ▸ Contours ▸ Export Contour Lines…*, or the same button in that block, saves the contours of the source picked as a
  DS9 region file or a table of vertices, in the sky frame of the window or in
  cube pixels. It is greyed out, with its reason, while no contours are shown. The PV diagram's contours have no sky: they are written in the
  diagram's own pixels (the offset axis along x, the rows along y).

### Views

- Zoom and pan: the frame and the ticks of the 2-D Slice and of the Product panes
  label the part of the image on screen, at every zoom and pan, and read the sky
  positions of that part (they agree with the cursor readout). Stepping the
  channel keeps the zoom and pan, and so does resizing the pane (the Inspector or
  a dock opening, another layout). A pane you have not zoomed or panned frames the
  whole image again when resized; `r` or *Shift+R* and another slice axis or map
  always do. `r` goes to the view under the pointer, without a click, unless you
  are typing in a field. No other single key changes a view: `3` (stereo), `w`,
  `s`, `p` and the other keys of the underlying graphics library do nothing. The
  last label of the bottom axis ends at its tick, clear of the colour bar.
  The colour bar keeps its width from one
  channel to the next, so Play does not change the slice's scale.
- *Overlay Slice on an Open Image*: sends the current 2-D slice as contours to
  the first open image viewer.
- *Link Views*: keeps cube windows (and the panes of one window) in step:
  camera, channel (matched by spectral value), colour map and blend. The 2-D
  slice and the Product panes share pan and zoom, and every camera change is
  followed, including *Shift+R* and the *Camera* presets. The cursor of a cube's
  slice is an orange crosshair in the slice of every other linked cube, at the same
  sky position through each cube's own projection (not the same pixel), and
  nothing where that position is outside the other cube; it follows with the
  *camera* chip. The chips next to the
  button choose which facets are linked. The *Linked* button of the window
  toolbar and this menu item are one state: either turns Link Views on or off,
  and both show it. Turning it on brings the other open cube windows into the
  group (the status line says how many), so one press links two cubes; turn it
  off in a window to leave the group, the others stay linked. See
  [Figures, movies and linked views](publication-output.md).
- *Panes with variables* (simulation volumes with other variables): the title menu
  of every pane lists the run's variables after the 3-D view and the 2-D slice,
  so each of 1, 2 or 4 panes can show its own variable of the same output in
  this one window; the slice, the time step and (with *Linked*) the camera are
  shared. See [A variable in each pane](pluto-output.md#a-variable-in-each-pane).
- *Add Field…* (left dock, *FIELDS*; simulation volumes with other variables):
  puts a second or third variable of the same run in this window's slice and 3-D
  box, as one picture, instead of a second window. *FIELDS* lists every field of the view as a
  card, the same card as the image window's layers: a tick (shown or hidden), the
  name, the colour map's gradient with its stretch and weight, and an **x** that
  takes the field out of the view and frees what it held (this window's own
  variable is the first card and has no **x**). The slice layout (*Layered*,
  *Additive*, *Split*, *Mirrored*) stays at its top. The selected card (a click, or
  the field's *FIELD* row in Session Data) is the field whose colour map, stretch
  and Min/Max the **Colour map** panel edits, as for an image layer; under the cards
  stay the settings about combining fields: *Weight*, *Opacity by value* (shape,
  *Rev.*), *Threshold* and the colour bar's tick. Each added field's opacity can
  ramp with its value, in the slice and in the box alike. *Add Field…* goes to the
  **active pane**: when that pane shows another variable of the run (see *Panes
  with variables*), the field is drawn over that pane's variable, in that pane
  alone, and *FIELDS* shows that pane's cards (the pane's variable first); every
  such pane keeps its own list, with its own colour maps, and the 3-D box keeps the
  fields of the window's own view. See
  [Several variables in one view](pluto-output.md#several-variables-in-one-view).
- *Link Views* also reaches image windows that have it on: the slice and the
  image follow each other by sky, and the cursor of one is a crosshair in the other.
  See [Link an image and a cube](publication-output.md#link-an-image-and-a-cube).
- *Send Selected Region to Linked Image*, *Send All Regions to Linked Image*
  (under Regions): copy regions to the image windows in the group, placed on the
  same sky.
- *Open in VR*: shows the cube on a PC VR headset through an OpenXR runtime
  (SteamVR, Oculus, Windows Mixed Reality, Monado). Needs a build with VR
  support (not the default macOS build); otherwise it says what is missing.
- *Open in VR Headset…*, *Show on Headset*, *Show Selection in VR Headset*,
  *Headset Activity*: for a Meta Quest, with no OpenXR runtime on this
  computer. See [VR](vr.md) and [VR from the desktop](../use-cases/08-vr-from-the-desktop.md).
- *Refine Selected Box…*, *Clear Refined Box*: see
  [Preview and full resolution](#preview-and-full-resolution).

## Spectrum row

The live spectrum, the spectra you keep (pinned pixel, region, stack, headset)
and a spectrum picked in Session Data share one full-width row at the bottom of
the pane grid. A click on the slice does not add a pane or change the size of
the panes above: they keep their layout (one, two side by side or stacked,
four) and their widths, and give up only the row's height, the same amount
whatever the layout.

- The row is a pane of the grid: the same header with the active border, the
  *Spectra ▾* menu (tick the spectra it shows; they stay in Session Data when
  unticked; below them *Open a spectrum* lists *Spectrum at the probe* and
  *Spectrum of the selected region* when they are not in the row, greyed with the
  reason, for example *(draw a region first)*, when they cannot be opened), *⤴* to pop it out into a window of its own (a second screen: a placeholder with *Bring back* keeps its place under the panes; *⤵*, *Bring back* or closing the window docks it back; the window opens as wide as the row was), *⤢* to maximise it and *✕* to close it. Closing the row gives the
  panes their height back exactly as they were; the spectra stay in Session
  Data and *Show in ▸ Spectrum row* brings them back, as does the next *Keep (+)*
  or, with *Extract Spectrum* still on, the next click on the slice (hovering
  alone does not reopen it). It closes by itself when its last spectrum leaves it.
- It opens tall enough for a readable curve (at least about 110 px between the
  axes, so about 300 px with its header, one line of hint and the plot's own
  title and axes), at most 60 % of the grid. Drag the divider above it to
  change that: a height you set is kept, the plots scroll if it is short. The
  height is remembered with the layout of the file.
- On a short plot the value ticks are fewer and written short (1.5e+05), and
  the legend stands beside the plot, never over the curves.
- *Layered* (default) draws every spectrum in one plot, each in its own colour
  with a legend. *Tabs* gives each spectrum its own tab, named by the spectrum,
  with the plot's own value axis, so spectra of very different amplitude stay
  readable. The tabs are the look of the Results row's tabs (drag to reorder, the
  *x* of a tab takes that spectrum out of the row). A new spectrum opens its own
  tab in *Tabs* and joins the plot in *Layered*. The mode is remembered for the
  window and with the layout of the file. Plots are never stacked one above the
  other, so the plot always has the row's height.
- Spectra in another unit (one saved before the display unit was switched, or a
  region's *Mean value*) or on another spectral axis (a stack over channels in a
  cube without a spectral axis) are never drawn on one axis. In *Layered* they go
  to tabs, one per unit with the spectra of that unit overlaid in it; the tab bar
  appears when there are two or more, and the header says *tabs by unit*. The
  stack of cubes is on the spectral axis and the brightness unit of the cubes, so
  it overlays a probe spectrum of the same cube.
- Switching the spectral axis (*WCS ▸ Spectral Axis*) draws the live spectrum
  again on the new axis, with its channel cursor. Spectra you kept are records:
  they keep the axis they were measured on, so they are not drawn on the same
  axis as the live one. Their cursor stands where the slice's channel is on
  their own axis, and a click on them still moves the slice.
- The dashed line is the channel of the slice, and a click on a plot (without
  dragging) moves the slice to that channel. Both stay linked while the slice
  is in view.
- Click the row or a plot to make it the selected pane: Session Data selects
  that plot's spectrum (in *Tabs*, the tab on show), *Fit Lines…* in the
  row header fits that plot's main curve (the live spectrum when the plot has
  one, else the first added), and *File ▸ Export Selected View* saves its CSV.
  To fit or smooth one spectrum of several, give them tabs or put it in a pane.
- *Keep (+)* in the row header keeps the live curve the row shows. For the
  probe's spectrum, the spectrum
  becomes a product, stays in the row, and the next click on the slice adds a
  new live curve beside it. For the selected region's live spectrum it does what
  *Analyse Region* does. It is off while the row holds only spectra you already
  kept. While the row holds one live curve a line above the plots says how to
  get a second one. While the probe is held by a click, the header reads *held at
  pixel (x, y) · click the slice to resume tracking*. Spectra of regions are
  added to the row too.
- With the selected region's live spectrum in the row, *Region ▾* in the header
  offers *Keep as product* (the same as *Analyse Region*), *Keep Spectra of All
  Regions* and *Overlay All Region Spectra*, the same actions as *Tools ▸
  Regions*.
- Right-click a curve (or a tab) for *Close*, which takes the spectrum out of
  the row and leaves it in Session Data, *Save as FITS (1-D)…* and *Save as CSV…*
  (also in the spectrum's right-click menu in Session Data; the same files as the plot's save buttons, for that spectrum whichever it is,
  a stack included), and *Remove from Session*, which also
  frees its arrays and what the backend holds for it. *Delete* (or *Backspace*)
  with the row selected does the same for the selected plot's main curve: a kept
  spectrum is removed from the session (after the usual question), a live one
  closes. A live spectrum has only *Close*: it goes with its tool, and
  *Spectra ▾ ▸ Open a spectrum* brings it back.
- A spectrum can still be put in an ordinary pane on purpose from the pane's ▾
  menu or *Show in ▸ Pane N*.

## Spectrum controls

Every spectrum plot, in the row or in a pane, carries its own controls, as the
image window's plots do. *Inspector ▸ Analysis* lists tools only.

- A plot that is short (a spectrum in a small pane, the row at its usual height, every plot of a
  *Tabs* row) shows a thin header: *Smooth*, *Fit Gaussian* and a *⋯* menu with the line list,
  the fit range, *Clear Fit*, *Compare* / *Clear Overlays* and the save commands (FITS 1-D, CSV, PNG). What the
  spectrum is and its statistics are in the header's tooltip. A taller plot shows the full
  header, the statistics line and the save buttons.
- A plot too narrow for every button in one line (a pane beside another, a small window)
  keeps the line list, fit range, *Clear Fit*, *Compare* and save buttons in the same *⋯*
  menu, so it never widens its pane at the others' expense: the split stays as it was.
- Plot: intensity (`BUNIT`) against the spectral axis from the WCS. Drag and
  wheel zoom. A dashed vertical line marks the channel shown in the slice.
- Stats line under the plot: `N`, `Min`, `Max`, `Mean`, `RMS`, `Median`,
  `σ(MAD)` (1.4826 × median absolute deviation) and `∫` (integral over the
  spectrum). The figures carry the unit of the value axis, which follows
  *Show as* (for example `Max=3.2 Jy/beam`), and `∫` carries it times the
  spectral unit (`Jy/beam·km/s`). The image window's spectra write theirs the
  same way.
- *Smooth*: display-only kernel (*None*, *Hanning*, *Boxcar 3 / 5 / 7*,
  *Gaussian σ=1 / σ=2*). *Save spectrum as CSV…* writes the raw data.
- *Fit Gaussian* / *Clear Fit* and the range menu beside them, *Load Lines…* /
  *Clear Lines*: see [Spectral analysis tools](spectral-tools.md). *Fit Lines…*
  (several lines, parameters in *Inspector ▸ Parameters*) is in the row header,
  and switches *Tools ▸ Spectral ▸ Spectral Line Fit* on.
- *Compare* / *Clear Overlays*: keeps the current curve on the plot as a
  coloured comparison curve with a legend, so spectra of several regions or
  pixels overlay. Display only; use *Keep (+)* in the row header to keep a curve as a product.
- *Save spectrum as PNG…*, *Save spectrum as CSV…*: the picture, or the data as
  two columns with `#` lines giving the dataset, pixel and sky position.

## View and WCS menus

- *View ▸ Sky Grid on the 2-D Panes*: sky-coordinate ticks on the slice and
  maps. Frame (*Galactic*, *FK5*, *Ecliptic*; a cube opens in its own) and
  format (*Sexagesimal*, *Decimal*) are in the *WCS* menu. Each axis is labelled with the coordinate
  along that edge. Sky coordinates (the ticks, the cursor readout, the
  spectrum's position, the PV path's ends, the catalogue overlay) go through
  the file's own projection (SFL, SIN, TAN, CAR, AIPS GLS and the others),
  read from its header as the image viewer does, so they stay right at the
  corners of a wide cube. For the first moment after a cube opens, before its
  header has arrived, they are read on the linear plane about the reference
  pixel, then redrawn.
- *View ▸ WCS Box in the 3-D View*: a labelled box with RA, Dec and velocity
  ticks around the volume. The RA and Dec ranges are read through the
  projection along the box's edges; the spectral axis is linear.
- Beam: when the header has `BMAJ` and `BMIN` (and `BPA`), the 2-D slice shows
  the beam as a white ellipse in the bottom-left corner. Structures of about
  the beam's size are only marginally resolved. Beam sizes are written in the
  unit that fits them, with three significant digits: milliarcseconds below
  1″ (an ALMA beam reads *22.8 mas × 18.4 mas*), arcseconds, then arcminutes
  above 60″.

## Display units

Pipelines write a velocity in m/s or km/s and a brightness in Jy/beam or
mJy/beam. Two controls show a cube in the unit you want to compare in. Both
only scale what is displayed; the file on disk is never changed.

- *WCS ▸ Spectral Axis ▸ Unit*: m/s or km/s for a velocity axis, Hz, kHz, MHz
  or GHz for a frequency axis. It sits beside the quantity (*As in the File*,
  *Frequency*, *Radio Velocity*, *Optical Velocity*), so an m/s cube set to
  km/s shows the same axis as a km/s cube. The slice header, the spectra,
  the channel titles, the line overlay, moments 1 and 2 (km/s), moment 0
  (the unit's velocity in the integral, for example Jy/beam km/s) and the PV
  diagram follow it. The menu offers only the units of what the axis
  measures; an axis that is neither a velocity nor a frequency has no *Unit*
  entry. Choosing another quantity goes back to that quantity's own unit.
- *Unit* in the Inspector (Properties): for a cube whose header has no `BUNIT`,
  *Set unit…* states the unit of the values (K, Jy/beam…; nothing is
  converted). The colour bars, spectra, statistics, moments, PV and exports use
  it, it is kept with the file (not written into it), and products written to
  FITS carry it as `BUNIT` with a `COMMENT` saying it was typed; *Edit…* and
  *Clear* change and forget it. The same control sits in the image window.
  Spectral-axis units are spelled the same way on every route (`m/s`, `km/s`,
  `Hz`, `GHz`). A velocity axis written in m/s opens in km/s (readout, spectrum,
  PV axis, moments 1 and 2); *WCS ▸ Spectral Axis ▸ Unit* switches it back to m/s.
  Spectra already plotted keep the label they were drawn with until they are
  drawn again.
- *Show as* in the left dock's UNITS section (also *View ▸ Units*): for a Jy-family `BUNIT`
  (`Jy/beam`, `mJy/beam`, `Jy/pixel`) Jy, mJy or µJy with what stands next to
  the Jy kept, so `Jy/beam` is shown as `mJy/beam`; for kelvin, K or mK. The
  colour bar, the cursor readout, the statistics, the region sums and fluxes,
  the contour levels, the spectra, the 3-D cube's threshold and range and the
  moment 0 (`mJy/beam km/s`) are in the unit shown, and values you typed (a
  locked colour range, contour levels, the threshold) keep their physical
  value when you switch. A mask threshold of a moment is typed in the unit
  shown. The control is absent when the unit is unknown: what a unit can be
  shown in is decided by the backend (astropy), and a unit it cannot read is
  offered no conversion. A switch rescales every spectrum recorded in the old
  unit at once, the kept ones and the live region spectrum included, with their
  titles and statistics (a spectrum recorded in another unit is left as it is).

*Export Sub-Cube as FITS…*, *Export Current Channel as 2-D FITS…*, the moment
and PV exports are written in the unit shown, with the matching `BUNIT`
(`uJy/beam` for µJy: a header card is ASCII), and a `HISTORY` line saying
the values were multiplied. The choice is remembered for the file: a window
opened on it later shows it in the unit you last chose (a unit you typed for
the file in the meantime makes the old choice void). Another cube window on
the same file shares that memory, not the live choice.

The 3-D view follows the unit in every render mode: in Local, Remote and Auto
the Threshold field, the colour bar's range, ticks and title, and its
threshold caption are all in the unit shown, and a switch converts them. (A
Remote session itself works in the file's unit; the window converts what goes
to it and what comes back.)

Still in the file's own unit whatever is shown: the Kinematic Lasso, the
line-width map and polarimetry (Stokes planes, RM synthesis), which label
themselves with the file's unit.
The image viewer has the same control; see
[Display units](image-viewer.md#display-units).

Details: [Cube viewer: methods](../../technical/methods/cube-viewer.md),
[Cube API](../../technical/backend-api/cube.md),
[Large cube loading](../../technical/design/large-cube-loading.md).
