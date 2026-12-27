# Regions, PV diagrams, noise

Four analyses drawn on a 2-D view of a cube: region statistics and spectra,
position-velocity (PV) diagrams, noise estimation, and Gaussian components of a
region. Regions also work in the
[image viewer](image-viewer.md). The commands are in the cube viewer's *Tools*
menu and in *Inspector ▸ Analysis*.

For walk-throughs, see [Regions](../use-cases/04-regions.md) and
[Moment maps and PV diagrams](../use-cases/03-moments-and-pv.md).

## Regions

### Drawing

*Tools ▸ Regions*. One drawing tool is armed at a time; choose it again (or press
*Esc*) to disarm it. With a tool armed, a press on an existing region still selects it,
and a press on empty image draws a new one. A finished region does not put the tool
down: the next drag draws another, as in the image viewer.

- *Box Region Analysis*: drag between two opposite corners.
- *Circle Region Analysis*: drag from the centre to the edge.
- *Polygon Region Analysis*: click each vertex, double-click to close.
- *Annulus Region Analysis*: drag the outer radius, then type the inner one
  (drawn in amber as you type). Use it for the local background around a
  source.
- *Point Region* (image viewer): click a pixel for its value; a line is drawn with
  *Tools ▸ Measure ▸ Profile* (*Draw ▸ Line*), or from the shape strip above the image; see the
  [Image viewer](image-viewer.md#tools--regions).
- *Polyline Region* (cube viewer) and *Profile* (image viewer, *Draw ▸ Polyline*):
  click each vertex of a path, double-click to finish; see *Profile Along Path* below.

Releasing the shape adds it to the window's region list. In the image viewer
it is measured at once (see [Region spectrum and statistics](#region-spectrum-and-statistics)).
In the cube viewer its spectrum appears in the live row under the panes (see
[Live region spectrum](#live-region-spectrum)) and nothing is added to Session
Data until you keep it; with *Live Region Spectrum* off, the cube viewer
measures every released shape as a product, as the image viewer does.

### The region list

Every region you draw, import or reopen from Session Data stays until you
delete it, through channel changes and after its spectrum is closed. In the
cube viewer the list is shown on the 2-D slice, on every pane showing a map
of the cube's sky plane (moment maps, line-width maps, the channel pane next to a moment map,
Faraday maps of an RM synthesis box) and on the 3-D cutting plane, also with
*Remote* rendering. An edit in one place shows at once in the others. The
selected region is drawn thicker, lightly filled, with white handles.

A region drawn by dragging (box, circle, annulus, line) needs a drag of at least a
few screen pixels: a plain click adds nothing. A left press made while the middle or
right button is held is ignored.

A drag or click starts a region only on the data. A press outside it adds nothing, and the
status line says why: *The region lies outside the data* when all that was drawn is
outside, *The region starts outside the data* for a drag that began outside and reached
into it. In the image viewer a first ruler or angle click outside the data says the same
of the ruler or angle.

| Action | Effect |
|---|---|
| Click a region | selects it; a click on empty image deselects |
| Drag a region | moves it |
| Drag a handle | reshapes it (box corner, radius, annulus radii, ellipse semi-axis, polygon vertex); the knob above a box or ellipse rotates it |
| Double-click a region | opens *Region Properties…* |
| Right-click a region | *Properties…*, *Analyse*, *Background Region*, *Delete*; a line or polyline also *Add Vertex Here* and *Remove This Vertex* |
| Delete or Backspace | deletes the selected region, or the PV path when no region is selected and PV mode is on (a 2-D pane must have the focus) |
| ⌘Z, ⇧⌘Z | undo and redo region changes (a 2-D pane must have the focus) |

The same commands are in *Tools ▸ Regions*: *Analyse
Region*, *Delete Region*, *Undo Region Edit*, *Redo Region Edit*, and the
tool *HI Mass* (the distance of the HI mass). Where regions overlap, a click on an outline
picks that region, and inside, the smallest one wins. A click on a catalogue
marker selects the source.

### Regions in Session Data

*Session Data* lists the regions under the dataset, in a *Regions* node (in
the cube viewer below *3D Volume* and *2D Slice*). Each row shows the
region's name, its shape and a swatch of its colour. The regions read from
one file sit under a node named after the file, for example
`hcg44.reg (4)`.

| Action | Effect |
|---|---|
| Click a row | selects the region on the image; selecting a region on the image highlights its row |
| Check box of a row | shows or hides that region |
| Check box of a file or of *Regions* | shows or hides all of them |
| Double-click a row | image window: the statistics of the region (measured first when they never were; a point, or a region without area, opens its properties). Cube window: *Region Properties…* |
| Right-click a row | *Properties…*, *Style of N Regions…* (when several rows are selected), *Analyse*, *Rename…*, *Hide* or *Show*, *Background Region*, *Delete*, *Export…* |
| Right-click a file or *Regions* | *Style…*, *Show All*, *Hide All*, *Delete All*, *Export All…* |

In *Region Properties…* the vertex table of a polygon or a line has rows tall
enough for the text typed in a cell. *Add vertex* puts the new vertex halfway
along the edge after the selected row (after the last row when none is
selected; for a polygon that is the closing edge, for a line it continues the
last edge by half its length), so two vertices never sit on one point.

A hidden region stays in the list but is not drawn anywhere: not on the
slice, the map panes, the 3-D cutting plane or the *Remote* 3-D view, and a
click on the image does not pick it. A hidden region selected from its row is
edited, deleted or exported from that row: *Region Properties…* and *Delete
Region* in *Tools ▸ Regions*, and Delete or Backspace on the image, do not
act on it. A file's node counts its hidden regions, for example
`hcg44.reg (4, 1 hidden)`. Hiding, renaming and deleting are region
changes like the others: *Undo Region Edit* takes them back. Spectra made from
a region keep their own rows and carry the region's name at the time they were
measured. The rows made from a region's measurement alone go away with the
region, in both viewers: *Polygon 1 stats* (a region's statistics, which in the image window are not a row of
their own but the sum and mean on the region's row) and the row
of a profile along a line or polyline, together with their Provenance in the
Inspector. *Undo Region Edit* brings the region back but not those rows; analyse
it again to get them.

### Regions on moment maps

The drawing tools also draw on a moment or map pane: arm a shape and draw in
that pane. Every pane the tool can draw in has the amber border. A shape
unfinished when its pane leaves the screen or changes map is dropped.
*Analyse* on a map pane gives the statistics of that map (the Inspector names
it); the spectrum is always the region's mean over the cube. A map not on the
cube's pixel grid (a kinematic fit over a selection's box) shows no regions.

### Region Properties

Sets a region by numbers: centre or polygon vertices, sizes, and the angle of
a box or ellipse. It is a block of the right Inspector's *Parameters* tab, in
the cube and the image window alike: *Properties…* on a region (double-click,
the right-click menu, *Tools ▸ Regions* or a Session Data row) selects it and
shows the block. Selecting another region shows that one in the same block, and
deleting the region takes the block away; *Close* does too. A window without an
Inspector opens the block as a small tool window. *Frame* chooses what the
numbers mean:

- *Image pixels (1-based, as ds9)*: sizes in pixels.
- *ICRS* or *FK5 (J2000)*: degrees or sexagesimal (`hh:mm:ss.s`,
  `±dd:mm:ss`; `13h29m52.7s` and `+47 11 43` are read too).
- *Galactic*: degrees.

Sky sizes are in arcseconds; the angle is counter-clockwise from the longitude
axis, as in ds9. Sky frames need a celestial WCS. *Apply* moves the region to
the typed values.

#### Region style

Below the numbers, each region has a style:

| Field | Meaning | ds9 | CRTF |
|---|---|---|---|
| *Colour* | outline and label colour; *Default* uses the viewer's cyan | `color=` | `color=` |
| *Line width* | width in screen pixels, 0 to 20; *Default* is 2, and a selected region is drawn 1.5 wider | `width=` | `linewidth=` |
| *Line style* | *Solid*, *Dashed* or *Dotted* | `dash=1`, and `dashlist=2 4` for dotted | `linestyle=--`, or `linestyle=:` for dotted |
| *Label* | draws the region's name above it | the name is the `text={…}` | the name is `label='…'` |
| *Label size* | size of the label in points; *Default* is 13 | `font="helvetica 14 normal roman"` | `fontsize=` |

*Apply* sets them with the numbers. Changing only the style leaves the
position alone. The style is drawn on the slice, on the map panes, on the 3-D
cutting plane (also in *Remote* rendering), and in the publication figure
when *Regions* is ticked. Export writes it to ds9 and CRTF files, and an
import reads it back, so a region set to red, width 3, dashed is the same
region after a round trip. A style left on *Default* is not written, so the
file says nothing and the program that reads it uses its own. A region read
from a file shows its label when the file gives one. Whether a label is shown
is not part of ds9 or CRTF: a file written with *Label* off still carries the
name, and reads back with the label shown.

To style several regions together, select their rows in *Session Data* (Cmd or
Shift click) and right-click one of them for *Style of N Regions…*, or
right-click a file or *Regions* for *Style…*. The dialog shows only the style
fields, each with a check box: only the ticked fields change, so regions that
differ in the others keep what they have. One Undo takes the change back.

*Settings ▸ General ▸ Regions* sets the style of the regions you draw from
now on. Regions already in the list, or read from a file, keep their own.

### Live region spectrum

In the cube viewer the spectrum of the selected region is shown in the spectrum row
(*Region spectrum (live)*) and follows the region:

- While you move or resize the region, the spectrum updates about six times a
  second, from the samples of the 3-D view, so it is instant. The pane's header
  says *preview* and how many samples of the view are inside the region.
- When you let go, or select a region in the list or on the slice, the
  backend's mean over every pixel of the file replaces it (the header then says
  *full resolution* and the pixel count). If the region moves again before the
  answer arrives, the answer is dropped: the pane always shows the region as it
  is now. A region seen before at full resolution is not asked for again.
  When the 3-D view already shows the whole cube at full resolution, the live
  spectrum is the full one from the start.
- The spectrum uses the spectral axis chosen for the window (*Spectral axis*
  menu: quantity and frame) and is drawn again when you change it.
- Clicking the empty slice to pan lets go of the selection but leaves the
  spectrum; deleting the region moves the live spectrum to another region
  when some remain, and closes it with the last one.
- Nothing is added to Session Data while you drag. *Keep as product* in the
  row header's *Region ▾* menu (shown with the live spectrum) or *Analyse Region* turns the
  current region into a permanent SPEC product, as described below.
- *Overlay all regions* (*Region ▾* in the row header, or *Tools ▸ Regions ▸ Overlay All Region
  Spectra*) lays the spectra of the other visible regions over the live one,
  each in its region's colour and named in the legend; the live region's own
  curve takes its region's colour too. When regions share a colour (the
  default one, for instance) each gets a different one from a fixed palette,
  so that the curves can be told apart (the legend shows which curve is which;
  the region's outline in the views keeps its own colour). The other curves
  come from the 3-D view's samples, or from the file if that region was
  already shown at full resolution.
- Exporting from the live spectrum (*Save spectrum as CSV*, *Save as PNG*, in the
  row or the Inspector, or *File ▸ Export*) first keeps the region as a SPEC
  product, with its statistics and the region in its Provenance, so that what
  you export can be found again and replayed. The product is made from the
  region's full-resolution spectrum, never from the drag preview or the 3-D
  view's samples: when only the preview is shown, the full-resolution one is
  asked for first (the status bar says so) and the export follows it. If that
  fails, nothing is exported. Exporting the same region again does not make a
  second product.
- *Tools ▸ Regions ▸ Keep Spectra of All Regions* (also in *Region ▾* in the
  row header, next to the live spectrum) makes one full-resolution SPEC
  product per region, hidden regions included, as a background batch with a
  progress dialog and a *Cancel* button (what was kept stays). After you
  import a ds9 or CRTF file with several regions the status bar points to it.

*Tools ▸ Regions ▸ Live Region Spectrum* switches the whole behaviour off
(it is on by default and remembered). The live pane takes a free pane, or
borrows one that is not the slice, and gives it back when the spectrum ends.

### Region spectrum and statistics

*Analyse Region* (or *Keep as product* on the live spectrum) produces a SPEC
product (*Box 1 spectrum*) in Session Data, shown in the spectrum row: the mean per channel over the
region, over all channels. On a preview it is the mean of the preview's
samples inside the region; the provenance's *Spectrum from* line says which.
The spectrum works as for a probed pixel (stats bar, smoothing,
*Compare*, *Load Lines…*, *Fit Gaussian*, CSV export; see
[Cube viewer](cube-viewer.md)).

The numbers of the region on the channel or map shown open as a *Box 1 stats* tab of the
results row under the panes, the same compact grid as the image viewer's *Region Analysis*:
*Statistics* (with *RMS (√⟨x²⟩)* and *σ (MAD)*), *Peak* with its pixel and sky position, and the *Flux* (or
*Σ T ΔΩ*) with its error. The subtitle names what they were measured on (*channel 123
(1420.4 MHz)*, or the map). The tab is one per region: *Analyse* again replaces it; scrubbing
to another channel measures the region again on that channel (only the tab on show; the
others say which channel their numbers are of and refresh when you open them, and a tab whose
channel cannot be measured, because a map is shown under the slice or the slice is off screen,
says so instead of keeping old numbers quietly); moving or resizing the region
marks the tab as of the earlier shape until you analyse it again. Closing the tab keeps the
product in Session Data (double-click it to reopen); right-click the region ▸ *Clear
Statistics*, or delete the region, to remove it. Nothing switches the Inspector to
*Parameters*: the product's provenance is there when you select its row.

The 2-D statistics are also in the product's provenance (*Inspector ▸
Parameters*): *Valid pixels*, *Blanked / NaN*, *Min*, *Max*, *Mean*, *Median*
and *Std dev* (about the mean), each with the unit of the map measured
(the cube's brightness unit, e.g. *Jy/beam*, on a channel; the map's own unit, e.g.
*Jy/beam km/s*, on a moment map). *2D stats from* names the
data they were measured on: the channel with its spectral value (*channel 123
(1420.4 MHz)*), or the moment map by its name, and the pane when it was a product
pane. On a channel or a moment-0 map the flux follows (see
[Region flux and HI mass](#region-flux-and-hi-mass)). The status bar line reads
as the image viewer's readout does: *Region 1 · channel 123 (1420.4 MHz) ·
Σ 12.5 Jy/beam · μ 0.25 Jy/beam · median … · n/N px*; on a map shown below the
cube's resolution Σ is scaled by the block each pixel stands for and marked ≈.
In the image viewer a *Region Analysis* window shows them, with *Sum*, *RMS (√⟨x²⟩)*, *Peak* and its pixel, and adds σ (MAD)
(1.4826 × median absolute deviation), the flux (*Flux*) with the peak
SNR, and per-layer values for a Stokes
set. Blank pixels are left out.

### Region flux and HI mass

*Analyse* gives what the sum of a region means in the map's unit (`BUNIT`,
or the unit inferred from `TEMPSCAL`/`BTYPE`/`LABEL`), in both viewers:

| Unit | Result |
|---|---|
| Jy/beam (with a beam) | *Integrated flux* S = (Σ − N · mean_bg) / Ω, Jy or Jy km/s |
| Jy/pixel | *Integrated flux* S = Σ − N · mean_bg, Jy or Jy km/s |
| MJy/sr, Jy/sr | *Integrated flux* S = (Σ − N · mean_bg) · Ω_pix, Jy (SPIRE maps are extended-source calibrated) |
| K, K km/s | *Mean W* (or *Mean T*) and *Σ W ΔΩ* in K km/s arcsec², with ΔΩ the pixel area. Not converted to Jy: T_A* needs the main-beam efficiency η_mb, and *Flux note* says so |
| unknown, or Jy/beam with no beam | no flux, and the reason |

| Value | Meaning |
|---|---|
| *Integrated flux* | as above, with its error |
| *Flux error from* | the background region and its pixel count, mean and σ, or the map noise |
| *Beam area* | Ω = π · BMAJ · BMIN / (4 ln 2) in pixels, and the beam |
| *Flux note* | how the unit was read, and when the numbers are approximate |
| *Flux warning* | the map looks masked or thresholded (see below) |
| *HI mass* | M_HI = 2.356 × 10⁵ D² S M☉ (D in Mpc, S in Jy km/s), on a moment-0 map in Jy of the 21-cm line: none when the rest frequency is another line's (CO), and a note when there is no rest frequency |

Σ is the sum of the region's N valid pixels. A moment-0 map is in Jy/beam
times the cube's spectral unit, and a velocity axis in m/s is converted to
km/s. A frequency axis is converted with the rest frequency (Δv = c Δν / ν₀)
in the cube viewer, as the backend's HI products do; without a rest frequency,
and in the image viewer (an exported map has none), it stays in Jy Hz. A peak
or mean map gets no flux. A map whose unit is unknown is never taken as
Jy/beam: it gets no flux, and the row says the unit is unknown.

*Error*. The pixels within a beam are correlated, so the region holds N / Ω
independent beams (one, when it is smaller than a beam), and with a
background region the error of its mean, subtracted N times, adds in
quadrature. For Jy/beam:

σ_S² = σ² N min(N, Ω) / Ω² + σ² N² min(N_bg, Ω) / (N_bg Ω²)

with N_bg the background region's valid pixels. The other units use the same
count times their own per-pixel factor; without a beam the pixels count as
independent, and *Flux note* says the error is then a lower limit. A σ that cannot be measured
(zero, or fewer than two pixels) gives no error.

*Background region*. Right-click a region (on the image or in Session Data)
and tick *Background Region*. *Analyse* on another region then subtracts the
mean of the nearest background region, measured on the same map, and takes its
standard deviation as σ. It is drawn dashed with a `bg` tag at its top-left corner, after its name when it shows one (a
dashed or dotted style you chose is kept), its Session Data row ends with
`· background` and is in italics, and *Region Properties…* says what the mark
does; it stays one when hidden. It is ds9's `background` property, so a region file with
`# background` brings it in and an export writes it back. Without a background
region nothing is subtracted, σ is the MAD σ of the whole map (in the image
viewer, of the pixels loaded; below full resolution, no error), and the second
term goes.

*Masked moment maps*. A moment computed with *Enable threshold mask* drops the
faint emission and the noise: the flux comes out high and σ small or zero.
*Flux warning* says so when the moment was computed with the mask, or when
more than a fifth of the noise pixels are exactly 0 or blank (an exported
masked map). Compute the moment with the mask off for fluxes.

*Beam*. A cube with one beam per channel (a `BEAMS` table) uses its header
beam, and *Flux note* says so; an exported moment map carries the beam of the
central channel of its range.

*Distance*. *Tools ▸ Regions ▸ HI Mass* puts a *Distance* field in *Inspector ▸
Parameters*, with the formula M_HI = 2.356 × 10⁵ D² S under it (D in Mpc, S in
Jy km/s). It takes a distance in Mpc (`25`) or a redshift (`z=0.0046`), and the
setting is kept. The tool is offered only while the map shown is an HI flux (a
moment 0 in Jy/beam km/s, Jy km/s and the like, a middle dot is read as a
product); the mass assumes the HI 21-cm line. A per-beam map also needs the beam
(BMAJ/BMIN) in its header, or the tool is greyed with "needs the beam". On any
other map it is greyed and its tooltip names the unit shown. In a cube window it
follows the moment maps held. A redshift gives the luminosity distance
D_L in Planck18 and the mass M_HI = 2.356 × 10⁵ D_L² S / (1 + z) M☉, the flux
being measured in the observed frame (Meyer et al. 2017, PASA 34, 52). Below
cz = 1000 km/s peculiar velocities (about 300 km/s) dominate a distance from
the redshift, and the result says so: type a distance instead. The setting is
kept between sessions and used by both viewers. Leave it empty to show no
mass.

On a reduced map (a preview) the flux is computed from the displayed pixels,
each counted for the block it stands for. The σ of block means is not a
pixel's, so flux and error are marked approximate.

Example: HCG 44 (`hgc44.fits`), moment 0 over channels 21 → 101 with the mask
off, circles on the galaxies and an annulus between 4′ and 5.3′ around the
central pair marked as background (2186 pixels). NGC 3190, NGC 3187 and
NGC 3185 give 3.32 ± 0.27, 5.80 ± 0.35 and 1.36 ± 0.35 Jy km/s (Ω = 30.66
pixels, σ_bg = 48.17 Jy/beam m/s), and at 25 Mpc 4.9, 8.5 and 2.0 × 10⁸ M☉.

Reopening the row in Session Data redraws the region, selected, and its
numbers. The Inspector's values can be copied (right-click ▸ *Copy*), and
*Export recipe as JSON…* saves them with their parameters.

Commands that take a box start from the selected region's bounding box:
*Estimate Noise...*, *Export Sub-Cube as FITS…*, *Mask 3-D Region…*, *Refine
Selected Box…* and *Rotation Measure Synthesis…*.

### Exporting regions

*Tools ▸ Regions ▸ Export Region (CRTF/DS9)…* writes regions for CARTA, CASA
or ds9, in sky (FK5) or pixel coordinates. It first asks which regions to
write: the visible ones, all of them with the hidden ones, or the selected
one. Hidden regions are written only when you choose so. It also offers a
third frame: each region in the frame it was typed in. Colours, labels and
other properties are written back. *Export…* on a row of Session Data writes
that region; *Export All…* on a file or on *Regions* writes those regions,
all of them unless you choose the visible ones only.

### Importing a region file

*Tools ▸ Regions ▸ Import Region (CRTF/DS9)…* reads a ds9 or CASA CRTF file
into the region list, in both viewers. One Undo takes the whole import back.

- Shapes: circle, ellipse, box, polygon, point, annulus (also elliptical and
  box annuli; a multi-radius annulus becomes one ring per pair of radii), and,
  drawn but not measured, lines, vectors and text.
- Frames: FK5, ICRS, FK4 (B1950), galactic and ecliptic, in degrees or
  sexagesimal, placed through the dataset's full WCS; ds9 `physical` through
  `LTM`/`LTV`. CRTF pixel positions count from 0, as CASA writes them.
- Colours, line widths, line styles, labels (`text={…}`) and other properties
  are kept; see [Region style](#region-style).

A report next to the viewer lists every line that did not become a region,
with the reason (unsupported shape such as `panda` or `compass`, a frame the
backend cannot convert, a sky region without a celestial WCS, a region off the
projection, a zero size). A `.reg` or `.crtf` file opened with *Tools ▸ Catalogue ▸ Load Catalogue
Overlay…* is read the same way.

### Profile along a path

A *polyline* region is a path of two or more vertices: a jet, a filament, a
ridge. *Tools ▸ Regions ▸ Polyline Region* arms it in the cube viewer (on the slice or on a sky map in a
pane), and *Tools ▸ Measure ▸ Profile* with *Draw ▸ Polyline* in the image viewer: click each vertex and
double-click (or right-click) to finish. It joins the region list as *Polyline n*,
is moved, reshaped and exported like the other regions, and is written as a ds9
`segment` and a CRTF `polyline`. Drag a vertex to move it; right-click the path
for *Add Vertex Here*, or a vertex for *Remove This Vertex*.

*Tools ▸ Regions ▸ Profile Along Path* (cube viewer) and *Tools ▸ Measure ▸ Profile* (image viewer) plot the values along the selected line or
polyline against the distance along it, in arcsec on the sky (pixels when there
are no sky coordinates). Its settings are in *Inspector ▸ Parameters*:

- *Path*: the selected line or polyline, with its number of vertices and length.
- *Plane* (cube viewer): the channel on screen. The profile is read from the file
  at full resolution; a map in the slice or a pane is not profiled.
- *Sampling width*: the number of parallel cuts, one pixel apart and centred on the
  path, averaged at each sample. 1 reads the pixels on the path; the arcsec it
  amounts to shows after the first profile.
- *Measure*: reads the profile (the same as *Analyse Region* on the path).
- *PV along path*: cuts a position-velocity diagram along the same path, in this
  cube (or, from the image viewer, in the cubes of the Link Views group).

Samples lie a pixel apart along the path, by bilinear interpolation; one off the
image or touching a blank pixel is left out. A path through collinear vertices
gives exactly the profile of the straight line between its ends, and a bent path
walks its legs in turn, so the distance is the length walked. The plot's *Save
PNG* and *Save CSV* write it; the result is also kept in *Session Data* with the
path it was taken on. Deleting the path closes the plot and removes its rows from
*Session Data* (Undo brings the path back; measure it again for a new plot);
removing a row from *Session Data* closes its plot too. Dragging a vertex, or
adding or removing one, while the plot is open reads the profile again when you
let go, so the plot always shows the path on the image.

## Position-velocity diagrams

### Drawing the path

1. *Tools ▸ Spectral ▸ Extract PV Diagram…*.
2. Click on the 2-D slice (or a moment map) to place the vertices.
3. Double-click or right-click to finish. The diagram is computed on the
   backend at full resolution and opens in a pane, and the tool goes off: the
   path stays on the image, without the click hint.

Every cut is a PV diagram of its own. Switching *Extract PV Diagram…* on again, or
pressing *New path* in a diagram, starts a new path: the previous path leaves the
maps, and the new cut becomes another row in Session Data (*PV diagram*, *PV diagram 2*,
…) with its own diagram. The earlier diagrams keep their paths and their settings.

To change the path of a diagram, press *Edit path* in that diagram (the prompt over
the image then says what the tool does: drag a vertex or the path, instead of
"click points"). While it is on, the path can be edited and that diagram follows:

| Gesture | Effect |
|---|---|
| Drag a handle | moves that vertex |
| Drag the path | moves the path |
| Shift + drag the path | rotates it about its centre |
| Double-click on the path | adds a vertex |
| Right-click a vertex | removes it (at least two remain) |

The wheel zooms and the middle button pans. Turning *Edit path* off freezes the
path; *New path* in the diagram starts over.

Each vertex of the path carries its number on the image, counted from 1, so a
bent path can be followed against the diagram: the same numbers are marked on
the diagram's offset axis (a dashed line at each vertex), listed with their
offsets in the header's *Vertices* row, and recorded in the product's
provenance and in the exported FITS. With *Smooth curve* on the cut runs along
a curve through your vertices, and the diagram marks only the vertices you
placed, at their distance along that curve. The exported FITS lists the samples
of the curve in its history rather than your vertices.

### Drawing on a moment map

This works for any map on the cube's grid: a moment map, and a 2-D map added
with *Data ▸ Add 2-D Map to Session…*. Click the map's pane to make it active, then arm *Extract PV Diagram…* or
the probe: the tool works on the map, which keeps its title and colours. If
the 2-D Slice was in another pane, that pane keeps the name *2D Slice*: it
follows the channel bar while the tool draws on the map. The colour bar beside
the map on the 2D Slice has the map's title, unit and range, and the 3-D view's
cutting plane keeps showing the current channel, with the channel's colours.

While *Extract PV Diagram…* or *Extract Spectrum* is armed, both panes are
framed in amber and take the cross cursor: the map and the 2D Slice. A click on
the one the tool is not drawing on moves the tool there and starts the path or
the spectrum on that same click. A path half drawn is cancelled by the move, and
the status line says so; a finished one stays. The region shapes draw on either
pane without moving. *2D Slice* in a pane's menu (or in Session Data) brings the
channels back to that pane.

### Where the PV path is shown

The path, with its handles and vertex numbers, is shown on the pane where it was
drawn or is being edited, and only while its PV is the one selected in Session Data
or its diagram is in the active pane. When you select another product or pane, the
maps are clean again; selecting the PV row (or clicking its pane) brings its path
back to the map it was drawn on, ready for *Edit path*. Removing the PV from Session
Data frees its diagram and takes its path off every map. The other sky maps (the 2D
Slice, a line-width or another moment map) show nothing of it. Right-click the *PV
diagram* row in Session Data ▸ *Show path on all maps* puts a thin line, without
handles, on those maps too, and keeps it there whether or not the PV is selected. It
is off by default and belongs to that diagram.

### The diagram

In a small pane the path and sampling boxes at the top stand one above the
other, with each value under its name, and the colour bar keeps the labels that
fit its height (the ends and the middle, then the ends only), so no text is cut
or overprinted.

Footer controls (in a narrow pane they wrap onto a second line):

- *Width*: width of the cut across the path, in cube pixels, and next to it
  the same width in arcsec (what a pixel of width is on the sky times the
  pixel count). Type either: a width in arcsec is rounded to the nearest whole
  pixel width, at least one. Values across the band are averaged. The header,
  the provenance row and the FITS (`PVWIDTH` in pixels, `PVWIDARC` in arcsec)
  give both.
- *Range*: the part of the spectral band to cut, as *Channels* (counted from
  1) or as values of the spectral axis shown (km/s or Hz, in the axis and frame
  chosen under *WCS ▸ Spectral Axis*). Leave a side empty for the end of the
  band; *Whole band* clears it. Only those channels are read and drawn, so the
  diagram covers the line and not the whole band. A FITS saved with a range
  has the same channels (`PVCHAN1`, `PVCHAN2`, 0-based) and its spectral axis
  starts at the first of them.
- *Path as region…*: puts the path in the region list as a polyline and, if you
  say so, the polygon of the band's width, and opens the region export (ds9 or
  CRTF, in pixels or the sky frame). ds9 writes the path as a `segment`; CRTF
  as one `polyline`.
- *Path from region*: takes the selected line or polyline region (a ds9
  `segment`, a CRTF `line` or `polyline`) as the PV path and cuts along it. A
  CRTF file of several lines gives several line regions: select one of them.
- *Extract PV in Cube…* (image viewer): a line drawn on a 2-D image of the same
  sky, with as many vertices as you give it, becomes the path here. See
  [Link an image and a cube](publication-output.md#link-an-image-and-a-cube).
- *Smooth curve*: a smooth curve through the vertices instead of straight
  segments, for a warp or spiral arm.
- *New path*: discards the path and starts a new one.
- *Save as FITS…*: writes a 2-D FITS to Workspace Exports: offset along the
  path in arcsec (`CTYPE1 = 'OFFSET'`), the cube's own spectral axis, `BUNIT`
  and beam, the width and step, and every vertex as `HISTORY`.
- *Save as PNG…*: saves the picture, as a PNG or, choosing the PDF filter (or
  typing a `.pdf` name), as a vector PDF. The colour map, the colour bar and
  the contours in view are in the file as they are in the window.

With the diagram's pane active, *Inspector ▸ Display* has, under *Scale*:

- *Color map*: any map of the registry, as for the other panes (Inferno until
  you pick one), including the single-hue ones. The colour bar follows it and
  the scale.

Contours are not a display setting: they are the cube's *Contours* tool, with
the diagram as one of its sources. Turn on *Tools ▸ Contours ▸ Show Contours*
with the diagram's pane active, and pick *PV diagram* in the *Contours of* box
of *Inspector ▸ Parameters*; *Show contours*, *Delete* and *Export Contour Lines…*
work there as for the other sources (the export is in the diagram's own pixels).
They are drawn over the diagram with the same settings as the image viewer's and
the cube's slice (see [Image viewer](image-viewer.md)): levels by count, by n ×
σ, logarithmic or a typed list; an optional smoothing (in pixels of the diagram,
or in arcsec along the offset axis); one colour, a colour map or a colour per
level; the line width; dashed negative levels. The first diagram starts as the
other viewers do: 3, 5, 10 and 20 σ (with −3 σ for a radio unit). σ is the noise
of the diagram's own pixels, 1.4826 × the median absolute deviation, which a
ridge of emission hardly moves; type another value or press *Estimate* to
measure it again. Averaging over the width lowers the noise, so the PV's σ is
smaller than the cube's. The settings stay when the cut changes, so moving the
path redraws the same levels. The publication figure is made from images, not
from this diagram: to get it as a figure, save the diagram as PNG or PDF here.

The X axis is the offset along the path, from 0 at the first vertex, in
arcsec with a celestial WCS (pixels otherwise). The Y axis is the spectral
coordinate placed by value, so a decreasing or non-linear axis is drawn
correctly. PV diagrams made with version 1.0.1 or earlier on a cube with a
decreasing spectral axis were mirrored and should be redone. The spectral axis
must be the cube's third axis.

## Noise estimation

*Tools ▸ Statistics ▸ Estimate Noise...* measures σ = 1.4826 × MAD (median
absolute deviation) per channel over a box of the cube. Pick a box in the same
field as the source, free of emission in the chosen channels, and large (a few
thousand pixels per channel).

Switching the tool on puts its parameters in *Inspector ▸ Parameters*, under
the caption *ESTIMATE NOISE* (switching it off clears the amber box):

- *Spatial region (pixels)*: *X (columns)* and *Y (rows)* ranges. Default:
  the whole cube, or the selected region's bounding box. *Reset to Full
  Extent* restores the whole cube.
- *Spectral range (channels)*: *Start → End*; default all channels.
- *Estimate*: runs it.

The box is remembered per cube, and while the tool is on, or its result is open,
it is drawn in amber on the slice and in the 3-D view. The result opens as a
*Noise Estimation* tab of the results row under the panes (the same row as in the image
viewer); estimating the same box again replaces the tab, and closing the tab clears the
amber box.

The result panel gives σ and MAD per channel as *Mean / Median / Min / Max*,
and warns when much of the box is blank: above 20 % blank, a note; above 50 %,
σ is computed without the exact zeros, and you should move the box inside the
data. The estimate is kept in Session Data (`Noise σ=… (x …, y …)`);
double-click the row, or right-click ▸ *Show the Numbers Again*, to reopen the
panel. A new box adds a row; the same box updates it.

The median of the per-channel σ is then used by *Compute Moment…* (*3σ of the
noise estimate*), the *Line-width Map* mask (3σ) and the *Kinematic Lasso*
threshold, and each records it in its provenance. Without an estimate each tool
uses its own σ over the whole cube.

For an image the same noise is one action in the image viewer: *Tools ▸ Regions ▸
Estimate Noise…* (background regions averaged, or the whole image sigma-clipped;
[Image viewer](image-viewer.md#tools--regions)).

## Gaussian components of a region

*Tools ▸ Statistics ▸ Gaussian Components* fits elliptical Gaussians to the
compact sources inside a region of an image: the continuum image of a target,
a moment-0 map, one channel of a cube. It is in the image viewer and in the cube
viewer (on the 2D slice or on a moment map, whichever pane you are working
in), and it is the same tool in both. The fit runs on the backend and reads
only the region, so it works with *Remote* and on very large images.

The tool's block in *Inspector ▸ Parameters* numbers the four steps where you
do them: 1 draw an area region, 2 add or pick components, 3 fit, 4 keep as
regions. *Fit* stays greyed, and its tooltip says why, until a region with an
area is selected.

1. Select a region with an area (box, circle, ellipse, polygon). The fit
   uses the pixels inside it, and *Fit* is greyed until there is one.
2. Switch the tool on. Its parameters are in *Inspector ▸ Parameters*:
   - *Brightest peaks*: with no component listed, the fit starts from this many
     of the brightest peaks of the region.
   - The component table: type or fill in the starting values (x and y in
     pixels, peak, major and minor FWHM in arcsec, position angle in degrees
     East of North). An empty cell is chosen by the fit: the peak from the pixel
     under x, y, the sizes and angle from the beam. Right-click a cell and
     choose *Hold fixed in the fit* to hold that value fixed (the cell turns
     italic). The cells show four significant digits (a small or large value in the
     short form `1.235e-4`); the full value is in the cell's tooltip and in the
     editor, and is kept until you edit the cell. The results table has every digit. *From points* adds a component at every Point region on the
     image: draw them with *Tools ▸ Regions ▸ Point*, one on each source.
   - *Background*: none, a constant, or a plane (a constant and a slope in x and y).
   - *Errors from*: *Image noise* refits the fitted model injected into
     source-free parts of the same image, so the errors follow the real,
     beam-correlated noise (slower; the default). *Fit covariance* is quick but
     assumes independent pixels, which an interferometric image is not: its
     errors are too small.
3. *Fit*. The table of the result opens, one row per component:
   - peak and integrated flux (in Jy when the image is in Jy/beam and has a beam;
     otherwise in the image's unit times pixel²);
   - centre in pixels and in the image's world frame;
   - major and minor FWHM in arcsec and the position angle East of North;
   - when the beam is known, the sizes with the beam taken out. A component no
     wider than the beam is *unresolved*: its deconvolved size is 0 and the table
     gives the upper limit the data allow (95 %).

   All with 1σ errors. *Export CSV…* writes the table with lines at the top
   (`# key: value`) saying what was fitted, on which map and region, how the
   errors were measured, the beam and the background.

The table in *Inspector ▸ Parameters* then holds the fitted values, flags kept,
so pressing *Fit* again is a refit from the previous result. Add or remove a
component, fix a parameter that wandered, change the background, and fit again.

What a run leaves:

- an ellipse (the FWHM contour) for every component, drawn in the region list
  like any region. A new run replaces them; *Keep as regions* (in the settings
  or in the table window) makes them ordinary regions, which the next run leaves
  alone and which export, move and delete like the others;
- *Model of fit N* and *Residual of fit N*, the model and the data minus the
  model over the region's bounding box, as maps: derived layers in the image
  viewer, images in a pane in the cube viewer. The residual should look like noise;
- a Session Data row (*Gaussian fit of …*) with the numbers in *Provenance* and
  the recipe, reopened by a double-click (the table and the ellipses come back).

Removing the row, or the model and residual rows, frees what they hold; the
unkept ellipses go with the row.

On a cube's moment map the moment is first written out and opened on the
backend, as for the other moment-map tools, and kept until it is recomputed.

Notes:

- The fit refuses more components than it can constrain (8 at most), more free
  parameters than pixels, and a flat region.
- A component that ends on a fit limit (a width at the largest or smallest the fit
  allows, a position at the edge of the fitted window) did not converge on a source.
  A value on a limit has no error, and when a width is on its limit the component
  has none at all, because refits that all stop on the same limit spread by nothing.
  The table writes *at limit* where the error would be (the tooltip says which
  parameters), the CSV has an `at_fit_limit` column and a `# warning:` line, and the
  notes under the table name the component. Start it closer to the source, fix a
  width, or narrow the region.
- Two components closer than about a beam are not separable by the data: expect
  large, correlated errors, and a residual that says so.
- Sizes are in arcsec along the image's pixel scale; an image with strongly
  non-square pixels is measured with the mean scale.

Details: [Regions, PV, noise: methods](../../technical/methods/region-pv-noise.md),
[Cube API](../../technical/backend-api/cube.md),
[Regions API](../../technical/backend-api/regions.md).
