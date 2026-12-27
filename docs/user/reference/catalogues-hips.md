# Catalogues, HiPS, and SAMP

These tools put cubes and images in context: a 3-D viewer for large
catalogues, catalogue overlays on images and cubes, a HiPS browser for
all-sky surveys, archive queries (hips2fits, cone search, VLKB catalogues) and
SAMP exchange with TOPCAT, Aladin and DS9.

For a walk-through, see
[3-D catalogues, HiPS and cross-match](../use-cases/06-catalogues-hips-crossmatch.md).

## 3-D catalogue viewer

Shows a catalogue as glyphs in 3-D. Open it with *Data ▸ Open 3D Catalogue
(CSV)…* (⌘⇧O), with *File ▸ Open…* on a catalogue, or from the Command Palette
(⌘K). It reads delimited text (comma, tab or semicolon; decimal commas are
recognised), VOTable (`TABLEDATA`, `BINARY` and `BINARY2` alike), FITS, speck
and IPAC tables on the backend, and VisIVO Binary Tables of points
([VBT tables](vbt-viewer.md)). The VisIVO Importer's XML index of binary
fields is a VOTable too, and opens as points
([importer XML tables](importer-xml-tables.md)).

A sky catalogue (RA, Dec) is placed in 3-D from a distance or a redshift; a
table of X, Y, Z columns is drawn in its own units (*AXIS MAPPING* picks the
columns).

