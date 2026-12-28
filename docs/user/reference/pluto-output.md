# PLUTO simulation output

A [PLUTO](https://plutocode.ph.unito.it/) run's binary output opens in the cube
viewer (a 2-D run in the image viewer), one variable at a time. The backend
reads the variable in place in the file, so even a 2048³ density (32 GB) opens
without a copy. Open it with *File ▸ Open…*; set *File type* to *All files*,
since PLUTO files are not in the default list.

For a walk-through, see
[Large cubes and simulations](../use-cases/05-large-cubes-and-simulations.md).

PLUTO's `.vtk` output opens too, the same way and with the same units and time
series: see [VTK files](vtk-files.md#pluto-vtk-output).

## What to open

PLUTO writes each output as raw samples, with two text files in the run
directory:

| File | Contents |
|---|---|
| `dbl.out` or `flt.out` | One line per output: number, time, step, layout (`single_file`, as `data.0042.dbl`, or `multiple_files`, as `rho.0042.flt`), byte order and variable names. |
| `grid.out` | The geometry and the cell edges along x1, x2 and x3. |

Open either:

- the `.out` file: the newest output it lists opens, on its first variable
  whose file is present;
- a data file (`data.0042.dbl`, `rho.0042.flt`): that output, on that variable
  (the first one for a `data.*` file).

A data file whose size does not match the grid and the `.out` line is
refused, with both sizes.

## Where the files are

VisIVO looks for `dbl.out` / `flt.out` and `grid.out` in the data folder, in
its parent and in the folder above that (the run folder, when the data are in
`out/`). `definitions.h` (or a `pluto.ini` that sets a `UNIT_*`) is looked for
in those folders and in the folders beside the data folder (a `src/` next to
`out/`). The nearest file wins.

When a file is not found, a dialog lists the three files: each row shows what
was found and has a **Browse…** button into the backend's own file system, so
the files can be anywhere the backend can read, also on a remote backend. The
required ones are marked: `grid.out`, and `dbl.out` / `flt.out` unless the file
holds a single variable (see below). `definitions.h` is optional; it only gives
the physical units.

- The files are checked before they are kept: a grid or `.out` that does not
  describe the data file (a size that does not match, an output the `.out` does
  not list) is refused, with the reason, and nothing is kept.
- The choice is kept **for the run folder** (the folder of the data file), on
  the backend. The next output of the run, and the other variables of the same
  one, open without asking.
- To change it later, use **Run files ▸ Files…** in the *UNITS* section of the
  left dock, below *Units*. A new `definitions.h` changes the units at once; a new grid or
  `dbl.out` is used when the dataset is opened again. *Forget kept files* goes
  back to the automatic search.
- *Data ▸ Cartesian View of a PLUTO Output…* asks the same question when the
  grid is not found.

### A single variable without `dbl.out`

A file named `<variable>.NNNN.dbl` or `.flt` (`rho.0000.dbl`) opens with only
its `grid.out`: the variable is the one in the name, the sample type the
extension, and the file size must be exactly the grid's cells times 8 (`.dbl`)
or 4 (`.flt`) bytes. The byte order is read from the values (PLUTO writes the
machine's own). The output's time and step are not in the name, so they are not
shown. A file of the wrong size is refused with both sizes; a `data.NNNN.dbl`
that holds several variables needs its `dbl.out`, since the names are only
there. Without `grid.out` the grid cannot be known: choose it.

## Variables

The other variables of the output are listed in *Session Data* as
*Field: name*, and in the title menu of every pane, after the 3-D view and the
2-D slice. They are all in the one window of the output: opening a variable
(a double-click on its row, or its file from *File ▸ Open…*) puts it in a pane
of that window and does not open another. With `multiple_files`, only the
variables whose files are present are listed. Face-centred magnetic fields of
a constrained-transport run (`Bx1s` …) are not listed.

### A variable in each pane

Choose *1*, *2* or *4* panes in the window toolbar and give each pane a
variable from its title menu (the title then reads, for example, *Pressure
(dyn/cm²)*). The panes share what the window has: the slice plane and its axis,
the time step of a run's timeline, and the camera when *Linked* is on (zoom and
pan one 2-D pane and the others follow). Each variable keeps its own colour
map, stretch and range, and the colour bar of a pane stands beside it, not over
the picture. The 3-D view and the slice are of the window's own variable; the
title of each names it.

A variable is read when a pane first shows it, one plane at a time, and let go
when no pane shows it (switching the pane to another view, or going from four
panes to one), with its dataset on the backend. While it is being read the
pane says so. A pane can be popped out into a window of its own and docked back
as any pane can; popped out, it keeps showing its variable and its plane
follows the slice of the main window. *Show on Headset* sends the variable of
the active pane, and a variable switched in the headset is shown in a pane. The
variable of each pane is part of the layout saved with that output file: it comes
back when you open the same file again, and goes on to the next output of a
timeline in the same window. Another file opens with one pane.

## Several variables in one view

To see two or three variables of the run together (a passive tracer over the
density, ρ beside p), open one and use *Add Field…* in the left dock, *FIELDS*.
It lists the other variables of the output; pick one and it joins this window,
with a *FIELD* row in Session Data. At most three fields are in one view, this
one included. *FIELDS* has one card per field, the same card as an image layer in
the image window: a tick (shows or hides the field), its name, the gradient of its
colour map with its stretch and weight, and an **x** that takes the field out and
frees what it held. This window's own variable is the first card and has no **x**.
Click a card to select it (selecting the field's row in Session Data does the same):
the **Colour map** panel then edits that field's colour map, stretch (*Linear*, *Log*,
*Sqrt*, *Square* or *Power*; a positive field over three decades starts on *Log*) and
*Min* and *Max*, as it does for an image layer. The fields show the range the colour
bar shows. A Min typed above the Max (or a Max below the Min) keeps the end you typed and
moves the end that follows the data; if you typed both ends and they cross, the fields are
outlined and the note says so. In *Log* an auto Min is the data's positive floor, and the
bars say whether an auto end comes from the plane or from the volume. A new field starts on a
black-to-colour map so that fields add up as dyes. Under the cards are the settings
about combining the fields: the *Weight* of the field in the slice, a *Threshold*, the
colour bar's tick and *Opacity by value* (below). Every field must be on the same grid.

**On a pane that shows another variable.** *Add Field…* adds to the pane you are working in
(the active one, with the amber border). On the 3-D view or the 2-D slice it adds to the
window's own view, as above. On a pane that shows another variable of the run (for
instance *prs* or *vx2*, picked in the pane's title menu) it adds the field to that pane
only, drawn over the pane's variable: *FIELDS* then lists that pane's cards, the pane's
variable first, and the *Slice layout* box applies to it too. Every pane keeps its own list,
so *prs* can carry *vx1* in one pane and *vx2* in another, each with its own colour map, and
the 3-D box is not changed. Each field's colour bar stands beside the pane's picture, one
after the other, never over the data. The selected card's colour map is edited in the
**Colour map** panel (the pane's own variable: the pane's colour map). The **x** on a card
takes the field out of that pane and frees what it held (its planes here and its dataset on
the backend) unless another pane or the window's own view still uses it; removing the field's
*FIELD* row in Session Data takes it out of every pane. At most three fields are in one pane,
the pane's variable included. **Drag a card** to change the order the fields are drawn in
(the order of *Layered* and *Split*; the colour bars follow it): the card goes where the
line shows when you drop it, and the layout remembers the order. The pane's own variable stays
the first card and cannot be dragged or dropped above. The cards of the window's own view (the
3-D box and its slice) are dragged the same way: the order is the one the fields are composed
in on the slice and in the box, and the colour bars follow it. A variable that the window's own
field names (the slice and the 3-D box) is not offered to a pane. The lists are part of the layout saved with the output
file and go on to the next output of a timeline, by name. So are the colour map and the stretch
(linear, log, square root, square, power) of each pane's variable and of each added field, and the
opacity of an added field, all by the field's name: reordering the cards never swaps their colours.
Min and Max are not kept (they follow the data). A layout saved by an earlier version has no colour
maps: its fields open with the defaults. The window's own view is saved in the same way: the
fields added to it, their order, each field's colour map, stretch and opacity (by name), and the
colour map and stretch of its own slice. They come back when the file is opened again, once the
run's variables are known (a field the run does not have is left out), and go on to the next
output of a timeline. Min and Max follow the data there too.

**Opacity by value.** With *Opacity by value* ticked (it is, for each added
field), a field's opacity ramps with its value: 0 at the bottom of the range, 1
at the top, times the field's *Opacity*. The shape box picks the ramp (*Linear*,
*Log*, *Sqrt*, *Square* or *Power*, the last with its exponent) and *Rev.* turns
it round (opaque at the bottom, clear at the top). The ramp is a choice of its
own, apart from the colour stretch, and it opens *Linear*: over several decades
a *Log* ramp makes the 3-D box nearly opaque. The range is the *Min* and *Max*
you typed; where you did not, it runs from the median to the 99.9th percentile
of the field's voxels, so the commonest half of the voxels stays transparent and
the field's structures show over the other field. It is the same in the slice and in the box (the colour map keeps
its own range, a plane's in the slice). Two layered fields then blend
smoothly where the upper one fades towards the bottom of its range, with no
edge. The same ramp is the field's opacity in the 3-D box, so the slice and the
box are transparent in the same places. In the box the ramp is read as the
opacity of a ray across the whole box: a ray adds up the ramp along its path,
so the box fades where the field is faint and is opaque only through its
bright parts, however finely it is sampled. (A ramp read as an opacity per
sample would saturate every ray after a few hundred samples.) A *Threshold* you
typed still cuts below it in both.
With it off, the opacity is a constant in the slice, and the 3-D ramp starts at
the *Threshold* (or the 95th percentile of the field's voxels). This window's own
field keeps a constant opacity in the slice, and in the box its own controls.

**In the slice** the fields become one picture. *Slice* picks how:

- *Layered*: each field drawn over the one below, weighted by its opacity and,
  with *Opacity by value* on, by its value (each pixel's alpha is the ramp). With it off,
  where an upper field is at its lower limit (or below its threshold, when you
  typed one) it lets the field below show.
- *Additive*: the colours added and clipped at white, as the image viewer's
  Blend mode does, each weighted by its opacity and, with *Opacity by value* on, by
  its ramp.
- *Split*: the first field left of a seam, the second right of it. The seam is
  the middle, or the coordinate typed in the box beside it (in the units shown,
  along the slice's horizontal axis).
- *Mirrored*: for a run that holds one side of an axis. The first field is
  reflected to the left of the axis, the second drawn as it is to the right.
  The axis is x = 0 when the grid holds it, else the grid's edge, or the
  coordinate typed.

Split and Mirrored take the first two fields shown and draw each half as it is
(*Opacity by value* does not apply there). Each field has its own
colour bar, side by side at the right edge. A crowded slice, on a small screen,
can do without some: untick *Bar* in a field's block to hide its bar on the
slice (this window's own field has the same box), or switch *View ▸ Colour
Bars* off to hide all of them, the slice's and the moment map's included.
Saved images and figures keep their own colour-bar option, and the 3-D bar goes
with its field. The probe, the regions, the
contours and the spectrum tools keep reading this window's own field. The
planes of the other fields are read at the same level as this one's, a plane
each, so the memory is a few planes.

**In the 3-D box** the fields are drawn in one ray cast, so they interleave
along every ray: a dense tracer behind lighter gas is seen behind it. Each
field has its own colour and opacity functions; emission and absorption are
summed along the ray, as in the headset's *Overlay* in *Sum* mode (there is no
*MIP* for several fields on the desktop, and the clipping box of the headset does not cut the cast: in *MIP* or *MinIP*, or while the headset's clip crops the box, the box shows this window's field alone, with a message, and the fields come back in *Composite* without the clip). Each field is read once, on the grid
the box is drawn on (the preview, or the full grid when that is loaded), so a
field costs one cube of that size; the box follows the grid if it changes. The
colour map, *Min*/*Max*, *Threshold* and *Opacity* of this window's own field
are the window's usual controls. Each field has its own colour bar beside the
window's, titled with the field's name and its unit ("density (g/cm^3)"), this
window's field included. The headset keeps drawing this window's field alone; its *Overlay*
does the same job there.

Three limits. The extra fields are drawn in *Composite* only, as above. The 3-D box needs the local renderer: in *Remote* the backend draws
the box and knows one field, so added fields show in the slice only, with a
message. And a refined box (Refine Selected Box) and several fields do not go
together: clear the refined box first.

Fields added follow the units of this window. When you switch between code and
physical units, their planes and voxels are read again in the new ones, and a
*Min*, *Max* or *Threshold* you typed (and the seam) keeps its physical value,
converted to the new units.

## Slices along x, y or z

A simulation volume is not a spectral cube, so its slice is not a channel. In
the left dock, *SLICE*:

- *Along* picks the axis the plane is normal to: X, Y or Z. The 2-D view then
  shows the other two axes (a Y slice is x by z), the cutting plane in the 3-D
  view follows, and the bar under the view reads `X 13 ── x = 0.05 pc` in the
  grid's coordinates instead of `CH 13`.
- *At* takes a coordinate in the units shown: type `0` and press *Enter* and
  the slice goes to the nearest plane. A value off the grid says so on the
  status bar and shows the nearest edge plane.

Changing the axis starts at the middle plane. The tools that read cube pixels
(*Extract Spectrum*, *Extract PV Diagram*, the region tools) work on Z slices
and are greyed out with the reason on X and Y slices. Moment maps, channel maps
and exports are unchanged. Along X or Y, a remote rendering session keeps its
own cutting plane at the last Z channel.

## A run's outputs as a time series

When the run directory holds more than one output of the variable you opened,
the left dock shows a *TIME SERIES* section below *UNITS*: which output is drawn is
display, like the units. It lists the
outputs `dbl.out` (or `flt.out`) names whose file for this variable is there, so
an output that was never written, or a variable copied for some outputs only, is
simply not in the series. The section has:

- a line with the output, its place in the run and its simulation time
  (`Output 63 · 3 of 7 · t = 6.13e+07 (code units)`); with *Physical Units* on
  and the run's length and velocity known, the time is in seconds, as the *Time*
  row below it;
- a slider over the outputs, which acts when you let go;
- *Previous*, *Play* and *Next*. *Play* goes forward every second and a half and
  stops at the last output.

A step shows the next output in the window you are in: you see the same window
change its data. The next output is drawn in a window put exactly over this one
(same place, size, screen, zoomed state and keyboard focus), where you cannot see
it, and it takes this one's place, which closes, once its first plane and your
view are drawn. The focus stays on the control you used (for example *Next*).
Under it the new output is a window of its own, because the planes, the preview,
the regions and the products all belong to one output. What you set up stays:

- the variable, the slice axis and the plane;
- the slice's pan and zoom, and the 3-D camera;
- the colour maps, their scale (Linear, Log, ...) and gamma, and the slice's
  *Invert*;
- the colour range **when you fixed it**: a slice range kept with *Same range, all channels*
  (or set by a percentile or typed Min/Max), and a 3-D Min/Max typed in the LUT
  editor. Otherwise each output is coloured from its own values, as a
  newly opened output is. Fix the range to compare outputs by colour;
- the volume or isosurface mode, the blend mode and the **3-D threshold when you
  set it** (the slider, a typed value, an isosurface level or a fixed range): the
  level you chose goes on from output to output, also through an output whose
  range cannot hold it. A threshold you never touched is each output's own
  default, as when it is opened. The levels of a multi-level isosurface stay;
- the switches of the 3-D view and the layers: *3D rendering*, the cutting plane
  and its opacity, the 3-D axes, the sky grid and the colour bars on the 2-D
  panes, *Cinematic lighting*, the *Default mask* switch and the ray-traced light
  with its settings;
- the contours (their levels when you typed them, else this output's) and
  whether they are shown;
- the fields added with *Add Field…* (by name, with their colour map, scale,
  range, threshold and opacity) and how the slice combines them;
- the panes and what each shows (the fields added to a pane by name, with the default
  colour maps), the display units (physical or code) and where
  the 3-D view is drawn (Auto, Local or Remote);
- the window's place and size, and how far the left dock is scrolled (its sections
  come back open or closed as a new window has them).

What does not stay: regions, the PV path, the probe, products in *Session Data*
(moment maps, spectra, masks), the pane layout beyond the slice and the 3-D box,
the Link Views group, and a selection made with the Kinematic Lasso. They belong
to the output they were made on. In a view drawn on the backend (*Remote*),
the 3-D camera and the volume's colour range are not carried, because the
backend draws that view; the slice and the colours are.

The next output is opened, and the plane on screen read from it, while you look
at the current one, so a step lands on a plane that is already there; the box
fills in after. An output that does not open (a file still being written) is
skipped from then on. A step waits until the window has finished loading the
current output (the full-resolution box too), and *Play* does the same, so it
never piles up outputs that are still reading; the output it leaves is closed on
the backend. If an output is slow to draw, the window you are in stays on screen
until it is ready (at most ten seconds), and the *TIME SERIES* line says that the
next output is opening. The 3-D camera you set stays when the full-resolution box replaces
the preview. An output on another grid than the previous one (a
restart that changed the resolution) opens without the view, and says so.

To see a run evolve without waiting at every step, *Tools ▸ Export ▸ Export Movie…* has a
*Time series* mode that goes through the outputs unattended and writes one stamped
frame per output (see [Export Movie](publication-output.md#export-movie)).

The same section appears for a VisIVO Binary Table volume, an HDF5 volume or a
FITS simulation volume whose file name ends in a number (`snap_007.bin`,
`cube_0042.fits`): the files in the folder that differ only in that number are
the outputs, in the order of the number. Those carry no time.

## Physical units

PLUTO writes values, coordinates and time in code units. The run's units are
three numbers in `definitions.h`:

| Name | Unit |
|---|---|
| `UNIT_DENSITY` | g/cm³ |
| `UNIT_LENGTH` | cm |
| `UNIT_VELOCITY` | cm/s |

When `definitions.h` is found (see *Where the files are*), VisIVO reads them and shows the variable in physical units: density in g/cm³,
velocities in cm/s, pressure (ρV²) in dyn/cm², the magnetic field (V√(4πρ)) in
G, coordinates in cm and the time (L/V) in s. Tracers stay as they are.
Expressions such as `(1.0e-24*CONST_mp)` are evaluated with PLUTO's constants.
A grid shown in cell indices (see below) has no coordinates to convert.
A relativistic run (`PHYSICS` is `RHD` or `RMHD` in `definitions.h`) that sets no
`UNIT_VELOCITY` measures velocity in units of the speed of light, as PLUTO does:
velocity and pressure then have their units too (c and ρc²).

*Units* in the left dock shows what is in force and where it came from. The same
two controls are in the cube window's **View ▸ Units** menu (*Physical Units*
and *Set Units…*). They are there even when the run gives no units: *Physical*
is then greyed out, its tooltip says that no `definitions.h` was found, and
*Units…* is how to give them.

- *Physical* switches between physical and code units. The colour bars (the 3-D
  bar's range and its threshold caption too), slice
  and probe values, statistics, histogram, isosurface and threshold levels, the
  axes of the 2-D view and the time all follow; the data in the file do not
  change.
- *Units…* takes the run's three units, or, for this variable and for the
  coordinates, what one code unit is: *1 code unit =* a factor and a unit
  (for example `Msun/pc^3`, `pc`).
  A field left empty keeps what the file gives; *Forget typed* goes back to
  `definitions.h`. What you type is kept with the run, so every variable of it
  and a later session use it, and it replaces `definitions.h` for that number.

*Export Current Channel as 2-D FITS* writes the plane being shown, along X, Y
or Z, with its axes (`CTYPE`, `CDELT`, `CUNIT`) and position (`SLICEAX`,
`SLICEIDX`, `SLICEPOS`). With *Physical* on, the values are multiplied by the
factor, `BUNIT` is the physical unit, and the header records `CODEUNIT`,
`UNITFAC`, `LENFAC` and `UNITSRC` so the file says what was done to the data.
Moment maps and other derived products are computed on the file's code units.

## Cartesian view

A polar, cylindrical or spherical run, or a Cartesian run on cells of growing
width, is stored on the cells of its own coordinates, so the as-stored view is
a table of cell indices. *Data ▸ Cartesian View of a PLUTO Output…* picks the
output on the backend and resamples it onto a uniform grid in space; the result
opens like any other volume, with the same variables, [physical
units](#physical-units), slices along X, Y or Z, isosurfaces and VR. The
as-stored view is untouched and opens as before.

| Run | Result |
|---|---|
| 3-D polar, cylindrical or spherical | a Cartesian cube (x, y, z) |
| 2-D polar (R, φ) | the x-y image |
| 2-D axisymmetric, (R, z) or (r, θ) | the meridional x-z image; x is the cylindrical radius. *Mirror* also draws the negative-x half |
| spherical, one θ cell and many φ cells | the equatorial x-y image |
| Cartesian with stretched cells | the same axes on uniform cells |

The grid is as fine as the finest cell along the run's length directions
(angles are left out: their arc length shrinks to nothing at the centre) and
is coarsened to stay under the *Resolution* limit, 64 million voxels by
default. The dialog shows the grid, voxel size and file size before anything
is written. Each variable is interpolated linearly in the native coordinates
between cell centres (half-way between the edges), wrapping across the φ seam
of a full circle; voxels outside the domain (the hole inside the inner radius,
the corners of the box, the part a wedge does not cover) are empty. A vector
component keeps its native basis: `vx1` of a spherical run is still the radial
velocity, not the x component.

The cube is a FITS file in the backend's exports directory, one per variable
(*Every variable of the output* writes them all in one pass). Its header
records where it came from: `PLUTOSRC` (the source variable), `PLUTOGEO`
(source geometry), `PLUTOVEW = 'CARTESIAN'`, `PLUTOMOD` (`cube`, `plane`,
`meridional` or `grid`), `PLUTOINT = 'trilinear'` and `PLUTOMIR`. The axes are
in the run's length unit, so *Physical* converts them exactly as for the
source.

## Axes and header

- Uniform Cartesian grid: the axes are X, Y and Z (x1, x2, x3) in code units
  (physical when [`definitions.h`](#physical-units) gives them), with the cell
  width as spacing and the first cell's centre as origin. The domain does not
  have to start at zero: a grid on [100, 101] shows 100 to 101, and a slice's
  coordinate is printed with the digits that tell its planes apart. `grid.out`
  prints its edges with a limited number of digits, and a uniform grid far
  from zero printed with few of them still counts as uniform (the cell widths
  may differ by what the printing cannot tell).
- Stretched grid, or a polar, cylindrical or spherical run: the axes count
  cells, starting at 1 as in `grid.out`. The header says why (`PLUTOGRD =
  'INDEX'` and `PLUTOWHY`, for example *non-uniform cells along x1*). The array
  is shown as stored, not resampled; [*Cartesian View*](#cartesian-view) makes
  the picture in space.
- The header also gives the time (`PLUTOTIM`), step (`PLUTOSTP`), output
  number (`PLUTONUM`) and geometry (`PLUTOGEO`). Click the *CUBE · …* tag in
  the cube viewer's toolbar to see the header.

The axes are space, so tools that need a spectral axis or sky coordinates are
hidden, as for a [VBT volume](vbt-viewer.md). A large variable is rendered by
the backend from its brick pyramid, built the first time it is needed; after
that the desktop's preview is read from the pyramid too.

See also [Ray-traced volumes](raytraced-volumes.md) and [VR](vr.md).

Details: [Datasets API](../../technical/backend-api/datasets.md).