A large X, Y, Z table with a column only gas particles have (smoothing length,
density, internal energy or temperature, also as logarithms such as `LogD` or
`LogT`; a mass alone is also a halo catalogue's), with no RA/Dec and no
redshift column and at least 500,000 rows, opens as a simulation's particles,
as a Gadget snapshot or a VBT does. It is drawn as points or Gaussian splats with no object glyphs and
labelled with its format and row count, and *Tools ▸ Quantities ▸ Add
Another Quantity…* is available. *Tools ▸ Treat Rows as Simulation Particles* switches either way
for a table the rule got wrong. The choice is remembered for the file, which
opens again. A table marked as particles has no snapshot timeline.

### Frame and distance

- *Frame*: FK5 / J2000 (default), Galactic (l, b) or *Supergalactic (SGL,
  SGB)*.
- Distance mode: *Real-space (comoving)* (default) or *Redshift-space (cz/H₀)*,
  the naive Hubble distance with the model's H₀ (Planck18 67.66, WMAP9 69.32,
  or the custom model's). Against an independent distance, the difference is
  the line-of-sight peculiar velocity.
- Distance source in real space, in this order: a `distance`, `dist` or
  `dMpc` column when > 0 (used under every cosmology), then a redshift column
  (`z`, `REDSHIFT`, `ZSPEC`, `ZMEAN`, `ZPHOT`) > 0 converted with the chosen
  cosmology. Otherwise the source has no distance.
- *COSMOLOGY* card: *Model* is *Planck18* (computed in the client), *Planck15*,
  *Planck13*, *WMAP9* (computed on the backend) or *Custom*, the ΛCDM set in
  *Tools ▸ Cosmology ▸ Cosmology Calculator…* with *Use in 3-D Catalogues*
  ([Cosmology tools](cosmology.md)). The card says what produced the positions
  on screen.

Sources without a distance (missing, z ≤ 0, or z = 0, which catalogues use for
"not measured") are left out and counted under the Cosmology section. *Tools ▸
Cosmology ▸ Unplaced Sources…* (its label carries the count) lists them with Name, RA, Dec, cz and the reason. Sources
with 0 < cz < 1000 km/s are placed but flagged as uncertain (peculiar
velocities of about 300 km/s make the distance uncertain by 30 % or more); a
measured distance is not flagged. A catalogue with no redshift and no distance
column at all is drawn on the celestial sphere at a radius of 300 Mpc, which
is not a distance.

Selecting a source shows where its distance came from (*Distance 12.3 Mpc,
from z (comoving, Planck18)*).

### Source representation and visual encoding

- *Shape*: *Ellipsoid*, *Sphere*, *Point*, *Cross*, *Gaussian splats*
  (additive light, for simulation particles; *Scale* sets their size; their
  brightness does not depend on the number of particles; for numbers use a
  projected map), and the
  separate *Ray-traced light* check, which draws a simulation for figures on
  the GPU from data prepared by the backend
  ([Ray-traced particles](raytraced-particles.md)).
- *Size*: *Fixed*, *Major axis* (the catalogue's size), *LLS*, *Flux*.
- *Colour by*: *Morphology color* or any numeric column.
- *Colormap* and *Range and scale…*: the map, and an editor over the column's histogram
  for Min, Max and the scale (Linear, Log, Sqrt, Square, Power). A colour bar
  on the right shows the range and the column.

### Selection and table

- Hover a glyph to see its fields in *Inspector ▸ Properties*.
- Click to select: a ring marks it, the *Source Info* page shows the row and
  the *Catalogue Data* table highlights it. Esc, a click on empty space or
  *View ▸ Clear Selection* deselects.
- Click a table row to centre the camera on the source.
- *Camera*: *Front*, *Back*, *Left*, *Right*, *Top*, *Bottom* (Ctrl+1 to
  Ctrl+6), in the Local, Remote and ray-traced views alike.
  `r` (no click on the view needed) fits the data again in each
  of them, keeping the direction you look in. Switching to a ray-traced view fits it the same way,
  unless you have zoomed or panned the view you come from or the views are linked.

### Tools, filters and loading

- *Tools* and *Inspector ▸ Analysis* list the same tools, in the same groups:
  *Selection* (*Filter Rows…*, *Selection Diagnostics*), *Quantities*,
  *Cosmology* (*Cosmology Calculator…*, *Unplaced Sources…*), *Simulation*,
  *SubFind objects* (in a SubFind window only) and *Views*. A tool that does not
  apply to the data on screen is greyed or left out, with the reason in its
  tooltip. The left dock holds only what decides how the points are drawn.
- *Filter Rows…* takes you to the *FILTERS* section of *Inspector ▸ Analysis*,
  where *Add field filter…* stacks conditions (`<`, `≤`, `>`, `≥`,
  `=`, `≠`, `contains`, `startswith`, `endswith`), combined with AND and
  applied on the backend. *Add field filter…*, *Select 3-D region…* and a
  double-click on a row open their fields under the list, in the same section
  (**Add** or **Update**, **Cancel**); there is no dialog. A row removed or a
  list rebuilt while the fields are open closes them.
- Tables over 50 000 rows load in pages: *Load more (N remaining)* and *Load
  all*.
- *View ▸ Rendering*: *Auto*, *Local* or *Remote*. On a remote backend that
  renders on its GPU, *Remote* (or *Auto*, when not every row is loaded) draws
  every row there while the loaded rows stay in the window for picking and the
  table; the status bar says which and how many are drawn (*Remote · all N
  rows*, *Remote · sample D of N rows* when the backend draws a sample within
  its point budget, 100 million points by default, *Local · sample n of N
  rows*, *Local · all N rows*). While the backend reads a very large table into
  its view, the status bar counts the time (*Preparing the view on the
  backend… 42 s*) and *Rendering ▸ Local* gives it up. The backend draws other shapes as points, morphology colour in one
  colour, and applies only numeric filters and 3-D regions. If the stream
  drops (sleep, network, tunnel), the view reconnects by itself and the status
  bar shows the attempts; after about two minutes it falls back to the loaded
  rows.
  The rendering mode chooses where the points are drawn and never moves data;
  loading rows is a separate step (*Load more*, *Load all*, or *View ▸
  Rendering ▸ Load all rows here…*, which asks first and is disabled when the
  table is too large to hold in this window). The badge reads *Local · sample n
  of N rows* while only a sample is loaded, and *Local · all N rows* once every
  row is. If the first rows of a huge table could not be read (a cold parallel
  file system), the window opens with a note above the empty table that says why
  and a *Retry*; the badge reads *Local · no rows loaded here*, never a sample of
  nothing. The local backend always draws here, so *Auto* and *Remote* never use
  a backend of this machine.

### 3-D regions and selection diagnostics

In a Cartesian table (VBT points, Gadget snapshots, Cartesian catalogues):

- *Select 3-D region…*, under the filter list, adds a named *Box* or *Sphere*
  with *Inside* or *Outside*, pre-filled from the scene bounds. Names default
  to *Region 1*, *Region 2* …, and a name already in use is refused on the
  block's status line, as is a box whose minimum is not below its maximum. Regions
  combine with the other filters, act on the whole table on the backend, and
  last while the window is open. For a *Sphere*, *Selected particle* and
  *SubFind object* (under *Around*) put its centre on the particle picked in
  the view or on the group or subhalo selected in a SubFind window of the same
  snapshot, the latter with the radius its catalogue gives it (R_200, or the
  column its markers are sized by); the other fields stay editable.
- *Tools ▸ Smoothed Slice / Cube*: a tool you switch on (its parameters are in
  **Inspector ▸ Parameters**) that makes the SPH-interpolated image or grid of a
  gas quantity, for figures; see
  [Gadget snapshots](gadget-snapshots.md#smoothed-slices-and-grids).
- *Tools ▸ Selection Diagnostics*: a tool you switch on, like the analysis
  tools of the cube and image windows. Its parameters (the diagnostic to
  compute and its quantity, weight, bins, centre and so on) are in
  **Inspector ▸ Parameters**, with **Compute**, **Run again on newest
  snapshot** and **Cancel** at the bottom. The result (the plot or table, the
  line that describes it, and *Save CSV…*, *Save PNG…*, *Save PDF…* and *Save
  FITS…* where they apply) opens as a tab of the *Results* row under the view when
  you press **Compute**; the *Black-Hole History* and *Object Properties* windows
  open there too. Closing the tab (its **✕**) leaves the tool on and puts the result
  away: the next run, or its row in Session Data, brings it back; *Remove* on that row
  deletes it. Switching the tool off in *Tools* takes the parameters out of the
  Inspector, and the tab goes with it unless it is on show (then it stays until you
  close it). Switching the tool off, or removing the result, while a run is under way
  cancels the run; looking at another tab does not.
  The *Histogram* diagnostic gives an exact histogram and summary statistics of
  one quantity, optionally weighted, over every row the
  **applied** filters match (those last sent with *Apply*), not only the
  loaded ones. The summary line gives the count, range, mean, σ and sum, and
  the median with the 1, 5, 16, 25, 75, 84, 95 and 99th percentiles of the
  finite values, as numpy's `percentile` gives them: exact up to four million
  finite rows, and beyond that read to better than a millionth of the
  quantity's range (a mass or density spanning decades is binned in its
  logarithm); they are not weighted, and *Save CSV…* keeps them as comment lines. It follows a new *Apply* while open. It runs as a backend
  task: the progress bar shows how far it has gone, and *Cancel* stops the
  task. It takes one of the session's compute slots, so while a moment map or
  a ray-traced render holds them the dialog says the backend is busy. *Save CSV…* keeps the numbers with
  their units and selection, *Save PNG…* the plot. Non-finite values are
  left out and counted; a negative or non-finite weight counts as zero, so
  choosing a weight never changes the unweighted statistics. The
  **Diagnostic** choice at the top of the parameters has four more entries,
  computed the same way (one run at a time, with progress and *Cancel*):
  - *Profile*: density (log-log), enclosed mass, and the
    mass-weighted median and 16–84th percentiles of the quantities ticked,
    in log-spaced shells around a centre. The centre is the shrinking-sphere
    centre (Power et al. 2003) by default (on a large snapshot it reads the
    particles twice, so about two profile passes, and says how long is left
    while it runs), a typed point or the particle
    selected in the window, or the SubFind group or subhalo selected in a
    SubFind window of the same session. With velocities, σ_r, σ_θ, σ_φ and
    β follow, about the *Polar axis* (the central particles' angular
    momentum by default, or x, y, z). Velocities are peculiar, relative to
    the centre's. Shells reaching past the selected region or half the box
    are drawn hollow. *Geometry* switches to cylindrical annuli in R, the
    distance from the *Axis* through the centre (surface density, and the
    volume density inside an optional slab in z), or to linear slabs in z
    along the axis (linear density, and the volume density within an
    optional radius limit); velocities then come as v_R, v_φ, v_z and their
    dispersions.
  - *Phase diagram*: a 2-D histogram of two quantities (linear or log, bins
    per axis), counted or weighted, drawn as log10 with a colour bar; radius
    and radial_velocity (and mach_radial = v_r / sound_speed for gas) use the
    profile tab's centre. The line under it
    gives the selected, binned, outside and dropped rows (and weights), which
    add up.
  - *Totals*: mass, centre-of-mass velocity, momentum, kinetic energy (also
    in the centre-of-mass frame), 1-D velocity dispersion and thermal energy
    of the whole selection, in Msun, km/s and erg when the snapshot declares
    its units, and as stored. A total that cannot be computed (no internal
    energy for dark matter, an undeclared unit) is left empty with the
    reason.
  - *Star formation* (the gas or stars of a Gadget snapshot): the
    instantaneous rate and the star formation history within an aperture of
    a SubFind object; see
    [Gadget snapshots](gadget-snapshots.md#profiles-and-star-formation-of-one-object).
    The profile also takes its radii in physical kpc or in R_200 / R_500
    of that object.

  Values are in the table's units as it states them (comoving and /h where
  the run uses them); the CSV gives the provenance and the factors to
  physical units.

## Catalogue overlay on cubes / images

Overlays a catalogue on the 2-D slice, moment map or image. Needs a celestial
WCS. The entries are under *Tools ▸ Catalogue* in both viewers:

- *Load Catalogue Overlay…*: reads a delimited text table with `RA` and `DEC`
  (or `DEC_DEG`) columns in degrees, and draws the sources. A `.reg` or
  `.crtf` file is read as regions ([Regions, PV diagrams and
  noise](region-pv-noise.md)). In the cube viewer loading replaces the current
  overlay; the image viewer keeps several (see below). With a
  remote backend, a question first asks whether the file is on *This computer*
  or *On the backend*; the second opens the remote file browser (the same
  choice is offered when importing regions).
- *Show Catalogue Overlay*: shows or hides the markers without unloading.
- *Show Catalogue Labels*: shows or hides the names (off by default; at most
  about 200 are drawn).
- *Clear Catalogue Overlay*: removes markers, labels and table.

The image viewer keeps several catalogue overlays at once, each its own row of
Session Data and its own tab of the table ([Image viewer](image-viewer.md)). In a
band-merged VLKB overlay the colour of each band can be changed from the *Catalogue
overlay* block of the Inspector; it is remembered across sessions.

The image viewer adds *Cross-match with Catalogue…*, the VLKB overlays, *VLKB
Catalogue Query…* and *Export Catalogue…* ([Image viewer](image-viewer.md)).
The sources are projected with the image WCS in whatever frame the viewer
shows. When CDS (SIMBAD, VizieR) does not answer, the application tries the official
mirrors (CfA for VizieR, Harvard for SIMBAD and Sesame) before giving up, so a CDS outage
usually goes unnoticed. When no host answers, the cross-match lists the hosts it tried
and what each said ("VizieR is not available right now. Hosts tried:
vizier.cds.unistra.fr: its maintenance page …") and can be run again later. Name
resolution and VizieR cone searches fall back the same way. A site with its own mirror
sets it in the backend environment (technical documentation, Configuration).

### Overlay file formats

A file is read by its content. One whose first lines split into the same number
of fields with a comma, a tab or a semicolon is a table: `LABEL`, `ID` or
`NAME` names the sources and every other column becomes a field. A file of DS9
region statements, or one that looks like a DS9 region file, is read as
regions. A `.csv` or `.tsv` that is neither is refused with the reason.

### Querying the VLKB directly

In the image viewer, *Tools ▸ Catalogue ▸ Overlay VLKB Compact Sources*,
*Overlay VLKB Filaments* and *Overlay VLKB Bubbles* query the VLKB over the
image footprint, or over a rectangle you drag, and overlay the result:

- Compact sources: the Hi-GAL band-merged catalogue. Every band comes back;
  each band's ellipse is centred on its own peak, and band toggles show one
  wavelength at a time.
- Filaments and bubbles: drawn as contours. The archive gives only the
  outline, so the table's GLON/GLAT columns hold the centroid of each outline,
  and a filament also has a *Length (arcmin)* column, measured along it.

They are disabled, with the reason in the tooltip, on an image without a
celestial WCS. The whole row is returned, so every band's flux is available
for SED fitting.

### The catalogue table

The overlay fills a table under the image: the catalogue's own names, RA and
Dec for every entry with a sky position, size and angle when given, and every
other column of the catalogue in file order. A band-merged catalogue is a tree:
the merged source is the parent row and its per-band detections are children.

- Click a row: highlights the source (the view does not move).
- Double-click a row, or a source in the image: zooms to it.
- Hover a marker: highlights its row.
- Right-click a row: *Fit SED of this source…* ([SED fitting](sed-fitting.md))
  and *Zoom to this source*.
- *Tools ▸ Catalogue ▸ Export Catalogue…* (image viewer): writes what is on
  screen to CSV, with names, positions in the overlay's sky frame (named in the
  header), pixel coordinates, shapes and every extra field.

A truncated last row of a file is skipped and reported.

## HiPS viewer

Browses all-sky HiPS surveys. Open it with *Data ▸ HiPS Viewer…*, from
*Archives* in the Data Hub, or from the Command Palette; it opens as a tab of
the main window. Tiles are fetched through the backend, which needs network
access; the desktop does not.

- *Browse…*: the image surveys registered with CDS (about 1400), grouped by
  category. *Search:* keeps rows that contain every word you type. The list is
  cached for a week; *Refresh* reloads it. Only sky image surveys are listed.
- *Survey:* and *Open*: open any HiPS by its root URL, from any server.
- Drag to pan, wheel or *−* / *+* to zoom, *⌂* to reset. The order in use is
  shown next to the zoom buttons. RA increases to the left.
- *Sky projection*: *TAN* (default, up to a 120° field), *SIN* (one
  hemisphere), *ARC* (true distances from the centre), *AIT* (whole sky),
  *MOL* (whole sky, equal area), *MER* (cut at ±85°). Past 90° the whole sky is
  drawn from the survey's AllSky image.
- *Target:* and *Go*: resolves a name with Sesame and centres on it.
- *Grid*: RA/Dec graticule in the current projection.
- *Cat*: overlays a catalogue on the field, either from a VO cone search
  (VizieR, NED or a pasted URL; centred on the view with a radius of half the
  field, at most 5°, saved as a CSV in the Workspace) or from a delimited text
  table on the backend. Only rows inside the visible field are drawn; the
  count is in the status bar.
- *Overlay:* a second survey on top, with an opacity slider; *⧸⧸* switches to
  a side-by-side split.

Galactic and equatorial surveys line up: every tile is returned in ICRS.
There is no MOC display, per-survey colour map or stretch, or pixel readout of
FITS HiPS; for those, send the image to Aladin over SAMP.

## SAMP

The *SAMP* menu (Data Hub and every image, cube and 3-D catalogue window)
exchanges data with TOPCAT, Aladin, DS9 and other VO tools: *Connect To Hub*,
*Disconnect From Hub*, the Data Hub's *Send Current FITS Dataset* and *Send
Current Catalogue* (the last dataset opened), and each viewer's own *Send … To*
items. Received tables open in the 3-D catalogue viewer, images in the image or
cube viewer, and sky positions centre the HiPS viewer. Every item, the linked
rows with TOPCAT and troubleshooting are on
[Working with TOPCAT, Aladin and DS9](interoperability.md).

## Getting data out of the archives

These entries write their result into the Workspace.

### HiPS cutout (hips2fits)

*Data ▸ HiPS Cutout (hips2fits)…* reprojects a HiPS survey onto a WCS you
choose, through the CDS service, and opens the FITS. Give a survey (any CDS
id), a position, a field of view and a size; cutouts over 30 Mpx are refused.
Percentile cuts and stretch apply only to `png` and `jpg` output.

### Cone search

*Data ▸ Cone Search…* queries a VO Simple Cone Search service (listed, or a
pasted URL) around a position. The rows are shown and saved as a CSV; *Open as
Catalogue* opens them in the 3-D catalogue viewer.

### ALMA Science Archive

*Data ▸ ALMA Science Archive…* (also a row of the Data Hub, and in the command
palette) finds ALMA images and cubes, the reprocessed ARI-L ones included, and
opens one **without saving it on your computer**: the backend fetches it, next
to where it will be read, and the viewers open it from there. With a remote
backend the file goes from ALMA to that machine and nothing passes through yours.

1. **Search.** Type a source name (`NGC 3351`) or a position (`160.99 11.70`, or
   `10:43:57.7 +11:42:13`), a radius, and optionally a receiver band and a
   frequency range; tick *ARI-L only* for the reprocessed image library. Each
   row is an observation, its spectral windows folded into one frequency range.
2. **Pick a product.** Selecting an observation lists its image and cube files:
   the source field (the science target first, calibrators last), the kind
   (primary-beam corrected cube, mask, ...), frequency, **size**, and whether the
   archive offers a cutout. The archive has no thumbnails, so for a small image
   the preview beside the list is drawn from the file itself; a cube shows its
   size instead.
3. **Fetch and open.** A whole product of 1 GiB or more is asked about first, with
   its size and the free space on the backend's disk, and one larger than that
   disk is refused. Where the archive offers a cutout, tick *Ask the archive for
   a cutout*: give a position, a radius and, for a cube, a frequency range, and
   only that piece is fetched. ARI-L products are whole files (a `.fits.tgz` is
   unpacked as it arrives). Cancel on the progress strip stops the download and
   removes what was written.

The product opens through the ordinary open, so every image or cube tool works
on it. Fetched files stay in a cache on the backend (so reopening is instant)
and are removed, oldest first, when it passes its limit; one that is open is never
removed. Not every ARI-L observation has every product; the size column shows what
the archive reports, and "size not given" is not an empty file.

### VLKB Catalogue Query

*Tools ▸ Catalogue ▸ VLKB Catalogue Query…* (image viewer) queries the VLKB
catalogues over a Galactic box prefilled with the image footprint:

| Preset | Content |
|---|---|
| Compact sources, band-merged | one row per source, fluxes in every band |
| Compact sources, one band | a single Hi-GAL band table |
| Filaments | filament spines with their branches |
| Bubbles | bubble rims |
| 3-D selection | sources with distances, with Galactocentric `x`, `y`, `z` |

You can also write the ADQL; the query sent is shown and can be edited. The
result is saved as a CSV and can be opened as a catalogue.

A band-merged table opened in the 3-D catalogue viewer is read as Galactic
(`GLON`, `GLAT`): the view starts in the Galactic frame and the cosmology
controls are hidden. The source name is its designation, and there is one row
per source. A note above the table counts the rows left out and says why (for
example a missing or `-9999` coordinate).

*Download & Open* of a VLKB cutout saves it as survey or band, position and a
short hash, for example `HIGAL250_l040.100_b+00.050__1a2b3c4d.fits`.

Details: [Catalogues, HiPS, and SAMP: methods and implementation](../../technical/methods/catalogues-hips.md),
[3-D catalogue viewer design](../../technical/design/catalogue3d-viewer.md),
[`/v1/catalogue/*`](../../technical/backend-api/datasets.md),
[`/v1/hips/*`](../../technical/backend-api/sky-services.md),
[`/v1/samp/*`](../../technical/backend-api/samp.md).
