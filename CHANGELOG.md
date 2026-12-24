# Changelog

Development history for VisIVO Visual Analytics.

These notes were kept in the README until the README became a front door for
people who want to *use* the software rather than follow its development. They
are preserved here unedited; the branch names they refer to are historical.

## Unreleased

Cosmological simulations get their own analysis (phase diagrams, object
properties and profiles, black-hole histories, run logs, SPH slices and
cubes), the image window compares layers in several ways, line cubes open
through a default mask, and every tool takes its parameters in the Inspector.

### Back to Local, the 3-D volume is drawn again (#1044)

- **Remote, then Local, no longer leaves a dim full box.** The view was rebuilt on the way back but
  not drawn after the default mask was applied to it, so the last frame showed the unmasked cube at
  the mask's threshold until the mask was toggled. The same applies when a Remote switch fails.

### More failures on the strip instead of a box (#1023)

- **"Backend not reachable" no longer opens a box.** Opening a catalogue, a VBT, a velocity field,
  an AREPO snapshot, a PLUTO or AMR view, several files, a VLKB cutout or a SKAVA download now says
  it on the status-bar strip (red, full text on hover, *Dismiss*), with the way out (start a local
  backend or set a remote one in Settings). The text is one shared helper in `app/RecentReopen.h`,
  also used by the open-by-path routes of #1021, unit-tested.
- **Open failures of the same kind follow:** a VBT, velocity field, VLKB image or SKAVA dataset the
  backend cannot open, a SKAVA dataset with no usable access URL or no backend on its node, a product
  a task wrote, the gas phase diagram of a dataset, and the copy that could not be opened in a window
  of the local backend.
- **In the window that started it.** The ALMA archive window says a refused or failed fetch (also
  "fetched on another backend than the active one") on its own strip beside the *Fetch and open*
  button; the AREPO extraction dialog says a snapshot it cannot read or an extraction that failed on
  its strip, and stays open instead of closing behind a box.
- **A VBT header whose data file is gone says so.** `x.bin.head` without `x.bin` now reports "The
  data file x.bin next to the header is missing." (classifier and open route), not "Unsupported file
  type".
- **A failure put away stays away.** A status-bar strip folded away for a long message no longer
  comes back empty when the message goes if its failure was dismissed meanwhile.
- **Dialogs that stay, because the user chooses:** the ALMA large-file question, the AREPO "Open
  the cubes now?", the SKAVA offer to register a backend or enter its token, the byte-order question
  of a VBT, "Open on <cluster>", the viewer choice for an ambiguous file. The VLKB query and cutout
  service errors, the SAMP connection and the Source Finding "open a cube first" are not open
  failures and are unchanged.

### Open failures without a choice on the strip (#1021)

- **No modal box for a failed open that has nothing to choose.** File not found (also a Recent
  entry whose file has gone), a simulation snapshot still being written, an HDF5 hyperslab or
  dataset the file cannot give, a folder that cannot be searched, a backend that is not reachable (on the open-by-path routes),
  a dataset no viewer can show, and a Recent entry that belongs to another backend: each says its
  reason on the status-bar strip (red, full text on hover, *Dismiss*), as an unsupported file has
  since #1015. The texts are shared helpers in `app/RecentReopen.h`, unit-tested.
- **Recent entries are no longer offered for removal in a box.** The file may be on a drive that is
  not mounted; the strip points to the ✕ on the entry's row in Recent Datasets, where a removal already
  lives.
- **Dialogs that stay, because the user chooses:** the HDF5 dataset / particle-type picker and its
  hyperslab prompt, the PLUTO companion files, the viewer choice for an ambiguous file, the VBT
  byte-order question, and "Open on <cluster>" for a cluster entry.

### Three small UI gaps (#1019)

- **Window size on open.** A viewer window (image, cube, catalogue, VBT) no longer opens as large as
  the whole screen: it opens where the last window of its kind was left when that place is still on
  the screen, else at most 1600 x 1000 (or 80% of the screen, whichever is smaller) centred on the
  Data Hub's screen. One shared helper (`showViewerOn`, rule in `app/WindowGeometry.h`) serves every
  viewer.
- **Catalogue table (cube and image window).** The chosen source's row is tinted cyan and bold in
  the table, as the cyan marker is on the picture, whoever made the choice (picture click, table,
  Cmd-click, clear). The table tints exactly the sources ringed on the picture (the chosen one and
  the ones picked with Cmd-click). A plain click on a source, a table row or empty sky replaces or
  clears the set, also when it hits the source already chosen; the add key is read from the click
  event (a stale application-wide Cmd state turned every click into an add). Cmd-click on a table
  row off and on again chooses its source again in the image window.
- **Publication figure.** A text annotation near the picture's edge is shown whole in the preview and
  in the export (it was cut at the axes box: "EDI"); a cropped export counts it in its box.

### Fixes from the review of merges #955-#973 (#1016)

- **Catalogue table (cube).** The right-click menu is owned by nothing but the handler, so a window
  closed while it is open cannot free it; Cmd-click the current row off and on again chooses its
  source again.
- **Regions.** A polygon whose outline crosses itself is drawn as an outline, with no fill (the fill
  used to spill outside it). A double-click or right-click near a region's handle now counts the
  real distance to the handle, so a closer ruler or note is picked instead.
- **Profiles.** The X and Y profiles of an image say "profile", not "spectrum", in the save buttons
  and dialogs.
- **Kinematic Lasso.** A lasso that has no source yet closes when another tool takes the pointer, so
  its panel is not left open.
- **Publication figure.** With Crop, imported text and region labels stay inside the crop (the bar
  titles were the only extra artists counted). A dashed arrow's dashes have the window's lengths
  at any zoom, with its minimum for thin lines.
### Garbage `.fits.gz` on the open strip (#1015)

- **A file that is not what its name says is reported on the status-bar strip.** A `x.fits.gz`
  that is not gzip no longer raises a modal box: the strip shows, in red, "x.fits.gz is not a valid
  gzip-compressed FITS file." with *Dismiss*. The backend's classifier tells the two cases apart: a
  real gzip of something other than FITS still says to decompress it, a file with no gzip stream
  no longer does.

### Open strip labels and hover (#1013)

- **Decompressing, then Opening.** While a compressed file is decompressed the strip says
  "Decompressing <file>…" with the bytes read as a percentage, and the status bar no longer keeps
  "Opening <file>…" over it; "Opening <file>…" comes back for the open request itself. The backend
  recognises a compressed FITS by its content, so a file such as `cube.gz.fits` (an fpack file) is
  now asked about too: before, only names ending `.fits.gz` or `.fz` reached the decompression
  task, and the others were decompressed inside the open request, with no progress.
- **Failures stay readable.** The reason of a failed open or tool run stays in the status bar until
  the next run or its *Dismiss* button (it went after 20 s), and hovering the text, or the strip
  around it, shows the whole reason broken into lines. A stop's note still goes after 6 s. The
  status-bar strip is one line (text, bar, a small *Cancel* or *Dismiss*), so the bar keeps its height,
  and a new open clears the failure an earlier decompression left.

### Inline progress with Cancel (#1011)

- **No modal "Working" sheet.** A tool that takes more than a moment shows a progress bar, the time
  elapsed and *Cancel* in its own block (or dialog, or the window's status bar when it has none),
  in the place of its *Compute* button. The window stays usable, and a run shorter than 400 ms
  shows nothing. The tool still closes on success and stays open on failure or cancel.
- **Cancel.** Backend tasks are stopped on the backend; a request that cannot be interrupted stops
  being waited for and its answer is discarded. The per-pixel line-width fit is now a backend task
  (`POST /v1/tasks/linewidth`) so it can be cancelled.

### Fixes from the review of recent merges (#1008)

- **Result tabs.** A result of numbers only (the noise report) keeps its height instead of
  collapsing; reopening a noise result from Session Data and closing it clears the amber box.
- **Region readout.** When the box is too narrow for any form, the sum and the mean take a line
  each instead of one clipped line.
- **Catalogue overlays.** Loading the same backend file again replaces its overlay; pressing the
  catalogue row that is already current selects it for Clear and Export again. A figure
  keeps the smallest outline of an overlay whose outlines are all longer than its share.
- **Out-of-core blocks.** The block choice for stereo looks at the eye's resolution and at the
  GPU's 3-D texture side; the ray-traced inset's region judges each pyramid level on its own
  slab reserve; a vector figure export no longer allocates a page-sized raster to place the
  colour bars.
- **VR.** A new crop or look starts a new allowance of poses asked again while a finer set loads.

### MinIP keeps what lies below the threshold; Cinematic lighting acts in Composite only (#1002)

- **MinIP inverts the threshold.** A MinIP ray carries the smallest value along it, so the
  usual ramp made the cube vanish at both ends of the slider. The ramp is now opaque at low
  values, fading to transparent at the threshold, transparent above: the threshold at the
  top shows the cube, at the bottom nothing. The scale (Linear / Log / Sqrt) and the default
  mask behave as in the other modes, and the opacity is rebuilt when the blend mode changes.
  Switching to MinIP starts the threshold at the top of the range (the whole cube), keeps a
  threshold you set there for the session, and going back restores the Composite / MIP one;
  the default mask's start value no longer pulls it. The share under the slider reads
  *% of voxels below*, the colour-bar caption *threshold ≤ x*.
  A remote view draws the same ramp.
- **Cinematic lighting no longer makes the volume disappear.** Its occlusion pass left
  nothing on screen in MIP and MinIP. It now acts in Composite and on the isosurface only; in
  MIP and MinIP the box is disabled (*Acts in Composite only*), the choice is kept and
  applies again in Composite.
### Line-width map gated by S/N and in km/s; baseline and other result cubes saved to Workspace Exports with Open (#998)

- **Line-width map.** A pixel is kept only when the peak of the 3-channel smoothed spectrum is at
  least 5 times the noise of that same spectrum; fits that fail, are one channel wide or wider than
  the selected range are blank, and each reason is counted in the Provenance. Widths are in km/s
  (optical velocity on frequency axes). The fast path says it is biased without a mask.
- **Baseline output** goes to Workspace Exports as `<source>_baseline_<fit>_<n>.fits` (no longer
  temporary). The same run again keeps its file; another fit or range takes the next number.
  Mask 3-D Region, sub-cube export and the lasso masked cube are saved there too. A status-bar
  *Open* appears after the run; Session Data rows open with right-click Open, or Enter (now in every Session Data tree, as a double-click).

### Slice tools draw on the moment or on the channel slice; the PV path only where it is used (#1001)

- **Extract Spectrum and the PV path work on both panes.** While one is armed, the moment map
  and the 2D Slice are both framed and take the cross cursor. A click on the one the tool is not
  drawing on moves the tool there and starts the path on that click; a path half drawn is
  cancelled, with a status line, a finished one stays. The pane that keeps the channels is no
  longer called "Channels": it stays *2D Slice*.
- **The PV path shows only where it was drawn or is edited**, while its diagram is open.
  Right-click the PV diagram row in Session Data ▸ *Show path on all maps* adds a thin line
  without handles on the other sky maps (off by default, per diagram). Closing or removing the
  diagram takes the path off every map.


### One colour-map control for the 3-D and 2-D panes of the cube (#997)

- **The 3-D pane has the colour-map swatch in its header**, as the slice and the 2-D
  products do, in Volume mode (it is hidden in Isosurface mode, as the Display colour map
  is). Picking a map there changes the volume, its colour bar and the Display combo;
  *More maps…* opens the registry picker and *Edit LUT…* the volume's LUT editor.
- **One colour-map list.** The 3-D Display combo, the slice pickers and the 2-D image
  window's combo all show the six curated maps, the current map on top when it is not one
  of them, and *More maps…*; MinMax (a range mode) is never listed. The fill, the custom
  entry and the picker dialog are one shared unit.
- **Scale on Display ▸ 3-D View.** The volume's Linear / Log / Sqrt stretch is a Scale row
  under Color map, the same control as the slice's, and stays in step with the LUT editor
  both ways.
### Keep (+) is the only way to keep a spectrum; tools go off after their result (#994)

- **Pin Spectrum is gone from Tools ▸ Spectral and Analysis.** *Keep (+)* in the Spectra row
  keeps the probe's curve or the selected region's. It is off for a curve that is already kept
  (the same pixel read again or probed again later, or a region whose spectrum has its
  product), so the same spectrum cannot be kept twice, whichever way it is asked for; removing
  the kept spectrum turns Keep (+) on again. A new pixel is a new curve.
  Keeping a region again after editing it adds a second product ("Box 1 spectrum (2)") and the
  earlier one stays; the same shape is never kept twice.
- **A tool that has produced its result goes off and closes its settings**, in the cube, and in
  the image window where the tool exists: Baseline Subtraction (also when it carries a warning, which stays in the status
  line and the product's Provenance), Line-width Map, Compute Moment, Estimate Noise, CO
  Isotopologues (LTE), Stack Cubes, Channel Maps, Kinematic Model, Gaussian Components, Angular
  Power Spectrum, Skeleton / Voids, Isosurface Levels. A failed or cancelled run leaves the tool
  on with its parameters. Region shapes, the pixel probe, Pick Spectrum on Plane Click and the
  Kinematic Lasso stay armed.
- **Extract PV Diagram goes off when the path is finished** and its diagram is up: no amber
  frame or click hint on the map, the path stays on the image. *Edit path* in the diagram (or
  Tools ▸ Extract PV Diagram again) edits it; *New path* starts over, as before.
- Each tool declares in the shared tool table what it does after its result (compute, gesture,
  pointer, mode, command), and a test lists them, so a new tool has to choose.
### Colour bars at the pane's edge in one band; the toggle reads 1 while a pane is maximised (#993)

- **Bars at the right edge, same band everywhere.** The bars of the 2-D slice, the
  product maps and the image window's panels no longer stand a fixed gap from the
  picture and as tall as it: like the 3-D bar, which now stands at the edge in every
  pane shape, they stand at the pane's right edge. Every pane gives them the same
  band, a fixed top margin down to just above the channel bar (the 3-D bar follows
  that bar's visibility; it runs to the bottom margin on the ray-traced page) or the
  bottom margin when none is shown. Two panes side by side have bars with the same
  top, bottom and height: every full bar has the same width (room for the worst-case
  tick label) and the same caption band under its strip, so the colour strips stand
  the same distance from the edge and end at the same place. The picture is centred
  in the room left of the bars. The
  slim and hidden forms of a narrow pane stay. In the 3-D view the bars are on a
  plate over the view, so after a zoom, pan or rotation the box can run under them;
  they stand beside the view only in a narrow pane, or on a page with no camera.
- **Maximise and the 1 / 2 / 4 toggle.** While a pane is maximised the toggle
  reads 1; clicking 1 keeps that pane as the single pane, 2 or 4 restore that
  layout, and restoring shows the layout it came from. In the cube, 3-D
  catalogue and image windows; in the image window the 1 keeps the maximised
  panel's layer as the one on screen.

### Two-pane button shows the split a click will open (#991)

- The "2" button of the pane toolbar showed "two rows" in a window that was
  opened small and then enlarged, while a click opened the panes side by side.
  While one or four panes are shown, its icon and tooltip now follow the width
  of the pane area, in the cube, 2-D image and 3-D catalogue windows.

### Cube Spectra row like the 2-D window's plots (#982)

- **The row's plots keep their own controls.** Smooth, Fit Gaussian, range, Load/Clear Lines,
  Compare, and Save spectrum as CSV…/PNG… sit on each plot, as in the image window, and the
  SPECTRUM block at the top of Inspector ▸ Analysis is gone: Analysis lists tools only.
  *Fit Lines…* and the live region spectrum's Keep, Keep all regions and Overlay all regions
  moved to the row header.
- **Adding a second spectrum is visible.** *Keep (+)* in the row header keeps the live curve
  the row shows (the probe's curve, Analyse Region for the region's; off when the row
  holds only kept curves), a line says "Keep this spectrum (+), then click another pixel to
  compare. Region spectra are added too." while the row holds one live curve, and a held probe
  reads "held at pixel (x, y) · click the slice to resume tracking" instead of "pinned, click
  again to resume".
- **A spectrum leaves the row by right-click or Delete.** Close takes it out of the row; Remove
  from Session also frees its arrays and the backend's copy.
- **Short plots get a thin header.** A spectrum in a small pane, the row at its usual height and
  every plot of a Split row show one line (Smooth, Fit Gaussian, a ⋯ menu with the rest and the
  save commands; the statistics are in its tooltip), so the curve keeps its room. The row opens
  tall enough for a curve at least about 110 px high (a height you dragged it to is kept), the
  value ticks of a short plot are fewer and written short, and its legend stands beside the plot
  instead of over the curves. Keep (+) stays on while the cube reloads after Show as.
- **Show as rescales every spectrum.** The kept spectra, the live region spectrum and the cached
  full-resolution curves follow a change of brightness unit with their titles and statistics, as
  the live probe spectrum does.
- **The stats line carries the unit.** Min/Max/Mean/RMS/Median/σ/∫ are written in the unit of
  the value axis, which follows Show as, in the cube and in the image window's extracted
  spectra.

### Cube results row and region results like the 2-D window (#983)

- **A region analysed on the cube opens a "<region> stats" tab in the results row**, the compact grid
  of the image window's Region Analysis (Statistics with RMS and σ (MAD), Peak, Flux) for the
  channel or map on screen, labelled as the readout is. One product per region: Analyse again
  replaces it, a channel change measures it again, moving the region marks it as of the earlier
  shape, deleting the region or right-click ▸ Clear Statistics removes it. Only the tab on show is
  measured again on a channel change; the others name their channel and refresh when shown, and
  a channel that cannot be measured (a map under the slice) is flagged, not left quietly. A tab
  keeps its place among the tabs when it is refreshed. The spectrum stays in the Spectra row,
  one per region too: Analyse again replaces it, deleting the region removes it. No result
  switches the Inspector to Parameters any more, in any cube tool.
- **The Results ▾ menu of the cube lists what it can open** (pixel histogram, region statistics),
  greyed with the reason when it cannot. The pixel histogram is a tab of the row, not a window: its
  markers follow the colour range at once, whoever changes it (Clip fields, percentile buttons,
  colour-map editor, scale), a drag of a marker is the same as typing the range in the Clip fields,
  it is read again on a channel change, and its errors go to the status bar.
- **The noise tab takes its title from the tool's record**, as in the image window.
- **A region tool stays armed after a region is drawn** (Esc or the tool's button puts it down),
  and Tools ▸ Contours gains Export Contour Lines…, greyed out with its reason while no
  contours are shown.

### Cube tools: prompt over the view, Kinematic Model in the Inspector (#984)

- **An armed cube tool says what to do, over its view.** The region shapes, Extract Spectrum, the
  PV path, the Kinematic Lasso and the 3-D spectrum pick show a short prompt at the top of the pane they listen to
  ("drag on the image", "click points, double-click to finish", then "Esc cancels"), as the 2-D
  window does, from the same hint table. It replaces the lasso's own text in the 3-D view and
  goes away once the lasso has a source.
- **The Kinematic Model's parameters are in Inspector ▸ Parameters**, not in a dialog: the disc,
  the optional per-ring table, *Fit from the lasso selection*, *Overlay* and *Save rings…*.
  The tool is lit while its block is open and switches itself off once the model is built.
- **The built overlay is a row of Session Data**, removed with right-click ▸ Remove or Delete;
  the *Remove overlay* button is gone. Removing it frees the 3-D surface, the model cube and
  the 2-D contour.

### Cube 3-D view: MinIP rim, cutting-plane colours, Isosurface colour controls and mode (#981)

- **MinIP draws no bright rim along the edge of blank areas, of the default mask or of the cut.**
  A linear sample between a voxel and a blank or excluded neighbour is a value that exists nowhere
  in the data; under the minimum projection it climbed through the top of the opacity ramp and was
  drawn opaque in the top colour. MinIP now reads each voxel as it is (locally and on the
  backend's renderer); Composite and MIP are unchanged. The Blend buttons say what each mode shows.
- **The cutting plane's colour map is under 3-D Layers ▸ Cutting plane**, with Edit, bound to the
  2-D slice's own table: the plane and the slice change together. Any change of that table (map,
  Edit, Linear/Log/Sqrt, clip, range) repaints the plane in the 3-D view at once, without a click.
  On a Remote view the slice's map is sent to the backend's plane too, from either picker.
- **Isosurface mode shows Surface color only**: the volume's Color map and Edit are hidden there.
- **In Isosurface mode the volume and its bar no longer show for a moment** after a colour-map
  change, Edit, a unit switch, a threshold change, a full-resolution swap or a Local/Remote
  switch: one step (`applyCube3dMode`) keeps the surface held until the next one arrives.

### Cube panes: colour bar at the edge, channel value not cut, armed border without a shift (#980)

- **The 3-D colour bar stands at the right edge of a wide pane.** In a pane much wider than tall
  (a maximised one) it no longer stands at about 70 % of the width with an empty band on its
  right; the isosurface legend stays left of it.
- **The channel strip's value is whole.** The strip's spectral value is written to a hundredth of the
  channel width ("120.38 km/s LSRK") by one formatter for the 3-D and the 2-D strip, and the
  colour-bar column is kept below the strip in every mode, so the strip is not cut where the column
  begins.
- **Arming a tool no longer shifts the pictures.** A pane's border and padding take 2 px in every
  state, so the amber armed border does not shrink the picture inside it (the same frame is used by
  the image window).

### Isosurface legend clear of the colour bar (#976)

- **The 3-D view's isosurface legend no longer sits over the colour bar.** It stands in the
  colour-bar strip, left of the bars (and of the cutting plane's caption), at any pane size, with the bars' own
  gaps (slim bars included). The
  unit is written once under the header instead of on every row; in a narrow pane the opacity
  column is dropped, then the legend, so the strip never takes more than half of the pane.
  Saved pictures and movie frames carry the bars as before, with no blank band where the legend
  stands on screen.

### Cube catalogue: hidden sources follow into VR, Cmd-click picks several on the slice (#974)

- **The headset drops what the desktop hides.** Hide selected, Show only selected and Show all
  sources in the cube's Catalogue table are sent to the headsets showing that cube
  (`catalogue_filter` command on the headset hub); the page removes those sources, matched by name
  and position, from the catalogue layer it loaded itself, and follows later changes live.
- **Cmd-click on the slice picks several sources.** As in the image window, Cmd-click (Ctrl
  elsewhere) on a source adds it to the Catalogue table's selection, with a ring on each, ready for
  Show only selected. With a pointer tool armed the click stays the tool's.

### Cube window: analysis buttons are not left lit after the tool has run (#969)

- **A tool that ran is off.** Compute Moment, Estimate Noise, Channel Maps, Line-width map, Baseline
  subtraction (unless the run carries a warning), Stack and Isosurface Levels now switch their
  button off, and close their settings, once they have produced their result, as the image window
  already did. A run that fails keeps its settings open, with the error in them. Estimate Noise keeps
  its region outlined while the result window is open, and reopening it over that result no
  longer wipes the box. Only a run started from the settings block still on screen closes it:
  a headless run (copilot, recipe) or one that ends after the tool was switched off and on
  leaves the block alone.
- **Show Contours goes off with its last set.** Deleting the last contour set, or removing the map
  that held it, no longer leaves the button lit over nothing. A hidden set still counts, and the
  tool stays while the box is on another source that is being set up.
- **Kept on purpose.** Spectral Line Fit (its settings hold the fit table, Clear and Save), Profile
  Along Path and HI Mass (settings the open plots and Analyse keep reading) and Headset Activity
  stay lit while their settings are open.

### Cube window: one pointer tool at a time, armed state visible (#968)

- **Every tool that takes the pointer is one group.** The region shapes, Extract Spectrum, the PV
  path, the Kinematic Lasso and Pick Spectrum on Plane Click: arming one turns off the one before,
  so the lit button, the amber pane border and the tool that owns the pointer are always the same
  one (the lasso and the 3-D pick used to stay on beside a slice tool). The per-pane availability
  rules are unchanged.
- **The lasso keeps its selection when another tool takes over.** Arming a slice tool only stops the
  lasso from listening; its selection and its Inspector controls stay, and clicking *Kinematic Lasso*
  again resumes. Turning the lasso off yourself closes it, and so does *Esc* with nothing armed.
- **Refine on 2-D map is a tool too.** It ends when another tool is armed, arming it turns off the
  slice tool that was on, the slice wears the armed border meanwhile, and *Esc* leaves the refine
  before the lasso.

### Cube window: region readout and stats name the data and the unit (#970)

- **Analyse Region says what it measured.** The status line is the image window's readout text
  (`visivo::regionReadoutText`): `Region 1 · channel 123 (1420.4 MHz) · Σ 12.5 Jy/beam · μ 0.25 Jy/beam
  · median 0.2 Jy/beam · 50/60 px`. On a moment map it names the map (`Moment 0 (HI)`), on a slice
  cut along another axis `slice 8 along x`. The channel's spectral value is the one the cube formats
  elsewhere (velocity or frequency, in the frame shown). The *2D stats from* provenance line, the
  spectrum plot's caption and the "no valid pixels" message use the same words in place of "current
  2D slice" and "current moment map".
- **Every statistic carries its unit.** *Min*, *Max*, *Mean*, *Median* and *Std dev* gain the unit of
  the map measured (the cube's shown brightness unit on a channel, the moment's own unit on a map), as
  Sum and Peak do in the image window. The *Std Dev* key is now *Std dev*, as in the image window.
- **A slice wearing a moment map is that map for the flux too.** The readout, the statistics and the
  flux now resolve the measured surface through one function (`regionSurfaceProductId`); the flux
  used to treat such a slice as a channel (Jy with a per-channel beam note beside statistics in the
  moment's unit). On a map shown below the cube's resolution the pixel counts are scaled by the
  block with Σ, so both are on one basis.
  Tests: `TestRegionReadout` (channel, moment and slice labels; the surface choice; the block scaling;
  the readout text).

### Cube window: keep only chosen catalogue sources (#967)

- **Show only selected, Hide selected, Show all sources.** The cube window's Catalogue table takes
  several rows (Cmd/Shift-click) and has the image window's right-click menu. A hidden source is
  not drawn, labelled, hovered or picked on the slice and on a moment map; it stays in the table,
  greyed with "(hidden)", and stays hidden when the same file is read again. A hidden row can still be selected for its info, but its ring is not drawn and it cannot be zoomed to (image window too). The Layers row reads
  "Catalogue sources (12 of 788 shown)". The helpers (`hiddenExcept`, `labelledSources`,
  `catalogueCountText`) sit with the image window's in `CatalogueOverlayPolicy.h` and
  `OverlayTreeRows.h`, and the image window uses them too. Tests: `TestCatalogueColumns`.

### Ruler and Angle styles (#964)

- **Rulers and angles have a style.** Colour, line width, line style (solid, dashed, dotted) and
  the size of the reading, with bold and halo, edited from *Properties…* (right-click on the
  line or on its Session Data row), a double-click on the line or on the row, in a *Measurement
  Properties* block of *Inspector ▸ Parameters* built on the region style editor. Changes show at
  once in every panel; the last style set is the start of the next measurement. Measurements
  from before, or with no style set, look as they did (orange line, yellow reading). A dashed or
  dotted ruler or arrow keeps the same dash length on the screen at any zoom (the arrow's dashes
  used to scale with the image). A double-click or right click that could hit a note, a ruler or
  a region opens the nearest one, a note before a ruler before a region on a tie.

### Profile hint follows the draw mode (#963)

- With Profile armed, the prompt over the image and the Mode strip name the one gesture of the
  chosen *Draw* mode: *Profile: drag a line on the image* for a line, *Profile: click points,
  double-click to finish* for a path, each with *Esc cancels*. The Region strip's Path says the same,
  and so does the line of text under *Draw* in Inspector ▸ Parameters. They change as soon as
  *Draw* does.
- A profile along a path saves with *Save profile as PNG…* and *Save profile as CSV…*; a spectrum
  keeps *Save spectrum as…*.

### Colour bars: slim bars keep their ticks and a short name (#959)

- **A slim bar keeps every tick that fits.** With four layers in Blend the channel bars went slim and
  kept three ticks even when tall; they now keep as many as fit their height (the rule full bars use),
  and fall back to three only on a short bar.
- **A slim bar names its layer.** Above the unit it writes the part of the name that differs, without the
  prefix the column's bars share ("Hi-GAL Mosaic 160 um" reads "160 um"); the whole name is the tooltip.
  The bar's width counts the name. It applies to every bar column: Blend channels, panels and the cube.
  The Blend bars are titled by the layer's own name ("Hi-GAL Mosaic 250 um"), as the readout and the
  figures write it, not by the cached file name, which is the second line of the tooltip.
  A column with a single bar has no name (nothing to tell apart), and the tooltip shows in the side
  column only, not in the overlay columns of the 3-D views.

### Regions: the light fill follows a concave polygon (#960)

- **A notch is no longer filled.** The light fill of the selected polygon, and of the polygon being
  drawn (image window, cube slice and moment windows), is now triangulated by one exact routine
  (`RegionFill.h`) instead of `vtkContourTriangulator`, whose ear clipping could cut a triangle across a
  notch of a simple concave polygon: on a six-vertex outline of 4231 pixels it shaded 5351. The fill
  now covers the outline's area and nothing else, annuli included (a ring is filled between its
  loops); the outline and the statistics were already right. The Publication Figure draws outlines
  only, so it was not affected. Tests: `TestRegionFillMesh` (areas, start and direction, a seeded run of
  random polygons) and `VisIVORegionFillTest` (the real overlay).

### Image window: units, readouts and results row (#948)

- **Blend channel bars follow *Show as*.** Changing the display unit of a layer (or of the base) now
  refreshes the unit line of each RGB channel bar; it kept the old unit until the blend set changed. The
  slim channel bars (three or more layers) now keep that unit line: they dropped it with their titles.
- **The region readout says what it measured.** `Box 1 · Hi-GAL Mosaic 160 um (base) · Σ 3.67e+08 MJy/sr
  · μ 3527 MJy/sr`: the base layer (when the window holds more than one) and the unit. The Region
  Analysis subtitle names the layer too. A cutout the backend cached under
  `<label>_l000.219_b+00.219__<hash>.fits` reads as its label, "Hi-GAL Mosaic 160 um". In a narrow
  window or panel the name gives way before the numbers do: a shorter name, then the name above
  the numbers, then no name, so the values and their unit are never cut. In panels the box stands in the active panel's plot, clear of its axes, and Mean, Median, Std dev, RMS and σ(MAD) in its provenance carry
  the unit as Sum and Peak already did. The "Statistics: a tab of the plots row" provenance line, which
  described the interface and not the measurement, is gone.
- **A point on an overview has a value.** The live readout of a Point read "no valid pixels" when the point
  fell between sampled pixels of a decimated image; it now reads the displayed pixel nearest to it
  (marked `≈`). The live sum and mean moved to a widget-free helper with unit tests.
- **Result windows fit the row.** In the results row (and in a window popped out of it) the sections
  stand side by side, a long section fills several columns, column by column, as many as the height asks
  for, the spacing is tighter and the title line is left to the tab; a note or any sentence is a paragraph
  under the grid, wrapped to the window's width, never cut. The sections are laid out as flat as the width
  allows and the row opens tall enough for them (its height is measured, not estimated, up to 60 % of
  the window), so a Box's statistics, peak and flux fit without a scroll bar.
- **The row is "Results ▾", and numbers are tabs.** The row's menu is renamed. The noise estimate of the
  image window and of the cube window (through a results row the cube window now has under its panes) and
  a result reopened from Session Data open as tabs of the row, one per product: running the tool again
  replaces its tab, Remove closes it, and closing the cube's noise tab clears its preview box.
- **Pixel histogram with the clip on keeps both markers on the plot.** *Clip to 0.5-99.5 %* bins over the
  robust range widened to take in the Low and High markers, so a colour-range end above the 99.5 % value is
  no longer off the plot, cut off, and out of reach (image and cube slice histograms). A marker that sits at
  the end of the data (the default colour range) does not widen the view, so ticking the clip visibly
  clips; the marker is drawn at the edge of the plot with its real value in the label, and can be dragged.

### Publication figure, contours and annotation style (#949)

- **A blend's Publication Figure lists its channels.** With *Drawing: Blend of N layers* the
  *Image* tab has no colour map, stretch or range (none applies to the composite): it shows one
  read-only row per channel (colours, layer, stretch, range and unit) and says they are set in
  the window's layer cards. The *Colour bar* box of *Axes* reads *Colour bars (one per
  channel)*. The note "the colour map, stretch and range of the dialog do not apply" is gone.
- **Colour-bar titles fit the figure.** A bar levelled with a wide, short picture is short and
  its vertical `name (unit)` ran off the top and bottom. The title is now set on two lines,
  then wrapped at its spaces, and only then made smaller (down to 60 % of its size), for the
  channel bars and the single bar, on any side.
- **Contour entries say what they do.** *Load Contour from FITS…* is *Contours of Another
  Image…* and *Export Contours…* is *Export Contour Lines…*, in the menu, the Inspector block and
  the cube window; the export dialog says the lines are written, not the image, and offers
  *DS9 region file (.reg)* or *Table of vertices (.csv)*.
- **Annotations have a style.** Colour, font size, bold, halo and, for an arrow, its width,
  line style and head size, edited from *Properties…* (right-click on the image or in Session
  Data) or a double-click, in an *Annotation Properties* block of *Inspector ▸ Parameters* that
  reuses the region style editor. Drawn in every panel, saved by *Save Annotations…* (files
  without a style load with the old look), carried to the Publication Figure, and the last style
  set is the start of the next annotation. **Change in the figure:** an annotation is now drawn
  as the window shows it, bold with a halo (an outline of the opposite tone), so even an
  annotation whose style you never touched no longer has the box behind it that figures had. A
  colour bar or title that cannot fit the figure, even shrunk, is reported in the figure's notes
  (the bar's ticks count, and a margin is kept from the edge). In the
  figure the default colour is the window's yellow (it was white), the size is the window's at
  its zoom (a share of the picture, not points), the halo is thin and proportional to the font,
  and a note is cut at the picture's edge and no longer moves the axes or the colour bars. The
  titles are fitted again after the bars are placed, so they stay inside the figure. A blend's
  channels are named as the readouts name a layer ("Hi-GAL Mosaic 160 um", not the file name).
- **A new arrow's head is screen-sized.** It gets the head a 14 px one has at the zoom it is
  placed at (it was 8 image pixels, which vanishes on a large image shown whole); the figure
  draws the same. With Crop, a colour-bar title longer than its bar is no longer cut.
- **Right-click on a note or an arrow** opens its menu on the press, as on a region or a ruler
  (it used to wait for a release that never came), also with the probe armed (it takes no
  click).

### VR inset: WebP colour (#938)

- **The ray-traced inset travels as a WebP where the browser decodes it.** The pose's
  `inset` takes a `format` (`jpeg`, the default, `webp` or `webp-lossless`), the VR page asks
  for WebP when a canvas encodes it (the Quest browser does) and keeps JPEG otherwise;
  `?inset_format=jpeg|webp` forces one. Measured on 48 insets of five cubes at the same
  quality 95: the colour is a median 41 % smaller at 1024 px per eye (24 to 73 %) and 40 % at
  1680 px (19 to 64 %), with a PSNR against the level-0 frame a median 0.9 and 0.3 dB higher;
  encoding takes 5 to 34 ms against marches of 9 to 820 ms. Lossless WebP was larger than the JPEG on noisy
  cubes, so it is not used. The depth image is two thirds of a message, so a message is a median 12 % (1024 px)
  and 8 % (1680 px) smaller. The VR reference no longer says the inset is "a few tens of kilobytes":
  a message is 13 to 409 KB at 1024 px and up to 1057 KB at 1680 px.
- `validation/vr_refinement_tiers.py run --encodings` measures the encodings.

### VR depth payload measured (#953)

- **The depth stays `u16-zlib`.** `validation/vr_refinement_tiers.py run --encodings` also measures
  the depth image of the settled tier-1 frame and of the inset, at depth scale 1 and at the page's 4
  (`--depth-only` skips the colour; `--keep-corpus DIR` keeps the payloads in DIR/LABEL): the bytes, the encode time and the
  page's decode time (Node, the page's own `refine.js`, in `validation/vr_depth_decode_bench.mjs`) of byte planes,
  a left, up or median-edge predictor and both, each decoded bit for bit. They save 19 % of all depth bytes
  at scale 1 and 2 to 6 % at the page's scale 4 (a median image is no smaller, and up to 2 times larger on
  sparse surfaces), so no new format is offered. Dropping 4 low bits of the 16 (0.03 level-0 voxel median
  error) would save 21 to 28 %, 6 bits 35 to 46 %; neither is used.
  The numbers are in the VR reference. The inset's message size there is corrected: the page
  asks for depth scale 4, so a median message is 16 KB at 1024 px per eye, not the 13 to 409 KB of the scale-1 harness.
- `render_session._stereo.quantise_depth` is the quantisation step of `encode_depth`, so the
  measurement and the payload share it.

### Catalogue overlays: all cross-match columns, show only chosen sources (#950)

- **The cross-match keeps the catalogue's columns.** SIMBAD, 2MASS, NVSS and FIRST used to give the
  Catalogue table a name and a position only. The backend now returns every other column of the answer
  (`extra`, with `extra_fields` for their order and units, e.g. `Jmag [mag]`), SIMBAD is also asked for
  object type, spectral type, parallax, redshift and V/B/K magnitudes, and the columns reach the table
  and *Export Catalogue…* through the same path a loaded file uses. The Size and Angle columns are left
  out when no source has a size, and the shape column is called *Shape*.
- **Show only chosen sources.** Pick sources in the table (Cmd/Shift-click) or on the image (Cmd-click),
  then right-click the table: *Show only selected*, *Hide selected*, *Show all sources*. Hidden sources are
  not drawn, labelled, hovered or picked and are not in *Publication Figure…*; they stay in the table
  (grey italics, "(hidden)" after the name) and in the export, which asks whether to write the shown sources or all. Session Data and the
  table tab read "12 of 788 shown", the export leaves out the radius, angle and outline columns of a
  catalogue of points, and reading the same catalogue again keeps the same sources hidden.

### Image window: one pointer tool at a time, visible armed state, right-click Remove (#947)

- **One tool takes the pointer, and the buttons say which.** The region shapes, Pixel Probe, Ruler,
  Angle, an annotation being placed and the three *Overlay VLKB* picks are now one group: arming one
  turns off the one before, so the Mode strip, the Tools menu and the Inspector buttons always
  agree. The VLKB buttons are checkable, read on while the pick waits for its rectangle, and a second
  click, *Esc* or another tool cancels it. The cube window's region shapes, Extract Spectrum and PV
  path are one group too.
- **Each armed tool says what to do.** The Mode strip's hint and a prompt over the image come from
  one table: *Profile: drag a line on the image · Path: click points, double-click to finish*, *click a
  pixel*, *drag a rectangle for that area, or click once for the whole image*, with *Esc cancels*. A
  profile along a line is titled *Profile along Line 1* and has no *Load Lines…* or *Clear Lines*.
- **A point, a line or a profile can be started inside a box.** With the Point, Line, Path or
  Profile tool armed, a press inside a region draws instead of moving the region; its edge and
  handles still select it.
- **Remove is a right-click.** The *Remove* button above *Compare* and *Clear Measurement* are gone:
  a layer, a ruler or an angle is removed by right-click ▸ Remove (a ruler or an angle also on the
  image itself) or Delete. *Region Properties…* is no longer listed among the analysis tools; it is
  the region's right-click menu, a double-click and *Edit ▸ Region Properties…*.
- **A tool that has run is not left lit.** Angular Power Spectrum, Skeleton / Voids, Gaussian
  Components and CO Isotopologues (and the moment-map versions in the cube) switch their button
  off once they have produced their result, or failed to, so it no longer stays highlighted after
  the product is removed.
- **Delete takes what you picked.** Selecting a ruler or an angle in Session Data lets go of the
  selected region, so Delete removes that measurement and not the region chosen before it. The Mode
  strip shows its hint whole or not at all, never cut to a stump; the tooltip keeps the text.

### VR inset and stereo frames on a node without a GPU (#940)

- **A software-OpenGL image.** `docker build -f docker/Dockerfile --target software-gl` adds Mesa's EGL
  and llvmpipe to the CPU image, so a render session (tier-1 stereo frames and the ray-traced inset)
  runs with no GPU. Measured on the thin-disc, 1024³ and 2000² × 520 cubes: the inset is served at tier 2
  in every pose with depth and the same image quality as on the Mac's GPU (PSNR to 0.1 dB); tier 1 is 1.7
  to 3.3 times slower than the Mac's GPU (medians 0.6 to 2.4 s). Numbers in the VR reference.
- **A level too large for llvmpipe no longer draws black.** Its 3-D textures fail above about 1.8 GiB with
  no error, only a blank frame without depth. On a software renderer the render session now lowers the GPU
  budget to 1.5 GiB (a GPU keeps its own).
- `validation/vr_refinement_tiers.py run --no-reference` times the tiers on a cube whose level 0 does not
  fit one GL texture; `machine()` reads `/proc` on Linux.

### VR inset in every look: MIP, MinIP, isosurface and clipping plane (#939)

- **The ray-traced centre of a still view is no longer limited to emission.** The marcher that
  draws the inset now has the looks of the GPU frame it lies over: maximum and minimum intensity
  (the extreme sample through the colour and opacity tables, no depth, as the mapper writes
  none), the page's clipping plane (the rays start and end at it, the section is composited in
  front with the nearer depth), and an isosurface (the first crossing of the iso value, lit by
  the headlight, with the surface's depth), drawn only where it is finer than the surface of the
  GPU frame (a cube over 256³ voxels: the GPU makes its surface from a coarse copy; below that
  the frame answers "the isosurface is at full resolution", since a per-pixel surface is no
  better than the mesh there). The answer is no longer `inset_unavailable` for the other looks. On a synthetic 256-voxel cube the lit pixels differ from a level-0 GPU frame by 1 to
  2 grey levels, and the rectangle gains 5 to 7 dB over a coarse tier-1 frame in MIP, MinIP
  and with a plane; the isosurface of a 384³ cube gains 1.7 to 2.6 dB and its depth error drops from
  about 1 voxel to 0.1. `validation/vr_refinement_tiers.py run --modes` measures it.

### VR page: a synthetic load supersedes a recovery at once (#936)

- **A user's Synthetic load now wins over a cube recovery under way.** The page bumped its load
  generation only when the synthetic cube had been prepared and shown, so a recovery of the
  backend cube started just before the click could finish first and reopen that cube (with its
  notice, session and refinement) under the synthetic one. The generation now moves when the
  load starts, as for a backend load, and the recovery answers `superseded`. The lifecycle check
  also waits for the synthetic cube to go on show before reading the page, since its
  preparation runs off the main thread.

### VR page: the flow layer frees its GPU buffers (#937)

- **Leaving a velocity field releases its streamline and arrow buffers.** The page created them
  (and the line program) but never deleted them, so every field opened and every cube opened
  after one left the previous ones on the headset's shared GPU memory, visible in the `flow`
  category of the GPU-bytes count. `FlowLines.dispose()` now deletes them, and the layers call
  it whenever the scene leaves the flow mode (another table, another field, the cube closed).
  A rebuild of the same field replaces the buffers' storage, so it holds one copy. A node test
  builds, rebuilds and removes a flow layer and checks the counted `flow` bytes are back to zero.

### Spectrum channel cursor (#944)

- **The current-channel cursor of a spectrum is drawn only inside the plot's x range.** A
  spectrum just added to the row was replotted before its axis had the data range, and the
  cursor at a value in Hz then sat billions of pixels away, an overflow found by a sanitizer
  run. Nothing was visible, but the cursor now waits for the range that contains it.

### Code review follow-ups of #904 and #912 (#931)

- **Export Catalogue looks the overlay up again after the save dialog.** A query of the same
  catalogue that finished while the dialog was open replaced the overlay, and the export then
  read the one that had been freed. The overlay is now found by its id once the dialog closes; if
  it was removed, nothing is written and the status bar says so.
- **The cached backend token expires after a second.** File times have millisecond resolution,
  so a token rewritten with one of the same length within the same millisecond went unnoticed
  and requests kept the old token.

### VR headset launcher tests: fewer timing failures under load

- Two launcher tests failed now and then when many copies of the suite ran at once. They gave a
  launch 3 s to be exchanged and watched a 600 ms window for the launch to be "followed", so a
  stalled process read as a dropped launch (Asleep). The launches the tests expect to succeed now
  get long timings, the "second Open while a launch is followed" check holds the launch open until
  the test lets the page connect, and the wait for an answer has a 60 s ceiling instead of 15 s.
- The second Open of the install test is repeated when the fake adb script never ran its
  `am start`: under heavy parallel load the script appears to be killed the moment it is
  spawned, and the launcher then follows a launch that never started. A script that did run is
  still judged.

### Cube pass items from the 1.6.0 pre-release (#916)

- **Moment 0 of a SPECLNMF cube is in Jy/beam Hz.** The MFImage sub-band axis carries no CUNIT3
  and WCSLIB does not know it, so the backend had no spectral unit and left moment 0 in the bare
  brightness unit although the map is a sum over the channel width. A frequency axis (FREQ or
  SPECLNMF) with no CUNIT now reads as Hz when its values are plausible frequencies in Hz; a header
  in GHz with no CUNIT is still not guessed. A unit a pipeline wrote in capitals ("JY/BEAM") is
  shown as Jy/beam, in the moment's own unit and in the cube's brightness label, cursor readout,
  colour bars and the Show-as menu (the file's spelling is still what the backend is sent).
- **The Spectral Axis display unit (kHz, MHz, GHz) works on a SPECLNMF cube.** WCSLIB does not
  know the axis, so the conversion refused it; a frequency axis it cannot place is now read from
  its own linear coordinates.
- **Moments follow the Spectral Axis display unit with values and label together.** In GHz,
  moment 1 is computed in GHz (1.8 for a 1.4-2.2 GHz cube, not 1.8e9) and labelled GHz; a
  test pins it for the in-memory, streamed and Dask paths. The summary line above the panes elides
  in the middle, so the unit at its end stays visible.
- **The spectrum axis no longer says "[unknown]".** A file with no SPECSYS got "Frequency [unknown]
  (GHz)" once a display unit was chosen; the frame is named only when the file gives one.
- **A map product's colour bar and status line carry its unit.** A moment's bar (beside the map) is
  titled "Jy/beam Hz", "km/s" or "Hz", and the line above the panes ends with it. Units written
  with capitals and a backend Hz ("JY/BEAM Hz") read as "Jy/beam Hz" in Provenance too.
- **The spectrum x-axis of a SPECLNMF cube reads Frequency**, not the raw CTYPE. Wavelength,
  wavenumber, energy, redshift and speed axes get readable names as well.

### Cube window and dialog follow-ups from a code review (#921)

- **Key R in the 3-D view** refits the box to the pane, with the channel strip taken into
  account, instead of VTK's bare camera reset that could leave the box outside a wide, short pane.
- **The spectrum row** takes the full-resolution samples when a region's answer arrives, so a fit
  or an export from the row no longer reads the preview curve.
- **Layered spectra** keep the case of an SI prefix in the unit: MJy/sr and mJy/sr (10^9 apart)
  no longer share one value axis.
- **Streamed 3-D views** read the camera for the colour bars after the resize has reached the
  backend (`RemoteRenderWidget::resizeSent`), not at the widget's own Resize event.
- **VLKB "Download & Open"** keeps the selection order alive until every request has settled, so
  closing the inventory no longer drops a cutout that waited behind an earlier one.
- **LTE with a fixed T_ex** no longer asks for the 12CO main-beam efficiency: the backend does
  not read 12CO then. The command is gated again when it is switched off with one input left.
- **A region's mean spectrum** names its unit on the value axis ("Mean value (Jy/beam)").
- **The VLKB inventory window** closes with Cmd+W like the other windows, and the busy cursor it
  set while cutouts were out no longer outlives it.
- **HI Mass distance** typed in one viewer is shown at once in the panels of the other open
  viewers.

### Image window: items from the 1.6.0 pre-release pass (#916)

- **Blend comes back when the panels end.** Starting the panels turns Blend off (the sum would
  cover every panel); ending them left the window on Overlay. Blend now returns, unless Step,
  Swipe, Blink or a Blend asked for by hand has started in the meantime.
- **The axes follow a resized view.** They are placed at the end of a frame, so a view that
  changed size (a dock opening, a plot taking the row under the image, Clear All Catalogue
  Overlays) kept the old size's ticks and y title, the title partly under the plot, until the next
  pan or zoom. The view now draws one more frame once it has its size.
- **Catalogue outlines stop at the axes.** Filament and source outlines, their hover and their
  selection are clipped to the frame the axes are drawn along instead of reaching over the labels.
  The panels keep clipping with their own viewports.
- **No colour-less strip at a blend's edge.** A layer whose pixels are coarser than the base's
  ended up to half a pixel short of the base's last rows, which then had the other layers' colours
  only (a magenta line in a red, green, blue blend). A base pixel within half a layer pixel of the
  layer's edge now takes the edge pixel's value; farther out is still no data.
- **Short views drop the y labels that would overlap.** With the catalogue dock and a plot row open
  the image view can be a few dozen points high: the y labels are thinned to every second or
  fourth, or left out when not even the two ends fit. The x title is kept clear of the bottom of
  the view by its own measured box.
- **One colour bar beside the panels, not two.** A queued update of the blend's bars could run after
  the panels had started and bring the window's single bar back next to theirs.

### Image window: nine fixes from a code review (#920)

- **Gaussian fit.** The peaks and background typed in the fit table keep their physical value when
  Show as changes unit (a peak fixed at 1000 mJy/beam becomes 1 Jy/beam), and the recipe records the
  request that was sent, not one rebuilt in the unit shown when the fit finished; a fit that ends
  after Show as changed lands in the unit now shown.
- **Spectral Index** opens for two file layers whose headers carry no frequency; the dialog prefills
  the frequencies it finds in the headers (a WAVELEN of 70 or 160 is micrometres, as in Hi-GAL,
  not metres) and the user types the others. Layers that all say the
  same frequency (the Stokes companions), and maps computed in the window, do not enable it.
- **Remove Layer on the base during a Blend** keeps the layers the user had on, instead of
  rebuilding the window with every layer hidden, and a layer shown in its file's unit becomes the
  base in that unit, not in the one last used for the file.
- **A moved polygon** marks its region statistics as changed, and a polygon that did not move no
  longer does; each shape is compared on the fields it is made of.
- **Pixel Histogram** is cleared when the layer in view is constant or all NaN: the bars, the Low and
  High markers and the data range go, so nothing edits the previous layer's colour range.
- **A cube added as a layer** confirms a blank-looking probe on the whole plane (within a 256 MB
  read budget) before skipping the channel, so a channel with a few finite pixels is no longer
  taken as blank.
- **Smooth / Regrid** names and records the result after the image it was started on, even if
  "Image to filter" changes while it runs.
- **A layer rotated onto the base grid, popped out of a panel,** says it is shown unrotated and
  leaves the sky axes off rather than labelling it with the base's coordinates.

### Backend follow-ups from a code review (#922)

- **A band-merged catalogue keeps a source's first valid position.** When the first row of a
  designation held the archive's -9999 marker in its position, the source kept the marker and
  was drawn nowhere. The merge now takes the first row whose longitude and latitude are both
  valid; a source with no valid pair keeps what the archive wrote.
- **RGB figure colour bars follow each channel's stretch.** The small bars were always linear.
  A channel may now carry `stretch` and `gamma` (linear when absent) and its bar is drawn with the
  same normalisation as the figure's colour bar. The image window sends each layer's own stretch
  and gamma with its channel, and the tick labels of a stretched bar are spaced along the bar so
  they no longer run into each other.
- **A hanging SIMBAD mirror no longer uses up the whole deadline.** Listing the output fields was
  asked once per field, each waiting out its own timeout inside a handler that swallowed the
  failure, so the healthy mirror was never tried. A failure of the host now moves on to the next
  host after one request capped at 15 s, and the hanging host is tried last for a while.

### Quality of the VR refinement tiers against a level-0 reference (#897)

- **Measured, not assumed.** `validation/vr_refinement_tiers.py` sends the headset's poses to the
  backend's render session and compares whole-level, block (with and without a crop) and ray-traced
  inset frames with a level-0 frame of the same pose: PSNR, SSIM, depth error, levels, blocks, bytes
  read, time to the tier-1 and tier-2 frames. Blocks beat the whole level mainly with a crop; the
  inset gains 3 to 8 dB where level 0 fits its memory limit. The table and its reading are in the
  technical VR reference.

### Full-resolution inset in the VR view (#896)

- **A still headset view gets its centre ray-traced from level-0 data.** After about 0.6 s
  without motion the backend ray-traces the middle of the view (about 36 degrees, both eyes)
  on the CPU, through the page's own colour and opacity, from the finest level of the
  cube's pyramid that fits `VISIVO_VR_RAYTRACE_BYTES` (4 GiB), and the page draws it over the
  GPU frame with a feathered edge and the same reprojection and fading. The ray tracing runs on
  the CPU, so level 0 needs no GPU texture, however large the cube; MIP, isosurfaces and a clipping plane keep
  the GPU frame alone.

### Publication Figure of a layer shown in another unit (#915)

- **A layer set to Show as Jy/sr (or any unit other than its file's) exports a correct figure.**
  The figure of a layer that is not the base image came out black, with the bar labelled in the
  file's unit: the window's colour range was in the unit shown while the backend drew the file's
  own values. The figure now asks the backend to draw and label the layer in the unit it is
  shown in, as it already did for the base image.

### Colour bars level with the picture, and even ticks for every stretch (#883)

- **A panel's colour bar is as tall as its picture.** In the 1x2, 2x1 and 2x2 views the bar
  ran down to the foot of the panel, under the x axis and over its last label ("39.67" read
  ".67"). It now spans the picture's own height, clear of the axes in every panel shape.
- **The publication figure's bar is as long as the picture too.** For an image wider than
  tall (or taller than wide) the figure's bar took the whole axes box; it now matches the picture,
  and a horizontal bar's ticks are chosen for the length it ends up with. The bar also stands
  beyond the tick labels and the axis label of its side (a wide picture's *Galactic latitude*
  label ran through a bar on the left), on all four sides.
- **Ticks of a Power (or any) stretch.** The labels stay at five even places along the bar, the
  data value at each. Where a stretch crowds the values (833.309, 833.310, 834.127) they are
  written with three digits, and a label that would repeat the one below is left out.

### Several catalogue overlays and VLKB band colours (#889, #887)

- **More than one catalogue overlay on an image.** Loading VLKB filaments no longer
  replaces the VLKB compact sources: each load is its own overlay, with its own row
  under *Overlays* in Session Data (name, check box, colour, *Show Labels*, *Remove*)
  and its own tab above the Catalogue table. Loading the same catalogue again
  replaces that overlay and keeps its colour, visibility, labels and bands; two files of
  the same name from different folders stay two overlays. *Clear Catalogue Overlay* acts on the selected overlay;
  *Clear All Catalogue Overlays* takes every one off, and frees what each held.
  Selection, hover, SED and *Export Catalogue…* work per overlay. The answer of a VLKB
  query (every column of every row, tens of MB for a band-merged field) is no longer
  kept by the query's future after the overlay is built, so removing the overlay gives
  that memory back; `VISIVO_CATALOGUE_DEBUG=1` logs the heap in use around each query answer
  and each removal. The colour swatches of the band block and of the Session Data rows are one icon per
  colour, reused: a new pixmap at every rebuild left its painted copies in Qt's pixmap cache,
  about 1.4 MB for each VLKB query. In the *Overlays* row menu, a band-coloured overlay has *Band Colours…*,
  which opens its band colours in the Inspector, instead of a greyed *Colour…*.
- **The publication figure draws every visible catalogue overlay** (*Catalogue
  overlays* in its *Overlays* tab), each in its own colour.
- **The Catalogue table keeps its columns to their contents.** The last column
  (*Length (arcmin)*) no longer stretches over the free width.
- **Each VLKB band can have its own colour.** In the Catalogue overlay block of the
  Inspector, click a band's swatch or name to choose its colour; it is remembered
  across sessions and used on the image and in the figure. *Reset colours* restores
  the defaults. (The 3-D catalogue viewer has no per-band colours.)

### Idle client memory (#911)

- **The client no longer grows while idle.** Every backend request, and so every
  status poll, read the whole process environment to look up one variable; on macOS
  that allocated memory the polling threads never gave back (about 3 MB a minute).
  The token lookup now reads just `VISIVO_TOKEN` and keeps the token of
  `~/.visivo_token` until that file changes. The order of the sources is unchanged.
  The VR headset dialog's periodic adb lookup reads only the variables it needs too.

### Image window: panes, plots menu and region statistics (#883)

- **Panels pop out.** The header of each panel has the *⤴* button of the cube and
  particle panes. It moves the panel's layer into a window of its own (colour map,
  stretch, range and colour bar included); the panel keeps its place with a note and
  *⤵* docks it back. The window is a display: it has its own pan and zoom and draws no
  regions or tools.
- **The mode strip no longer touches the image.** The same gap under it as above it,
  as in the cube window.
- **The Plots menu offers what the window can open.** Under the open plots it lists
  *Pixel histogram*, *Row / column profile*, *Profile along a path*, *Angular power
  spectrum* and, for a dynamic spectrum, *Extracted spectrum* and *Pulse profile*;
  one that cannot be opened is greyed with its reason. The cube window's *Spectra ▾*
  menu lists *Spectrum at the probe* and *Spectrum of the selected region* the same
  way.
- **Several plots in one tab: side by side or stacked.** A *Stacked* button in the row
  (and in a popped-out plot's window) arranges the row / column profile's two plots;
  the choice is remembered, and without one a tall window stacks them.
- **Region statistics as a tab.** *Analyse* on a region opens its numbers as a tab of
  the result row, one per region, instead of a floating window over the Inspector. The
  tab follows the region's name and says when the region was moved after the
  measurement. The figures stay in Provenance and in an exported recipe, with a line
  that points to the tab. A point region reads "value" in Session Data.
- **The row's height can be dragged.** The divider above the result row is a 7-pixel bar
  (it was one pixel, so a drag landed on the image and changed its colour range).
- **The row / column profile stays when you draw a region.** Moving to a region tool no
  longer closes the probe's plot; its tab keeps the last values until it is closed.
- **The cube's live probe spectrum is named *Spectrum at the probe (live)*,** as the
  *Spectra ▾* menu calls it.

### Regions and products in Session Data (#883, items 8-12)

- **A background region looks like one.** It is drawn dashed with a `bg` tag
  after its name (on the image, in the cube window's views and in the Remote
  plane), its Session Data row is in italics as well as ending `· background`,
  and *Region Properties…* says what the mark does.
- **The polygon vertex table fits its text.** Rows are as tall as the cell
  editor, and *Add vertex* inserts the new vertex halfway along the edge after
  the selected row (the closing edge after the last), not a copy of the last
  one.
- **A contour row only after contours are started.** *Contours · image* shows in
  *Overlays* once the contours were first turned on, not as soon as the image
  opens.
- **Power spectrum.** The x-axis title keeps its own height clear of the controls
  row in the tab, the pop-out and the PNG. Provenance writes the pixel scale as
  11.5, and a long value (the slope sentence) takes the width under its label.
- **Every product with something on screen has a visibility box.** Power
  spectra, extracted spectra, the skeleton overlay, the image-noise numbers and
  result windows can be unticked to put them away without losing the product;
  tick or double-click brings them back. Same in the cube window for products
  with a window of their own. *Remove* still deletes.

### Measurements that stay, and arrows that stay (#884, #891)

- **Rulers and angles persist.** A finished ruler or angle stays on the image, drawn
  solid, until you remove it; switching tools no longer clears it, and several can exist at
  once. Each is a row under Overlays in Session Data (`Ruler 1 · 20.5′`, `Angle 1 · 91.2°`)
  with a check box to hide it and Delete in its menu and on the Delete key. *Esc* cancels only
  the measurement being placed, *Clear Measurement* removes it or the selected one, and the new
  *Clear All Measurements* removes every one.
- **Arrow annotations stay.** A press-drag-release or a click then a click places an arrow.
  Before, the release of the first press cancelled the pending arrow, so none was ever
  placed. The hint line names both gestures, and a left-drag while an annotation waits no
  longer windows the image. Notes and arrows are rows of Session Data too (hide, move, delete).
- **Region *Clear Statistics*.** The region's right-click entry that forgot its numbers
  is called *Clear Statistics*, with a tooltip saying the region stays and *Analyse*, or a
  double-click on its Session Data row, measures it again; *Clear Measurement* is for rulers and angles only. It is in the right-click
  menu of the region on the image as well as in Session Data, and it hides the Σ / μ box in the
  corner too.
- **A note no longer windows the image.** Placing a text by a press or a drag left the colour
  range changed; no annotation press does that now.
- **They travel with the image.** Removing the base layer, which rebuilds the window on the next one, re-projects the
  measurements through the sky, as regions and annotations are; one with a point off the new
  image is left out. Annotation rows follow the *Annotations* switch of the Overlays block
  (unticked and greyed while it is off, and left out of figures), and a deleted annotation's id
  is never reused.

### One Blend mode for comparing layers (#881)

- **Blend replaces Additive, and the per-card *blend* tick is gone.** *Compare ▸
  Blend* (and *View ▸ Blend*) sums the visible layers; the visibility box is the only
  selector. *Blink Layers* cycles the visible layers too. Nothing is lost: with no tick
  the old behaviour already was "the visible layers".
- **A Blend block under the Compare control.** While Blend is on it holds *Colour by
  wavelength* (the former *RGB…* button; N images get N hues from red to blue) and *Save
  blend as PNG…* (the former *Save PNG…*, which looked clickable in other modes). Neither is
  shown in Overlay, Swipe or Step, and the *View* entries are greyed with the reason.
  Switching Blend off closes *Colour by wavelength*. *Add image file…* is no longer in
  the tool: use *+ Add layer…*.
- **Balanced hues for more than three images.** With five hues green was in three of them
  and the sum washed out; *Apply* now fixes a per-channel balance for the layers it coloured so
  the red, green and blue totals are equal (five hues: green at 2/3; three, four and six are
  unchanged). It belongs to that set (hiding a band does not recolour the others) and a layer
  recoloured by hand drops out of it. Screen, colour bars, saved PNG and Publication Figure agree.
- **Colour by wavelength pre-ticks only layers that overlap the base image**, not an image of
  another field.
- **The colour bars of a Blend no longer crowd the picture out (#883, item 13).** Five layers
  made five bars of about 355 pt each, filling the view; the strip is now held to a quarter of
  the window's width: long layer names are shortened in the middle, then the bars go slim, then
  stand in two or three rows. Each bar's top colour is the balanced colour the picture adds
  (and the saved PNG's legend agrees), and the first Blend shows its picture without a second
  toggle. The Blend block's two buttons stand one under the other, so their text is not cut.
- Recipes and sessions do not store the blend set, so old recipes read as before.

### Smooth / Regrid and Publication Figure on the selected layer (#892)

- **Smooth / Regrid works on the selected layer and says so.** The dialog names its
  input (size and pixel scale included), offers the other layers in a list, and says
  that the original is kept and the result is a new layer to remove like any other.
  The new layer is named after what was done (`Hi-GAL 500 µm · smoothed 36″`,
  `· regrid ÷2`) and has a Session Data row with the input and the parameters.
- **The Publication Figure draws the layer you choose.** With several layers it asks
  which: the selected layer is preselected, the blend is offered when Blend mode is on.
  The figure uses that layer's colour map, range and stretch; its Session Data row
  records what it was drawn from and reopens on the same layer.

### SIMBAD, VizieR and Sesame fall back to their mirrors (#888)

- **A CDS outage no longer stops the cross-match, the name resolver or VizieR cone
  searches.** Each tries the primary host, then the official mirror (VizieR at CfA,
  SIMBAD at Harvard, Sesame through the CfA VizieR host). A host that does not connect in
  6 s, times out, answers 5xx or 429, answers CDS's "This page is currently unavailable"
  404, or returns a page that is not a table, counts as unavailable. The host that answered
  is returned as `catalogue_host` by the cross-match. A host that failed is tried last for
  two minutes.
- **The outage message names every host and what it said**, in the cross-match (503), the
  VR cross-match layer, the assistant's cross-match tool, the name field and the cone search.
- **The host lists are configurable** with `VISIVO_VIZIER_HOSTS`, `VISIVO_SIMBAD_HOSTS`,
  `VISIVO_SESAME_URLS`, `VISIVO_CATALOGUE_CONNECT_TIMEOUT` and
  `VISIVO_CATALOGUE_READ_TIMEOUT` (backend environment; see Configuration).
- **A name-resolver outage is no longer remembered.** A failed lookup was cached along with
  the names no resolver knows, so a name stayed failed after CDS came back.

### CO Isotopologues (LTE) waits for its data (#885)

- **The command is greyed until the session holds two inputs.** *Tools ▸ Spectral ▸
  CO Isotopologues (LTE)* needs two cubes, or line maps in K km/s or K; with continuum
  images only, it was enabled and could not run. The tooltip says *Needs ¹³CO and C¹⁸O
  cubes, or their integrated maps in K km/s, open in this session.* The same test fills
  the lists of the Parameters block, and the command follows the session when a
  dataset is opened or closed, in the image window and the cube window alike.
- **The Parameters block starts with three steps:** open the two isotopologues, pick
  which is which, fill what is missing (η_mb, for one) and Run. A short use case is in
  the Spectral tools reference.

### Image window: Show as follows the selected layer (#882)

- **Each layer has its own brightness unit.** *Show as* (UNITS in the left dock, also
  *View ▸ Units*) used to change the base image only and stayed on the base when another
  layer was selected. It now shows the selected layer and what its own file can be shown in
  (µJy/beam for a Jy/beam layer, mJy/sr for an MJy/sr one), and converts that layer: its
  colour bar and range, histogram, contours, the blend and its RGB legend, and the file *Save
  FITS As…* writes (values and `BUNIT`). The choice moves with the layer when it is dragged
  and goes with it when it is removed; the layer that is the base stays the base wherever its
  card is. The polarisation maps made from several layers bring each to the base's unit by the
  ratio of the two choices. A layer keeps its file's values while shown in another unit, so
  returning to the file's unit gives them back exactly, and *Remove Layer* on the base keeps each
  layer's unit, the one that becomes the new base included. A layer whose file has no `BUNIT`, and a map computed in the
  window, offer no unit. The colour-bar unit label was checked for the lost micro sign: the
  bundled font draws it and the label is the unit offered ("µJy/sr"); nothing was changed there.

### Colour pickers return to the viewer (#886)

- **Closing a colour picker no longer brings the Data Hub to the front.** The region,
  contour, surface, overlay and kinematic-model colour pickers are now a sheet of the
  window they were opened from (the colour counterpart of the file panels fixed in
  #836, #855 and #878), and that window is raised and activated when the picker
  closes, with OK or Cancel. The picker is the Qt colour dialog on every platform, so it
  looks the same in all viewers. The text boxes of Add Text Annotation and Add Arrow
  Annotation give the key back to the image window the same way.
  Only one file or colour sheet is open at a time: asking for a second one (from a detached
  Inspector, say) raises the open one instead of nesting a second.

### Layers on the right sub-pixel (#880)

- **A layer of another pixel size sits where its pixel edges are on the sky.** The
  placement fed 0-based pixel indices to libwcs, which counts from 1, so every layer
  was drawn `1 - s` base pixels off, `s` being its pixel size over the base's (a shift
  equal to the base pixel minus the layer pixel, in arcseconds). Hi-GAL 500 µm over a
  160 µm base was 7″ off and 350 µm 3.5″ off, so a strip of the finer layer showed past
  the coarser one. Layers of the base's own pixel size were unaffected. The local
  reader, the backend reader (full and decimated layers) and the legacy add-by-path
  route now share one call, `AstroUtils::placeOnto`; Overlay, Additive blend and its
  PNG, Swipe, panels and blink follow.

### Image window: layers keep their own state when moved or put back (#879)

- **A dragged layer keeps its name, role and range.** The layer names, Stokes roles,
  saved linear ranges and product bindings were kept by row, so after dragging a card
  the layer that landed on a row was shown with another layer's name (panes, contour
  rows, the Colour map panel title), and the colour bar, its stretch and unit and an
  open histogram stayed on the old row. They follow the layer now (the shared
  `layersel` row helpers also serve the blend ticks).
- **A rebuilt window gives the new base its range in the unit shown.** Removing the
  base layer carries the range the new base had as a layer (in its file's unit) to the
  window opened on it; that window may open the file in the unit last chosen for it, and
  the range is now put in that unit.
- **The Colour map panel title and the contour sets follow a rename or a drag.**
- **While a rebuilt window takes over, the old one stays as it was.** Layers cannot be
  removed from the old window until the hand-over ends, and the two windows say which is
  which in their titles ("being replaced by...", "replacing..."; after a failed move "NOT
  replaced, nothing removed from it" and "incomplete").

### VR: the headset's GPU memory in the measurement record (#894)

- **Every GPU texture and buffer the VR page makes is counted.** One module
  (`js/gpu-mem.js`) wraps the WebGL context's allocating and deleting calls and
  keeps the bytes by kind: volume, overlay, mask, refined colour and depth,
  points, isosurface, flow, interface, spectator, other. A lost context empties
  the count.
- **The measurement record logs it once a second** (`gpu`: total, kinds, the
  record's peak at any allocation, the page's peak, context losses), and
  `validation/vr_measure_report.py` reports the peak and the bytes by kind
  (`gpu_by_kind.csv`, `gpu_memory.png`), each phase's own peak, the context
  losses within the record and the capacity or overlay requests the GPU
  refused (`gpu-alloc-failed`; the peaks count requested bytes). Older
  records still report, with n/a.
- **When the cube's GPU memory is fixed** is stated in the technical
  reference: with automatic binning at a Max side whose capacity fits the
  device's share (the default 256 on every headset) the volume bytes are the
  capacity's whatever the cube's size; otherwise a cube in storage of its
  own is bounded by the share. A cube in storage of its own is now given
  back before the next one is allocated, so two are never held at once.
- **The `?debug` HUD's memory line starts with the total and its peak.**

### Measurement labels and save panels (#877)

- **The Ruler label shows the arcminute sign.** A distance under one degree reads
  `130.0 px (15.6′)`; the sign was dropped because the label used VTK's built-in
  font. The Angle label, the on-image hint, annotations, catalogue labels and region
  labels use the bundled Lato too.
- **A typed extension is not doubled.** Typing `ov.fits` in Save FITS As… or
  `rec1.json` in Export recipe as JSON… no longer saves `ov.fits.fits`. The shared
  file-sheet helper (and the spectrum and PV-diagram save panels) drop the second copy,
  and ask before replacing an existing `ov.fits`.
- **Save and open panels start where you work.** A panel given only a file name opens in
  the folder last used for that kind of file, else next to the data, else in Documents,
  not in the folder the app was started from (a large source tree made the native panel
  slow to list). `VISIVO_PANE_DEBUG=1` logs the time to build and open each panel.

### Tool clarity (#863)

- **The Parameters tab shows itself.** A tool's settings mounted while another
  Inspector tab is in front mark the *Parameters* tab with a dot and name the
  tool in its tooltip, in every viewer (the Inspector does it, not each window).
  Its *Export recipe* button now says that *File ▸ Replay Recipe…* reads the file.
- **Gaussian components are four numbered steps.** Draw an area region, add or
  pick components, fit, keep as regions. *Fit* is greyed, with the reason on its
  tooltip, until an area region is selected (it used to fit the whole map).
- **HI Mass is a tool with a distance field.** *Tools ▸ Regions ▸ HI Mass*
  replaces the *HI Mass Distance…* input dialog: the distance is typed in
  *Inspector ▸ Parameters*, under the line M_HI = 2.356×10⁵ D² S, and the tool
  is greyed unless the map shown is an HI flux (Jy/beam km/s, Jy km/s...) and,
  for a per-beam unit, the header gives the beam. The mass assumes the 21-cm line.
- **CO isotopologue LTE says what it needs.** The line pickers leave out
  continuum maps (flux densities per Hz, moment 1 and 2 in km/s); the required
  fields are listed above them; *Run* reports every missing field at once, η_mb included when a header names
  none, and a
  field that did not parse is not also reported missing; a run that solves no
  pixel says so (status line, result warnings, backend log) and its maps are NaN
  where flagged, the ratio map included (below S/N it is not reliable, not even
  as a limit). The session dataset listing now carries each dataset's `bunit` and
  spectral axis.
- **A SED result says what it was fitted with.** The bands that entered the fit
  (a ticked point with zero flux is not one), the upper limits apart (a hard cut
  on the models), and the Fit-tab settings it used, above the Results
  table, so *Fit greybody* from the *Photometry* tab no longer hides its
  parameters.

### Image window: Session Data (#861)

- **One row per region.** The statistics of a region are no longer a second
  `REGI` row: the region's row carries the sum and mean, a double-click opens the
  statistics (measuring first when needed), and removing the region removes them.
  A region moved or resized since shows `(region changed)` and is measured again
  on a double-click; *Clear Measurement* in its menu forgets the numbers alone.
- **Catalogue and contours are rows.** An *Overlays* node lists the catalogue
  overlay and each set of contours (the image's, a layer's, a file's), each with
  a check box, a colour and *Remove*, which frees the sources, lines and pixels
  it held.
- **Rows reopen their window.** A publication-figure row opens the dialog with the
  options it was rendered with; a SED-fit row shows the SED window again with its
  fits (it is kept, hidden, while a row of its fits exists); the Image Quality row
  keeps reopening its numbers.
- **Provenance follows the selection.** Selecting a region shows what was measured
  on it, instead of the last tool that ran.
- **Removing the base layer keeps the others' settings.** Name, colour map,
  stretch, range, opacity and visibility of every layer, the new base's included,
  survive the rebuild, and a cube added as a layer comes back as a layer rather
  than opening a cube window.
- **The selected catalogue source** has its own label style (selection colour,
  bold, dark plate), so it no longer looks like *Show catalogue labels* is ignored.

### Data and interoperability

- **VLKB cutouts are named after what they are (#864).** *Download & Open*
  saves `<survey and band>_l040.100_b+00.050__<hash>.fits`: the survey or
  species, the position, and a short hash only so that two different requests
  never share a file. The names are file-system safe.
- **A cube with the latitude axis first is no longer "non-celestial" (#864).**
  The WCS menu title reads *WCS (latitude axis first)* for a GLAT-then-GLON
  cube. The frame and format choices stay off for it, since they assume
  longitude first.
- **Catalogue overlays from the backend's disk (#864).** With a remote backend,
  *Load Catalogue Overlay…* and *Import regions…* ask whether the file is on
  this computer or on the backend, and the second choice opens the *Open
  remote* browser. New route `POST /v1/files/read_text` (capped at 32 MiB).
- **Band-merged VLKB tables in the 3-D catalogue viewer (#864).** A table with
  Galactic `GLON`/`GLAT` opens in the Galactic frame, with the cosmology
  controls hidden; the designation is the source name; a note above the table
  says how many rows were left out and why. The backend reads one row per
  source (repeated `DESIGNATIONFT` values are merged, and a note says so); other tables are never merged.
- **RGB composite: one colour bar per channel, and in the figure (#864).** The
  strip beside the image shows a bar for each blended layer, and the
  Publication Figure draws the composite itself, with a bar per channel beside
  the plot.
- **File ▸ Replay Recipe… (#864).** Reads a `visivo-recipe/1` file, lists the
  steps, and after confirmation replays the ones that need only a dataset
  (spectral region and probe, image fit, angular power, skeleton). Steps that
  need an earlier answer, a mask or an unknown route are listed as not
  replayed, with the reason.
- **Standard axis types in phase-diagram FITS (#864).** `CTYPEn` is now
  `LINEAR`, with the quantity in `CNAMEn` and the unit in `CUNITn`, so other
  tools no longer warn about 8-character limits. Old files still open.

### Image window: analysis and display kept apart (#860)

- **One Compare control.** *Compare [Overlay | Additive | Swipe | Step]* in the left
  dock replaces the Additive, Step and Swipe boxes. Swipe's divider direction is two
  icons, and its two layers are chosen with L and R (T and B for a horizontal divider)
  chips on the layer cards. A mode that needs two layers is greyed with the reason when
  there is one. *Tools ▸ Layers* is gone: *Save PNG…* sits beside *RGB…* on the layer list
  and in *File ▸ Export*.
- **One Profile tool.** *Line*, *Polyline* and *Profile Along Path* are *Tools ▸ Measure ▸
  Profile*: it arms the drawing (line or polyline, a setting of the tool), reads the path at
  once, and keeps the sampling width and the PV button in the Inspector. Starting a region,
  the ruler or the probe switches it off. The pixel probe is now called *Pixel Probe*.
- **Link Views is the Linked button** of the image toolbar, as in the cube window, and no
  longer a tool of the Analysis list. It is greyed, with the reason, when no cube is open.
- **Edit menu.** *Undo Region Edit*, *Redo Region Edit* and *Delete Region* are in a new
  *Edit* menu (greyed with their reason); *Analyse Region* left the menus (the region's
  right-click menu has it).
- **Tools say what they need.** Catalogue overlay, cross-match and the VLKB queries are
  greyed without sky axes in the header; noise, CO (LTE), Gaussian components and Profile
  without a backend copy of the file, each with the reason in its tooltip.
- **Ruler and Angle show a live rubber band** from the first click, with the distance or
  angle read as the pointer moves. The hint now names the point that is next, and appears at
  the top of the view for the ruler, the angle and annotations; Esc cancels (a second Esc
  leaves the tool).
- **File ▸ Save FITS As…** replaces *Export to Workspace as FITS…*: pick the layer, see
  when the file is written in another brightness unit, choose where to save it. A copy stays
  in Workspace Exports.

### SED fitting and contour levels

- **The SED fit stays inside the ranges you set (#859).** The grid refinement
  pushed a range outward whenever the best value sat on its wall, so a λ₀ range
  of 10 to 300 µm could return 4.4 µm. Each refinement step is now clamped to
  the range typed in the Fit tab. A best fit on an end of a range gets one note
  in the Results table and the log: widen the range, and remove the bands
  shorter than 100 µm only when warm emission is the likely cause (a
  temperature at its ceiling, λ₀ at its floor).
- **SED inputs and verdicts (#859).** *Fit greybody* warns when bands shorter
  than 100 µm are ticked (a greybody describes cold dust) and offers to untick
  them, asking again only when the set of such bands changes. The distance has
  no default: the field is empty until you type one, and both fits ask for it;
  the API still assumes 1000 pc without one, and says so. *Fit λ ≥* ticks the
  bands when you commit a changed value, and the *Tick these bands* button is
  gone. A *Poor fit* row, with the p-value, appears when the flux errors are
  given and P(χ²) for the degrees of freedom is below 10⁻³. Without errors the χ²
  is not a statistic and no verdict is given.
- **Contours start at a display range (#859).** The image's own contours and a
  cube's slice contours used the data's minimum and maximum as *Lower* and
  *Upper*, so one compact peak far above the rest left a single tiny contour.
  The image's now start at the colour bar's range and follow it until you type a
  bound; a cube slice starts in multiples of the noise (3, 5, 10, 20 σ), or at
  its own colour range when you locked it; the contours of a cube pane use the
  pane's range for their fallback levels. Logarithmic levels and *n × σ of the
  noise* (with the existing noise estimate) stay one choice away in the same
  panel.

### Cubes and images

- **A cube added as a layer works on a remote backend (#875).** With
  `--backend http://host:port`, *Add Image Layer…* on a spectral cube failed with
  "Unprocessable Entity" from `/v1/image/preview`, which takes 2-D images only. The
  layer is now read from the cube's own slice route, strided like any large
  plane, and shows the same plane as with the local backend: the first channel
  with data (a cube whose edge channels are blank no longer adds an empty layer).
  The layer's name and the status line say which channel is shown, and which
  Stokes plane for a polarisation cube. A cube whose first two axes are not on
  the sky (a position-velocity cut, for example), or an image of RA by velocity,
  is refused with both axes named, on either backend. The backend now reports a
  FITS file with four non-degenerate axes (RA, DEC, FREQ, STOKES) as a cube,
  with the first Stokes plane; it was reported as an image and refused by every
  route. The open answer lists the dropped axes (`extra_axes`), so a cube window
  names the plane it shows ("Stokes Q (plane 1 of 4)" in the badge and tooltip)
  and enables the polarimetry tools from the file's own Stokes axis, without
  companion files. A file whose spectral axis comes after the Stokes axis (CASA
  order RA, DEC, STOKES, FREQ, with several planes of both) is not reported as a
  cube, since its channels would be Stokes planes. The open answer carries the
  reason (`not_displayable_reason`) and the app says "reorder the axes" in a
  message, instead of opening a window that stays on "Loading image". A refused
  image, tile or slice request now shows the backend's reason, not "server
  replied: Unprocessable Entity", and a failed image load clears the "Loading
  image…" text and keeps the reason in the status bar.
- **Image window: result plots in a row under the image (#862).** The row /
  column profile, the profile along a path, the pixel histogram, an extracted
  spectrum, the angular power spectrum and a pulse profile no longer open
  windows of their own: they are tabs of one full-width row under the image (the
  row of the cube window's spectra). A tab can be popped out into a window and
  docked back, and closing one deletes the plot and what it held. The profile is
  titled *Row / column profile* and its horizontal axes are in the image's sky
  coordinates (pixels without a celestial WCS). The histogram names the unit on
  its axis, no longer cuts the *High* and *Low* labels at the edges, and its
  markers are dragged on the plot with the image following; the cube window's
  slice histogram is the same widget.

- **Commands that cannot run are greyed, with the reason (#858).** *Send
  Selected Region*, *Send All Regions* and *Extract PV in Linked Cube* of the
  image window, and the *PV in linked cube* button of *Profile Along Path*, are
  disabled until a cube is in the Link Views group (and follow it as cubes link
  and unlink); the polarisation tools (*Show Polarization Vectors*, *Compute
  Pol. Intensity / Angle / Frac. Pol. / Debiased P / Faraday RM*) until the
  Stokes layers they read are loaded, and *Compute Spectral Index* until there
  are two layers at different frequencies. The SED window greys *Scale 350/500 µm to the 250 µm source
  size* on a source without the SPIRE bands and says why the scaling exists.
  Cross-match with the catalogue service down answers 503/502 with "SIMBAD
  (CDS) is not reachable right now; try again later." (or "answered with an error" when it replied with one) and the client shows that
  sentence instead of "Error transferring http://… Internal Server Error".
- **Image window: every export and tool follows the unit shown (#856).**
  *Publication Figure…* no longer comes out black when *Units ▸ Show as*
  differs from the file's unit: the window sends the factor and the unit, and
  the backend draws, ranges and labels the figure in the unit the window shows
  (new `value_scale` and `value_unit` fields of the figure route). *Image
  Quality / Artifacts* reports its brightness metrics in that unit and names
  it. *Export Contours…* writes the unit of the levels, the *Pixel Histogram*
  axis names it, the peaks, background, residual rms and the model and residual maps of *Fit Image* are in it, and a
  threshold or pruning level typed for *Skeleton / Voids* is read in it (the
  recorded recipe keeps the file's unit).
- **Image window: five viewer fixes (#855).** The picture no longer jumps by a
  few pixels when stepping between layers: the strip that holds the colour bar
  keeps the widest form its labels have taken while the window lives, and
  the bar reserves room for the widest labels of every layer from the start. In *Pan*
  mode Shift+left-drag pans (a trackpad or a Magic Mouse has no middle
  button), in the image window, the cube's 2-D panes and the compare panes, while
  no tool is armed; the mode line says so. Loading a catalogue or VLKB overlay leaves the camera
  where it was, and the overlay no longer counts in the bounds a camera reset
  frames. The file pickers the image and cube windows open (catalogue
  overlay, annotations, region and contour import and export, saved views, and the
  tools' own exports) are sheets of the viewer and hand the focus back to it, not to
  the Data Hub; the pickers of the other dialogs (profile, ray-traced output,
  cosmology, black-hole histories) are unchanged. *Make RGB
  Composite* › *Apply* refreshes the *Layer settings* opacity slider and colour
  map of the selected layer.
- **A header with an over-long CTYPE no longer aborts the app (#853).** The
  bundled libwcs cut a header string to the size it was given without ending
  it, then copied it into a 16-byte field; a CTYPE of 16 characters or more
  made the checked copy abort the process ("detected buffer overflow") when an
  image was added as a layer. The string is now always ended, and the copies
  into the WCS structure are bounded to their fields.
- **3-D view in Remote keeps one unit after a unit switch (#804).** Changing a
  simulation between code and physical units, or a radio cube's brightness
  unit, while the 3-D view is drawn on the backend left the threshold in one
  unit and the colour bar's range in another ("threshold 17.9 > Max"). The
  window now shows the session's threshold, range and masks in the unit
  displayed, in Local, Remote and Auto, and converts back to the file's unit
  for what it sends to the session.
- **Default 3-D view of a line cube (#755, #762, #766, #767, #768).** A cube
  with a spectral axis opens drawn through a default mask: the cube is lightly
  smoothed, clipped at 3.5σ of the smoothed noise and only connected groups of
  voxels are kept, so isolated spikes and noisy map edges stay dark. A
  *Default mask* box next to the threshold turns it off. Without a mask, the
  threshold and colour range now come from spectral structure rather than
  single-channel spikes. Local and Remote draw the same view, including the
  log10 copy. The mask reads its size cut from the cube's own noise at several
  smoothing scales, so faint extended emission is kept and absorption is left
  out (#769); it holds through the level-of-detail refine in Auto mode and is
  computed for large cubes in Remote too (#769, #790).
- **Image window: compare layers (#48, #577).** *Step* shows one layer at a
  time (PgUp/PgDn), *Swipe* splits the image between two layers with a
  draggable divider, and *Panels* (the *1 / 2 / 4* strip, a layer dropdown in
  each panel title) shows layers side by side on one camera. A *blend* tick on
  each layer card picks the layers *Additive Blend*, *Make RGB Composite…* and
  *Blink* act on; Blink cycles all the ticked layers. Several files can be
  added at once, and any layer, the base one included, can be removed.
- **Display units (#582).** The cube window shows velocities in m/s or km/s,
  frequencies from Hz to GHz and brightness in Jy, mJy or µJy; the image
  window has the same brightness control. The choice is remembered per file.
  A cube or image whose header has no `BUNIT` can be given its intensity unit
  for the session (*Set unit…*); spectral units have one spelling everywhere.
- **Parameters in the Inspector (#685).** Moments, isosurface levels, channel
  maps, noise, line width, baseline, stacking and LTE take their parameters in
  *Inspector ▸ Parameters* instead of dialogs. Contours are one tool in the
  image and cube windows: switched on from *Tools*, set in the Inspector, from
  any image layer, several sets at once (#578, #681).
- **One layout and one colour bar (#682, #684).** Display controls are on the
  left and analysis on the right, with one dock style in every window. Every
  viewer draws its colour bar beside the data, never over it.
- **Colour map editor as a panel (#579)** under the image window and in the
  cube window, following the selected layer or the active pane.
- **Line fitting and regions (#492, #493, #494).** A spectral line fit with
  several Gaussian or Lorentzian components; Gaussian components of an image
  region fitted on the backend; a polyline region with the profile along its
  path. Regions have their own colour, line width, line style and label.
- **PV diagrams (#581, #576).** A choice of colour map, contours, and only the
  placed vertices marked on a smoothed path.
- **A 2-D map in a cube's Session Data (#584).** A map from another band or
  telescope is added to a cube and reprojected onto its sky; its blank pixels
  carry no weight, and a cube is refused as a map (#743).
- **3-D WCS axes of a cube.** The right ascension axis of a cube drawn in
  RA---NCP (an Apertif cube) showed one label at a corner, and the frequency
  axis a clump of marks. The axes now take five labels per axis through the
  file's projection, like the 2-D axes (sexagesimal or degrees, in the frame
  chosen), titled "RA (ICRS)" and "Dec (ICRS)"; the spectral axis reads in the
  unit chosen in *WCS ▸ Spectral Axis* (GHz for a frequency in Hz) and is left
  out while the view looks along it. On a sky cube the axes stay at the corner
  the labels are read at. Saved PDF and SVG views print the labels of the edge
  they draw. The labels also follow the simulation units. The 3-D catalogue
  view leaves out an axis it looks along the same way, so its numbers return
  when the view turns back.
- **Cube window details.** Sky coordinates through the file's own projection
  (#741); *Properties ▸ WCS ▸ Frame* names the frame the axes use, from the
  file's native frame (#751); celestial axes in ARCSEC, ARCMIN or RAD read as
  degrees (#750); a new channel keeps the zoom (#757); the 2-D panes refit on
  every resize (#747); the *Linked* button and *Tools ▸ Link Views* are one
  state (#753); a recomputed moment map takes its own default colour range
  (#752); the remote volume histogram comes from the backend's statistics
  (#696). The image window's WCS axes open in the file's own frame and run
  across the whole view (#654). *Frac. Pol.* accepts co-registered Stokes
  I, Q, U whichever layer is the base (#775).
- **Removing frees memory (#683).** Removing a layer, product or window frees
  its backend dataset, never one another window still uses.

### Archives and formats

- **VLKB: Download & Open keeps every cutout; filaments and band-merged
  catalogues read right (#857).** Selecting several images in the inventory
  and pressing *Download & Open* could open one layer fewer than selected,
  with no message. A layer asked for in the instant the previous one had
  finished was started on top of it and the first one was discarded; the
  window now counts a load as running until its result has been taken, a
  cutout that fails reports its error and no longer holds the others back,
  and the layers are added in the order the rows were selected, not the order
  the archive answered. VLKB filaments in the catalogue table get GLON/GLAT
  from the centroid of their outline and a *Length (arcmin)* column. In a 3-D
  catalogue, the archive's `missing` and `-9999` are no values: in a value
  column they are not coloured, not part of a range and are shown as "—", in
  Local and in Remote alike (the backend reads them as gaps, and a column of
  numbers and `missing` is a numeric column). A position column keeps `-9999`
  as a coordinate. A table of X/Y/Z positions shows no RA/Dec instead of
  `0.0000` on every row.
- **ALMA Science Archive (#497).** Search the archive (*Data* menu, Data Hub,
  command palette) by target, position, band and frequency, and open its
  images and cubes on the backend without saving them on this computer first.
- **CASA images and MIRIAD datasets (#495)** open locally and remotely; they
  are converted to FITS once, in the backend's cache.
- **More importer formats (#553).** Tipsy/ChaNGa snapshots, VTK files (legacy
  and XML), the VisIVO Importer's XML tables and Hecuba stores open in place.
- **Scaled-integer FITS** (`BSCALE`/`BZERO`/`BLANK`) open in place (#653).
- **PLUTO (#585, #586, #590).** Choose where `dbl.out`, `grid.out` and
  `definitions.h` are, open a single-variable `.dbl` without `dbl.out`, step
  through a run's outputs with a time slider in the cube window, and an offset
  domain is shown on the coordinates.
- **Remote opening of large snapshots (#723).** Longer timeouts with one retry,
  a progress bar with *Cancel*, a status badge that says whether a sample or
  all rows are drawn, and a retry note instead of an empty table.

### Simulations

- **One window per simulation output, a variable in each pane (#798).** The
  variables of a PLUTO output (and of the other gridded outputs: VTK and HDF5
  grids, uniform AMR cubes, RAMSES, yt meshes) are listed in Session Data and in
  the title menu of every pane of the one cube window, instead of opening a
  window each. With 1, 2 or 4 panes each shows its own variable, sharing the
  slice, the time step and, when linked, the camera; each variable keeps its
  colour map and range, its colour bar stands beside its pane, and it is read
  when first shown and freed when no pane shows it. A pane can be popped out and
  docked back, *Add Field* and the timeline work on the same variables, and
  *Show on Headset* sends the active pane's variable.
- **Gadget gas (#594, #598, #599).** A phase diagram of all the gas in one
  action (n_H or overdensity against temperature, contours, FITS/CSV export);
  sound speed and radial Mach number; SPH-smoothed slices and gridded cubes
  from gas particles (with a Wendland C6 kernel among the choices, #709);
  velocity vectors and streamlines from particle data (#34).
- **Halo catalogues and objects (#393, #596, #597, #602, #647, #640).** Stellar,
  gas and black-hole mass of every FoF/SubFind object and the M*–MBH plot;
  profiles in physical kpc or R200/R500 and the star formation of one object;
  density, temperature and entropy maps of one object side by side, with the
  electron abundance they assume stated; the stellar mass function and the
  black-hole luminosity function of a snapshot; the legacy `group_tab` FoF
  catalogue opens like the HDF5 one.
- **Black-hole histories and run logs (#708, #595, #786).** Histories of
  each black hole from the run's `blackhole_details` logs, indexed once and
  checked against an independent reader. On a cluster, an indexed run lists
  its black holes in a fraction of a second and opens one history in under
  half a second; new log lines update only the black holes they touch; *Tools ▸ Run Log Plots…* plots and follows the
  run's text logs (star formation, black holes) while the run writes them.
- **Running simulations (#601).** New snapshots appear in the timeline, a
  snapshot still being written is refused with a notice, a diagnostic reruns on
  the newest snapshot, and *Copy Region to This Computer…* brings a region home
  as a Gadget HDF5 file.
- **Selections (#414, #612, #641, #655).** Selection statistics give sums and
  percentiles, the copilot summarises a selection, regions can be drawn around
  an object; totals read *unavailable* instead of zero; the shrinking-sphere
  centre makes two passes on a large selection; diagnostics give physical
  density in one window per object.
- **Particle window (#394, #618, #625, #637, #634, #642).** Several components
  in one view, each with its own look; panes take about 50 ms to add instead of
  1 s; cube-window pane icons; windows open inside their screen.
- **Ray-traced particles and splats (#690, #728, #730, #732, #734, #735).** The
  snapshot's smoothing lengths are used by default, neighbour sizes are
  cached, the default splat radius comes from the occupied volume, SPH versus
  visual smoothing and the kernel are stated in the view, and *Colour by
  Speed |v|* colours the view with its unit on the bar.
- **Simulation volumes (#588, #589).** Single-hue ray-trace maps, every stretch
  for added fields, colour bars on demand, an isosurface opacity ramp, and
  opacity that ramps with value, alike in slice and box, starting from the
  field's median.
- **Movies (#54, #395).** Movies at a chosen size without blocking the viewer;
  camera paths with keyframes, fly-to and orbits, and snapshot sequences that
  follow one object.
- **VR: several components of a snapshot in the headset (#662, VR follow-up of
  #394).** With *Several components* ticked in the particle window, *Open in VR Headset…*
  (link, pairing code, *Show on Headset*, the VR app) hands the layer set to
  the page: gas, dark matter, stars and black holes are drawn together, each
  from its own reduced sample with its colour map (the backend's tables, new
  route `POST /v1/particle_layers/colour_tables`), intensity and visibility;
  black holes as rings sized and coloured by mass. The wrist menu's
  *Components* page shows, hides and reorders them. The splats share one
  float target and the headset's row budget. A component reference
  (`::gadget-type=N`, `::ramses-family=…`) typed on the page opens as a point
  table. Refined frames from the backend stay single-table: with several
  components the headset draws alone.

### Backend and clusters

- The data root is bound read-only on clusters; dynamic-spectrum sidecars go
  to the cache (#720). Cluster connect, clean-up and cancel no longer block the
  interface (#614). Failed tasks say why (#718), and a cancelled task's output
  is discarded.
- Sign-in through OIDC sends its own PKCE `code_verifier` (#711).
- Fixes: an HDF5 file with a dangling soft link opens (#613); HDF5 compound
  tables read only the field, window by window (#609); LTE converts map units
  first (#608); a simulation plane export keeps its physical unit (#611);
  PLUTO Cartesian plans stay within the voxel budget (#610); AMR gas cells
  respect the column budget (#617).

## 1.5.1 (2026-11-27)

Session Data gains removal in every viewer, and the particle window compares
quantities in panes, as the cube window does.

- **Remove from Session (#580).** In the cube and 2-D image windows, Delete or
  *Remove from Session* on Session Data rows removes products: moment maps, PV
  diagrams, spectra, channel maps, derived maps. Several rows can be selected
  at once. The panes showing a product close, a popped-out pane comes back
  first, and a temporary file is deleted once no window reads it. A copy saved
  in Workspace Exports is never touched. Products that others were made from
  ask first. In the image window a layer other than the base image can be
  removed from the layer list too.
- **Compare quantities in panes (#604).** In the particle window *Compare
  Quantity* adds a pane to a 1 / 2 / 4 grid instead of opening a new window.
  Each pane has its own quantity, colour map and rendering. The camera,
  selection, filters and snapshot step stay linked and can be unlinked per
  pane. Panes pop out and dock back, and the particles are loaded once for all
  of them. Session Data lists the particle types, the quantities with their
  pane numbers and the SubFind catalogue; removing a quantity row closes its
  pane. The layout, quantities, slots and active pane are remembered for each
  table. The pane grid and pop-out are now shared with the cube window.

## 1.5.0 (2026-11-26)

Every format of the legacy VisIVO Importer opens in place, without a VBT step,
and adaptive-mesh simulations get their own views (epic #556).

- **RAMSES outputs, read natively (#549).** Pick any file of an `output_NNNNN`
  folder (`info_…`, `part_…`, `amr_…`): the particles open one family at a time
  (dark matter, stars, sinks) and the AMR cells as a *gas cells* component.
  Units come from `info_*.txt` (kpc, Msun, km/s, proper at `aexp`). Outputs
  without `*_file_descriptor.txt` are read by position. No yt needed.
- **AMR views (#550).** *Gas cells* draw as points sized by their own cell in
  the ray-traced view. *Data ▸ Uniform Cube of an AMR Output…* resamples a
  field at a chosen level, over the box or a region, into a cube (mass
  conserved; velocities and scalars density-weighted), with the run's units
  under *Display ▸ Physical*. In that cube, *Inspector ▸ AMR mesh ▸ Show AMR
  blocks* outlines the cells the slice cuts, coloured by level, and *Refine
  this box…* re-extracts the crop box at the finest level it holds.
- **Other simulation codes through yt (#554).** With yt installed beside the
  backend (it stays optional), FLASH, Enzo, Athena, GAMER, AMReX/Nyx and others
  open the same way: refined outputs get every AMR view, one-level outputs open
  directly as a cube. An AMReX plot opens by its `Header` file.
- **Raw points, raw grids and FLY (#551).** `rawPointsDesc` / `rawGridsDesc`
  descriptors and FLY files (bare or with a descriptor) open in place: grids as
  volumes, points as tables, time-tagged lists as series; both byte orders,
  float and double. The open dialog has a *Raw points, grids and FLY* group.
- **Any HDF5 file (#552).** Rank-3 and rank-2 datasets open as volumes and
  images (mapped in place when contiguous, unpacked once when compressed),
  1-D or compound datasets as tables. With several datasets the open dialog
  asks which, and takes an optional hyperslab (`0:64,:,:`). Units come from the
  `units`/`unit`/`BUNIT` attributes.
- **An axis seen end-on is hidden (#569)** instead of being drawn as a diagonal
  streak, in the local and the backend-drawn 3-D points views.
- **The snapshot component dialog wraps its description (#567)** instead of
  growing wider than the screen.
- **A use case on an adaptive-mesh simulation (#555)**: the RAMSES demo run
  from its gas cells to a uniform cube, its AMR blocks and a refined box,
  with screenshots.

- **Where the points are drawn is not how many rows are loaded (#570).** In the
  3-D points window *Local* and *Auto* looked the same on the local backend:
  both drew the loaded sample (75 000 of 2 097 152 rows). View ▸ Rendering
  still only chooses where the points are drawn; a new *Load all rows here…*
  item loads the rest (it says how much memory that takes, and is disabled
  above the limit, where Remote rendering draws every row). The badge reads
  *Local · sample n of N rows*, *Local · all N rows* or *Remote · all N rows*,
  and its tooltip explains a sample.
- **RAMSES in the 3-D points window (#563).** The axis titles name the unit the
  column is stored in (`X (box units)` for RAMSES, not `X (Mpc)` over ticks of
  0 to 1), Session Data names a table by its format (RAMSES, GADGET) instead of
  VBT, and a table no longer opens coloured by a constant column (the mass of
  dark-matter particles): another column that varies, or a single colour; a
  constant column's colour bar shows its one value, not a made-up range, in
  the local view, on a backend that draws the points, and over a ray-traced
  picture.
- **Connect to a cluster with nothing set up on it (#561).** The client carries
  the SLURM launcher and runs it over ssh from standard input, so the frontend
  needs no clone of the repository; with no image in the profile it pulls the
  published backend image of its own version (`-egl` when a GPU is asked for),
  into the project's work area on Leonardo. *Connect to a cluster…* has ready-made
  sites (Leonardo, PLEIADI), says how to renew an expired Leonardo SSH
  certificate or accept a new host key, and shows the queue wait with SLURM's
  reason, the image pull and the backend start; the wait for a node is the
  profile's and *Cancel* ends it. Profiles saved by an older client keep
  running their clone (the profile now stores whether the client sends its
  launcher). Only a release package picks the image of its own version
  (`VISIVO_RELEASE_BUILD`, set by the release workflow): a build from the
  repository asks for *Image to pull*, since no image exists for its number.
  The launcher keeps waiting for a job that SLURM still reports as pending when
  `squeue` fails, cancels one it can no longer find, and makes the project's
  shared image folder group-writable.
- **Published backend images (#66).** Each release publishes the backend on
  the GitHub Container Registry as `ghcr.io/visivolab/visivo-backend:<version>`
  (CPU, amd64 and arm64) and `:<version>-egl` (server-side EGL rendering for
  NVIDIA GPUs, amd64), to be run with Docker, Podman or, pulled with
  `apptainer pull docker://...`, on HPC and SRC nodes. The image starts only
  when a data directory is bound at `/data` (or `VISIVO_DATA_ROOT[S]` is set),
  so a token alone never reaches the rest of the user's files. The
  self-hosted copilot backend (`deploy/copilot-llm`) is built from the same
  recipe: it now runs as a non-root user on Python 3.12, confined to `/data`.
- **Building the backend image yourself (#66).** `docker/build_sif.sh` builds
  the image on any x86_64 machine with Docker or Podman and converts it to a
  `.sif` for Apptainer or Singularity. On a cluster, `apptainer/backend-conda-egl.def`
  builds in two steps (`VTK_STAGE=deps`, then `build`) and takes a VTK source tree
  prepared on the login node (`VTK_SRC`), for sites whose compute nodes have no
  internet. Documented in `docs/technical/deployment/hpc-slurm.md`.

## 1.4.0 (2026-11-25)

Radio image and cube tools refined from user feedback, simulation volumes
with several fields and physical units, and figure export.

**Images and cubes**

- **Selected layer and contrast (#518).** The FITS header dialog and the
  Inspector *Unit* follow the selected layer. The axes table reads
  *CTYPE (CUNIT)* and marks axes beyond the sky plane as *collapsed*.
  Dragging on the image changes the selected layer's colour range;
  *View ▸ Reset Display* (or R) restores the initial stretch. Delete removes
  the ruler or the PV path when no region is selected.
- **Single-hue colour maps (#523).** Purples, Blues, Greens, Reds, Greys,
  Oranges and their reverses are in every colour-map picker, including the
  publication figure.
- **PV tool (#520).** The width is shown and accepted in pixels or arcsec.
  Vertices are numbered on the image and on the diagram's offset axis.
  *Path as region…* puts the path in the region list and opens the region
  export; *Path from region* takes a selected line as the path. The cut can
  be limited to a range of channels or of spectral-axis values.
- **Live region spectra (#521).** Moving or resizing a region updates its
  spectrum in one transitory pane; on release the full-resolution spectrum
  replaces it. *Keep as product* or *Analyse Region* makes it permanent, and
  *Overlay All Region Spectra* lays the other regions over it. *Tools ▸
  Regions ▸ Live Region Spectrum* switches this off.
- **Contours (#519, #49).** Levels in n × σ, logarithmic steps or a typed
  list, optional Gaussian smoothing, one colour, a colour map or a colour per
  level, dashed negative levels, for the image's own contours, contours from
  another FITS file and the cube's slice contours. *Export Contours…* writes
  a ds9 region file or a vertex table in sky coordinates.
- **Image and cube in sky coordinates (#522).** *Link Views*, switched on in
  an image window (*Tools ▸ Views*) and in a cube window, makes pan and zoom
  follow by sky position and angular size, with the cursor shown as a
  crosshair in the other window. *Send Selected Region* / *Send All Regions to
  Linked Cube* (or *Linked Image*) converts regions between the two WCS, and
  *Extract PV in Linked Cube* turns a line drawn on the map into the cube's
  PV path.
- **Additive blend and RGB composite (#45).** *View ▸ Additive Blend* sums the
  visible layers per pixel, each with its own colour map, range and weight.
  *Make RGB Composite…* sets up black-to-colour maps for the ticked layers,
  and *Save Blended Image as PNG…* writes the result at full resolution.
- **Isosurfaces at several levels (#526).** *Levels…* in the volume window's
  isosurface mode draws up to 8 nested surfaces, linear or log spaced or
  from a typed list, each with its own colour and opacity and a legend.
- **Axes and log scale (#542).** Axes on a 2-D image, a cube slice or a
  product pane follow the image under pan and zoom, so a tick reads the
  coordinate beneath it, and hide when too little of the image is on screen.
  When the image is small on screen, x labels are thinned so they do not
  overlap (#544); reduced pyramid levels and decimated slices are labelled in
  full-resolution coordinates (#539).
  A linear WCS is named as such. The floor of a logarithmic stretch is set
  relative to the peak in every viewer, so data in physical units (1e-24)
  and maps with many tiny residuals both display.
- **Display fixes (#544).** A zoomed product pane redraws its axes when the
  WCS frame or format changes. The colour bars of a multi-field view are all
  titled with the field's name and unit. The image viewer's mode hint says
  that dragging sets the colour range and the middle button pans. The session
  tree no longer logs a negative font size, files without units no longer
  log missing unit headers, and the Sanity check reads the X, Y, Z axes of a
  simulation box as space. In the Publication Figure dialog Return no longer
  presses Render, and the colour-map list is not rebuilt under an open popup.

**Simulations**

- **Slices and physical units (#524).** A simulation volume is sliced along
  X, Y or Z at a typed coordinate, and the bar reads in coordinates.
  PLUTO's unit constants are read from `definitions.h` or typed, and
  *Display ▸ Physical* switches values, coordinates, time, colour bars and
  thresholds. Moment maps, noise and mask tools stay in code units.
- **Several fields in one view (#525).** *Add Field…* in the Inspector's
  Fields section adds up to three fields of the same grid, each with its own
  colour map, range, threshold and opacity. They are volume-rendered together
  in 3-D (Composite mode, local backend) and shown in 2-D as layered,
  additive, split or mirrored; typed limits follow the physical-units switch.
- **Cartesian view of PLUTO output (#527).** *Data ▸ Cartesian View of a
  PLUTO Output…* resamples polar, cylindrical, spherical and stretched grids
  onto a regular grid, so they are seen in their real geometry: a 3-D
  spherical run becomes a cube, an axisymmetric (r, θ) run the meridional
  x–z plane (optionally mirrored), a 2-D polar run an x–y image. The result is
  written in chunks, so large views do not need the whole cube in memory. The
  source, geometry and interpolation are kept in the FITS header.

**Figures and export**

- **Save View As (#528).** *Save View As…* for the 3-D views writes PNG (with
  an optional transparent background), PDF or SVG at the view's size, 2×, 4×
  or a given width. Axes, colour bar and title are optional.
- **Publication figure (#41).** The dialog shows a live preview and starts
  from the window's colour map (sent as its colour table, so hand-made maps
  are drawn exactly), stretch, range and sky frame. It controls
  figure size, fonts, titles, sky grid and frame (equatorial, Galactic or
  ecliptic), colour bar, beam, scale bar (arcsec, arcmin or degrees chosen
  from its size, or a chosen unit), a compass in the grid's frame, and the
  window's contours, regions and annotations. The output is PNG, PDF, SVG
  (with editable text) or EPS. Anything asked for and not drawn is listed in
  the result.

## 1.3.2 (2026-11-24)

ALMA and ATCA data, checked against an ALMA analysis tutorial for radio
astronomers.

- **CASA axis order (#498, #506).** Cubes exported with a size-1 STOKES axis
  before FREQ (RA, DEC, STOKES, FREQ) are read as spectral cubes everywhere:
  the viewer's spectral axis, spectra and their CSV and line fit, the brick
  pyramid, server-side rendering and VR. One rule decides which axes form the
  cube; a pyramid built with the old rule is rebuilt.
- **Velocity and reference frame (#496).** *WCS ▸ Spectral Axis* shows the
  spectral axis as frequency or radio/optical velocity, in the file's frame or
  barycentric, LSRK, LSRD, geocentric, topocentric or galactocentric, with an
  editable rest frequency (astropy `SpectralCoord`; date and site are needed
  only for geocentric and topocentric). Spectra, region spectra, moments 0–5,
  PV diagrams and channel maps follow it, and every label names the frame;
  saved moment and PV FITS state quantity, frame and rest frequency.
- **Region spectra at full resolution (#499).** A region's spectrum on a cube
  is computed by the backend over every pixel of the region and every channel
  of the file, not from the 3-D preview.
- **Continuum measurements (#503).** Region statistics add the sum, the
  unweighted RMS √⟨x²⟩ (beside the standard deviation) and the peak with its
  position. Point and line regions in the image viewer (value at a pixel,
  profile along a line in arcsec), exported as ds9 and CRTF. *Estimate Noise*
  on images: sigma-clipped over the whole image (bounded memory) or over
  regions flagged as background, with the Jy/beam → Jy/pixel conversion.
- **Files and overlays (#500, #501).** FITS files without an extension are
  recognised by their first card (listing, open, layer and contour pickers,
  Stokes companions). Contours loaded from another FITS are placed through its
  WCS, like layers; *Add Image Layer* says why it waits while an image loads.
- **Display (#502, #508, #516).** Beam sizes in mas/arcsec/arcmin; channel
  maps keep the requested columns, the image aspect and readable two-line
  captions; Inspector values elide with a tooltip and the panel can be widened;
  tick label precision follows the field size and axis titles clear their
  labels; DS9/CRTF angles near 0 are written as 0; a local backend is called
  local; the PV path says how to finish it; status-bar messages are no longer
  hidden by the bar's permanent labels.

## 1.3.1 (2026-11-23)

- **Profiles along and around an axis (#426).** *Selection Diagnostics* →
  *Profile* now has a geometry: spherical shells as before, cylindrical
  annuli in the distance R from an axis through the centre (surface density,
  and the volume density inside an optional slab in z), or linear slabs in
  the signed height z along the axis (linear density, and the volume density
  within an optional radius limit). The axis is given, or the angular
  momentum of the central particles, or the table's z; velocities come as
  v_R, v_φ, v_z with their dispersions. Every particle is accounted for:
  in a bin, below, above, or outside the slab or limit.
- **Physical totals of a selection (#426).** A new *Totals* tab gives the
  mass, centre-of-mass velocity, momentum, kinetic energy (also in the
  centre-of-mass frame), 1-D velocity dispersion and thermal energy of the
  whole selection, out of core and cancellable, in Msun, km/s and erg when
  the snapshot declares its units and as stored otherwise. A total that
  cannot be computed (no internal energy for dark matter, an undeclared
  unit) is left empty with the reason. New routes `/v1/catalogue/totals`
  and `/v1/tasks/catalogue_totals`.
- **Fixes (#448).** In the diagnostics histogram a row with a negative or
  non-finite weight now weighs zero instead of being dropped, so choosing a
  weight no longer changes the unweighted count, range, mean and σ. The
  *Camera* menu sits after *View* instead of before *File*.

## 1.3.0 (2026-11-23)

- **Gadget and SubFind simulations (#31, #392, #398).** Gadget snapshots
  (formats 1, 2 and HDF5, single or multi-file) open in place as particle
  tables, one per particle type, out of core for large runs, with comoving and
  h units, derived temperature and entropy, and periodic boxes. SubFind and
  FoF catalogues (binary and Gadget-4/Arepo HDF5) open as halo targets: a
  double-click frames a group or subhalo at 1.25 × its radius, and the line
  that says so appears in the status bar and the Inspector. Subhalo
  velocities are read as peculiar km/s and Vmax as physical km/s; the
  convention can be changed with `svel=` in `VISIVO_GADGET_UNITS`, and the
  copilot can check it on Gadget-4 data against the member particles.
- **Simulation analysis (#425, #426, #438, #442, #414).** Named 3-D regions
  (box, sphere) act on the whole table on the backend, in the local and Remote
  views, and wrap across periodic boxes. *Selection Diagnostics* gives exact
  histograms and statistics over every selected row, radial profiles (with a
  shrinking-sphere centre or a SubFind target, minimum-image distances,
  dispersions and β) and phase diagrams, all as cancellable backend tasks
  with progress. Camera presets (Ctrl+1 to 6) are shared by the 3-D viewers.
  IPAC and CSV tables that hold particles open with the particle defaults.
- **Comparison views and snapshot timeline (#427, #429, #430, #433).**
  Several quantities of one simulation side by side, linked in camera,
  selection and representation, and a timeline that steps through snapshots
  keeping the camera.
- **Particle rendering (#434, #436, #447, #455, #456, #457, #469, #476, #477,
  #479).** Gaussian splat brightness no longer depends on the number of
  particles, in the local, Remote and VR views (within 1 % from 100,000 to
  30 million particles). The *Splat size* slider works over its whole range.
  Smoothing lengths are computed past the faces of a cut and across periodic
  boxes; the light is normalised at a percentile and the ray-traced view says
  how many rows were dropped or clipped. Projected maps carry physical units
  (M☉/kpc², K, keV cm², physical kpc) and draw each particle with its SPH
  kernel (cubic spline by default, Wendland C4 optional) integrated along the
  line of sight, mass conserved per particle. The backend can compose several
  particle components (gas, dark matter, stars, black holes) in one picture,
  each with its own colour map; the desktop controls follow.
- **Molecular-line cubes (#416).** Intensities without `BUNIT` take their unit
  from `TEMPSCAL`/`BTYPE` (K for CHIMPS), so a moment 0 reads K km/s. Pixel
  Math refuses maps that do not overlap. The Gaussian fit starts from the data
  and fits the visible part of the spectrum by default, warning when the
  result is suspect. A beam can be typed when the header has none. Region
  flux follows the intensity unit (Jy/beam, Jy/pixel, MJy/sr, K) and HI mass
  is given only for the 21 cm line. A new *CO Isotopologues (LTE)…* tool
  gives optical depth, excitation temperature, column densities, N(H₂) and
  mass from ¹³CO and C¹⁸O (optionally ¹²CO), per region and as maps.
- **SED fitting (#444, #482).** WISE and 2MASS bands sit at their wavelengths,
  MSX reaches the SED, the default fit uses 160 to 500 µm, fluxes can be
  edited and 350/500 µm scaled to the 250 µm source size, and an
  observed + greybody L_bol is reported. The plot draws the band-merged tree
  of counterparts (or one line with *Collapse branches*), colours bands by
  survey with error bars on every point, and sets its axes from the data.
- **Regions and products (#389, #401, #405, #406).** Regions are listed in
  Session Data (show, select, rename, delete). Region flux on moment-0 maps in
  Jy km/s with its error, a background region and HI mass. Product panes have
  Linear, Log and Sqrt scales; the power-spectrum fit reports χ²/dof.
- **Remote and large data (#381, #390, #411).** A wide cube channel arrives at
  the resolution of the view, with full resolution on zoom and the exact
  pixel value under the probe (0.3 s instead of a 30 s timeout on a
  7233 × 7233 channel). Remote sessions reconnect by themselves after
  transient backend errors. The Remote 3-D view refits its clipping range
  every frame and applies camera presets.
- **VR (#383, #386).** VisIVO VR opens, scans the QR code and lands in the
  cube; the app is prepared for the Meta Horizon Store.
- **Documentation.** Use cases 10 to 14 (HI in a galaxy group, cosmology, the
  SED of dust clumps, a molecular cloud in CO isotopologues, the particles of
  a cosmological simulation) and a reference synced with the viewers.

## 1.2.0 (2026-11-17)

- **Desktop: SKAVA Discovery described as our prototype.** The Data Hub
  card, the command palette and the *Data ▸ SKAVA Discovery* tooltip no longer
  say that SKAVA searches across SKA Regional Centres: SKAVA is our discovery
  prototype, not a service validated by SRCNet.
- **Backend: cross-match on Galactic images (#379).** Cross-match with a
  catalogue (*Tools ▸ Catalogue ▸ Cross-match with Catalogue…*, and the VR
  cross-match layer) used an image's own coordinates as ICRS: on a Galactic
  Hi-GAL cutout it queried the wrong part of the sky and drew no markers. The
  image centre is now converted to ICRS for the query and each source is
  converted back to the image's frame before it is placed (CAR, TAN, latitude
  on either axis); the centre pixel is no longer half a pixel off.
  (#151).** A CRTF sky region without `coord=` is now in the image's own
  frame, as CASA reads it, instead of J2000: on a galactic image
  `circle[[150deg, 2deg], 10arcsec]` lands at l = 150°, b = 2°. Ellipse
  and rotated-box angles were checked against CASA's code and against
  casatools 6.7 masks: the ellipse's first semi-axis is at position angle
  `pa` from north through east, a rotbox turns by `pa` from north through
  east, and VisIVO already read and wrote both that way; on north-up,
  east-left grids the masks agree. Where they differ (a sky ellipse or a
  pixel rotbox on a mirrored or rotated grid) is documented in
  `docs/technical/backend-api/regions.md`, with round-trip tests.

- **Desktop: WCS axis labels follow every camera change (#362).** The axis
  labels of the 2-D views (the cube's slice and moment map, its Product panes
  and the image viewer) were computed after each frame was drawn, so a single
  frame (Shift+R, a fit, a zoom to a region, a restored product, a camera
  taken from a linked view) left the old labels on screen until the next
  interaction. A frame that moved the camera is now drawn once more when the
  camera settles; the catalogue labels follow the same way.
- **Docs: user and technical documentation (#359).** The documentation has
  two parts. The user documentation (`docs/user/`) has nine use cases, step
  by step with screenshots of the application, and a short reference page per
  viewer and tool (`docs/user/reference/`), trimmed from the old user guide:
  the eleven VR pages are one reference page. The technical documentation
  (`docs/technical/`) has the architecture, backend API, contract,
  configuration, testing, deployment (clusters, SRC nodes, headset pairing),
  design notes, the VisIVO Server tools, and new methods pages
  (`docs/technical/methods/`) with the implementation detail taken out of the
  user pages. Every old page address forwards to the new one
  (`sphinx-reredirects`, listed in `docs/conf.py`). Paths in code comments,
  tests and scripts (`docs/technical/contract/visivo_headers.json`,
  `docs/technical/demo-datasets.md`) follow the move.
- **VR: take a simulation model apart (#371).** The hand menu's new
  *Explode* page (from *Display ▸ Rendering*) pulls a simulation volume
  apart into pieces: the overlaid fields, each in its own colours, or 2–4
  value ranges of one field (shells and layers between its threshold and
  colour max, equal in decades on a log scale), each in a colour of its own
  with its own colour bar. Pieces sit in a row, a column or a ring, animate
  between assembled and exploded, can be hidden, and a grip inside one moves
  and turns it; *Reset* puts them back. Every piece is the same resident 3-D
  texture (the overlay storage or the cube's) drawn again with its own
  matrix and uniforms, so nothing is allocated in VR. The pieces are scaled
  so that together they cover no more than the cube alone, and the animation
  shrinks the model before parting it, so no frame of it costs more. The plane
  split (opening the model like a book, after #369) and isosurface pieces
  (#370) are follow-ups.
- **VR: isosurfaces of a cube's field (#370).** The hand menu's new
  *Surfaces* page (from *Display ▸ Rendering*) shows up to four
  isosurfaces, each a level of the field with its own colour and opacity,
  with the volume or on their own, cut by the crop and the clipping plane. The level is set on the
  cube's own scale (in decades on a log-scaled density) and written in the
  field's unit. The surfaces are extracted on the backend from the original
  data by the new `POST /v1/isosurface/extract` task: the cube itself, or
  the finest level of its brick pyramid within 512³ voxels, read slab by
  slab and contoured with flying edges (in log space on a log scale), then
  decimated to 150 000 triangles and cached per field, level, scale and
  level of detail. The headset gets a compact mesh (16-bit positions, 8-bit
  normals, `GET /v1/isosurface/mesh/{id}`) into buffers sized once (no
  allocation per frame, no 3-D texture); the clipping plane (#369) cuts
  them as it cuts the volume. Each surface exports as PLY or binary glTF, in a simulation's
  world coordinates (`.../export`). On the 2048³ PLUTO density, three
  surfaces from the pyramid's 512³ level take 3.0 s (2.6 MB each on the
  wire) and come back from the cache in 10 ms.
- **VR: a free clipping plane for simulation volumes (#369).** On a
  simulation volume (a VBT volume or a PLUTO output) the hand menu's *Range*
  page has a clipping plane where a cube has its velocity range, and the tool
  palette a *Clipping plane* tool in place of *Velocity range*. Hold the
  trigger and the plane moves with the controller and tilts with the wrist;
  the primary stick moves it along its normal. It hides one half-space and
  draws the section on the plane with the current colour map and threshold;
  *Flip* keeps the other side, *Snap* turns it to the nearest box axis,
  *Slab* keeps a slab between two parallel planes (the stick ↔ sets its
  thickness), *Reset* puts it back through the centre. On the 2-D page a drag
  on the plane moves it, Shift and a drag tilts it. The plane is sent to the
  render session (`set_clip_plane`, in the cube's voxel coordinates as
  `set_crop` and the desktop's cutting plane), which clips the volume with it
  and draws the same section in the refined stereo frames; a frame drawn
  without it (an older backend) is not shown. Nothing new is allocated in VR:
  the plane is a few shader uniforms. The plane's state and GLSL are exposed
  (`clip-plane.js`, `clip-plane-ui.js`) for other draws to be clipped by it.
- **VR: overlay two or three variables of a simulation volume (#357).** The
  hand menu's new *Overlay* page (from *Display ▸ Rendering*) shows two or
  three variables of a VBT volume or a PLUTO output in one view, each with
  its own colour map, scale (log or linear), threshold, colour max and
  opacity, and its own colour bar. *Sum* composites the fields as emitting
  and absorbing media with per-field opacity; *MIP* takes the brightest field
  value. The fields come from the new `POST /v1/cube/reduced_fields_bin`
  (fields reduced with the cube's factors, each on its own scale,
  interleaved) into one multi-channel 3-D texture (RG8 or RGB8) with a LUT
  atlas and a per-field skip grid. Its storage is allocated before VR, beside
  the capacity, when the device's share allows, so an overlay shown in VR
  allocates no 3-D texture. The readout gives each field's value; the
  desktop's *Headset Activity* says which fields are overlaid.
- **Desktop and backend: regions on the cutting plane with Remote rendering
  (#356).** With the 3-D view rendered on the backend, the render session now
  draws the window's regions on its cutting plane, as the desktop does in
  Local rendering: the desktop sends the drawing (outlines, paths, markers,
  labels in cube pixels) whenever the list changes (`set_regions`), and the
  session places it at the plane's channel, so the regions are in the frames
  it sends, depth-tested against the volume, and never lag the camera.
  The backend's plane now spans -0.5 to n - 0.5, as the desktop's: it used to
  sit half a voxel off the volume it cuts.
- **Desktop: regions on moment maps in Product panes (#355).** Every pane
  showing a map of the cube's sky plane (moment maps, line-width maps, the
  Channels pane, Faraday maps of a boxed RM synthesis) draws the window's
  region list, with selection, handles, editing, Region Properties, the
  context menu, Delete, Cmd+Z and Analyse, as on the 2-D slice. The drawing
  tools draw on the map itself instead of turning the pane into the slice, and
  the new region joins the same list. Each pane places the regions by its own
  grid and crop origin, and an edit in one pane shows in all of them.
  *Analyse* on a map pane measures that map and says which one.
- **Desktop: linked 2-D views follow every camera change (#358).** In the
  cube viewer, the 2-D slice and the Product panes (a moment map, say) used to
  share their pan and zoom only from mouse gestures; Shift+R reset one view
  and left the linked panes and the linked windows behind. They now compare
  the camera after every frame, as the 3-D view does since #338, so a reset
  or any other camera change made in code is followed too. Refits the window
  makes itself (a new channel, a resized pane, a new colour bar) are not
  pushed onto the other views, and a view never sends back a camera it took
  from another. The image viewer streams the tiles of the region on screen
  after any camera change as well: after Shift+R on a zoomed large image it
  used to keep only the zoomed patch.

- **Desktop: the cube's regions on the 3-D cutting plane (#343).** The
  region list is drawn on the cutting plane of the 3-D view as on the 2-D
  slice, in its colours with the selected region thicker, pulled towards the
  camera so the textured plane never hides it. It follows the channel, the
  preview or full-resolution cube on screen, and every edit, and hides with
  the plane. The plane is now placed by the same rule as the regions: cube
  pixel *i* of the slice it wears is where the volume shows that pixel, and
  its height is the channel's in the volume. On a strided preview the plane
  used to span the preview's bounds and sit at a fraction of its depth, so its
  last texels and its height were up to a sample off; a pick on the plane
  reads the pixel under the cursor by the same rule.
- **Desktop: region files are imported whole in both viewers, with the
  reason for every line not read (#342).** *Tools ▸ Regions ▸ Import Region*
  is now in the image viewer too, and both viewers read the file through the
  backend with the dataset's WCS into the region list: every region (one
  Undo takes the import back), at sub-pixel precision, in any frame and
  coordinate format. Lines, vectors, text, elliptical and box annuli are drawn
  (the last two measured between their edges); the rings of a multi-radius
  annulus are named as one group and move together; colours, `text={…}`
  labels and the other properties are kept for export. Every line that does
  not become a region is listed in a non-modal report with its number, text
  and reason. A `.reg` or `.crtf` picked in *Load Catalogue Overlay* is read
  as regions too; the overlay's own ds9 reader, which skipped galactic,
  physical and sexagesimal positions and image-frame shapes, no longer sees
  region files.
- **Desktop: regions in the cube viewer are a list you edit and keep
  (#341).** The 2-D slice (and a moment map shown under it) draws every
  region of the window's list, as the image viewer does: click selects, drag
  moves, handles reshape, double-click opens Region Properties (positions in
  pixels or a sky frame through the cube's WCS), Delete/Backspace and the
  right-click menu remove, and Cmd+Z undoes while the slice has the focus.
  Regions no longer vanish when their spectrum closes or the channel changes.
  *Tools ▸ Regions* gains Region Properties, Analyse Region, Delete Region,
  Undo and Redo Region Edit, gated on a selected region. Analysis runs on the
  selected region: its statistics on the slice shown, and its mean spectrum
  over the cube shown in 3-D, now read through the preview's sampling (a
  strided or block-mean preview counts its own samples inside the region,
  and the spectral axis is placed at the samples' channels). The spectrum
  opens in a pane, or in a window only when no pane is free. Estimate Noise,
  Export Sub-Cube, Mask 3-D Region, Refine Selected Box and RM Synthesis start
  from the selected region's bounding box; Import Region puts every region of
  the file in the list at the backend's sub-pixel position (rotation kept);
  Export Region writes all regions or the selected one; a Session Data row
  puts its region back in the list.
- **Desktop: headset pairing works with no setup (#344).** *Settings ▸
  Backends ▸ Headset Pairing* now offers the pairing service and loader hosted
  by INAF (`wss://vr.visivolab.oact.inaf.it/pair`,
  `https://vr.visivolab.oact.inaf.it/`) as defaults: an empty field uses the
  default shown in it. The environment (`VISIVO_VR_PAIR_URL`,
  `VISIVO_VR_PAGE_URL`) still wins over the fields. New: *Pair headsets by
  code* (on; off passes nothing to the backend) and **Restore Pairing Defaults**.
  Values typed before are kept. The defaults are the CMake options
  `VISIVO_DEFAULT_VR_PAIR_URL` and `VISIVO_DEFAULT_VR_PAGE_URL`, so a site can
  build with its own server; the backend still has no built-in host.
- **Desktop: the image viewer keeps a list of editable regions, with positions
  typed in a chosen frame (part of #341).** Every region drawn stays until it
  is deleted, in full-resolution pixels at double precision, so it survives the
  swap from overview to full resolution. Click selects, drag moves, handles
  reshape (box corners, radii, ellipse axes, polygon vertices, a rotation knob
  for boxes and ellipses); Delete/Backspace and a right-click menu
  (Properties…, Analyse, Delete) remove and edit; Cmd+Z undoes any change.
  **Region Properties** sets the centre, sizes, angle or vertices in image
  pixels (1-based, as ds9), ICRS or FK5 (degrees or sexagesimal) or galactic
  degrees; the numbers follow the region while it is moved. Analysis runs on
  the selected region, Export Region writes all regions or the selected one
  (optionally each in the frame it was typed in), and a Session Data row puts
  its region back in the list.
- **Backend: `POST /v1/regions/convert`** moves canonical regions between
  pixels (0- or 1-based) and sky frames with the dataset's full celestial WCS,
  and reports the dataset's sky frame (empty without a celestial WCS).

- **Backend: region files are read whole, with a reason for every line not
  read (part of #342).** `/v1/regions/parse` now reads every ds9 shape (line,
  vector, text, ruler, segment, projection, every point style, annuli with
  any number of radii, elliptical and box annuli) and the CRTF line, vector,
  text, `ann` and `-` forms, and keeps colour, width, dash, font, text, tags,
  include/exclude and the `global` properties. ds9 `physical` coordinates go
  through the dataset's LTM/LTV keywords, and CRTF pixel positions are read
  as 0-based (they were one pixel off) and CRTF ellipse axes as CASA writes
  them (they were swapped). Each statement that does not become a
  region comes back in `diagnostics` with its line, text and reason, next to
  the regions that were read, instead of being skipped or failing the whole
  file. Sizes are converted along each region's own axes through the local
  grid, so rotated and skewed CD matrices and unequal pixel scales give the
  right pixel sizes, and a file of thousands of sky regions converts in a
  fraction of a second. Region statistics take elliptical and box annuli.

- **Desktop: linked cube views follow every camera move (#338).** A linked
  window now sends its 3-D camera whenever a drawn frame shows it moved, not
  only on mouse gestures. Picking *Camera → Front/Back/Top/Right/Bottom/Left*
  in one window used to leave the other linked windows where they were; they
  now follow, as they do for rotate, pan and wheel zoom. A window that adopts
  a peer's camera never sends it back.

- **Desktop: the 3-D view of a large cube refines where the camera looks
  (closes #321).** About 200 ms after a rotation, pan or zoom, the viewer plans
  the part of the cube in view at the level the zoom can show, within the
  detail budget and the GPU's 3-D texture limit, reads only the blocks it does
  not have yet, and swaps them in once all have arrived. Zooming out until the
  preview is enough goes back to the plain preview. Blocks already read are
  kept (up to twice the budget, also through *Clear Refined Box* and MIP or
  MinIP) and blocks still needed stay on the GPU, so turning back reads
  nothing. The view is planned once the camera has not moved for 200 ms,
  whatever moved it (drag, wheel, Camera menu, linked views). A box chosen with *Refine Selected Box…* stays
  until the new *Clear Refined Box*. The 3-D pick and spectrum probe walk the
  fine blocks inside the refined box. New setting: *Refine automatically when
  the view settles* (Settings → General → Large Cubes, on by default). The box
  dialogs label the third axis of a simulation volume *Z*, counted from 0,
  instead of *Z (channels)*.

- **Desktop: refine a selected box of a large cube (part of #321, client part
  of #320).** *Tools → Views → Refine Selected Box…* reads a box of the cube
  at the finest level the detail budget allows (exactly that box, rounded
  only to the level's samples) and draws it over the 3-D preview, which
  keeps covering the rest of the cube as up to six coarse pieces. All the volumes share one colour map, threshold and opacity, are
  cropped so that they meet without seams, and are drawn back to front. The
  view swaps only when every block has arrived. Full resolution, a region, a
  new preview, MIP/MinIP, the isosurface, remote rendering and VR go back to
  the plain preview. A *Level of detail* switch and a *Detail budget* are in
  Settings → General → Large Cubes. The preview is now placed with its own
  sampling everywhere the viewer converts between the 3-D view and cube
  voxels: pick, marker, lasso, regions, headset clip, kinematic model, WCS
  axes, isosurface, camera ROI and ray-traced view. A block-mean preview
  stands for the centre of each block. With a ready pyramid the preview stride
  is rounded to a power of two, and the status line names the preview, for
  example *Preview: block means, pyramid level 3*. On the 2048³ PLUTO density,
  a level-0 box of four 256³ blocks took 2.9 s from the click to the refined
  view on a local backend.
- **VR: the crop shows its region in more detail (#328).** Once the spatial
  crop has settled, the page reads the cropped region at the finest level of
  detail that fits the room kept for cubes (`region_level_bin`, from the
  brick pyramid), codes it on the whole cube's codes and draws it in the
  crop's place, from the room's spare half: there is no new 3-D texture in
  VR. A quarter of the 2048³ density comes at 2× binning instead of 8×,
  about 0.4 s after the crop settles. Clearing the crop shows the coarse cube
  again at once. The refined frames of a log-scaled cube are now drawn in
  log10 of the values. Drawn in values, VTK's lookup textures put the faint
  decades in one texel, and 29 % of a seven-decade density's pixels were
  lost against a log10 render. For a cube read from its pyramid, *Max side*
  384 gives the same 256³ cube as 256 and takes 171 MB instead of 51 MB, so
  256 stays the default.

- **VR: a variable picker for simulation volumes (#317).** For a file with
  several fields (a PLUTO output's variables on disk, a VBT volume's fields),
  the last row of the hand menu's *Display* page picks the variable on show.
  In VR the chosen variable is written into the room kept for cubes (no new
  3-D texture during the session) and shown within about 0.1 s for a
  64×48×24 field in the headless check. The crop stays, and each variable
  keeps its own colour map, stretch, scale, threshold and colour max. With
  one field the row is the catalogue's, as before. `reduced_info` now lists
  `fields` and `field_name`, so a cube sent from the desktop has its picker
  too. The desktop's *Headset Activity* says *Variable vx1 of rho.0000.flt*.
  The window of the variable left behind, with *Follow the headset's look*
  on, brings forward the new variable's window, or opens its *Field*
  product.

- **VR: a cube sent to the headset during its first brick pyramid build
  waits for it (#329).** A large cube opened on the headset while the backend
  was building its brick pyramid for the first time (a 2048³ PLUTO density,
  for example) failed at the page's second progress check with "the backend
  did not answer", although the backend had answered: the page took the 202
  "still building" answer to a request with a deadline for no answer. The
  page now shows *Preparing the cube… N %* for the whole build, in the
  headset app's room in VR too, and loads the cube when the build ends. A
  progress check that gets no answer is sent again. The page gives up only
  after 3 minutes without any answer, and a backend that cannot be reached
  at all is still reported at once. Measured on a synthetic 2048³ PLUTO
  output (32 GiB, 49 s build): every route the page uses kept answering in
  under 80 ms during the build.

- **Bounded memory for a large cube's statistics (#333).** Opening a 32 GB
  cube made the backend read every voxel for the Inspector's whole-cube
  statistics through a memory map, and it grew past 40 GB until macOS ran out
  of application memory. A cube opened as a preview is no longer read whole:
  the minimum, maximum and mean come from its brick pyramid when there is one,
  the rest from a sample of about 4 million voxels (0.7 s and 0.2 GB on the
  2048³ density, where the backend used to grow by 3 GB/s). An exact pass,
  for smaller cubes or with `?exact=true`, reads slab by slab and holds one
  slab at a time (16 s and under 0.4 GB for the same 32 GB cube). The answer
  says which (`source`: `exact`, `pyramid` or `sampled`) and which numbers
  are exact (`exact_fields`). Scaled FITS (BSCALE, BZERO, BLANK) now work
  too.
- **One brick pyramid per file, whatever the letter case of its path
  (#325).** On macOS (and Windows) the same file opened as
  `.../step62/rho.0000.flt` and `.../STEP62/rho.0000.flt` got two pyramids
  (39 GB each for a 2048³ density), and the headset waited for the second
  build. Pyramids, decompressed copies and tile pyramids are now keyed on the
  name the file system stores.

- **Backend: levels of detail for large cubes (part of #321).** Two routes are
  the groundwork for the desktop to refine the part of a large cube it looks
  at.
  - `/v1/cube/region_level_bin` returns one box of one level with a
    one-sample ghost. Level 0 is read from the file, with no pyramid, for
    FITS, VBT and PLUTO alike. Higher levels come from a ready brick pyramid,
    or from a strided read when there is none. It never starts a build.
    Headers give the level, the source, the level origin and the voxel offset.
  - `/v1/cube/pyramid_status` reports the pyramid's state and the shapes of its
    levels, and builds only when asked.

  On the 2048³ PLUTO density, a 256³ box takes 0.03 to 0.07 s from the
  pyramid at levels 1 and 2. The server's out-of-core renderer now reads its
  blocks through the same `BrickPyramid.read_region`, with no change in
  behaviour.

- **Desktop: the preview of a large cube from its brick pyramid (#320).**
  When a cube's brick pyramid is already built (for the headset or remote
  rendering), the desktop's preview of a large cube is made of block means
  from the matching pyramid level instead of every N-th voxel: thin or noisy
  structures no longer alias or vanish, and the source file is not read. On a
  2048³ PLUTO density at stride 8 it takes 1.0 s against 1.5 s (4.1 s cold)
  and equals the exact block mean. Without a pyramid the preview is the
  strided one as before; opening a cube never starts a pyramid build. The
  answer of `/v1/cube/preview` says which source it used (`source`, `level`,
  `factors`, `voxel_offset`).

- **PLUTO simulation output opens as volumes (#315).** The native binary
  output of the PLUTO code (`data.NNNN.dbl/.flt` or `<var>.NNNN.dbl/.flt`,
  described by `dbl.out`/`flt.out` and `grid.out`) opens in the cube viewer
  and in VR, from the data file or from the `.out` file. Each variable present
  is a field, memory-mapped in place: a 2048³ float32 density (32 GB) opens in
  under 0.1 s. A uniform Cartesian grid gets physical X/Y/Z axes; a
  non-uniform or non-Cartesian one opens on cell indices with a notice; a
  2-D output opens as an image. VBT volumes and PLUTO variables now share one
  raw-field reader for the pyramid, moments, render sessions and caches.

- **VR: simulation volumes shown as simulations (part of #317).** A
  simulation volume whose values are all positive and span more than three
  decades (a density) now reaches the headset as codes of log10 of its
  values (`scale` on `/v1/cube/reduced_bin`, `auto` by default; headers
  `X-Visivo-Scale` and `X-Visivo-Log-Range`), so every decade keeps its
  share of the 8-bit codes. Every other cube (radio, masked or
  moment-derived) is quantised exactly as before under `auto`; `log` can
  still be asked for on any cube. `reduced_info` says when a cube is a
  simulation volume (no spectral axis, linear axes) and gives its axes and
  grid spacing; its default threshold is then the 99th percentile instead of
  the noise rule. On the VR page such a volume's box is drawn to its grid
  spacing (the backend's full-quality frames too), its threshold, readout and
  new colour bar show values, and the channel, velocity, σ, beam and rest-line
  wording and the spectral tools (Kinematic Lasso, Spectrum probe, moments,
  PV slices) are gone. A VBT or PLUTO field reference opens as a volume
  whatever its file is called. The variable picker comes later.

## 1.1.0 (2026-11-15)

- **Desktop: no stall with many workspace exports (#312).** The Data Hub's
  Workspace Exports list was rebuilt, one row per export, on every backend
  health check (every 4 s); with a few thousand exports the app froze at
  every interaction. The list is now rebuilt only when it changes, and lists
  the 100 most recent exports with a line counting the older ones. The VR
  browser checks no longer write their test products into the user's
  workspace exports.

- **Desktop: double-clicking a Recent Datasets entry no longer crashes the
  app (#310).** The click on a Data Hub card now runs after the mouse event
  has been delivered. Before, a reopen that showed a dialog let the rebuilt
  list delete the row while the event was still being delivered through it.
  A double-click also opened the dataset twice; it now acts once.

- **A tagged release always ships the VisIVO VR headset app.** On a tag push
  every platform's build now fails when the headset app job did not build a
  signed APK (missing signing secrets or a failed build), so a release is never
  published without it. A manual run of the release workflow, or a fork
  without the secrets, still builds the packages without the app, with a
  notice or a warning.

- **VR: Enter VR works on the first press (#291, part of #305).** The page no
  longer offers its session to the browser (`navigator.xr.offerSession`)
  unless its address has `?offer`, so the browser's own button and the page's
  Enter VR never compete for one session. With `?offer`, the page's button
  still enters on the first press and a session the browser starts meanwhile
  is ended at once. Every Enter VR failure now says what to do (the browser
  holding the session, both buttons pressed at once, another VR session open,
  VR not allowed for the site, a paused page) on the status line, beside the
  WebXR status and in the diagnostics. The flag that keeps 3-D allocations out
  of a VR session (#229) now has one owner: a refused session that ends late
  no longer clears it under the running one, and work deferred to the end of
  the session (a staged cube, a WebGL context restore) also waits while Enter
  VR's request is pending.

- **VR page: pre-release fixes (part of #305).** A desktop relaunch of the
  headset app no longer aborts a product save under way. Mask *Pick* works
  from any mode: it switches to Select instead of pinning the readout, moving
  the slab or following an armed PV path. A mask opened by the desktop is
  saved by its file too, so the save survives a backend session change. A
  quick burst of snapshot steps no longer leaves datasets open on the backend,
  or the page on a closed one. A desktop mask whose cube failed to load is
  dropped instead of being laid over the next cube. The Mask window says
  "sent to the desktop" only once the desktop was told, and says why when it
  was not. A source found by eye is not added to another cube's list. Panel
  textures no longer leak (about 3 MB a window) on a WebGL context restore. A
  mask layer goes when a point table or velocity field is shown.

- **Desktop: pre-release fixes (part of #305).** The catalogue's *Open in VR
  Headset…* dialog follows the new backend session after the window reopens
  its catalogue (for example on *Load more* after the session expired): the
  unused code is revoked and a new one shown. Shared selections take a
  refreshed backend token at once instead of failing with 401 until the window
  is reopened. Only the backend's own "Not Found" turns the headset hub off
  for good; an HTML or empty 404 from a proxy or tunnel is probed again after
  a minute. The first-run bootstrap also installs `requirements-webrtc.txt`,
  and a user-data environment made without it is updated before the backend
  starts (never fatal), so headset pairing and stereo video work from
  environments made before 1.1.0.

- **Backend and release: pre-release fixes (part of #305).** Saving a refined
  mask from the headset refuses a malformed request with 422 and an oversized
  body (over 65 MiB, chunked or not) before buffering it, and a mask opened by
  dataset id falls back to its path after a session change. Classifying the
  sources of a large catalogue writes the VOTable about 25 times faster with
  about half the extra memory (1 M rows × 37 columns: 7.2 s → 0.29 s). A
  non-finite colour range for a point table is refused (422). Headset launch
  tickets are limited per user token, so one user's launches no longer cancel
  another's, and junk sent to the public ticket exchange cannot block a valid
  launch. A broken `VISIVO_VR_ASSETLINKS_FILE` is logged and skipped instead of
  stopping the headset app from opening full screen. The `setup_backend`
  scripts install the WebRTC packages (wheels only, not fatal), and aiortc
  (1.16.0) and PyAV (18.1.0) are pinned. The version now has one source,
  `backend/app/VERSION`: CMake and the backend read it (the backend used to
  report 1.0.0), and the release workflow fails when the tag, that file and
  CITATION.cff disagree. A manual run of the headset app workflow on a tag no
  longer replaces the published APK.

- **VR: the first velocity moment of the whole field no longer sorts every
  pixel (#302).** The colour range of a Moment 1 map (median ± 4 robust
  sigma) is now measured on up to 65 536 of the map's finite pixels, all of
  them when there are fewer, the first time the map is shown as when its crop
  changes, and for a moment of a selection too. Before, the first range
  sorted every finite value on the page's main thread: 1.4 s for a dense
  2048² map on an M-series Mac, several seconds on a Quest 3. It now takes
  15 ms (30 ms for a NaN-masked map with 30 % of the pixels finite). The
  sample takes one value in each equal share of the finite pixels, at an
  offset that moves from share to share. A fixed stride of 64 took the same
  32 columns of every row of a 2048-wide map, which moved the range of a
  velocity gradient along x by 0.65 % of its width; the error is now 0.1 %.
  Moments 0 and 2 keep their exact minimum and maximum.

- **VR: mask layers (#282).** A label mask on the cube's grid (a SoFiA-2 mask,
  a desktop mask) is drawn over the cube in the headset: *Outline* (the
  sources' surface as a faint skin), *Mask only*, *Residuals* (the cube
  without the masked emission), *Off*, and labels at the centroids. It comes
  from the desktop (Show on Headset in a mask's window now sends a `mask`
  command) or a path on the page (`POST /v1/cube/mask_layer_bin`: only the
  sources' voxels, refused when the grid differs). *Pick* a source by
  pointing, then the Kinematic Lasso's Replace / Add / Subtract edit it
  (never another source's voxels), *New* makes a source with the next ID,
  *Undo* takes edits back. *Save* writes the mask as FITS with the same grid,
  header and IDs (`POST /v1/cube/mask_layer_save`) and sends it to the
  desktop with its recipe; Headset Activity opens it as a cube. The layer
  shares the capacity's mask storage with the selection (texSubImage3D only,
  #229) and raises its skip-grid cells instead of turning skipping off. On
  HCG 44 with its SoFiA-2 mask: 17 sources and 42 171 voxels in about 0.1 s,
  encoded in 7.5 ms at 3×3×1. An xrfake check loads, picks, refines, undoes
  and saves.

- **VR: a source list to browse, visit, classify and send (#279).** With a
  catalogue over the cube, *Select ▸ Sources ▸ List* opens a *Sources* window
  (name, RA/Dec or l/b, velocity at the source's channel; sorted by any
  column, ten a page). A row (or *Visit*) brings the source 0.55 m in front of
  you at a comfortable size, orientation kept, with a white bracket, and moves
  the velocity range to hold it; *Prev*/*Next* step through the sorted list.
  Flags (real / doubtful / spurious by default, configurable on the page) and
  preset notes classify the current source, its marker taking the flag's
  colour; *+ Found* adds the Kinematic Lasso's object (or the probe's voxel)
  as a source found by eye. *Send* writes a VOTable in the Workspace Exports
  (`POST /v1/catalogue/classified_votable`: every original column and row,
  `vr_flag`, `vr_note`, `vr_origin`, pixel and velocity, the found sources
  appended) and posts a `classification` product; the desktop's Headset
  Activity opens it in the cube's Catalogue table (flag, note, velocity,
  origin, row) with *Save VOTable…*. Large catalogues: the 3 000 markers and
  40 labels nearest the current source. Work kept in the browser across a
  reload. On HCG 44 with its SoFiA-2 catalogue: 18 of 18 sources placed within
  0.002 px of SoFiA's x, y, the velocity at z equal to `v_app`. An xrfake
  check drives it with the controller; `catalogue_pixels` now also answers
  `source_frame` and each source's `row`.

- **VR: controls for simulation data (#259).** A point table's Display tab
  gets *Data ▸*: *◂ Previous* / *Next ▸* step through the numbered snapshots
  beside the file (new `/v1/points/series`; no time-series model, each
  snapshot is a file opened as any table, keeping the columns, colour, crop,
  selection and view), *X/Y/Z* choose the position columns, and *Splat size*
  sizes each splat by a smoothing-length column (σ = h/√2, the ray-traced
  renderer's kernel, light kept per splat; `sample_bin` gains `size_field`,
  16-bit log codes). A colour bar beside the box carries the column's unit
  (`/v1/points/info` gains `units` from the catalogue's file). The Select tab
  has a *Box select* for particles (drawn and grabbed as the crop): *Show
  inside*, *Hide inside*, *Show all*, tested in the point shader and sent to
  the refined frames as a new `box` filter (`filters`, `set_filters`). Pure
  logic in `sim-controls.js` and `colour-bar.js`, unit-tested; a headless
  check in `validation/vr_sim_controls.mjs`.

- **VR: a re-cut moment keeps its colour range on sparse maps, and the splat
  row governor no longer stays frozen while still (#300).** When the crop of
  a whole-field moment changes, Moments 0 and 2 now take their exact finite
  range again (one pass, no sort), and Moment 1's robust range is measured
  on up to 65 536 of the crop's finite pixels, all of them when there are
  fewer. Before, a strided sample of a NaN-masked 2048² map with a 13×10
  source gave [10, 16] for all three orders instead of [5, 17] (Moments 0
  and 2) and [-6.8, 28.8] (Moment 1), and a sample with no finite value gave
  [0, 1]. A re-cut of a 2048² map takes 2.5–10 ms for Moments 0 and 2 and
  11–36 ms for Moment 1 on an M-series Mac. While a still view is refined,
  the splat row governor still cuts at once, but its ceiling no longer rises
  and the rows do not grow while a refined frame is on its way or fading in.
  Under a frame shown in full that does not cover the view (a particle close
  to the eye), the rows rise at most one step per frame, after it has been
  shown for 5 s. Each step drops the frame on show, because the frame is
  drawn for the same rows. Before, the rows stayed at their last cut until
  the user moved. Simply lifting that hold would have dropped the refined
  frame every 20 s for good, 26 times in 120 s in the modelled case, against
  5 times in the first 20 s now. A frame whose depth image is empty (no particle in its
  view) is tested for coverage at the centre plane, where it is warped, so
  the splats under it are skipped as under any other covering frame. The
  coverage test is prepared once per shown frame and eye (about 470 → 144 ns
  per eye and frame, no garbage), and the moment window's per-frame crop
  check compares six numbers instead of building a JSON key.

- **VR: the threshold in multiples of the noise, the cube's spectral
  information, stretches and a histogram (#258).** The headset now knows the
  full cube's noise σ, measured exactly as the desktop's *Estimate Noise*
  measures it over its default region (the median over channels of 1.4826 ×
  MAD about each channel's median; one helper, `noise_threshold.plane_mad`,
  now serves both `/v1/cube/noise` and `/v1/cube/reduced_info`, which gains
  `noise_sigma`, `noise_sigma_method`, `rest_frequency_hz`, `rest_line` and
  `beam`). The menu's threshold line reads *= 3.2 σ*, with *3σ* and *5σ* next
  to the slider; an info line under the Display rows gives the rest frequency,
  the channel width in km/s and the restoring beam. A new *Levels* page
  (*Levels ▸*) holds a histogram of the drawn cube's values on the threshold
  slider's scale (σ lines, drag to set the threshold), σ presets, percentile
  presets for data with no noise to measure, and the desktop's stretches
  (Linear, Log, Sqrt, Square, Power with γ), applied in the headset's shader
  and in the refined frames' transfer function alike (`levels.js`, pure and
  unit-tested). The look sent to the desktop carries the stretch's name. The
  integrated flux of a selection is #280's.

- **VR: the headset's view on the desktop (#281).** **Headset Activity →
  Watch the Headset** opens a window with what the person in the headset
  sees, live: the left eye, cropped to the middle of the view, about
  15 frames a second at 512 px, with the cube, the rays, the menu, the wrist
  cards and the result windows. The composition layers are not in the
  projection layer, so the page draws them into the copy. **Snapshot** saves
  the view as a PNG in the Workspace Exports. Watching is off by default.
  The headset shows a **Desktop watching** badge while it is watched, and
  the watch ends 10 s after the desktop stops reading. The page captures
  with a scaled blit and an async `readPixels` into a PBO behind a fence,
  copies the bytes out right after the frame, and encodes the JPEG in a
  worker, with one capture in flight. On a Quest 3 at 72 Hz the frame CPU
  stayed at 1.3 ms, with no missed frames added and 14.4 fps delivered.
  Backend: `POST /v1/vr/headset/spectator`, `GET|POST
  /v1/vr/headset/spectator/frame`, `POST /v1/vr/headset/spectator/snapshot`,
  and a `watch` command in the hub's queue
  (docs/technical/backend-api/headset-hub.md). Desktop: `src/app/VrSpectator.h`
  (widget-free), `VrSpectatorFeed`, `src/gui/VrSpectatorWindow`.
- **3-D sky catalogues: the selected source follows a model change, and the
  cz < 1000 km/s flag reads the cz the file shows (#298).** Changing the
  cosmology model, the distance mode or the frame now keeps the source
  selected and rewrites its panel ("Distance …, from z (comoving, WMAP9)");
  before, the selection was dropped while the panel kept the old text. After
  a filter or Load more the source stays selected when it is still loaded
  (found by its row in the table), and is deselected visibly otherwise. The
  uncertain count compares the catalogue's cz column (km/s) when it has one,
  otherwise c·z rounded to 10⁻⁶ km/s: rows with cz = 1000.0 in the file were
  counted as below 1000 because z = cz/c rounds a hair low. The desktop and
  the backend apply the same rule.
- **VR: a spatial crop you can see and grab (#277).** While the *Spatial
  crop* tool is on, the crop box is drawn (edges, a faint fill) with a dot on
  each of its six faces; the dot under the ray, or near the controller,
  lights up before the trigger. Trigger on a dot and drag: that face follows
  the ray along its axis. On the inside: the whole crop moves, its size kept.
  Elsewhere: a drag draws a new crop from two corners across the axes facing
  the ray, its depth kept (`crop-gizmo.js`, pure and unit-tested; a 2-D
  texture for the fill and the dots, uploaded once, lines rebuilt only when
  the box or what is pointed at changes). The same on a cube, a point table
  and a velocity field (the tool is no longer cubes only), with the mouse in
  the desktop view (Shift for a new crop). A toast and the wrist legend
  (*drag: dot, inside, or new*) say how. Verified end to end: the crop limits
  what is drawn (cube, refined frames through `set_crop`, points, lines,
  catalogue) and where every pick lands, and a cube's crop reaches the
  desktop as clip activity (#268). Fixed: the moment of the whole field now
  shows and counts only the cropped pixels (*Moment N of the cropped field*;
  it was the whole field whatever the crop). A lasso still grows over the
  whole cube, as on the desktop. An xrfake check lights a dot, resizes, moves
  and draws a crop with the controller. After review: a ray nearly along a
  face's axis leaves the face in place; a face taken with the controller's
  tip follows the tip; a flat axis of a planar table gets no dots and no
  NaN; a drag is an undo step only when it changes the crop, and a tool or
  mode change mid-drag ends it properly, and B mid-drag undoes that drag; the
  moment map is cut with the crop of its request and cut again when the crop
  changes and stays still for 0.25 s (only while shown, its colour range from
  a sample, in the headset and the desktop view alike).

- **VR: X toggles the menu above the controller, and no text is clipped or
  overlapping (#276).** X (the secondary controller's lower button) now
  opens the menu and, pressed again, closes it; the × at the right of its
  title bar closes it too. It opens just above and beyond that controller,
  0.95 m from the eyes along the line through the controller (at most 50°
  from the gaze, its centre within 8 cm above and 30 cm below the eyes),
  facing the head, world-locked and still moved by its title bar
  (`hand-menu.js` `menuToggle`, `menuAbove`). With tracked hands the palm
  turned up toggles the same way, steadied (`Steady`: up for 0.15 s to count,
  tracking dropouts under 0.25 s ignored) so a palm held up neither flickers
  nor closes the menu. *Keep open* is removed (the menu stays open until
  closed); the footer is *Undo* and *Reset view*. The guide, the wrist legend
  (*X: menu: open, close*) and the docs say so. Every canvas's text goes
  through `text-fit.js` (`fitLine`, `wrapFit`, `drawFit`): wrapped, shrunk to
  85 % at most, cut with an ellipsis last. Buttons whose full name does not
  fit carry a short label and the full name as a tooltip written under their
  row while pointed at (*M0*/*M1*/*M2* for *Intensity (M0)*, *Velocity (M1)*,
  *Dispersion (M2)*; *Splats* for *Smooth (splats)*); a notice's hint line
  has its own row above the buttons (it was drawn over *Back*/*Next*); the
  readout shrinks rather than squeezing its lines. A new headless check,
  `validation/vr_text_fit.mjs` (about 0.6 s, part of the CI smoke through
  `vr_lifecycle.mjs --regressions`), draws every canvas for every page, tab,
  data kind and state with the browser's fonts (menu tabs with each widget
  pointed at, palette and tooltips, wrist cards, toasts, notices and room
  cards, the guide, window bars, products, the selection panel, the
  readout) and fails on a text wider than its box, a text over a widget, two
  texts or widgets overlapping, a cut button label or a text past the edge.
  After review: a secondary hand lost for a frame no longer toggles the menu
  (the gap counts as let go through the palm's steadying); a recentre places
  the open menu again above the hand; a hand behind or beside the user opens
  the menu along the gaze; `--font` checks the font is really installed.

- **VR: particle splats hold the frame rate on the Quest 3 (#295, part of
  #261).** On the Quest 3 splats and ray-traced styles ran at 12–26 fps at
  every budget: they are fill-rate bound, and the row governor never acted,
  because it needed a GPU timer the Quest Browser does not have.
  - **Governor without a GPU timer.** The governor now falls back to the frame
    intervals (`FrameRowGovernor` in `points.js`). More than 15 % missed
    frames, or a median interval above 1.12 periods, cuts the rows by the
    period over the interval. Sustained sparse misses or slow frames cut them
    by 8 %. Clean frames add 12 % a quarter second, up to just under the count
    that missed. Pauses over 250 ms are not frames, and a cut soon after a
    probe upward doubles the wait for the next one (halved again for every
    20 s without such a cut). It runs only in a VR session whose display
    rate has settled, so a desktop browser without a GPU timer keeps the
    count. Time not spent drawing splats (under a refined frame, a pause)
    earns no clean time, and neither do the samples-per-voxel and eye-buffer
    governors.
  - **Half-octave steps.** The rows drawn move in half-octave steps, kept
    until the count is 0.4 octave away, and they do not grow while a still
    view waits for its refined frame. Refined frames are drawn for those
    rows, so the governor rarely makes a refined frame stale and its
    brightness matches the preview.
  - **Headset defaults.** Splats go into half floats (about half the fill
    cost of float32; the f16 splat rule keeps its 1/512 floor) and start at
    200 k rows of the sample. `?splattarget=f32|f16|8bit` overrides the
    target.
  - **Still views.** Splat refined frames are asked for with a 6 % margin.
    The splats under a fully shown refined frame are not drawn while that
    frame, warped to the current pose, covers each eye's whole view.
  - **Eye buffer.** It comes back up after 9 s of clean frames. A step taken
    back soon doubles the wait, and showing something else resets it.
  - **Logs.** The display rate and the quality policy are logged once the
    session's rate has settled (`xr-rate`; it said 90 Hz for 72).
  - **Measured on the Quest 3** (3.93 M rows, quest budget of a 1 M sample,
    f16, eye buffer 1.0×):
    - Moving (refinement off): splats 71.6 fps with 0.14 % missed, ray-traced
      71.7 fps with 0.09 % missed, both at 185 k rows. Before: 18.5 and
      17.8 fps at 1 M rows.
    - Still, with the refined frame shown: 72.0 fps, 0 % missed.
    - Points: 72.0 fps, 0 % missed.
    - An eye buffer set to 0.85× came back to 1.0× after 19 s.

- **VR: the splats' look (#263, part of #261).** The page adds its splats
  into a float target (float32 where it can be blended, else half floats)
  and tone-maps it onto the view: luminance Y → 1 − exp(−Y), hue kept, never
  above 1. Dense halos no longer burn out to white (size 4 on the 3.9 M-row
  snapshot: 17.9 % of the view saturated before, 0.04 % now), and faint
  splats are no longer rounded away at each 8-bit addition. Also:
  - Splat opacity is divided by the size step squared, so *Size −/+* changes
    the size and not the brightness (view mean 19.4 at size 1 and 19.7 at
    size 4; before, 21.4 and 60.1).
  - Splats are instanced quads instead of point sprites, so near splats grow
    up to 256 px instead of stopping at 64.
  - A table opens coloured by a density-like column (`LogD`, `*dens*`,
    `*rho*`) where it has one, instead of `vx`; a catalogue by its first
    column that is not a position, velocity, sky coordinate or identifier.
  - A sky catalogue's box is labelled *x (Mpc)* instead of `@x`.

  The backend's refined frames follow the page: `set_point_style` takes the
  page's `splat_rule` (`v1`, sent by none, the look before; `v2-8bit`, no
  float target, the desktop's opacity, since over size² a size-12 splat
  would add less than half an 8-bit step and vanish; `v2-f16`, opacity over
  size² at least 1/512, tone-mapped; `v2-f32`, over size², tone-mapped), the
  splat cap is 256 px (64 px for v1, as an older page drew), for both the page-rule splats and the ray-traced
  ones. Each stereo frame says the rule it was drawn by and the page shows
  only frames of its own: with a backend from before #263 its splat frames
  are not shown (the panel says why) instead of popping in at another
  brightness; an older cached page sends no rule and gets the old look. Refined frame against preview, light over the background: 1.039 at
  size 1 and 1.031 at size 4. In half floats the size-4 figure was 1.175,
  hence float32 where it can be blended; with the old 8-bit preview it was
  1.089 at size 1. GPU time on the Mac for 1 M rows (headless Chrome, ANGLE
  Metal, whole frame, noisy: an unchanged points frame read 3.2 then 3.9 ms):
  splats size 1, 4.0 → 4.5 ms; size 4, 5.3 → 5.2 ms; inside the box,
  3.8 → 4.0 ms. A headset without float render targets keeps the old
  additive look and says *8-bit* in the HUD.
  
  The desktop too: in the VBT viewer and the point session's VTK view,
  Gaussian splats without a colour column now follow the intensity.
  vtkPointGaussianMapper applies its opacity function only to mapped scalars,
  so with scalar visibility off every intensity drew the same picture (mean
  51.8 at 1, 35 and 100; now 35.5, 44.5 and 50.2, as with a colour column).
  They keep their scalars now, mapped through a one-colour table whose NaN
  colour is that colour too, and are set to 0 when going solid (a column
  with NaN left them behind, drawn dark red at an undefined opacity;
  `src/gui/SolidSplats.h`). Solid splats are therefore dimmer than before at
  the default intensity, as coloured ones are, and no longer match the 3-D
  catalogue viewer's (vtkWindowCatalogue3D, deliberately left alone).

- **VR: ray-traced still views of particles (#264, part of #261).** A point
  table has a third style on the menu's Display tab, *Ray-traced*: the page
  draws the same splats while the view moves, and when it holds still the
  refined frame comes from the backend's ray-traced particle renderer (the
  desktop's *Ray-traced* shape, `app/particle_raytrace.py`) over every row
  the session holds. Each splat becomes a smooth Gaussian kernel carrying the
  light the page's splat carries in expectation (`app/point_splat.py`
  `raytrace_eye`), so the swap keeps brightness and colours: on a 3.9 M-row
  snapshot the refined frame adds the same light over the background as the
  *splats* frame, within 0.1 % (both 9 % above the preview, whose 8-bit
  additions round faint light away). The frame also carries the depth its
  light comes from (the light-weighted mean distance per block, `"source":
  "medium"`), so it is reprojected like a cube's instead of as a plane: 2.7 to
  3.7 dB closer to the true view after a 1-4° orbit, and kept on show beyond
  1 cm of head motion. A VBT point table opens *ray-traced*, a catalogue as
  points, until a style is chosen (`/v1/points/info` now says `format`). The
  point session takes `stereo_renderer` (`"splat"` | `"raytrace"`) in
  `set_point_style` and names the renderer in each stereo frame's header.
  Measured on an M-series Mac, 1600 × 1000 eyes: 3.9 M rows about 63 ms per
  eye (splats 44 ms), camera stop to refined frame shown 385 ms (splats
  335 ms); 11.5 M rows 535 ms. The ray tracer itself got faster for the
  desktop too: tiles binned in parallel and the Gaussian evaluated per row
  and column of a footprint give the same image (within 3e-6 of the peak) 1.5 times faster
  (448 → 274 ms for a 3.9 M-particle 1280 × 720 still), and the page's
  frame conversion (`page_frame`) went from 34 to 11 ms per eye.

- **3-D sky catalogues: sources without a distance are no longer put on a
  300 Mpc shell (#265).** In a catalogue that has a redshift or a distance
  column, a row with no usable distance and a redshift that is ≤ 0, zero or
  missing has no position: it is left out of the scene (and of the
  server-side, ray-traced and headset views) and counted, in every distance
  mode. A catalogue with no redshift and no distance column at all (positions
  only) keeps a view: its sources are shown on the celestial sphere (radius
  300 Mpc, not a distance), which the status line, the pick and the headset's
  status line say. The 3-D catalogue window shows "N placed · M unplaced (no
  distance) · K with cz < 1000 km/s (distance uncertain: peculiar
  velocities)", an **Unplaced Sources…** table (Name, RA, Dec, cz, Reason),
  and the selected source's readout names where its distance came from
  ("Distance 12.3 Mpc, from z (comoving, Planck18)", "… from column DIST")
  with "cz < 1000 km/s: uncertain" when that applies. A measured distance
  column now wins under every cosmology; before, any model other than
  Planck18 replaced it with the distance of the redshift, on the desktop and
  on the backend alike.
- **VR: a sky catalogue is placed with the desktop window's frame, distance
  mode and cosmology (#260).** The link, the pairing code, the app launch and
  the hub's `show` carry the window's applied settings; `/v1/points/info` and
  `/v1/points/sample_bin` take them as `sky` and apply them as the ray-traced
  view does, and answer the counts (`sky_settings`, `X-Visivo-Sky`,
  `X-Visivo-Unplaced`). Samples skip the rows with no position, so the
  budget, `X-Visivo-Step` and the splat size count the placed rows
  (`X-Visivo-Placed-Rows`). A custom cosmology is refused as for the
  ray-traced view (the window goes back to Planck18 and says so), also when
  it is chosen while the headset window is open; a pairing code still unused
  is renewed when the placement changes. The page's status line
  shows the placement and the unplaced count. Redshift-space mode now uses
  the chosen model's H₀ (WMAP9: 69.32) instead of a fixed 67.66, on the
  desktop and on the backend.
- **VR: standard HI measurements of a selection (#280).**
  `/v1/cube/mask_stats_bin` answers, under `hi`, what an HI catalogue quotes
  for a lasso or box selection: the integrated flux in Jy km/s with its
  uncertainty from the noise (corrected for the channel correlation measured
  around the selection, lags 1-3: ×1.5-1.8 on HCG 44; the independent value
  and ρ1 are returned too), the peak, peak S/N and integrated S/N, W20 and W50
  from the integrated spectrum (flagged as lower limits when the line reaches
  the selection's edge), the systemic velocity (W20 midpoint) with the
  velocity convention and a readable frame named (SPECSYS, else the AIPS CTYPE
  suffix; topocentric cubes are flagged), the flux-weighted centroid (pixels,
  ICRS RA/Dec, velocity) and the size (semi-axes of the moment-0 footprint,
  not deconvolved, and its PA east of north from the WCS). The
  definitions are SoFiA-2's (`app/compute/hi_measures.py`). New query
  parameter `sigma`: the session's noise; without it the noise is measured
  around the selection with SoFiA-2's local rule, from a frame read thinned
  to at most 4 M voxels. The velocity-convention label is now one for
  `reduced_info`, the kinematic fit and the statistics (a bare `VELOCITY`
  CTYPE says *convention not stated*). The VR page shows the
  numbers in the selection window, the flux ± error, Vsys and W50 on the
  secondary wrist card, and records them in the selection's Provenance; the
  page and the shared-selection publish pass the grow's σ, and the replay
  records it. The desktop's note for a shared selection adds the uncertainty
  with its correlation label, peak S/N, Vsys with its convention and frame,
  W20 and W50. Validated against SoFiA-2 2.7.0 on HCG 44
  (18 sources) and WALLABY (12): the same mask gives the catalogue's values
  (local noise within 7 %, see `backend/tests/test_hi_measurements.py`).
  **Definition change:** the kinematic comparator's w20/w50 now use the same
  interpolated definition, so they change by up to two channels (wider) from
  before. The pixel-to-sky conversion moved to
  `fits_dataset.pixel_to_icrs`, shared by `/v1/datasets/pixel_to_sky` and the
  centroid.
- **The release packages carry the VisIVO VR headset app (#255).** The
  project's release key now signs the app: its certificate
  (`A1:54:C4:5B:…:43:04:D8:D4`) is in `backend/app/vr_app.json`, so every
  backend, local or on a cluster, lists `it.inaf.oact.visivo.vr` at
  `/.well-known/assetlinks.json` and the desktop's precheck passes for the
  release app. `release.yml` calls `quest-app.yml` once per run and bundles
  `visivo-vr.apk` + `visivo-vr.json` where the desktop looks: macOS
  `Contents/Resources/quest-app/` (before the bundle is signed), Linux
  `app/usr/bin/quest-app/`, Windows `bin\quest-app\`; the packaged smoke test
  checks they are there. On a tag the APK is also attached to the release
  once (`quest-app.yml` lost its own tag trigger). Without the signing
  secrets (a fork) the packages are built without the app, with a notice; a
  failed app build gives a warning and never holds the release. The app
  build fails when its certificate is not in `vr_app.json`. The app's icon is
  now the VisIVO logo (plain and maskable launcher icons on white, made by
  `tools/quest-app/make-icons.py`); `versionCode` 2 (1.0.1), so the desktop
  offers **Update** on headsets with the first build.

- **Desktop: Open on Headset installs and starts the VisIVO VR app (#255).**
  In **Open in VR Headset… → Advanced (USB cable)** the desktop says whether
  the headset app is installed and current (`pm list packages
  --show-versioncode` against the `version_code` of the `visivo-vr.json`
  beside the APK) and offers **Install** / **Update**. **Open on Headset**
  installs it when needed (asking before it uninstalls a build signed by
  another key), checks that the backend lists the app at its origin's
  `/.well-known/assetlinks.json`, forwards the port, checks that the headset
  is awake (`dumpsys power`), asks for a one-time ticket and sends ONE
  `am start`; then it follows `GET /v1/vr/launch/{launch}`: *Starting on the
  headset…*, *In VR*, or after 8 s *Put the headset on, then press Open
  again* and after 10 s more *VisIVO VR started but could not connect to
  this computer*. A page already connected in the session gets the hub's
  `show` instead of a launch, checked before anything and again right before
  the launch. The ticket is never logged (redacted from every adb line and
  message) and the token is never in the intent. The APK is found in
  `$VISIVO_QUEST_APK`, the desktop's resources (`quest-app/`), or the source
  tree's `tools/quest-app/out/` for development; without one the Quest
  Browser page stays (also as **Open in Browser**). Widget-free:
  `src/app/VrHeadsetApp.h` (commands, parsing, the launch tracker, the
  one-launch rule) and `src/app/VrAppLauncher` (the chain), tested against a
  fake adb and a fake backend (`tests/test_vr_headset_app.cpp`). Measured on
  a Quest 3 over USB with a development build: install 3 s, Open → *In VR*
  1.3–1.6 s (`xr-start: immersive-vr, 90 Hz`), Open again → `show` in 2 ms
  with no adb command, an asleep headset refused before any launch.

- **VR: a graphical tool palette (#257, part of #253).** A on the primary
  hand opens a small panel of its own, about 0.8 m in front of that hand,
  with one large icon per tool (our own vector drawings) grouped by task:
  Look (Explore), Select (Kinematic Lasso, Spectrum probe, Box region), Range
  (Velocity range, Spatial crop), Measure (Moment, PV slice). Pointing at an
  icon shows the tool's name and a one-line description; the trigger picks it
  and closes the palette; A again or × closes it unchanged. The tool in use is
  lit, tools that do not apply to the data shown are greyed, and the palette,
  drawn over the menu, takes the ray first. The secondary stick ←/→ steps
  through the same list in the same order (the colour map is on the menu's
  Display tab). The menu's tool buttons carry the same icons. A
  no longer steps through the modes (feedback from the Quest: the lasso was
  looked for on A).

- **VR: the hand menu in front of you, organised the way an astronomer works
  (#257, part of #253).** The menu no longer stands by the left wrist: opened
  by the secondary hand (X held, or the palm up) it stands about 0.95 m in
  front, 12 cm below the eyes, turned to them, at the same angular text size
  as before, and stays there until it closes (world-locked; its title bar
  moves it; *Keep open* stays). Its tabs follow the work and are the same on
  every dataset: **Display** (colour map swatches, threshold first with its
  value in BUNIT, colour max, opacity, Emission / MIP, the catalogue overlay;
  for a point table colour by column with log and range, Points / Smooth
  (splats), size, intensity, Particles shown, Sample again, box and ticks; for
  a velocity field streamlines, arrows and length, seed density and Reseed
  streamlines, colour by speed and range, box size), **Range** (Velocity
  range with km/s, convention and channels, Full band, Spatial crop per axis,
  now also for point tables and velocity fields), **Select** (Spectrum probe,
  Box region, Kinematic Lasso, Lasso: New / Add / Subtract, Clear, and
  Isolate / Remove / Show result cube only while something is selected),
  **Measure** (Intensity / Velocity / Dispersion (M0/M1/M2), PV slice and PV
  width in pixels and arcsec, Pin spectrum) and **More** (handedness, button
  labels, haptics, wrist readout, guide). A footer holds Undo, Reset view and
  Keep open. Choosing a tab sets the mode (the Mode page and the Help tab are
  gone); a control that does not apply to the data shown is greyed with a
  one-line reason. A moment with no selection is now that of the whole field
  over the velocity range, with the desktop dialog's automatic mask. The
  technical settings (frame-rate governor, refinement, depth reprojection,
  refined frame size, measurement recording and runs, threshold source) are
  reachable only with `?debug`; the threshold always starts from the full
  cube's, as on the desktop. Names follow the desktop's (Velocity range, Full
  band, Spatial crop, Show result cube, …). A unit test proves each task of
  the issue's Done list is at most two presses from opening the menu.

- **VR: the refined frame of a point table drawn as splats is no longer almost
  black (#262, part of #261).** Holding still with *splats* replaced the
  page's picture by a frame close to the background (mean 14.3 against 13,
  where the preview is 21.4, on a 3.9 M-row snapshot). The cause was the
  backend's VTK Gaussian mapper under the stereo camera: from VTK 9.4 it
  projects each splat with the view-to-clip matrix over the view-space depth,
  and the stereo camera's view is in table units with the metre scale in the
  projection, so every splat was smaller by that scale (1/50 for a box 50
  units wide) and almost nothing was drawn. The point session now draws
  stereo splats on the CPU by the page's own rule (`app/point_splat.py`): the
  sprite size, near/far-only clipping and the sub-pixel floor of the page's
  shaders, the splat radius and opacity the page uses for its sample, each
  row weighted by sampled rows / rows held, drawn at the page's eye size and
  reduced to the refined frame's. The page sends `sample_rows` and
  `viewport_size` with each pose. Measured on the same snapshot: refined
  frame 21.8 (page with it blended in 22.1) against the preview's 21.4, lit
  fraction 0.182 against 0.176; about 50 ms per 1600 × 1000 eye (0.3 s for
  a session's first frame). The desktop's own point view is not affected
  (its camera has no such scale; splats there are as bright as before).
- **Desktop: the cube window follows the headset's look by default (#268,
  part of #253).** A colour map, threshold or clip box (a slab included)
  changed in VR now shows in the cube window's 3-D view while a headset
  shows that cube, without opening Headset Activity first: the following no
  longer depends on that panel being built. Each change taken from the
  headset is said briefly in the status bar (*Colour map and threshold from
  the headset*). **Follow the headset's look** is still in Headset Activity
  and can be unticked; the choice is remembered in the app's settings. Only
  what the headset shows now is applied, once: a look from before the page
  switched to another cube is not, and the desktop sends no look back, so
  nothing loops (src/app/VrHeadsetFollow.h, docs/user/reference/vr.md).

- **VR: result window title bars above their content, named after the
  window, long lines wrapped (#267, part of #253).** On the Quest 3 the
  Spectrum probe window's title bar ("Selection", the move hint and ×) was
  drawn across the middle of the window, over the position and velocity
  lines. The cause was the composition layers: the Quest Browser draws a
  WebXR quad layer from minus to plus its `width` and `height` about its
  centre, and the page gave it the panel's full size, so every quad layer
  (windows, menu, wrist cards, readout) was drawn twice as wide and twice as
  tall as the panel the ray hits; the bar, placed just above the true
  content edge, landed a fifth of the way down the doubled content. On the
  Quest Browser the layers now take half the size (`xr-layers.js`
  `quadExtentFactor`, `quadLayerSize`), so what is drawn and what the ray
  hits agree again; other browsers keep the full size, as the specification
  words it and Chromium's OpenXR path reads it, and `?layerhalf=1|0` forces
  either. The bar names what the window shows (*Spectrum probe*,
  *Kinematic Lasso*, *Box region*, *Moment 0/1/2*, *PV diagram*), drops its
  move hint when a long title needs the room and cuts a title wider than the
  bar with …; the selection window wraps long lines (the velocity line with
  its convention, errors, the flux note) instead of running past the right
  edge, and the moment and PV windows wrap their lines into three rows above
  the image. Pure layout tests in `backend/tests/vr/windows.test.mjs`.

- **VR: the headset app, started straight into VR (#255, backend, page and
  build; the desktop side follows).** The VR page can be installed on the
  Quest as **VisIVO VR**, an immersive Horizon OS app built from
  `tools/quest-app/` (Meta's Bubblewrap pinned at 1.24.1, four patches, a
  development key made on the computer at the first build, the release key a
  CI secret; `.github/workflows/quest-app.yml` builds it on tags when the
  secret exists and skips otherwise). The desktop starts it with one launch
  carrying a one-time ticket (`POST /v1/vr/launch`), never the token: the page
  trades it once (`POST /v1/vr/launch/exchange`, 60 s, single use, only hashes
  kept), enters VR at load before the cube with *Opening …* shown in VR, or an
  empty room that says what to press on the computer, and names the launch in
  its hub hello so the desktop can follow it (`GET /v1/vr/launch/{launch}`).
  Leaving VR quits the app, so the way out says **Quit VisIVO VR**; a page in
  the app's VR session never stands down for another page, and a second
  launch hands its cube to it (measured on a Quest 3: the user stays in VR).
  `/.well-known/assetlinks.json` lists the release and development apps. The
  port is the backend's own, passed in the launch: verified on the device.
  Measured on a Quest 3 over USB: ticket exchanged 1.4 s after the launch,
  first immersive frame at 3.5 s with the cube already in it.

- **VR: the numbers and the button help on the wrists, shown only when looked
  at (#256, part of #253).** The headset no longer keeps cards in view: the
  frame-rate and technical numbers are shown only with `?debug` (and during
  the headset benchmark), the label cards above the controllers are gone, and
  the Selection window opens only with a result instead of as soon as Select
  mode is on. Turning a wrist towards the eyes, as to read a watch, fades in
  a small 8 cm card on it: on the secondary wrist the cube, the mode and tool
  and the selection's numbers (lasso voxels, flux and velocity range; box
  statistics; the spectrum's value and peak), on the primary wrist the button
  legend of the tool in use. The cards fade out when the wrist turns away;
  the gesture has hysteresis and a short hold, so they do not flicker. It is
  the opposite of the hand menu's palm-up gesture (a hand with its palm up
  never shows a card, and the secondary card gives way to the open menu).
  Short messages (a cube shown from the computer, a selection done, the mode
  changed, a tool's error) are a small toast low in the view that fades
  after about 2 s; notices that ask for a choice stay on the message card.
  The sides follow the left-handed setting. Settings: *Button legend on the
  wrist* and *Cube card on the wrist*.

- **Headset Activity: a long cube name no longer widens the Inspector (#251,
  part of #234).** The line saying what the headset shows breaks inside the
  file name like the activity rows do, so a name of 80 characters wraps
  instead of pushing the whole Parameters page, and its Open buttons, past
  the Inspector's right edge. Names with no separators at all also break, at
  least every 16 characters. The status bar's headset label is elided in the
  middle (the whole line stays in its tooltip) and no longer pushes the other
  status bar labels away.

- **Headset Activity and the headset dialog: defects found in the real app
  (#249, part of #234).** The activity rows wrap to the panel's width: the
  look, clip and cube rows showed no text and the Open buttons sat behind a
  horizontal scroll bar, cut in half (the theme's list-item padding squeezed
  the item widgets; the rows are now a scroll area of their own,
  `HeadsetActivityList`). A PV opened from the headset in the cube's PV view
  is recorded once: the view's row carries the headset's record instead of a
  second row without it. The Open in VR Headset dialog stays within the
  screen's available geometry when it grows (it moves up; on a short screen
  its sections scroll and Close stays reachable), says why pairing is off
  once instead of twice, and switches to the connected-headset view when a
  page connects after it was opened, without leaving a blank gap. A moment
  the headset measured on a selection names that selection under *Mask*.

- **VR: a cube switch in VR no longer stops the frames (#246, part of #234).**
  The new cube's empty-space grid, the top of its colour range and the apron
  of the capacity's corner are computed in a module Web Worker
  (`cube-prep-worker.js`), the voxels transferred there and back, never
  copied; the write into the capacity's spare bank goes in slabs of at most
  4 MB, about 4 ms at a time, between frames. A newer cube, or a newer load,
  wins over a stale result. Without module workers (and with `?noworker`)
  the same is computed on the page. On an M5 Max (headless Chrome, 256³), the
  longest frame gap during a switch fell from 87 ms to 18.5 ms with Metal
  (idle: 16.8 ms), 120 ms to 18.7 ms at 16-bit, and from 82 ms to 32 ms with
  SwiftShader (idle up to 33 ms); `validation/vr_switch_block.mjs` measures it.

- **VR: the secondary stick no longer changes the tool by accident (part of
  #185).** On the Quest the tool changed to the spectrum probe while the cube
  was being moved: the thumb slid on the stick past the flick threshold. A
  tool step now needs a mostly sideways push (twice as far sideways as up or
  down) held for 180 ms, never while that hand holds the grip or a tool is
  busy; a push spoilt that way, or reversed, starts again only from rest, and
  rest is judged on the raw axes. Colour-map steps in Explore stay immediate
  but also need a sideways push.

- **VR: one headset page, driven by the desktop and reporting back to it
  (#237, part of #234).** The VR page says hello to the session's headset hub
  (#236) with its transport (`adb` on localhost, `pair` in the public loader,
  `lan` otherwise), keeps it told whether it is in VR and which cube it shows
  or holds for the end of the session, and takes the desktop's `show`
  commands with one long poll at a time (acknowledged by `after`; a backend
  restart resets the cursor; a 404 says hello again; no `keepalive`). A `show`
  loads that cube into the page, in VR when in VR (the capacity of #235), with
  a card naming it; its voxel box becomes the clipping box. The page reports
  back: the look and the clipping box (0.5 s after the last change, the
  latest per cube), each product with its recipe record (a moment saved by
  `moment_fits`, a PV slice by `pv_fits` after its path settles 1.5 s, a
  spectrum by `spectrum_table` as CSV, an isolated or removed cube as
  `mask_apply_bin` wrote it, a catalogue, point table or velocity field by its
  file) and each cube switch; from timers, never in a frame, failures only in
  the diagnostics. The one-page claim goes by content: a page with nothing on
  show never makes the page with a cube stand down, it stands down itself and
  names the cube; a page keeps its rank while in use, so the pages settle on
  exactly one whatever order their messages arrive in; *Use this window*
  still wins; the page that stands down leaves the hub. Fewer *Enter VR*
  presses: launched from the installed loader's icon (`launch=app`, or
  display-mode standalone) the page tries to enter VR once its first cube is
  on show and falls back to the button when the browser refuses;
  `navigator.xr.offerSession` is used where it exists; the page stays in VR
  across the cubes the desktop sends. Browser checks (`vr_headset_hub.mjs`,
  fake WebXR, Metal): a `show` in a running session switched the cube in
  108 ms with no new tab and no 3-D allocation; one hub event per action
  (cube, look, clip, spectrum, moment, PV, Isolate), each product's file
  present and readable by the desktop's parser rules.

- **VR: cubes change inside a VR session (#235, part of #234).** The page
  now keeps fixed-capacity 3-D textures, allocated and zeroed on the 2-D page
  before any session: two banks (the cube on show and the next one) of *Max
  side* voxels per axis in the page's texture, with their empty-space grids,
  and one selection mask (48 MiB at the default 256 and 8-bit, 80 MiB at
  16-bit; reduced to fit this device's share, widened outside VR to a larger
  cube when twice it still fits). Each cube is written into the bank not on
  show with `texSubImage3D` at its corner, with a one-voxel apron, and the
  shader scales the texture coordinate by the cube's size over the storage's
  and clamps it half a voxel inside the cube; the skip grid and the mask are
  read only over the cube's own cells and voxels. *Show that cube* after
  *Isolate* or *Remove*, a load at another binning and a cube of another
  dataset are therefore shown at once in VR, with no 3-D allocation; only a
  cube larger than the capacity (or of the other texture) still waits for
  the end of the session, with *The new cube is shown when you leave VR*
  and the reason. The capacity is counted in the memory budget and in the
  diagnostics' memory line; the `tex3d-in-xr` guard stays. The image of a
  cube in a corner of the capacity, with a brighter cube's voxels beyond it,
  matches the same cube in storage of its own size (largest channel
  difference 0–1 of 255 over four views, Metal; validation/vr_tex3d.mjs).
  Costs measured on an M5 Max: a 256³ 8-bit cube is written in 3 ms plus
  59 ms of CPU for its empty-space grid, once per switch; a draw costs one
  clamp more per sample (40 ms against 37.5 ms per 1280×800 frame on
  SwiftShader; on the Quest's GPU it is still to be measured). `vr_lifecycle.mjs` takes
  `--timeout-min` (default 10) for slow software-GL runs.

- **Backend: a headset hub per session, and spectra saved as tables (#236,
  part of #234).** The backend now knows which headset pages are open in a
  session and carries the conversation between them and the desktop:
  presence (`POST /v1/vr/headset/hello` and `/state`, `GET` and
  `DELETE /v1/vr/headset`: the pages seen in the last 45 s, what each shows,
  whether it is in VR), commands from the desktop to a page
  (`POST /v1/vr/headset/command`, `show` a cube; the page's long poll
  `GET /v1/vr/headset/commands`, acknowledged by `after`, a newer `show`
  replacing an unacknowledged one) and the page's activity for the desktop
  (`POST`/`GET /v1/vr/activity`: look, clip box, products, cube switches, a
  ring of 256 per session, the latest look and clip per cube). Bounded like
  the selection hub (pages, commands, events, payload size, waiting polls),
  no token in any body, the long polls end as soon as the backend begins to
  exit, and the routes work over HTTP and through the pairing bridge. A
  spectrum is saved in the Workspace Exports by
  `POST /v1/products/spectrum_table` (the desktop's spectrum CSV, or a FITS
  table), next to `moment_fits` and `pv_fits`, so what the headset makes can
  be opened on the desktop (docs/technical/backend-api/headset-hub.md).

- **Desktop: Show on Headset, and the headset's activity on the desktop
  (#238, part of #234; needs the backend's headset hub, #236).** *Open in VR
  Headset…* asks the backend first whether a headset page is open in this
  session; when one is, it names it (transport, in VR, the cube on show) and
  **Show on Headset** sends this window's cube to it, with no new code, no adb
  and no new browser window (pairing and the USB cable stay under **Pair
  Another Headset**). The cube window gets **Tools → Views → Show on Headset**
  while a headset is connected, the headset's state in its status bar, and
  **Headset Activity** (Inspector ▸ Parameters): what was done in the
  headset, newest first, with each product opening in the desktop's own
  viewer (a moment map in the image viewer, a PV slice in the cube's PV view,
  a spectrum as a spectrum product, an isolated or removed cube in a cube
  window) and recorded once in Provenance with the headset's record.
  **Follow the headset's look** (off by default) applies its colour map,
  threshold and clip box to the 3-D view. One link per backend session
  follows the hub (presence every 5 s, a long poll of the activity); an older
  backend is detected and left alone (docs/user/reference/vr.md).

- **Desktop: Headset Activity follow-ups (#245, part of #234).** A spectrum
  the headset saved as a FITS table (`POST /v1/products/spectrum_table` with
  `format=fits`) now opens as the same spectrum product as its CSV, with the
  same axis labels and blank channels; the file is told apart by its first
  bytes. *Open in VR Headset…* grows when new text in the USB section (the
  backend check, adb's state) wraps onto more lines, instead of squeezing the
  labels into each other.

- **VR: no 3-D texture is allocated during a VR session, which fixes the
  Quest 3 context loss at the first lasso (#229, part of #166 and #185).** On
  the headset (Quest Browser 154, Adreno 740) the GPU process rejects a
  `texImage3D` issued while a WebXR session runs ("Error: 5 for Command
  kTexImage3D", then a GPU process restart); the first lasso was the first
  time the page allocated the selection mask's texture, in VR. Every 3-D
  texture is now immutable storage (`texStorage3D`) filled with
  `texSubImage3D` on the 2-D page: the selection mask is allocated and zeroed
  with the cube over its whole reduced grid (one byte a voxel, now counted in
  the cube's memory budget) and each selection is a sub-image upload into it;
  a cube that arrives in VR (*Show that cube* after Isolate or Remove, a load
  at another binning, a load from the desktop) is kept and put on show when
  the session ends, with the notice *The new cube is shown when you leave
  VR*; the headset benchmark prepares its cubes on the page first (*Prepare
  the headset benchmark*, then *Start*) and only switches between them in VR;
  a context restored before the session ended is rebuilt after it. A guard on
  the WebGL context refuses any `texImage3D`/`texStorage3D` during a session
  before it reaches the GPU and logs `tex3d-in-xr`
  (docs/technical/vr/troubleshooting.md, *GPU context loss at the first
  lasso on a Quest 3*; validation/vr_tex3d.mjs).

- **VR: the controller models shaded correctly on the Quest 3 (part of #166
  and #185).** On the headset the Touch Plus models looked grainy and their
  dark plastic turned white in patches that followed the view. The model
  shaders ran in `mediump`, which the Quest's GPU executes in half precision:
  the models' nodes are scaled by 0.01, so the world-space normal had a
  length of 0.01, its squared length flushed to zero, and `normalize()` gave
  Inf/NaN, saturating the pixel to white (reproduced on the Mac by emulating
  half precision in the old shader). The shaders now run in `highp`, the
  normal is made unit length in the vertex shader with the inverse transpose,
  and the fragment shader approximates glTF metallic-roughness: base colour
  and emissive textures uploaded as sRGB, metallic and roughness factors and
  map, a GGX highlight, sRGB output, the alpha modes (OPAQUE writes alpha 1
  with blending off; MASK; BLEND in a second, premultiplied pass), double-sided
  materials lit on the side seen and single-sided ones culled (clockwise
  under a mirroring node). Textures get 4× anisotropic filtering where the
  browser has it; they stay at 1024 px (10.7 MB for a pair of Touch Plus
  controllers; 2048 px would be 42.7 MB while the context loss of #229 is
  open). Blending, depth test, culling and the front face are restored after
  the models are drawn. `validation/vr_controller_shading.mjs` (part of
  `vr_lifecycle.mjs --regressions`, also runnable alone with PNGs) draws the
  vendored models offscreen from eight directions with the page's pipeline
  and checks that dark plastic stays dark, light plastic is lit but not
  clipped, the output is opaque, the culled side is the back, and the GL
  state is left as found.

- **VR: debug switches for the Quest 3 context loss at the first lasso, and a
  redraw loop removed (#229, part of #166 and #185).** With `?debug`, the
  address switches `nohover`, `nohud`, `noreadout`, `noselpanel`,
  `noseloutline` and `novolume` each leave one per-frame path out, without
  touching the selection; the diagnostics and the wrist numbers name the
  active ones (docs/technical/vr/troubleshooting.md, *Diagnosing a GPU
  context loss*). The results panel kept one "changed" flag that only the
  headset's texture cleared: while the Selection window took no texture, the
  page repainted both 768×560 canvases at every hover update, about 36 times a
  second in a 72 Hz session, for as long as a selection was shown. The paint
  and the upload are now tracked apart, and a hover that did not move no
  longer rebuilds the selection's lines.

- **VR: the real controller models (#226, part of #166).** Each controller is
  drawn with its model from the WebXR Input Profiles project (MIT licence):
  the page takes the first of the controller's profile names it has an asset
  for, as the project's registry does, so a Quest 3 shows its Touch Plus
  controllers (`meta-quest-touch-plus-v2` or `meta-quest-touch-plus`); the
  Touch Pro, the Quest 2's Touch (`oculus-touch-v3`) and
  `generic-trigger-squeeze-thumbstick` are the fallbacks. The trigger, grip,
  stick, face buttons and thumb rest move with the gamepad's values as each
  profile's visual responses describe. The models (6.8 MB of `.glb` and
  profile files) are vendored under `backend/app/static/vr/models/` with their
  licence and served with the page; nothing is fetched from a CDN. The page
  reads them with its own small glTF 2.0 reader (`gltf.js`), uploads each model
  once and allocates nothing per frame to pose them. Textures are decoded
  straight to at most 1024 px a side, one at a time, and their bitmaps closed
  once uploaded (decoded again after a lost context); the models a headset
  used last are loaded on the 2-D page, before Enter VR. A controller no
  profile fits, or whose model has not loaded or fails to load (tried once
  more after 10 s), keeps the page's own model; tracked hands are drawn as
  before. `validation/vr_lifecycle.mjs --xrfake` checks that the stand-in's
  `meta-quest-touch-plus` controllers get the real model, that its trigger
  moves with the trigger's value, and that a later page loads the models
  before Enter VR.
- **VR: the first Quest 3 session's findings fixed (#226, part of #166 and
  #185).** The page asks for 72 Hz by default; the frame-rate governor gives
  up samples per voxel first, all the way to its floor, and lowers the eye
  buffer only as a last resort and never below 0.85× (it went to 0.7× before),
  and the diagnostics and the measurement record name that policy. The hand
  menu, the controller labels, the cursor readout, the result windows, the
  numbers on the wrist and the message card are WebXR composition layers (quad
  layers through `XRWebGLBinding`, the `layers` feature asked for as optional)
  where the browser has them, so the compositor shows them sharp at any
  eye-buffer scale; the ray uses the same planes, and without layers they are
  drawn in the scene as before (`?nolayers` forces that). The tick labels and
  axis titles are fixed to the cube (no longer turned towards the head), on
  faces that read from the start position. The cursor readout's text is at
  least 0.9° high from 30 cm to 4 m, white on a near-opaque card. A newly
  opened VR page tells older pages of its origin (a `BroadcastChannel`, the
  public loader's iframe included) to stand down: they say *Open in another
  window*, disable Enter VR, stop drawing and close their refinement, and
  *Use this window* takes over again. The controls guide is shown on the 2-D
  page before entering VR; in VR (Help → Guide) it stands beside the cube on
  the primary hand's side, under the menu and the labels. Controllers are
  drawn as small solid models made by the page and tracked hands as joints
  and bones. Repeated selections no longer give the panels' and the selection
  mask's textures new storage at every redraw (244 re-specifications, 661 MB,
  over three bursts of fast picks on the Mac before; none after), superseded
  selection requests are cancelled, and *Reload page* after a lost graphics
  context reopens the cube. `validation/vr_lifecycle.mjs --alloc` and
  `--xrfake` (both part of `--regressions`) check the allocation bound, the
  headset path through a WebXR stand-in with and without layers, and the one
  active page across two tabs.
- **VR measurement records and a guided measurement run (#224, part of #166).**
  The VR page records a session: *record measurements* on the page, the hand
  menu's Settings → *Record measurements*, or `?record` in the address. One
  sample a second (FPS, frame mean, p50 and p95, missed %, CPU and GPU time,
  the frame intervals themselves, the wrist's numbers, eye buffer and display
  rate, refinement on/off, its transport, size and quality, pose→frame and the
  last stop→refined, the WebRTC video's and the pairing channel's link figures,
  the cube's dataset id, binning and pyramid level) and events with their own
  times (loads, enter/leave VR, link down/up, stop→refined, changes of
  transport, quality or binning), after a header with the device, the setup,
  the units and the definitions. Every figure is the page's own counter
  (FrameStats, the refiner's quantiles), not a second definition. A new
  authenticated route, `POST /v1/vr/measurements`, writes one JSON-lines file
  per record in `VISIVO_VR_MEASURE_DIR` (default `~/.visivo/vr-measurements`),
  over a direct link or the pairing bridge; sizes are bounded, strings are
  scrubbed of tokens and paths, a resent batch is written once, and a record
  that cannot be stored answers 507 without disturbing the session. *Run
  measurement protocol* (page, or Settings → *Run protocol*) takes the loaded
  cube through the reduced cube alone, refinement over JPEG and over WebRTC
  video (optionally both at 0.6× refined size), each through timed phases
  (hold still, turn slowly, turn and stop) with prompts on the message card
  and pulses on the controllers, the governor held off, cancellable from the
  card. `validation/vr_measure_report.py` turns records into Markdown and CSV
  tables per condition and phase and a frame-time plot;
  `validation/vr_lifecycle.mjs --measure` checks it end to end and measures
  recording's cost (none measurable on the Mac's desktop page).

- **VR headset: no more black world on Quest Browser 154.** The page
  created its WebGL layer without an alpha channel. Quest Browser 154 gives
  such a layer an incomplete framebuffer, so every draw failed: the headset
  showed black, with no cube and no controllers. The layer now always has an
  alpha channel; the page still clears to opaque black in VR, so nothing
  changes on screen. The request for the display rate is also bounded to
  1.5 s, so a browser that never answers it cannot delay the first frame.
  Found and checked on a Quest 3.
- **Headset pairing documented (#215, part of #210).** Pairing by code is now
  the first way into the headset in the VR quickstart (open the cube, *Open in
  VR Headset…*, type the code or scan the QR code on the Quest, install the
  page as an app); the USB cable moves to an *Advanced: USB cable* section for
  offline use and demos. Troubleshooting gains a pairing table (codes expired,
  used or unknown; `not-configured`, including macOS 13 on Apple Silicon;
  `unreachable`; devices isolated on the network and TURN; the macOS firewall
  prompt; no internet; a dropped and resumed link as *Copy diagnostics* shows
  it; a disconnected headset and a closed application). A new deployment page,
  *Hosting headset pairing*, covers running the pairing service (Docker,
  compose with coturn, Apptainer, an nginx or Apache proxy with TLS), hosting
  the loader, configuring backends and the desktop, moving to another server
  value by value, and the security of codes, resume codes, host keys and the
  token. The technical reference lists the pairing checks to run on a Quest 3.

- **Open in VR Headset pairs by code (#214, part of #210).** The dialog now
  opens on a pairing code: a large code with its countdown, a QR code of the
  public headset page that carries it, and the live state polled from the
  backend (waiting, *Headset connected* with *Disconnect*, expired with *New
  Code*). It uses the backend's new `/v1/vr/pair` routes; the token never
  leaves the backend, the code is not logged, and closing the dialog revokes
  an unused code. The adb flow moves under *Advanced (USB cable)*, opened by
  itself with the reason when the backend answers 409 `not-configured` or
  `unreachable`, or has no pairing route. The pairing service and page a
  locally started backend gets (`VISIVO_VR_PAIR_URL`, `VISIVO_VR_PAGE_URL`)
  are set in Settings ▸ Backends ▸ Headset Pairing, empty by default; the
  environment takes precedence. The QR code is drawn with Project Nayuki's QR
  Code generator (MIT), vendored in `src/thirdparty/qrcodegen`.

- **Third-party notices ship with the application.** The notices of the code
  compiled into the executable (the QR Code generator, MIT; QCustomPlot,
  GPL-3.0 with its licence text) are installed in `licenses/` next to the
  bundled backend: `VisIVOVisualAnalytics.app/Contents/Resources/licenses` on
  macOS, `bin/licenses` on Windows and `app/usr/bin/licenses` in the Linux
  package.
- **VR headset: the page over a WebRTC data channel, from a public loader
  (#213, part of #210).** A small static loader (`web/vr-loader/`, any web
  server, any path; the pairing service named in its `config.json`) pairs the
  headset with the user's backend with a code (`#pair=CODE` or typed), holds
  the WebRTC link, and runs the VR page in a same-origin iframe
  (`allow="xr-spatial-tracking"`). The page's files come from the backend over
  the `api` channel through a service worker that keeps each page build in its
  own Cache Storage, so the page always matches its backend. The page's
  requests and WebSockets go over the data channels (HTTP-over-channel with
  16 KiB chunks, fragmented `ws` frames, a 1 MiB send pause, cancel on abort);
  the token never reaches the headset. A dropped link resumes with the
  backend's resume code, without a new code and without a reload, and the
  `GET`/`HEAD` requests it interrupted, and the cube's reduced-copy requests
  (read-only POSTs), are sent again (a body that had begun
  goes on where it stopped when both answers have the same strong ETag and
  length); only a failed resume, or a pairing without a
  resume code, asks for a new code, through the page's notices. The
  diagnostics name the transport (ICE candidate types, round trip). The loader
  installs as an app. Served directly by the backend (adb `localhost`, a
  cluster's HTTPS portal), the page is unchanged. Checked with
  `node validation/vr_lifecycle.mjs --paired [--regressions]` against an
  in-repo fake of the pairing service and bridge.
- **Ray-traced particles keep particles far from zero apart (#208, part of
  #166).** Stills, movie frames, the backend preview and the desktop's GPU
  view read positions as float32. As a result, 1e9, 1e9 + 1 and 1e9 + 2 merged
  into a single particle, and smoothing lengths estimated from the neighbours
  were wrong far from 0. Positions are now read through
  `point_sample.place_rows`, as the remote point session reads them: float32
  offsets from a float64 origin. The camera is moved into that frame in float64,
  and the smoothing lengths, splat radii and slab are unchanged, so the three
  particles land where the point session draws them. Particles still take 12
  bytes each. `/v1/particle_render/particles` takes an opt-in `local_frame` and
  returns `X-Visivo-Particle-Origin` and `X-Visivo-Particle-Scale`. The desktop
  asks for the local frame and shifts its GPU camera and the box overlay in
  double precision. Older clients and backends keep working as before.
- **Headset pairing by code: the pairing service (#211, part of #210).** A
  small, self-hostable service (`services/vr-pair/`) pairs a headset's VR
  page with a backend through a short code and relays their WebRTC offer,
  answer and ICE candidates, then steps aside: no data passes through it.
  Pair codes are 6 characters without look-alikes (30 bits), single use, for
  5 minutes; a connected headset gets a 192-bit resume code for 12 hours.
  Failed joins are rate limited per address and in all, and so are new codes
  and TURN credentials per address; pages must come from an allowed origin,
  hosts may be required to present a key, and connections are pinged and
  time out. It hands out STUN and TURN servers, TURN with time-limited
  credentials from a shared secret (coturn's `use-auth-secret`). Offers, answers, candidates and codes
  are never logged. It ships with a Dockerfile, an Apptainer definition, a
  compose example with coturn and reverse-proxy notes; no host name is built
  in.
- **Remote point rendering keeps colours far from zero apart (#209, part of
  #166).** The point render session coloured points from a float32 copy of the
  colour column, so 1e9, 1e9 + 1 and 1e9 + 2 got one colour. It now reads the
  column in float64 a chunk at a time, works out the range, the log scale and
  each row's colour in float64 as the VR page's sample does, and hands the GPU
  16-bit codes over that range: the same codes as the VR page for the same
  table on a linear and a log scale, 2 bytes a point instead of 4, and a
  colour step of 25 MB instead of 90 MB at its peak for 10 M rows. The colour
  bar and the reported data range stay in the table's units. NaN and -inf now
  take the map's lowest colour and +inf its highest, as on the VR page.
- **Headset pairing by code: the backend side (#212, part of #210).**
  `POST /v1/vr/pair` gives the desktop a code and the page address that opens
  it, `GET /v1/vr/pair` lists pending codes and connected headsets, and
  `DELETE /v1/vr/pair/{code_or_id}` revokes a code or disconnects a headset.
  With `VISIVO_VR_PAIR_URL` set, the backend connects out to the pairing
  service and answers a headset's WebRTC offer itself; the page's API
  requests and WebSockets then reach the backend's own routes over data
  channels, in-process, with the token added by the backend (the page never
  has it). Responses stream with backpressure (100 MiB in 6 s with 2 MiB of
  memory in a loopback test), requests can be cancelled, WebSocket messages
  of any size are fragmented, and the stereo video's signalling works over
  the bridged render socket. aiortc and PyAV come from
  `backend/requirements-webrtc.txt`, installed in the release bundles and in
  CI; without them pairing answers 409 `not-configured`. On Apple Silicon
  pairing needs macOS 14 or newer (the PyAV wheel's minimum). Bundling
  aiortc does not change the remote 3-D view: aiortc 1.10 and later have no
  encoder factory for the NVENC patch, so such a backend keeps advertising
  JPEG only, as before, unless `VISIVO_WEBRTC_H264=1` asks for the H.264
  stream (then encoded in software).

- **Remote point rendering keeps points far from zero apart (#206, part of
  #166).** The backend's point render session drew float32 positions, so
  1e9, 1e9 + 1 and 1e9 + 2 merged into one point in remote and remote stereo
  views. It now reads positions as the VR page's sample does: float32 offsets
  from a float64 origin per axis, the origin carried as the points' model
  matrix, so the box, camera, splat size and stereo placement stay in the
  table's coordinates and the stereo frames land on the page's points. The
  points still take 12 bytes each; rows beyond float32's range are still left
  out.

- **VR headset: large cubes from the brick pyramid (part of #166).** A cube
  above the in-core limit gets its headset copy from a level of its brick
  pyramid instead of a pass over the whole cube: `/v1/cube/reduced_info` and
  `/v1/cube/reduced_bin` take `source` (`auto`, `pyramid`, `cube`), build the
  pyramid first when it is missing (202 with the fraction done; the page shows
  the progress, gives up on a build that stalls, and sends a request that got
  no answer once more), and fall back to the
  whole cube with `auto` when no pyramid can be built. The reduced voxels
  cover exactly the blocks of the factors, so the page's selection mapping is
  unchanged (tested with odd sizes and partial blocks); their values are the
  full cube's block means: the level is weighted by pixel count and its voxels
  next to blank ones are recomputed from level 0, all or none within a
  1 GiB budget counted before any read (a level's mean of means
  gave up to 8.6 times the reduced noise along a blank cut). Automatic factors
  may grow at most 2x on an axis, also beside a given one (a finer level is
  read, up to 16 GiB); given
  factors that would read a level over 1 GiB are refused with the nearest
  ones that fit; max binning reads the whole cube. Every read of a reduction
  is now bounded by size whatever the factors (a block larger than a piece is
  accumulated), so the explicit-factor limit of 64 is gone too: the page
  keeps automatic factors as 0 (the fix for a field 8193 pixels wide with
  "Max side" 128, factor 65, which gave 422), and factors above 64 given
  explicitly are now accepted as well. Out-of-core render
  sessions now give stereo frames and take `set_crop`: the eyes are drawn from
  one whole pyramid level within the GPU budget and the GPU's 3-D texture
  side, with the in-core placement, threshold, clipping, velocity slab and
  depth image (a synthetic sphere drawn both ways matches); the page no longer
  turns refinement off for such cubes and starts from the full cube's
  threshold when it refines or reads a pyramid, unless the viewer chose
  another. In-core `set_crop` planes are now converted as the out-of-core
  blocks' are, so the faces are drawn where the box has them. On an 11.2 GiB
  synthetic cube (M5 Max): pyramid built in 10-18 s once, then open to first
  reduced frame 1.5-1.7 s (10.9 s for a whole-cube pass), pose to frame
  135 ms median (HCG 44 in core: 88 ms), stop to refined 83 ms. New
  `validation/vr_large_cube*.py|mjs`; docs in the VR guide (Large cubes) and
  the cube and render API pages.
- **VR: clearer controls and one hand menu (#201, part of #166).** The
  headset's controls follow fixed roles: the primary hand (right, or left with
  the new *left-handed* setting, kept in the browser) points and acts with its
  trigger; the secondary hand holds the menu; either grip grabs and both grips
  move, turn and scale the cube. Three explicit modes, Explore (stick:
  threshold and opacity; trigger pins a cursor readout), Select (spectrum,
  Kinematic Lasso, box region) and Clip (velocity slab, clipping box with a
  face dragged by the controller), give each stick one meaning; the buttons
  keep global actions only (A next mode, B undo, hold X the menu, Y reset
  view). Holding X opens one hand menu by the wrist, with Mode, Look (the
  former control panel), Analysis (the former analysis panel), Layers (the
  former strip), Settings and Help tabs; the always-shown panels and strip are
  gone. Labels above the controllers say what each control does in the
  current mode (on at first use, can be turned off); a cursor readout follows
  the ray with RA/Dec, velocity, channel and value with its unit; haptic pulses
  confirm presses and results and signal errors; spectrum and statistics,
  moment and PV results stand in windows moved by their title bar and closed
  with ×, their places kept. Tracked hands keep the roles: pinch acts, a fist
  grabs, the secondary palm turned up opens the menu. The first-run guide is
  rebuilt for this scheme and the menu's Help tab shows the control map of
  each mode. In a desktop browser the same menu and windows are used with the
  mouse (`?panel3d`), and a click does what the trigger does in the chosen
  mode. Node tests cover the control map, the left-handed setting, hand
  tracking (palm up included), the menu, the windows and the readout;
  `validation/vr_menu.mjs` drives the menu with real mouse events in CI
  (`vr_lifecycle.mjs --regressions`, or `--menu`). The VR guide is now a
  section, `docs/user/reference/vr.md/` (overview, quickstart, controls and the hand
  menu, analysis, data types, cluster backends, troubleshooting, technical
  reference with every Quest 3 check list); `vr-headset.md` stays as a short
  page whose anchors lead there.
- **Backend review fixes (#192, #193, #196, #197, #198, #199).**
  - An orphaned child's farewell line on stderr can no longer hold its exit:
    the line is written from a thread of its own and the exit waits for it
    at most 0.2 s (a full stderr pipe inherited from the dead backend used to
    block the watcher for ever).
  - A shutdown's budget now shortens a render-session release already under
    way: the release's stage deadlines are shared, so a bounded close moves
    them earlier and the child is terminated, then killed, within the
    shutdown's budget instead of the 5 + 5 + 2 s of the first release.
  - Velocity basins: a saddle rotated off the grid axes (eigenvalues -1, -1,
    +0.02 along (1,1,1)/√3) was one basin of 8293/15625 voxels. A candidate
    attractor is now rejected when the flow's local Jacobian has an
    eigenvalue with a positive real part beyond 10⁻³ of its largest modulus,
    before the axis probes.
  - Shared selections: a publish reserves its body's bytes from a 128 MiB
    budget before reading the body, and frees them once the body is packed
    (even when the request was cancelled meanwhile); the selection is
    measured from the packed bits, 1/32 of the body, which a measurement
    that outlives its request keeps. Concurrent publishes no longer each
    buffer up to 64 MiB. A `meta` number out of the range of a double
    (`1e999`) is refused (422) instead of being kept as infinity and failing
    every later read of the selection.
  - VR page: the log's event name is scrubbed of tokens like the other
    fields, and a page file is served as `immutable` only when its bytes,
    read once, are the ones the requested build was hashed from (an upgrade
    could cache new bytes under the old build's address).
  - Stereo WebRTC: every caller of a link's close waits for the same close,
    so the old link's encoder off always reaches the session before a
    replacement link turns it on.
  - Points sampled for the headset keep coordinates far from 0 apart (1e9,
    1e9 + 1 and 1e9 + 2 were one point): positions are read as float64
    offsets from a value of their own axis, and bounds and codes worked in
    float64; an axis whose offsets would lose precision (overflow, a
    reference far from the rows kept, a span under 1e-30) is read again as
    fractions of its range. The colour column is read in float64 too (1e9 +
    k was one colour; a colour range wider than the largest double is
    scaled first). Rows beyond float32's range (3.4e38) are still left out,
    as the remote point session leaves them out. Peak memory unchanged:
    0.41 GB at 10 M rows.
  - Catalogue RA/Dec and GLON/GLAT columns are read in the unit the table
    declares (VOTable, FITS, IPAC, or the column name), for cube overlays and
    point tables: RA in hours is no longer read as degrees. FITS `DEG`, `RAD`
    and `HOURS` are accepted in any case; a unit that is not an angle is
    refused with 422.
  - Tests that assumed POSIX now hold on Windows too (a process sentinel in
    the parent-watch test, the killed exit code per platform).
- **Review fixes for #193, #196, #197 and #199.** The velocity viewer drops
  a backend divergence reply that a newer box change superseded, instead of
  showing the old box's density at the new box's placement (and does not
  fall back to the local computation for it). The VR page and the desktop
  retry a publish answered 429 only while it is still their latest own
  selection on the same cube and link, so a late retry can no longer replace
  a newer selection in the hub and split the clients. The VR page keeps the
  automatic reopen of the cube pending after a timeout, a busy or a failing
  backend, and tries again at the next healthy check after the 10 s throttle;
  a file that changed still waits for the user. When the WebRTC video is
  given up, a still view asks for its pose again as JPEG.

- **VR: keep recovery and asynchronous layers on the correct dataset (#166).**
  Reopening a cube verifies its file revision before reusing its texture and
  coordinates; a changed file requires an explicit reload. Selection sharing
  follows the reopened dataset. Late catalogue and flow replies are discarded
  after a scene change, and newer flow requests cancel older ones. Catalogue
  buttons sit below the analysis panel instead of overlapping its seed
  controls. Automatic binning above 64 keeps working during load and recovery.
  CI exercises these cases against a real backend and headless browser.

- **VR headset: refined frames as H.264 video over WebRTC (part of #166,
  #189).** The `/vr/` page can receive the colour of the backend's refined
  stereo frames as WebRTC video instead of JPEG: the render session's
  WebSocket negotiates a peer of its own (`xr_rtc_offer` / `xr_rtc_answer` /
  `xr_rtc_stop`; not a mono WebRTC peer, so the one-owner rules of the stereo
  mode hold), the render process encodes both eyes side by side (libx264, or
  NVENC on Linux) and the header and depth image stay on the WebSocket. Each
  video frame carries its pose id in a 48-cell stripe under the eyes (start
  and end patterns, 32 id bits, CRC-8), read back by the page after decoding,
  so a frame is shown only with the pose it was rendered for; no mismatch in
  a synthetic stream of 20 000 poses nor in the browser runs. The page
  chooses the video by itself when the JPEG frames' network time exceeds
  40 ms (`?refine_transport=webrtc|jpeg|auto`) and falls back to JPEG when
  WebRTC is missing, does not connect, the encoder fails, or frames arrive
  that do not pair. A frame the backend cannot send is never followed by one
  that refers to it: the next one is a keyframe. Measured on the Mac (HCG 44,
  Quest-size eyes, headless Chrome): a quarter of the bandwidth (4 against 15
  Mbit/s), about 3 dB less PSNR on the emission (41.7 against 44.7; the page
  alone 26), pose->frame 153 against 149 ms on an unthrottled link. With the
  WebSocket throttled to 15 Mbit/s through the DevTools protocol (which does
  not slow the WebRTC video, so not a Wi-Fi measurement) 142 against 176 ms;
  over Wi-Fi on a Quest 3 it is still to be measured. New
  `validation/vr_refine_webrtc.mjs` measures it.
- **VR headset: point tables, catalogues over a cube and velocity fields
  (part of #166, #190).** The `/vr/` page opens a VBT point table or 3-D
  catalogue (an even sample within a budget, 8 bytes a row, drawn as points or
  additive splats with the page's colour maps, fewer rows while a frame would
  be late; refined when still by the point render session, which now draws a
  headset's stereo frames with every row, `data_to_model` in the pose), places
  catalogue sources over a cube (a catalogue file, VLKB compact sources and
  filaments, a cross-match) in the cube's pixels with its full WCS, CAR and
  TAN alike, at their channel when the catalogue has a spectral column, and
  draws a velocity field's streamlines and arrows traced by the backend with
  the desktop viewer's own filters on its display grid. New routes
  `/v1/points/info`, `/v1/points/sample_bin`, `/v1/cube/catalogue_pixels`,
  `/v1/velocity/lines_bin` (docs/technical/backend-api/vr-layers.md); the pairing link
  gains `kind=` and `box=`, and the point and velocity windows an *Open in VR
  Headset…* entry. A catalogue opened from a VOTable, FITS or IPAC table keeps
  its columns' units (and a FITS table its `SPECSYS`); the stereo `xr_error`
  carries a `code` (`out_of_core`, `unsupported`). Measured on an M5 Max: 10⁷
  rows held at 60 FPS (3.4-6.0 M drawn, about 10 ms GPU); HCG 44's 18 SoFiA-2 sources within 0.003 px of SoFiA's
  own pixels; streamlines identical to the desktop pipeline's.
- **VR headset: more of the desktop's analysis, and hand tracking (part of
  #166, #191).** In the `/vr/` page, an analysis panel hangs under the
  control panel: Kinematic Lasso seeds that **add** a source or **carve** a
  region (the grow with `add_seeds`/`sub_seeds`, as the desktop's Shift and
  Alt double-clicks), **Isolate** and **Remove** (the mask shown, posted to
  `mask_apply_bin`; *Show that cube* loads the new cube), the **moment maps
  M0-M2 of the selection** (its isolated cube through `/v1/products/moment`,
  shown on a plane in the room with its colour bar and unit), and a **PV
  slice along a path** drawn with the trigger (`/v1/cube/pv`, the desktop's
  request and row orientation, live as the path grows). Every action is
  recorded in the page's `visivo-recipe/1` records: seeds, Isolate and Remove
  as the desktop records them; moments and PV diagrams by the page (the
  desktop records no replay steps for them), the moment chained to its
  isolated cube by a `{new_dataset_id}` placeholder and a `replay_caveat`. A
  moment uses the cube Isolate made, or a temporary
  `<cube>_vr-moment-tmp-<tag>.fits` deleted when the selection changes.
  **Hand tracking**: a pinch is the trigger (panels, sliders, tools), a
  closed hand the grip (one or two hands); controllers and hands switch
  without a reload. `validation/vr_analysis_identity.py` checks every tool
  against the desktop's calls on HCG 44 (seeds Dice 1.000, Isolate/Remove
  cubes identical, moments bit for bit with Σ M0/beam = 6.0607 Jy km/s, PV
  rows equal to a port of the desktop's row ordering and unchanged on a
  reversed spectral axis). New modules
  `tools-lasso.js`, `tools-moment.js`, `tools-pv.js`, `tools-panel.js`,
  `product-canvas.js`, `analysis.js`, `hands.js`, with node tests. Hand
  tracking has not been tried on a headset yet.
- **VR headset: selections shared with the desktop (part of #166, #188).** A
  session's selection hub on the backend (`/v1/share/selection`, with its
  mask route) keeps the latest Kinematic Lasso or box per cube, bit-packed and
  measured on the full cube when it is published, with the side and client
  that made it and the creator's record; clients wait for a newer one with a
  long poll (token and session headers as for any route; at most 16 Mi voxels
  per selection, 4 cubes per session, 64 MiB of masks overall, 8 waiting polls
  per session; it goes with the session and with the cube; the latest is the
  last to arrive, a slower earlier publish is answered 409). A client starting
  to follow the hub takes its current selection as the cursor without showing
  it. The `/vr/` page publishes each
  lasso and box it makes and draws a desktop selection as its own lasso, with
  the backend's statistics and no recipe step of its own (`share.js`). The cube
  viewer follows the hub once *Open in VR Headset…* was used: a headset
  selection appears as the lasso's selection (overlay, isosurface, channel
  profile, count) with a note giving its voxels and flux; **Show in VR
  Headset** (lasso panel, and *Tools → Views*) sends the lasso on screen to the
  headset. Isolate and Remove apply a received selection: a headset lasso is
  recorded as the headset's grow (*Made in: VR headset*), a headset box as the
  box, a lasso received without its grow as the mask alone with a caveat. On HCG 44 NGC 3187's lasso made in the page reaches the
  desktop's poll 48-98 ms after it ends with the same 13 216 voxels and
  6.061 Jy km/s (`validation/vr_share_e2e.mjs`).
- **VR headset with a backend on a cluster (part of #166, #187).** *Open in
  VR Headset…* names the backend it pairs with (local, or remote through this
  computer's tunnel, whose port `adb reverse` forwards) and asks it the new
  authenticated `GET /v1/vr/backend_check` first (redirects not followed): the
  headset page's build, which of the page's routes it lacks and whether its
  stereo frames carry depth, so a cluster running an older `--backend-src`
  overlay shows a warning instead of 404s in the headset; the backend logs
  the details (code directory and dates) at startup. A backend under a path
  prefix (a portal's proxy that strips it) now pairs: the page finds the
  prefix in its own address and sends every request and its render WebSocket
  under it. Stereo frames check their depth against their own picture; a GL
  that cannot read depth back (GLES, some Mesa or EGL stacks) gets
  colour-only frames whose header says `"reprojection": "pose"` and why
  (`depth_unavailable`), the session stops asking after two structural
  failures with no good depth in between (tried again on a blend or render mode change), MIP and
  MinIP frames go without depth (the ray caster writes none), and
  `VISIVO_XR_DEPTH=0` forces it; the page warps such frames by the pose alone,
  shows them only within 1 cm of their pose and says so on the numbers panel.
  Over a far link the page keeps enough poses in flight for the round trip
  (window 2 to 6, from the measured round trip and the frame's render, depth
  and JPEG time) and a running push stream accepts a new ack window; the eye
  size is not reduced (measured: a 768 px eye scaled up is worse than the
  headset's own picture). The VR guide has a section on cluster backends with
  the PLEIADI numbers and what to measure there.
- **VR headset: no dead ends, safe upgrades, a first-run guide, diagnostics
  (part of #166).** The `/vr/` page now loads its code from addresses that
  change with every version (`/vr/b/<build>/…`, cached for good; the page
  itself is always revalidated), and checks the backend's page build and page
  API at start and at every reconnection (`GET /v1/vr/info`, public): an open
  tab older than the backend says *The backend was updated: reload*, a page
  outside the backend's API range says *reload* or *update the application*.
  The page watches the backend every 5 s (1 to 5 s while it does not answer)
  and says what went wrong on a card in front of the viewer in the headset
  and in a banner on the page, each with its way out: the backend unreachable
  (in a headset over USB: the `adb reverse` link lost, *Open on Headset*
  restores it), the backend restarted (the cube is opened again by its path,
  the view kept), the cube's dataset gone after the desktop's session ended
  (opened again), the token refused (re-open from the desktop, or paste it),
  the render session's socket dropped (the headset's own rendering meanwhile,
  reconnection with a backoff, the panel says so), a WebGL context lost (every
  GL object made again from what the page holds; the VR session is ended, and
  *Enter VR* goes back in), the VR session ended by the headset. The first
  entry into VR shows a three-page controls guide on the card (kept as seen
  in the browser's settings; **?** on the panel recalls it). The frame-rate
  governor, on by default, now also makes the eye buffer smaller (down to
  0.7×) when the samples per voxel are already at 0.5 and frames are still
  missed, and the panel says *Quality lowered to hold 90 Hz: …*; a cube over
  the device's memory budget (256 MiB of texture on a headset with 8 GB) is
  refused before it is read. A lasting error card moves aside after 6 s and
  **Hide** folds it into a line on the panel. Page errors and lifecycle events
  go to the backend log through `POST /v1/vr/log` (token needed, 16 KiB, 25
  events per request, 60 events a minute per token; tokens, token and session
  values, render ids, path directories and control characters scrubbed, on
  the page and again on the backend); `/v1/vr/info` limits token checks per
  client address; a non-ASCII token gets a 401 instead of a 500 on every
  route; the page's render WebSocket carries its token as a subprotocol, not
  in the URL;
  **Copy diagnostics** gathers versions, GPU limits, settings and the last
  events. *Open in VR Headset…* gives numbered next steps for each state with
  the install command for adb on this system, says on macOS when the Quest is
  on USB but adb lists nothing (*developer mode or USB debugging is off on
  the headset*), offers **Retry** and **Copy Error**, and selects the headset
  used last time. CI runs the page's JavaScript tests and a headless-Chrome
  smoke of the page against a backend (`validation/vr_lifecycle.mjs --smoke`).
  Fixed on the page at the same time: a load now records the file it was
  started for (the path field edited during a transfer no longer renames the
  cube in the recipes), and of two loads the newest is shown even when the
  older one finishes last; a refined frame of the previous cube decoded after
  a cube change is dropped instead of fading in over the new one; a late close
  of the old render socket no longer stops the new stream; a right ascension
  crossing 0° is interpolated and ticked through 0 (it ran back through 180°).
- **A single channel is one channel in the HI products and the copilot's
  moment summary.** `POST /v1/analysis/hi-products` and the copilot tools
  `hi_products` and `moment_map_summary` read `channel_end <= channel_start`
  as "no range", so a request for channel 3 alone (3, 3) integrated the whole
  cube: on an 8-channel cube the flux and HI mass came out 8 times too large.
  The range is now inclusive with `null` as the only "not given" marker:
  omitting both ends still integrates the whole cube, `(k, k)` is channel k,
  and a reversed range is refused (422). An explicit `0, 0` now means channel
  0. The desktop client does not call this route; the copilot tools are told
  to omit both ends for the whole cube.
- **Gaussian line fit without a baseline fits 3 parameters, not 5.**
  `POST /v1/spectral/linefit` with `with_baseline: false` kept the two
  baseline terms as free parameters that the model then ignored: 4 samples
  could not be fitted and with more samples every uncertainty came back
  unavailable because the covariance was singular. Only the peak, centre and
  width are fitted now; the response is unchanged in shape, with `baseline`
  `[0, 0]` (it used to echo the starting guess) and `continuum` 0. Every fit
  now needs one sample more than its parameters (4 without a baseline, 6
  with): 5 samples with a baseline used to "fit" with zero degrees of freedom
  and no uncertainty at all. A fit that lands on a negative width now converts
  its covariance to `|sigma|`, so the integrated-flux error no longer uses the
  amplitude-width covariance with the wrong sign (0.97 instead of 0.51 on a
  test line). The desktop always fits with a baseline: its dialog asked for
  4 finite channels, the backend in effect needed 5 (4 failed inside the
  fit), and both now need 6.
- **Velocity-field display grid: right spacing on thin grids, samples at
  their block centres.** When one axis was shorter than the block-averaging
  factor, `grid_bin` (and the basin, density and difference LODs) returned the
  grid unreduced while multiplying its spacing by the factor, so a
  (2, 128, 128) grid kept its size but its spacing went from 1 to 4. The
  factor is now per axis (a short axis is reduced only as far as two samples
  survive) and the spacing follows each axis's factor; the new header
  `X-Visivo-Downsample-Factors` gives them as `x,y,z`
  (`X-Visivo-Downsample-Factor` is still the largest). The origin of the
  reduced grid is now the centre of the first block,
  `origin + (f - 1) / 2 · spacing`, instead of the original first sample,
  which shifted the reduced field by half a block. The desktop viewer now
  follows this geometry (next entry).
- **Desktop velocity viewer: reduced grids are drawn where the backend put
  them.** The viewer rebuilt the display LOD from the full shape times one
  factor with the full-resolution origin, so glyphs and streamlines sat half a
  block off a full-resolution ROI and the two slices of a (2, 512, 512) field
  were drawn four cells apart; the basins and the backend density were
  stretched end to end over the box, a third placement. Each reduced product
  is now placed from what its route sends, rescaled to the viewer's box size,
  with each sample at its block centre (`src/gui/VelocityLodGeometry.h`):
  glyphs and streamlines from the `grid_bin` factors
  (`X-Visivo-Downsample-Factors`), origin and spacing; basins from the
  `basins_bin` factors, origin and spacing; the backend density from the
  `density_bin` origin and spacing, with factors recomputed from the request
  (that route sends none). With an older backend that sends no per-axis
  factors, the viewer works them out from the single factor (`grid_bin`) or
  from the request and the size that came back (`basins_bin`), and places
  every sample at its block centre. The viewer now always sends its current
  box as `box_mpc` (0 for unit cells) with `basins_bin` and `density_bin`, so
  the backend works in the same cells the viewer draws: the basins follow the
  flow in cells, box/(n_i - 1) per axis, and the backend ∇·v matches the local
  fallback (`vtkGradientFilter` on the viewer's spacing). When the box size
  changes, both follow one rule: on a non-cubic grid, a change to or from
  "no box" changes the ratio of the cells, so the basins and the backend ∇·v
  are asked for again; a change between two boxes, and any change on a cubic
  grid, scales every cell by one factor k, so the cached basin labels are
  re-placed and the cached ∇·v is rescaled in place (positions by k, values by
  1/k). The Gaussian line fit's minimum is now one rule: the dialog asked for
  4; the backend in effect needed 5; both now need 6.
- **Basins of attraction no longer depend on the flow's speed.** The basin
  segmentation stepped each streamline by `min(0.5 cell, |v|)`, comparing a
  speed with a length, and counted a path that stayed in one cell for 5 steps
  as converged: a slow but regular flow was declared converged everywhere. A
  one-attractor field gave 1 basin over all 4913 voxels, but the same field
  times 0.001 gave 8 basins over 64 voxels, and a two-attractor field times
  0.001 gave none. Streamlines are now integrated with a fixed half-cell step
  along the flow direction (velocities converted to cells per axis), so the
  labels are identical at any speed scale. Saddles are no longer basins:
  every candidate attractor is probed one cell away along each axis and kept
  only if the probes flow back to it, so the separatrix between two wells
  (625 voxels on a 25³ double well) stays unassigned instead of forming a
  third basin, and a pure saddle gives none instead of one. NaN voxels are
  left out of the interpolation; a path whose sample is mostly missing data
  is dropped rather than counted as stuck, so a blank region cannot become a
  false basin, and a sink one or two cells from a small blank patch keeps its
  basin (it used to keep only 68.7% of the grid at two cells, and nothing at
  one). On a non-cubic grid the segmentation uses the physical cell size per
  axis, so it changes with the box size; on a cubic grid it does not.
  `basins_bin` and `density_bin` take an optional `box_mpc` to compute with
  the box the viewer shows instead of the one the field was opened with (`0`
  = unit cells, omitted = the dataset's box, negative = 422), and their
  `X-Visivo-Spacing`/`X-Visivo-Origin` follow the box actually used;
  `basins_bin` now also sends them, with `X-Visivo-Downsample-Factors`. A
  probe that runs into blank voxels while moving away counts as escaped, so a
  saddle with blank voxels on its unstable axis is not a basin either (a 33³
  double well with two small blank patches gave its 1089-voxel separatrix as
  a third basin).
- **The desktop leaves no local backend process behind (#176, desktop part).**
  The local backend the client starts runs in a process tree of its own (a
  process group on macOS and Linux, a job object that kills its processes when
  the client exits on Windows). At quit, after the render sessions are closed,
  the client stops the whole tree: `SIGTERM` to the group, up to 3 s for it to
  empty — the workers, not only the server — then `SIGKILL` for the rest.
  Workers the backend left running when it exited by itself are ended too.
  Before, the client waited only for the server process, so pool workers and
  the resource tracker could outlive it with parent PID 1.
- **The backend's child processes end with it, even when it is killed
  (#176, backend half).** Compute-pool workers and the resource tracker were
  found running nine days after their backend was gone. Every child the
  backend starts (compute pool, render-session processes, cube readers,
  pyramid builds and their workers) now runs a small watcher thread that
  exits the process once its parent is gone: the parent's multiprocessing
  sentinel (a pipe on POSIX, a process handle on Windows) plus a once-a-second
  parent-PID check (a change from the PID seen at start, so it also holds
  under the `forkserver` start method), and on Linux the parent-death signal
  for children started from the main thread. A pyramid build is asked to stop
  first and gets 5 s, so its partial file goes too. A child inside a native
  call that holds the interpreter lock ends when the call returns. Once the
  children are gone the resource tracker ends and removes leftover shared
  memory. Measured by hand on a Mac with `kill -9` of a uvicorn backend with
  three busy pool workers and a render session: all five children, the
  resource tracker included, gone within 2.2 s. On shutdown the render
  sessions now close in parallel, each within 2.5 s (1.5 s to close its
  session, then it is ended and if need be killed). A backend whose desktop
  client (`VISIVO_EXIT_WITH_PID`) is gone exits outright if uvicorn is still
  waiting on connections 10 s later, but lets a shutdown already under way
  finish first (up to 8 s more).

- **VR headset, final version: the desktop's cube in the same session, a
  panel in the headset, settings kept (#172, step 6 of #166).** The `/vr/`
  page reads the desktop's pairing link (`#token=…&session=…&dataset=…&path=…`,
  each value decoded once), removes all of it from the address bar and the
  history entry, keeps it for the tab only (session storage), uses the
  desktop's session for every request and loads the desktop's dataset with
  nothing typed; when the session no longer holds it, the page opens the path
  again in that session, and when the session is refused, in a new one, and
  says which. In the headset a control panel stands in the room left of the
  cube (it never follows the head; its title bar drags it): colour map,
  emission or maximum intensity, threshold and its source, colour maximum,
  opacity, the channel range with its velocities, refinement on or off with
  its state, the selection tool and Clear, and the cube's shape, binning and
  session; used with the right controller's ray and trigger, a trigger on it
  never starts a selection. A desktop browser shows the same panel in the 3-D
  view (`?panel3d`) and uses it with the mouse through the same ray code. The
  colour map, threshold source, refinement settings, the panel's place and
  the last tool are kept in the browser's local storage (never the token
  unless asked, nor the session). In passthrough and during the benchmark the
  page now closes its render session (no render slot held) and opens a new
  one on resume; a stale failed connection attempt no longer overwrites the
  refinement's error. Pairing, panel layout, hit-testing, pointer and settings
  are unit-tested (`backend/tests/vr/pairing.test.mjs`, `vr-panel.test.mjs`).
  The user guide (`docs/user/reference/vr.md`) starts from the desktop,
  covers the panel and the settings, cluster backends through a tunnel, a
  Quest 3 checklist and the known limits.
- **Refinement in the VR headset: full-cube frames from the Mac blended in
  when the view is still (#170, step 4 of #166).** The `/vr/` page keeps
  drawing its reduced cube every frame; when the eye is still or moving slowly
  relative to the cube (below 15 °/s and 6 cm/s, with hysteresis up to 30 °/s
  and 15 cm/s), it asks its own render session for stereo frames of the full
  cube at the current eye poses, with the page's look (colour map, threshold,
  opacity per path length, clipping box and velocity slab), and blends them
  in over 120 ms, reprojected to the current pose through their depth. Any
  faster motion fades them out within 60 ms, so motion never waits for the
  network. The selection mask, box outline and labels stay drawn on top. The
  desktop-browser mode runs the same path with the mouse camera; the panel
  shows the refinement state, frame age, remote frame rate, pose-to-frame
  latency and the time from "view stopped" to "refined shown".
  - New render-session command `set_crop`: the volume cropped to a box given
    in fractions of the cube (the VR page's clipping box).
  - `POST /v1/cube/reduced_info` adds `render_out_of_core`: the page asks no
    refined frames (and starts no pyramid build) for a cube a render session
    would draw out of core. Refinement is off in passthrough; turning it off
    closes the page's render session.
  - `validation/vr_refinement.mjs` and `vr_refinement.py`: quality (PSNR,
    SSIM against the backend's full-quality reference), reprojection error,
    stop-to-refined time and compositing cost, on HCG 44 in a headless
    browser against a local backend.
- **Stereo frames for a headset's pose (#169, step 3 of #166).** A cube render
  session takes `xr_pose` messages on its WebSocket (each eye's view and
  projection, the eye buffer size, the cube's placement in the headset's
  world) and renders both eyes on its one GPU copy of the cube, side by side
  in one JPEG, with a small 16-bit depth image for reprojection (the first
  sample above the threshold, within a voxel of the surface on a synthetic
  sphere) and the server's timings, all tagged with the pose id. They go out
  over the existing push stream, now up to 120 frames per second; `xr_stop`,
  or closing the connection, brings the mono view back. The desktop is not
  affected. `benchmark/remote_render/stereo_pose_latency.py` drives a session
  with synthetic poses at 72/90 Hz and reports rate and latency. On the
  M5 Max, 1024 x 1024 per eye: HCG 44 at 45 frames/s, pose to frame 29 ms
  median (59 frames/s without depth); a 2 GB Apertif cube at 24 frames/s,
  49 ms. Point tables and cubes drawn out of core are refused for now. See
  *Stereo frames for a headset* in `docs/technical/backend-api/render.md`.
- **Selections in the VR headset, analysis on the backend (#171, step 5 of
  #166).** On the `/vr/` page the right trigger (or a mouse click in a desktop
  browser) picks on the reduced cube the headset draws, with the renderer's
  own values, threshold and clipping, and maps the pick to a pixel and channel
  of the full cube through its block (the seed is the brightest full voxel of
  that block). Three tools, cycled with the left trigger: a spectrum along the
  line of sight (`/v1/spectral/probe`), the Kinematic Lasso with the desktop's
  route and parameters (`/v1/cube/kinematic_select_bin`), its mask drawn in
  green on the reduced cube (a drawn voxel is marked when any of its voxels is
  selected), and a box region from two corners (one `mask_stats_bin` call in
  box mode). A results panel in the headset and on the
  page gives the ICRS position, the channel's velocity, the spectrum, and the
  selection's voxels, flux in Jy km/s and velocity range. Each action is
  recorded as a `visivo-recipe/1` record with the desktop's requests and
  labels, downloadable or copied from the page.
  - New route `POST /v1/cube/mask_stats_bin`: statistics of an explicit
    selection mask (the `mask_apply_bin` wire) or, with `box=true`, of every
    voxel of a box, reading only the box one channel at a time.
  - `POST /v1/cube/reduced_info` adds `full_velocity_kms` and
    `full_channel_width_kms` for every channel of the cube.
  - `validation/vr_selection_identity.py`: on HCG 44, the selection made from
    the page's pick on NGC 3187 equals the desktop's (Dice 1.0 against the
    level field it shows and against its recipe's grow), the spectrum is the
    desktop's, and the selection scores Dice 0.610 against Serra et al. (2013)
    and 0.844 against SoFiA-2, the paper's values for that source.
- **Open in VR Headset from the cube viewer (#172, part of #166).**
  *Tools → Views → Open in VR Headset…* continues with the open cube in a
  Meta Quest connected with adb (USB or adb over Wi-Fi), in the same backend
  session: it forwards the backend's port with `adb reverse` and opens the
  WebXR page in the Quest Browser with the token, session, dataset id and
  cube path in the link's fragment (never sent to the server, never written
  to the application's log). The dialog finds adb outside the `PATH` too
  (Homebrew, the Android SDK), says whether a headset is missing, waiting for
  *Allow USB debugging*, offline or ready, lets the user choose among several
  devices, and offers *Copy Link* for opening it by hand. A cluster backend
  works through its local tunnel; a backend at a network address is refused
  with the reason. The link builder and the adb helpers are unit-tested
  (`tests/test_vr_link.cpp`).
- **Cubes in a VR headset from a Mac (#167, first step of #166).** The backend
  serves a WebXR page at `/vr/` that a Meta Quest 3 opens in its browser
  (over `adb reverse`, so the page is `localhost` and needs no certificate;
  over Wi-Fi with adb connected wirelessly). The headset's GPU ray-marches a
  reduced copy of the cube (WebGL2, front to back with early termination,
  empty-space skipping, a frame-rate governor), with threshold, colour map,
  clipping box and a velocity slab on the controllers, and grab to move,
  turn and scale. Axes in world coordinates and the velocity axis in km/s
  with its scale against the sky written out; the binning in use is written
  over the cube. A panel shows FPS, frame times, GPU time, steps per ray and
  the eye-buffer size; a built-in benchmark measures four cube sizes at three
  sampling rates. The same page works in a desktop browser without a
  headset. The token is read from the URL fragment, which is never sent to
  the server.
  - New routes `POST /v1/cube/reduced_info` (factors, default threshold, world
    coordinates of the reduced voxels) and `POST /v1/cube/reduced_bin` (the
    cube binned by mean or max, in 8 or 16 bits, read in bounded memory).
  - `validation/vr_reduction_fidelity.py` measures, on HCG 44 and WALLABY
    NGC 3137 against their reference masks, the flux and voxels each binning
    still draws above the threshold. See *Cubes in a VR headset* in the user
    guide.
- **Server-side rendering on a macOS backend (#168, first step).** A backend
  on a Mac now renders cube and point-table views on the Mac's GPU, as a
  Linux backend does with EGL: each render session draws into a hidden
  `vtkCocoaRenderWindow` (Apple's OpenGL 4.1 over Metal) in its render
  process, on that process's main thread (Cocoa refuses windows made on any
  other), and the process stays out of the Dock. `server_side_rendering_available`
  is true there when the backend can reach the logged-in user's window
  server; started over ssh with nobody logged in, or as a system service, it
  stays false. Measured on an M5 Max, 2540 × 1560 frames: the 2 GB Apertif
  cube rotates at 82 FPS in one session (29.5 on a V100 of PLEIADI-GPU, same
  script) and 45 FPS each with four at once; through the push stream to a
  client on the same Mac, 56 FPS against the 60 FPS cap. The log names the
  OpenGL renderer each session draws with. A session reached from any other
  thread (a backend embedded off its main thread with
  `VISIVO_RENDER_IN_PROCESS=1`) is refused before a window is made, and
  closing it still frees its reader process and shared memory. The desktop's
  "cannot render server-side" tooltips now give the real reason (no EGL, or a
  Mac without a logged-in user session). The render processes never show in
  the Dock (a context with no window, declared background-only before AppKit
  starts). Quitting closes every render session the desktop holds, one
  bounded DELETE each, all at once, instead of leaving them to the five-minute
  idle timeout. A view whose session ends under it (its render process
  killed) asks for a new one by itself, once, and then offers Retry; the
  backend closes such a stream with the reason `session ended` and logs one
  line instead of a traceback.
- **VBT tables with the wrong byte order in their header (#165).** Opening a
  VBT (points or a volume) now samples a few thousand values per field and
  compares both byte orders; when the values are absurd as declared and
  plausible the other way, the open answer carries `byte_order_warning` and
  the desktop asks "This table's header says little-endian, but its values
  look big-endian." with *Open as big-endian* / *Open as declared*. The open
  routes (`/v1/catalogue/open`, `/v1/datasets/open`, `/v1/vbt/open`) take
  `byte_order`; the choice is kept per file in a store every backend process
  reads (render sessions, worker pools, pyramid builds), datasets open in the
  other order are closed, pyramids and cached products are kept apart,
  provenance and exported recipes record it, and the file is never rewritten.

- **SAMP from the viewer windows (#130).** The image, cube and 3-D catalogue
  windows have a **SAMP** menu that acts on that window's data, not on the
  last dataset opened, with a *Send … To* choice of recipient: all the tools
  that take it, or one of them by name (from the hub's list, two copies of one
  tool told apart by id; a call to one tool is a `samp.hub.call`). The Data
  Hub's SAMP menu is unchanged.
  - *Send Image To*, *Send Cube To*, *Send Catalogue To*; the progress and
    each tool's answer show in the status bar of the window sent from.
  - **Subsets:** rows selected in the catalogue table (it now takes several:
    Shift, Cmd/Ctrl, Select All), or every row the window holds after a
    filter, a sample or a partial load, go out as a new VOTable
    (`row_indices` on `POST /v1/samp/send-catalogue`, which keeps units and
    UCDs and says `subset: true`; an older backend that would send the whole
    table instead is refused). The subset stays linked: its rows are mapped
    to the catalogue's in highlights and selections, both ways. *Select These
    Rows in Other Tools* sends `table.select.rowList` to the tables the other
    tools already hold of the catalogue. Also in the table's context menu.
  - **Positions:** *Send Clicked Position To* sends the last pixel clicked on
    an image, a cube's channel map or its moment map as `coord.pointAt.sky`
    in ICRS, placed by the backend with the file's full WCS (new `POST
    /v1/datasets/pixel_to_sky`: rotation, CD/PC, SIP, every projection, the
    frame); an older backend gets the client's own TAN/SIN/linear conversion,
    without rotation or distortion, and the status bar says so. *Send Source
    Position To* sends the selected catalogue source's RA/Dec. *Send
    Positions of Clicked Pixels/Sources*, off by default, sends every click
    that no tool (region, PV, lasso, probe, measurement, annotation,
    catalogue pick) takes.
  - **The backend's outbound queue no longer loses messages.** `GET
    /v1/samp/pending?lease=true` keeps each message until the client
    acknowledges it (`POST /v1/samp/pending/ack`) once the hub has taken it;
    one the client fetched and failed to send comes back after 60 s, so
    delivery is at least once. Without `lease` the queue drains as before,
    for older clients.
  - New user-guide page, [Working with TOPCAT, Aladin and
    DS9](docs/user/reference/interoperability.md). Spectra
    (`spectrum.load.*`) are not exchanged yet.
- **Quitting cancels a ray-traced render (#149).** A still or movie being
  rendered by the backend (`POST /v1/tasks/volume_render`,
  `/v1/tasks/particle_render`) kept running after the application quit: its
  DELETE was sent from the viewer's destructor, after the event loop had
  ended, and never left, so on a remote or cluster backend the render ran to
  its end. The render task is now held by a handle registered with the quit
  drain (`src/app/RenderTaskHandle.h`; `TaskQuitDrain` gains `QuitCanceller`
  for followers that run on the GUI thread's event loop): on ⌘Q or the Dock's
  *Quit* the drain sends `DELETE /v1/particle_render/{id}` from a thread of
  its own, bounded to 3 s, before the application exits, exactly once; a
  completed still held for regrading is removed the same way. The create now
  runs on a worker, so a create still answering at quit is waited for and its
  render deleted, and no render is created once quitting has begun. The
  render creates had the 5-minute timeout of a task status read (their
  paths look like one), which a quit lets run out; every task create now
  keeps 10 s, checked against the backend's routers. Tests:
  `TestTaskQuitDrain` (fake backend) and `VisIVOQuitExitRender` /
  `VisIVOQuitExitRenderWhileQuitting` (a process of their own, `exit()` while
  the render is polled on the application thread).
- **Cosmology and skeleton fixes from the scientific review (#129).**
  `GET /v1/cosmology/distances` under de Sitter (Ωm = 0, ΩΛ = 1) answered
  HTTP 500 because its age is infinite; a non-finite quantity is now `null`
  and the rest of the answer is kept, on every cosmology route. A request body
  carrying `NaN`/`Infinity` into a field that refuses it now gets its 422
  instead of a 500. `POST /v1/cosmology/distance` names the proper transverse
  scale `scale_kpc_per_arcsec`; `proper_motion_kpc_per_arcsec` is a deprecated
  alias with the same value for one release. The skeleton's
  `persistence_threshold` (an intensity cut, not a topological persistence,
  as the API docs now say) is honoured at 0 and below instead
  of being ignored, and the response echoes the cut applied (a recipe
  recorded by an earlier desktop with a ticked cut ≤ 0 now replays with that
  cut applied). `POST /v1/cosmology/distance` and its batch refuse z above
  10 000, where the integrals returned 0 Mpc. The skeleton's
  smoothing was already normalised over the finite pixels (#140); a test now
  pins that a blank area draws no false void along its edge. The desktop
  reads the new scale field (falling back to the old one), computes de Sitter
  instead of refusing it, and its skeleton tooltips no longer say that blanks
  count as 0 or that cuts ≤ 0 are ignored.

- **Saying when a backend is older than the client.** A backend that predates
  a feature answers its routes with FastAPI's bare `404 {"detail":"Not Found"}`,
  which the ray-traced views showed as it was ("No camera for the ray-traced
  view: Not Found" on a cluster, "Ray-traced view: Not Found" with the local
  backend, the check left on over a black view). They now say *The backend on
  <name> does not have ray-traced views (it is older than this client); update
  it.*, with the backend's name as the status bar gives it, and turn the view
  off. Covered: the camera (`GET /v1/render/{id}/camera`), the grid and the
  particles for the GPU view and the frames without one
  (`/v1/volume_render/grid|preview`, `/v1/particle_render/particles|preview`)
  in the cube and point viewers, and the start of a still or movie
  (`/v1/tasks/volume_render`, `/v1/tasks/particle_render`). A route's own 404
  (an unknown render session, a missing file) is not taken for an old
  backend. The point viewer now shows the ray-traced view only once its
  camera has arrived, as the cube viewer does, so a failed camera request no
  longer puts back the camera of an earlier time the view was on; in both
  viewers only the latest camera request counts. One shared, tested check (`src/app/MissingRoute.h`), which the file
  preview's fallback now uses too.

- **A preview for every file in the file browser (#159, item 3), backend.**
  `POST /v1/files/preview` describes any selected file from its first bytes:
  the HDU summary and header of a FITS file (also `.fits.gz`, read off the
  stream, and `.fz`), the first lines of a text file with the separator and
  column count of a delimited table (sniffed from the content, UTF-8 or
  Latin-1), the `.head` of a VisIVO Binary Table (for a `.bin`, the one beside
  it), the group/dataset tree of an HDF5 file (at most 200 objects, no data
  read), the start of a gzip/bzip2/xz/zip that is not FITS, a hex dump of
  anything else, and the entries of a directory. The file is read at most
  `max_bytes` (16 KiB by default, 64 KiB at most), so it works the same through
  a remote backend.
- **Desktop findings from testing (#159, client).**
  - *SKAVA as an archive.* SKAVA Discovery was a Data Hub tab made at start-up,
    and once closed there was no way back to it. It is now an entry of the Data
    Hub's *Archives* section, beside HiPS and VLKB, and of *Data* and the
    command palette; it opens as a tab on demand, and a closed tab reopens
    with its filters and results.
  - *Open starts on All supported files.* The main *Open…* remembered the type
    last chosen, so a type picked once hid every other kind of file the next
    time. Every entry point (File menu and ⌘O, Data Hub, command palette)
    now goes through one call that starts on *All supported files*; the
    single-purpose opens still remember their last type.
  - *A preview for every file.* The file browser said "Header preview is
    available only for FITS files". It now asks the backend's
    `POST /v1/files/preview` for the start of any file (FITS HDUs and cards,
    the first lines of a text table, a VBT's `.head`, an HDF5 file's tree, a
    folder's contents, type and size otherwise), monospace, with the format
    as a caption and a note when only the start is shown. A reply for a file
    no longer selected is dropped; on an older backend without the route a
    FITS file still shows its header.
  - *Feedback during opens.* Reopening a large CSV from *Recent Datasets* showed
    nothing for a while: the catalogue window reads the table and builds its
    scene before it appears. Every open (Open and Recent, for cubes, images,
    catalogues, VBT tables, velocity fields and HDF5 files, local or remote)
    now shows a busy indicator in the main window's status bar, a moving bar
    with *Opening name…* and a busy cursor, and says *Opened* or *Could not
    open* before any error box. Publication figure, image quality, pixel math,
    mosaic and the vector field's backend divergence show it too, in the
    window that asked. One helper (`BusyStatus`) does it for all of them.
  - *Ray-traced light is not a shape.* In the 3-D catalogue viewer it was the
    last item of *Shape*. It is now a separate **Ray-traced light** check under
    the shape, as in the cube viewer; the shape is kept for when it is cleared,
    and the controls that do not apply to the ray-traced view are greyed out
    rather than hidden. A table not open on the backend clears the check again.
  - *No box behind the colour bar.* The 3-D colour bar (catalogue and cube 3-D
    view, ray-traced overlay) was drawn on a dark box; it is now drawn straight
    on the view like the image and cube viewers' colour bars, with a dark halo
    under its labels, ticks and outline so that it also reads on a white
    background (saved stills included).
  - *Selection marker and deselection.* Selecting a point could show a sphere
    covering much of the view. The marker now starts from the data (the glyph
    it wraps, or a fraction of the mean particle spacing) and is kept to a few
    pixels on screen, re-sized as the camera moves; Esc and *View ▸ Clear
    Selection* deselect, besides a click on empty space.

- **Three small desktop defects (#150).**
  - *Preview statistics.* On a cube opened as a preview (above the
    full-resolution threshold) the Inspector's *3D cube* rows showed Mean and
    RMS as `0`: the preview path passed placeholders for the two numbers the
    strided preview does not measure, and wrote them over the backend's
    full-resolution statistics whenever the preview landed after them (Std,
    Median and Sum, which only the backend fills, were right). The rows now
    show the backend's whole-cube scan once it has answered, and a preview
    refresh or a sub-cube load no longer overwrites it; until it answers,
    Mean and RMS of a preview read `-`, with a tooltip saying they are being
    computed (or that the backend could not compute them), and a camera-ROI
    load no longer puts its own numbers in rows that stand for the whole cube.
  - *Deleted Recent Datasets file.* Reopening an entry whose file had been
    deleted sent the path to the open route, whose supported-type check
    answered "Unsupported file type…". The file is now looked for first (on
    this machine with the local backend, through the backend's classifier
    with a remote one); when it is gone the message says it is not found,
    offers to remove that one entry (*Keep* is the default), and the attempt
    is listed in *Last 5 jobs* as a failed open. A file behind a folder that
    cannot be opened is reported as unreadable, not deleted. SODA cutouts and
    node products are now recorded as living on their SKAVA node (sources
    `soda`, `node`) and are not looked for on the window's backend.
  - *Second launch with a path.* A second launch started its own instance
    when its only paths did not exist (they were not counted as files to hand
    over), and whenever it ran with another `$TMPDIR` than the running
    instance (the lock and the socket were looked for in the temporary
    folder, which a terminal, a script or a tool may set differently): the
    lock and the socket now live in the per-user folder macOS assigns
    (on Linux `/run/user/<uid>`, else a private `/tmp/visivo-va-<uid>`,
    whether or not `$XDG_RUNTIME_DIR` is set), and missing paths are handed
    over too,
    reported and listed in *Last 5 jobs* by the running instance. A window on
    a remote backend or a cluster used to take no part in the hand-over; there
    is now one seat per backend, so a second launch with the same `--backend`
    URL or `--connect-cluster` profile hands its paths to that window, while a
    launch on another backend (or on the local one) still starts its own
    instance rather than being merged into one on a different backend.

- **Tab- and semicolon-separated catalogues (#155).** The classifier took a
  text table separated by commas, tabs or semicolons as a catalogue, but the
  3-D catalogue viewer, the catalogue overlays and the SAMP table export then
  read it with a comma-only reader, so a `.tsv` opened as one column or failed
  with no useful message. One reader (`backend/app/text_table.py`) now serves
  all of them and the classifier: the separator is judged on the same first
  8 KB the classifier looks at, so what is called a catalogue is read with the
  separator that made it one. Quoted fields may contain any separator; blank
  lines and `#` comment lines are skipped, also between rows, except that a
  header written as a comment (`#id,ra,dec` above the first row) is the header
  and a `#` line with the table's field count is a row (a source named `#S5`);
  a semicolon table with decimal commas in two columns or more reads as
  numbers; a comma file with uneven rows opens as it always did; and a text
  file that is not a table is refused with a message saying so. The
  classifier no longer strips the leading whitespace of the text it judges, so
  a table whose header starts with a tab (a pandas index column) is a
  catalogue for both. `.tsv` is listed again in the file browser,
  under *Catalogues* and under *Delimited text tables* (formerly
  *Comma-separated tables*), where the HiPS catalogue overlay starts.
  *Load Catalogue Overlay* in the image and cube viewers, which reads the file
  in the client, sent `.csv` to its table reader and every other name to the
  DS9 region reader, so a `.tsv` found "no supported entries". It now decides
  by content with the same rule (`src/gui/DelimitedText.h`): a `.reg` file is
  regions; a file whose first lines make a comma, tab or semicolon table is
  that table, whatever its name, with the usual RA/DEC columns (unless every
  one of those lines is a region statement such as `fk5;point(…)`); a file
  that is no table but looks like DS9 is regions; and a `.csv` or `.tsv` that
  is neither is refused with a message saying why instead of being tried as
  regions. Fields follow the csv rules the backend reads with (a `"` opens a
  quoted field only at the start of a field, so `3"` is three arcseconds),
  lines may end in a lone `\r`, and comment lines (and a `#` header or `#`
  row), decimal commas (column by column) and uneven comma rows are handled
  as in the backend. Both file pickers now list `.tsv` and
  `.txt` beside `.csv`.
- **A file-type drop-down in the file browser (#153).** The backend's file
  browser, used by *Open…* with the local backend as well as a remote one, had
  a single *FITS only* checkbox from when the application opened only FITS;
  callers that wanted another kind relabelled it, and their six lists of
  extensions had drifted apart (the Stokes companions missed `.fz`). It is now
  a **File type** drop-down beside *Cancel* and *Open*, as in the native
  dialogs: *All supported files*, *FITS images and cubes* (`.fits .fit .fts`,
  their `.gz`, `.fz`), *Catalogues* (`.csv .txt .vot .votable .xml .tbl
  .speck`, FITS tables), *VisIVO Binary Tables* (`.bin.head .head .bin`),
  *HDF5* (`.h5 .hdf5 .hdf .bfdata`) and *All files*. The lists come from one
  table in the client (`src/app/SupportedFormats.h`), following what the
  backend classifies and opens. Folders are always listed; hidden files and
  folders such as `.DS_Store` only under *All files*. Each entry that opens
  one kind of file starts on that kind (velocity field, Stokes companions,
  image layer, catalogue, galaxy catalogue overlay, VBT, AREPO snapshot, HiPS
  catalogue overlay) and remembers the type chosen last. The title says what
  the browser opens and on which backend (*Open Dataset — Backend: Local*, or
  the cluster's name), instead of "Browse Remote FITS Files".

## 1.0.12 (2026-11-09)

- **Small desktop fixes from the GUI tests (#133).**
  - *Live spectrum on a preview.* On a cube above the full-resolution
    threshold the live spectrum under the cursor stayed empty and *Pin
    Spectrum* greyed out: the curve was read out of the decimated preview at
    the slice's full-resolution pixel, outside the preview's extent for most
    of the image, and from the wrong line of sight in its lower-left corner.
    The line of sight is now asked of the backend (`/v1/spectral/probe`),
    asynchronously, one request at a time with only the latest pixel queued,
    and a reply for a pixel the cursor has left is dropped. A pick in the 3-D
    view of a preview is converted to the cube's voxels (preview voxel i is
    the cube's i × stride), and its marker stays on that voxel when the full
    resolution replaces the preview.
  - *Galactic latitude axis.* The 2-D views read every tick of both axes on
    the image diagonal. On HCG 44 shown in Galactic coordinates the latitude
    axis therefore printed the latitude of points far to the right of it
    (54.59 at the top to 55.54 at the bottom, where astropy gives 56.02 and
    55.58 along the left edge), against a hover readout that is right at the
    reference pixel and, measured against astropy over the field, off by up
    to 0.07° in b and 0.09° in l towards the corners (the viewer's WCS is
    linear per axis and ignores the NCP projection; not changed here). Each
    axis is now read along its own edge, in the cube's slice and moment
    panes, the image viewer and the pane views; the same linear WCS applies
    to the labels.
  - *Inspector statistics.* The 3-D cube's Min, Max, Mean and RMS lost their
    left side ("00124432 JY/BEAM" for "-0.00124432 JY/BEAM"): the read-only
    fields kept the width of 17 characters and scrolled a longer value to its
    end. They are now sized to their text.
  - *⌘W* (Ctrl+W, Ctrl+F4) closes the cube window and every other viewer
    window, as its close button does.
  - *Quit during a long task.* The moment, moment FITS export and moment-map
    power spectrum / skeleton progress sheets were window-modal, which on
    macOS greys out the application menu: Quit did nothing until the task
    ended. Like the decompression window (#57) they are now non-modal tool
    windows, and quitting cancels the task on the backend. Every quit path
    (the Quit menu and Cmd+Q, the Dock) cancels every followed task and waits
    for its worker while the application still exists (as long as the
    cancellation takes, three seconds at most for one sent by the quit; no
    new task is started meanwhile):
    a worker left for the application's destructor sent its DELETE with no
    event loop to run it, and the exit hung. The Dock's Quit now asks "Do you
    want to exit?" as the Quit menu does: it used to close every window
    first, and a cube computing a moment, which defers its close, cancelled
    the whole quit after its moment had been stopped. The moment's progress window
    belongs to the cube window, so closing the Moment dialog no longer takes
    its Cancel away.
  - *Last 5 jobs.* A failed open is answered by a message box, and the Data
    Hub does not poll while a dialog is up: closing the box left the failure
    out of the list until the next poll, up to four seconds later. The list is
    now refreshed as soon as an open returns. Failed opens read "1ms" because
    the backend times only its `datasets/open` request, which refuses a bad
    file at once. The client now records its own opens (in memory) and the
    panel shows an open's end-to-end time, from the request to the viewer,
    the error or the cancellation, matched to the backend's job by time, with
    the backend's part in the tooltip. Opens refused before reaching the
    backend (file not found, unsupported, backend unreachable) are listed as
    failed entries too, as is a path given on the command line at launch
    that is not a file on this machine.
- **Imported regions are moved between sky frames.** A region was handed to
  the image's WCS in whatever frame the file used, so a galactic circle at
  (l, b) = (0, 0) on an FK5 map centred on the Galactic centre came back at
  [NaN, NaN] instead of the centre pixel [32, 32], and an explicit FK5 to
  galactic conversion left both frame and coordinates as they were. Positions
  now go through astropy from the region's frame to the image's (and to any
  requested sky frame, with no dataset needed for sky to sky), and ellipse
  and box angles turn with the frame: by 58.6° between FK5 and galactic at
  the Galactic centre, and with the pixel grid's rotation, mirror,
  unequal scales and skew. `fk4` (B1950) and `ecliptic` are new frames; CRTF
  `B1950`, read as J2000 before, is FK4, and `global coord=` is honoured. A
  region off the WCS projection is a 422 instead of NaN.
- **Each region size keeps its own unit.** `ellipse(10,20,1',30",0)` had
  semi-axes 1 and 30 arcmin (the second size took the first's unit, a factor
  of 60); it is now 1 and 0.5 arcmin, and the same holds for boxes, annuli
  and CRTF. Pixel sizes in a sky frame (`6i`) and angular sizes in the image
  frame (`10"`) are read and converted; a region mixing the two is refused.
- **ds9 files written in degrees reimport.** The exporter wrote `0.01d` and
  the parser rejected it ("Cannot parse size token"); every ds9 suffix (`d`,
  `r`, `p`, `i`, `'`, `"`), `fk5;circle(...)` on one line and exponents such
  as `1e-05` are now read. Export then import is exact to 10⁻⁹ for all six
  shapes in every frame and unit, in both formats; positions are written
  with 12 significant digits (6 before: an RA above 100° was rounded to 0.001°, up to 1.8").

- **PSRFITS and HDF5 dynamic spectra open again.** Both converters wrote a
  `→` into the sidecar's `ORIGIN` card, which astropy refuses (FITS values
  are ASCII), so every conversion failed before writing the file. The cards
  are ASCII now, and a test scans the backend for non-ASCII literals written
  to any FITS header.
- **PSRFITS samples are converted to physical values.** The converter used
  `DATA` as stored; it now applies `DATA × DAT_SCL + DAT_OFFS` per row,
  channel and polarisation (`(DATA − ZERO_OFF) × DAT_SCL + DAT_OFFS` for
  search data), so a sample of 10 with scale 2 and offset 100 reads 120, not
  10. Channels with a zero `DAT_WTS` weight become NaN, which the averages,
  the pulse profile and the RFI mask already treat as flagged; Stokes I is
  `AA + BB` for `AABB`/`AABBCRCI` data instead of `AA` alone.
- **PSRFITS layout comes from the headers.** Fold or search is read from
  `OBS_MODE` and the row shape from `NBIN`, `NCHAN`, `NPOL`, `NSBLK` and
  `NBITS`, instead of guessed from which axis has length 1, 2 or 4. A search
  file of 2 sub-integrations × 16 samples × 1 polarisation × 3 channels was
  refused (`Unrecognised PSRFITS DATA shape: (2, 16, 1, 3)`) and now gives 32
  time samples of `TBIN`; a search row of 2 samples × 1 pol × 2 channels was
  read as a folded row and gave one wrong pixel. 1-, 2- and 4-bit packed
  search samples are unpacked and `SIGNINT = 1` samples read as signed
  (byte 255 is −1); other widths, or an `NBITS` that disagrees with the
  stored type, are refused by name. A folded file's time step is its
  `TSUBINT` (10 s in the test file), not `TBIN × NBIN` (0.002 s, one pulse
  period). Rows are placed by `OFFS_SUB`, so times count from the start of
  the observation and a dropped sub-integration is a blank column: rows
  centred at 5 s and 25 s used to become two adjacent columns from 0 s.
- **Folding and dedispersion respect a decreasing time axis.** Both tools
  took `|CDELT1|`, so the same observation stored backwards folded to
  `[0, 0, 1, 0]` instead of `[1, 0, 0, 0]` and was dedispersed in the wrong
  direction; sample times and dispersion shifts now keep the sign of
  `CDELT1`.
- **Pixel Math reprojects maps that are on different sky grids**, not only
  maps of different size. Two 64×64 maps of the same source, one with its grid
  shifted by 4 pixels, used to be subtracted pixel by pixel (residual 0.86 of
  the peak); B is now reprojected onto A's grid (`reproject_interp`,
  bilinear, as `/v1/image/reproject` does at order 1) and the residual is 0.
  Maps whose WCS agree within 0.01 pixel are combined exactly as before. The
  response says so in `info.reprojected` and the output carries a `HISTORY`
  card. A map with a sky WCS and one without are refused instead of combined
  blindly, and so is a map whose sky WCS cannot be read. SIP cubes keep their
  sky WCS when loaded (astropy refuses SIP on a 3-D header, and they used to
  look WCS-less), and lookup-table distortions are read and carried into the
  output.
- **A spectral index from two negative fluxes is now blank.** Pixel Math's
  `spectral_index` took the log of the ratio, so −2 and −1 at 2 and 1 GHz gave
  α = 1; α is now NaN unless both fluxes are finite and positive, and equal
  frequencies are refused.
- **Regridding keeps SIP astrometry.** The ×f block average now rescales the
  SIP coefficients (`A`/`B`/`AP`/`BP` by f^(p+q−1)): on a cubic SIP, block
  centres were 0.44 pixel off at ×2 and 0.61 at ×4, now under 10⁻³.
- **Image Quality flags perfectly uniform stripes.** An image of pure
  horizontal bands had `striping_metric` 0 and no `striping` flag, because one
  of the two variances was zero; it is now the metric's ceiling, 10⁶ (all
  ratios are capped there), and flagged. A flat image stays 0.
- **Cached products follow the file on disk.** Moment, PV, isosurface and
  line-width products (and Export Moment as FITS) were cached by path and
  parameters only, so a cube replaced or rewritten under the same name came
  back with the old values and `cache_hit: true`. The cache key now carries
  the file's version (device, inode, size, modification and change times, and
  a VBT's `.head`); the cube statistics, catalogue overlay and ray-traced
  preview caches use the same version.
- **Weighted spectral stacking ignores blank channels correctly.** The
  weights were normalised once over all cubes, so a channel blank in one cube
  was pulled towards zero (equal weights, values [1, NaN] gave 0.5) and a
  channel blank in every cube came out as 0. Each channel is now divided by
  the weights of the cubes that have a value there, and a channel without any
  is NaN. Explicit weights must be one per cube, finite, non-negative and not
  all zero (a list of the wrong length used to fall back to automatic
  weights silently).
- **3-D masks of cubes stored in a FITS extension.** Box masking and the
  Kinematic Lasso mask writers edited the primary HDU of the copy, so a file
  with an empty primary and the cube in `DATA_EXT` failed with "3D masking
  requires a 3D cube dataset". They now mask the HDU the dataset reads.
- **SAMP: VisIVO receives, and links rows with TOPCAT** (#130, steps 1, 2 and
  6). VisIVO is now a callable SAMP client: a loopback XML-RPC endpoint, run
  with the hub traffic on a thread of its own, takes tables, images, sky
  positions, row highlights and row selections, and answers calls once the
  data opened or failed. TOPCAT lists VisIVO as a target. A received file is
  downloaded by the client and staged with `/v1/samp/upload-file`, so remote
  backends work; `/v1/samp/import-url` now uses the guarded fetch. Rows are
  linked both ways by their place in the original table (new `row_index` in
  `/v1/catalogue/query`, new `table_id` in `/v1/samp/send-catalogue`). The
  SAMP menu shows whether VisIVO is connected and receiving, and a failed
  callback or subscription is reported in the status bar and Diagnostics.
  Sending a file is now a SAMP call: VisIVO reports what each tool answered
  instead of assuming success. Staging runs off the backend's event loop
  (`deliver`, `rows`, `size_bytes` on `/v1/samp/send-*`), and a converted
  table is a BINARY2 VOTable. A single click now selects a source in the 3-D
  catalogue view (it needed a double-click), and its first page of rows knows
  the table's total, so *Load more* appears. A received table is shown under
  the sender's name (title, path bar, Session Data, Inspector) and, being a
  temporary copy, is not added to Recent Datasets. Before staging a file
  VisIVO asks the hub whether any tool takes it (`getSubscribedClients`), and
  reports answers under the name actually sent. A click highlights the row in
  the table VisIVO received and in every copy it sent back. Unnamed sources
  and the table's row header use the original table's row number, also after
  *Load more*, and the table scrolls to the selected row. Connect with no hub
  running, or a hub going away, leaves VisIVO waiting and retrying every few
  seconds until one runs (Disconnect stops it). Received images get the same
  naming and Recent Datasets treatment as tables. Repeated peer lists are no
  longer logged twice. SAMP connect no longer logs two 401 warnings (a stale
  settings token was used instead of the local backend's token file).
- **Compressed FITS open directly** (#57). Gzipped (`.fits.gz`) and
  tile-compressed (fpack, `.fz`) images and cubes open like their uncompressed
  versions: the first open decompresses the file once into the workspace cache
  (`VISIVO_DECOMPRESS_CACHE_DIR`, capped by `VISIVO_DECOMPRESS_CACHE_MAX_BYTES`),
  and every viewer, moment, spectrum, SODA cutout and velocity field reads that
  copy. A large file is decompressed as a task with progress and cancellation
  (`POST /v1/tasks/decompress`); a truncated or damaged file is refused with
  its reason. Recent files and provenance keep the original path.
- **Region flux on multi-beam cubes.** Region statistics now divide by the
  selected channel's beam from a CASA `BEAMS` table instead of the
  primary-header beam (a 4" channel beam under a 2" header beam returned a
  flux 4x too large), and give a flux when only the table defines the beam.
- **Reprojection keeps unit and beam.** A reprojected image now carries the
  source's `BUNIT`, `BTYPE` and beam (`BMAJ`/`BMIN`/`BPA`), so a Jy/beam map
  stays measurable; the target WCS is never overridden. A 4-D cube is
  reprojected as one plane, as documented.
- **Skeleton and void smoothing respects blanks.** Pre-smoothing is normalised
  over the finite pixels and NaN pixels stay invalid; before, an unobserved
  area was filled with 0 and `void` mode traced false voids inside it.
- **Power spectrum and skeleton read one plane.** Only the selected plane is
  cast to float64; peak memory for a 128x128 plane went from 17 MiB on a
  128-channel cube to 1 MiB, the same as on a 2-channel one.
- **Photometry and polarisation no longer return wrong numbers silently**
  (#137). Aperture photometry and the 2-D Gaussian fit find a 4-D cube's
  spectral and Stokes axes from the header and measure Stokes I of the
  requested channel (a (spectral, Stokes, y, x) cube used to give a Stokes
  plane of the first frequency; a multi-plane Stokes axis without I is now
  refused, and a single-plane Q, U or V file is measured as labelled), and
  report `resolved_channel` and `stokes`.
  Their ICRS RA/Dec are converted to the image's frame, so Galactic and FK4
  images work. Polarised intensity/angle and RM synthesis compare the Q and U
  pixel → sky mapping, refusing a pair rotated by `PC`/`CD` and accepting the
  same grid written either way; PI/PA refuses a channel that U does not have
  or that sits at a different frequency in U.
- **Faster out-of-core moment maps** (#116, #117, #119). Large cubes are
  read with explicit plane reads and read-ahead, and the number of worker
  threads is chosen from the CPUs and the memory budget instead of a fixed
  four. On a PLEIADI-GPU node M0, M1 and M2 on the dask path are 1.6 to 2.6
  times faster, with the same maps. Export Moment as FITS now uses the same
  out-of-core path as the moment itself. Measurements are in
  `benchmark/RESULTS.md`.

## 1.0.11 (2026-11-06)

- **Linux: the release opens again** (PR #131). The Linux AppImage crashed
  at start, inside QtWebEngine, when run from its FUSE mount (Ubuntu 22.04
  and 24.04, releases up to 1.0.10). The Linux package now holds the
  application in `./app` with a launcher: extract the tarball and run
  `./VisIVOVisualAnalytics`. It no longer needs `libfuse2`. The VLKB
  panoramic view is loaded when its tab is first shown, so a web-engine
  failure can no longer keep the application from opening, and each release
  now starts the packaged client before it is published.
- **SODA `BAND` on MeerKAT sub-band cubes** (#115). Obit MFImage cubes with a
  `SPECLNMF` spectral axis (the MeerKAT Milky Way Bulge and MGCLS releases)
  now accept `BAND`: it returns the sub-bands whose centre frequency
  (`FREQnnnn`) falls in the interval, and 204 when the interval holds none.
  The cutout's header lists the frequencies of the planes it holds, as a
  standard `FREQ` axis when they are evenly spaced, and the DataLink
  descriptor advertises the cube's `BAND` range.
- **One VLKB service URL for queries and batch cutouts** (#76). With
  `VISIVO_VLKB_URL` unset, the TAP query composer and the multi-cutout batch
  now both use the public VLKB at `https://vlkb.ia2.inaf.it`; the batch used to
  answer 503 ("No VLKB service configured") and the query used
  `https://vlkb.ia2.inaf.it/vlkb`, where the service answers 404. A request's
  own `service_url` still wins, then the variable. The rule lives in
  `app/vlkb_service.py`.
- **Self-hosted copilot: no silent `gpt-4o`, and the environment URL is
  checked** (#75). With `VISIVO_LLM_BASE_URL` set and no
  `VISIVO_ASSISTANT_MODEL`, the backend asks the server for its models at the
  first question and uses the only one; with none or several it answers which
  names the server serves and which variable to set. `VISIVO_LLM_BASE_URL` now
  gets the client URL's checks (http(s), no credentials, no query or
  fragment); a value that fails them keeps the copilot off with the reason in
  its answers and in `/v1/assistant/status` (`problem`), and is never
  contacted, while the rest of the backend starts as usual.
- **The desktop says why the copilot is off** (#75 follow-up). When the
  backend reports a `problem` (a self-hosted server with no or several
  models, a refused base URL), the copilot panel shows it above the
  conversation and Settings ▸ Scientific Copilot shows it under the provider
  fields, in place of the generic "No LLM provider is configured" hint. It
  goes once the backend stops reporting it, for example after a model is set.
  A backend without the field shows what it showed before.
- **The desktop keeps the server's copilot configuration by default.**
  Settings ▸ Scientific Copilot has a new first choice, "Use the server's
  configuration", and it is the default: the desktop no longer replaces what
  the backend's operator configured through `VISIVO_ASSISTANT_PROVIDER`,
  `VISIVO_LLM_BASE_URL` and `VISIVO_ASSISTANT_MODEL`, and a refused
  `VISIVO_LLM_BASE_URL` now reaches the user. Claude, ChatGPT, Your server and
  Off still replace it for the user's session. A "None" saved by an earlier
  release reads as the server's configuration, or as Off when a key or URL
  was saved with it. `POST /v1/assistant/config` accepts `reset: true`, which
  returns the session to the environment's configuration. The panel's status
  line says which configuration is active, e.g. "Provider: server's
  configuration (self-hosted, model qwen) · ready".

- **Cosmology tools in the interface** (#29). Every cosmology route of the
  backend now has a desktop entry or a stated reason:
  - **Tools ▸ Cosmology Calculator** (main window and 3-D catalogue viewer):
    one or many redshifts under Planck18, Planck15, Planck13, WMAP9 or a custom
    ΛCDM (H₀, Ωm, ΩΛ; flat by default, and said in words when it is not).
    Comoving, luminosity and angular-diameter distances, lookback time, age and
    kpc per arcsecond, all from the backend; copy, or export as CSV. The
    custom-model route `GET /v1/cosmology/distances` has its client binding.
  - The 3-D catalogue viewer's **Model** selector gains **Custom**, the model
    set in the calculator; the status line names the model the sources were
    placed with.
  - **Angular Power Spectrum** and **Skeleton / Voids** on 2-D images
    (Tools ▸ Structure) and on a cube's moment map (Tools ▸ Maps): P(ℓ) on log
    axes with its fitted slope, the skeleton as an overlay or a mask map, each
    a product with its replay record. Until now only the Copilot reached them.
  See the user guide page *Cosmology tools*.
- **Truncated FITS files are refused by name** (#118). Opening a FITS file
  shorter than its headers declare now fails at once with "The file … is
  truncated: 697.9 GB on disk, 961.4 GB declared (5644 of 7776 planes
  present).", instead of "buffer is too small" at the first read. The check
  reads headers only, covers extensions and tile-compressed HDUs, and is the
  same on the local and remote backends: HTTP 422 from the open routes and the
  node cutout, a 422 `Error:` from SODA, `valid: false` from the filter and
  velocity routes. The desktop shows the backend's message for a refused open
  instead of an HTTP status phrase. A file cut only inside its final padding
  block still opens.

## 1.0.10 (2026-11-06)

- **Suggested SoFiA-2 parameters** (#64). The cube viewer's SoFiA-2 dialog
  now starts from parameters suggested from the cube itself, each with the
  reason it has its value. The backend reads the cube once on a sample (about
  10 s on a 44 GB cube) and measures:
  - the noise as SoFiA reads it;
  - the beam;
  - the rest-frame channel width;
  - the channel-to-channel noise correlation;
  - continuum residuals and the memory SoFiA needs.

  It asks only when the data type or the line widths are ambiguous. Values
  stay editable, and parameters can be added, each with SoFiA's default
  shown. The dialog used to send parameter names SoFiA-2 rejects and could
  not run; it now runs SoFiA as a backend task and opens the mask in MIP. The
  backend checks every value as SoFiA reads it, since SoFiA itself checks
  none: `bogus` for a statistic used to run silently with another one. A run
  with no sources left is an empty result, not a failure. On the held-out
  SKA SDC2 development cube, scored with the challenge's own scorer, the
  suggestion passed every criterion fixed before the data
  (`validation/sofia_suggest_spec.md`, `validation/out/sofia_suggest/RESULTS.md`).
- **Remote views wait for a rendering slot** (#4). When a backend already
  renders as many views as `VISIVO_RENDER_MAX_SESSIONS` allows, a new
  remote cube, point or catalogue view waits in a queue instead of being
  refused. The view shows its place in the queue, and "Give up place" leaves
  it. Places are served in order and fairly across users. A view that stops
  waiting, or whose window closes, gives its place back. While others wait,
  a view nobody is connected to frees its slot after a grace period.
- **POL in the SODA service, and DataLink links** (#7). SODA cutouts accept
  `POL` (Stokes I, Q, U, V and the rest, several at once). `/soda/links`
  answers a DataLink request with service descriptors whose BAND, TIME and
  POL ranges come from the dataset, so TOPCAT and pyvo offer the cutout form
  directly.
- **Long moments and PV diagrams follow their task** (#3). Moment maps,
  Export Moment as FITS (now a task too: `POST /v1/tasks/moment_fits`) and
  PV diagrams are followed until they end, with no time limit on the
  desktop. The client used to give up after 30 s and start the same
  computation again synchronously. Cancel stops the task on the backend. A
  PV whose path is edited while it runs is replaced by the newest path, and
  closing the cube window stops a PV under way.
- **Moment 0 on large cubes blanks empty lines of sight** (#3). Above
  512 MB a moment is computed out of core in blocks, and there a masked M0
  reported 0 where no voxel passed the threshold; it is now blank, as on
  smaller cubes. Measured on the SDC2 development cube: 707 of 1920 pixels of
  a 3-sigma M0 over 160 channels changed from 0 to blank.
- **Out-of-core moments stay within memory on SKA-size planes** (#3). The
  block-wise moment used for large ranges read a 6082² plane (148 MB) as one
  block. Its temporaries and partial sums then reached 14 GB on four
  threads, and M1 and M2 of a 450 GB cube failed under a 16 GB cap. Planes
  larger than `VISIVO_MOMENT_CHUNK_BYTES` are now read in bands of rows, and
  the centroid map of M2 and up is split the same way. The maps are
  bit-identical.
- **Moment and PV tasks have no time limit** (#3). The 900 s ceiling
  (`VISIVO_HEAVY_TIMEOUT_S`) now applies only to synchronous requests, and
  their 504 points to the task routes. Before, a moment task on an SKA-size
  cube failed at 900 s while its worker ran on. `VISIVO_TASK_TIMEOUT_S` sets a
  ceiling for tasks if wanted. Cancelling a moment task now stops the
  block-wise computation used above 512 MB within one block; before, it ran
  to its end.
- **Out-of-core moment benchmark for HPC nodes** (#3):
  `benchmark/moment_ooc_bench.py` and `benchmark/remote/run_hpc_moment_bench.sh`
  time M0, M1 and M2 under a memory cap on SLURM/Apptainer or any Linux host,
  and check the streamed and block-wise maps against the in-memory ones.

## 1.0.9 (2026-11-05)

- **Ray-traced particles** (#101). A point table can be drawn as a
  continuous medium: each particle is a Gaussian kernel the size of its
  smoothing length, and along each ray the kernels emit and, optionally,
  absorb, with the light kept in floating point and graded by a tone curve
  (Dolag et al. 2008). Two styles: *3-D light* in perspective, and a
  *Projected map* of the column density, coloured by density, a column or
  the local velocity dispersion. The view is drawn on the desktop's GPU and
  stays interactive on millions of particles; stills up to 8K, orbit movies
  and floating-point FITS of the light are rendered by the backend. The
  3-D volume view also gains gradient shading and ambient occlusion.
- **Ray-traced volumes** (#106). A cube can be drawn as light in the same
  way, with *Ray-traced light* in the cube viewer's *Display, 3D* section:
  faint diffuse emission and bright cores together, with no opacity curve to
  tune. The colour can come from a second quantity: another field of a VBT
  volume, or, for a spectral cube, each channel's velocity, so that a
  projected map seen along the spectrum is the intensity-weighted mean
  velocity. Values below the threshold emit nothing, so a radio cube's noise
  does not veil the source. On a remote backend the grid is gzipped (a
  WALLABY grid through a tunnel: 34 MiB in 8 s became 0.4 MiB in 0.4 s), and
  a desktop without a GPU view gets frames drawn by the backend.
- **VBT volumes open as cubes** (#83). Each field of a VisIVO Binary Table
  volume is read in place and opens in the cube viewer, locally and on any
  backend, with every tool that applies to a cube whose third axis is
  spatial. The 3-D view gains a colour bar, a scale chosen in the LUT
  editor (Linear, Log, Sqrt, Square, Power), and the share of voxels above
  the threshold; the isosurface is bounded (a 512³ field in 1-2 s instead of
  200 s). Log colour tables were drawn linearly and are now log-spaced.
- **Point tables and sky catalogues drawn on the backend** (#83). VBT point
  tables open in the 3-D catalogue viewer, which gains Gaussian splats,
  named colour maps, the LUT editor and the colour bar. A table or
  catalogue larger than what the window loads can be drawn on a backend
  that renders server-side (*View ▸ Rendering*: Auto, Local, Remote). Sky
  catalogues are placed there exactly as the desktop places them (frame,
  distance convention, cosmology).
- **Command-line datasets on remote backends** (#108). A path given after
  `--backend` or `--connect-cluster` is the backend's and is opened there;
  it was dropped because it did not exist on the local machine. A path the
  backend does not find is reported as such, and missing local paths are
  reported in a warning.
- **Faster exact region statistics** (#99). The exact median and MAD of a
  large region take three passes instead of five, with the same results: a
  1.1 billion-pixel box on PLEIADI went from 94 s to 50 s of computation.
  The local copy of the region is no longer written to a temporary directory
  held in memory (tmpfs) on a cluster.
- **The sign-in is kept on Linux** (#56). The Linux release is built with
  libsecret, so the VLKB sign-in survives a restart through the Secret
  Service; without one the client asks for the login, as before.
- **Backends started by the desktop exit with it**, instead of being left
  running after a crash. Values written into a SLURM job script are quoted
  and validated.

## 1.0.8 (2026-11-02)

- **2-D images larger than memory** (#85). An image above
  `VISIVO_IMAGE_PYRAMID_BYTES` (256 MiB as float32) gets an averaged tile
  pyramid, built out of core in the background by the backend, local or on a
  cluster. Until it is ready the tiles are sampled from the file as before;
  then the view reloads, averaged, without moving the camera. The data-state
  panel shows the build's progress and says what a displayed pixel is ("each
  pixel the mean of N×N", or "sampled: 1 pixel in N×N"), and so does the
  cursor readout. On a 16 GiB image the build takes under a minute with 8
  processes, and a tile comes in about 27 ms instead of 100.
- **Region statistics from the full-resolution data** (#95). Below full
  resolution, or when a region reaches beyond the pixels loaded, the
  statistics of a box, circle, ellipse, annulus or polygon are computed by
  the backend on the file, out of core and exactly (median and MAD
  included), instead of on the displayed block means or samples. The dialog
  says what they were computed on, and the live readout says when they are
  being computed. A region of 1.1 billion pixels takes about 25 s on a
  laptop and 100 s on PLEIADI (BeeGFS), in about 1 GB of memory; its values
  are copied once to local disk (`VISIVO_REGION_SPILL_DIR`) so that the file
  is read only once.
- **Readable region readout.** The live Σ / μ box over the image takes its
  background from the theme: in the light theme it was dark text on black.
  Pixel counts in the statistics are grouped by thousands.
- **Cluster jobs that fail at start-up are reported.** The SLURM launchers
  stop at once with the job's state and the tail of its log, instead of
  waiting five minutes and saying that no node was assigned.

## 1.0.7 (2026-10-29)

- **The local token stays local.** The token in `VISIVO_TOKEN` or
  `~/.visivo_token` belongs to the local backend, the one set in Settings. It
  was also sent to any other backend on this machine (another port), and
  used as the retry after a `401` from any backend, remote ones included.
  Now only the configured local backend receives it; every other backend
  keeps the token it was registered with.
- **Large cubes on a machine with little memory.** The size above which a
  cube opens as a preview, with full resolution on request, is 4 GiB or a
  quarter of the backend's memory (its container's limit, or the machine's)
  when that is less, so an 8 GB machine no longer runs out of memory loading
  a 3 GB cube at full resolution. `VISIVO_FULL_RES_THRESHOLD_BYTES` still
  sets it outright.
- **Moment maps follow the free memory.** A channel range is integrated in
  memory only when it is below `VISIVO_MOMENT_STREAM_BYTES` (2 GiB) and
  twelve times its size is free; otherwise it is streamed from disk, in slabs
  of at most `VISIVO_MOMENT_CHUNK_BYTES` (64 MiB) rather than a fixed number
  of channels, so wide planes no longer exhaust a small machine.
- **Credits.** The About dialog and the backend's API page name VisIVOLab at
  INAF - Osservatorio Astrofisico di Catania, with links to the source code
  and the documentation.

## 1.0.6 (2026-10-27)

- **VLKB cutouts for a source table** (*Data ▸ VLKB Cutouts for a Source
  Table…*), the legacy client's *Load User Table* brought back: a table of
  sources (id, l, b) is searched source by source, the Images and Cubes tabs
  preview which surveys cover each source (green, yellow, red), and the ticked
  sources and products go as one asynchronous archive job. Beyond the legacy:
  comma-, semicolon- and space-separated tables and `#` comments, drag and
  drop, All/None ticks, a coverage legend, a progress bar with Stop, and a
  live count of the cutouts that will be requested.
- **VLKB sign-in works again.** `AuthKeys.h` was committed with empty
  endpoints, so *Sign in* did nothing. The IA2 endpoints are now CMake
  defaults and the client credentials come from `VISIVO_VLKB_CLIENT_ID` /
  `VISIVO_VLKB_CLIENT_SECRET` (release: repository secrets); a build without
  them says sign-in is not available. The login page opens above the Settings
  dialog instead of behind it.
- **The VLKB sign-in survives a restart.** The refresh token is kept in the
  system's secure store (macOS Keychain, Windows Credential Manager, libsecret
  on Linux when installed), never in the settings file; at start the session
  is renewed silently. A token the SSO refuses is forgotten; an SSO that cannot
  be reached is retried at the next start; *Sign out* removes it.
- **The VLKB batch window.** *Download* keeps the cutouts without opening them
  (*Show folder* reveals them); *Open…* opens them with the images of each
  source as layers of one viewer and each cube in its own window, asking first
  above twelve files. *Abort job* stops the job on the archive, and closing the
  window while it runs asks whether to stop it or leave it running. The status
  shows the elapsed time (the archive reports a phase, not a progress). The
  results no longer include the archive's `.tar.gz` and its `response_*.json`,
  which were offered to the viewers and failed with "Unsupported file type".

## 1.0.5 (2026-10-26)

- **New-version notice.** Once a day at startup the client asks GitHub for the
  latest release and, when a newer one is out, offers to open its download
  page (*Download…*, *Skip This Version*, *Later*). *Help ▸ Check for
  Updates…* asks on demand and always answers. The startup check can be
  switched off in *Settings ▸ UI*; the request tells GitHub only the user's IP
  address and the version they run.
- **Velocity fields reopen from Recent Datasets.** They are now recorded in the
  list and reopen in the vector-field viewer. An older entry that had recorded
  a velocity field as an image no longer opens a blank image viewer: cube and
  image entries are re-identified when reopened.
- **Moment maps of large cubes are out-of-core in fact, not only in name.**
  The dask path handed the memory-mapped cube to `dask.array.from_array`,
  which copies an ndarray before chunking it: the whole selected channel range
  was read into memory. A service capped at 8 GB was killed computing a masked
  M0 of an 8 GB cube. The cube is now read block by block from the file, blocks
  are sized in bytes (`VISIVO_MOMENT_CHUNK_BYTES`, 64 MB by default) and the
  moments that need the centroid first (M1 to M5) are computed in two passes
  instead of keeping the first pass's blocks. Results are unchanged. A file
  replaced on disk during the computation is reported instead of read half old,
  half new.
- **Basins and full-resolution regions do not freeze the window.** In the
  velocity-field viewer both are computed in the background under the same
  progress sheet as the other analysis tools, instead of a blocking wait
  cursor.

## 1.0.4 (2026-10-26)

- **Left dock no longer clipped.** The cube viewer's sidebar sized itself to
  the widest page of its *Display* section, hidden ones included, so the 2-D
  page (266 px) pushed the 3-D controls past the 272 px dock and Volume,
  MinIP and the threshold field were cut on the right. Only the page shown
  counts now (content 234 px).
- **Channel strip.** The slider takes the width of the strip; the spectral
  readout takes only what its value needs (compacting to GHz/MHz in a narrow
  pane and widening back), instead of half the strip as blank space. The
  symbol follows the axis: ν for a frequency, λ for a wavelength, v for a
  velocity.
- **2-D layer list does not scroll sideways.** Layer cards are as wide as the
  list and follow it when the dock is resized or a scrollbar appears.
- **Docs publish through the `VisIVO-doc` mirror again.** The sync workflow
  and `scripts/sync-docs.sh` are back, now keyed to this repository: a push
  that touches `docs/` copies the tree into `VisIVOLab/VisIVO-doc`, which is
  what the Read the Docs project builds (`VISIVO_DOC_DEPLOY_KEY` secret
  required here).

## 1.0.3 (2026-10-22)

- **Recipe replay steps are typed.** *Export recipe as JSON…* now writes each
  replay call with its `request` as the service takes it, under the API's
  field names with numbers as numbers and seeds as `[z, y, x]` (`seed_z`,
  `reach`, `lambda_v`, `reach_max`, …; the apply's `mode`; the fit's `sigma`
  and `min_ring_pix`), plus a `body` line naming what travels as bytes — the
  float32 mask the grow returns, posted to the apply with the origin and
  dimensions of that response — so a script posts the record back instead of
  parsing the Provenance labels. The request recorded is the one the mask on
  screen was grown with, kept beside the mask, not the sliders' values at the
  time of the apply (a keyboard nudge of λv invalidates the field without
  regrowing it). The schema name stays `visivo-recipe/1`; the display
  `parameters` are unchanged. A C++ test reads the fields of the service's
  request model out of the router and holds the recipe to them.
- **The lasso says when its domain was cut.** A source larger than the grow's
  graph budget (four million nodes) is cut to a seed-centred box, and the
  selection is exact within that box only. The service now reports it
  (`X-Visivo-Trim-Box`, the largest box half-width over the seeds), the
  completion message says so, and the product's Provenance (*Domain trimmed*)
  and the cube's FITS `HISTORY` (`domain_trimmed=`) record it; nothing is
  added when no grow was cut.
- **Validation harness.** `usecase_ngc3137.py` reports how the default
  selection splits between the 2.5σ component and the sub-threshold shell;
  the interface figure adds enlarged crops (`figure_interface.py` lays panels
  out in rows); Figure 1's storyboard drops the API strip, keeps its panel
  notes on two lines and draws the navigation step (a)→(b) dashed, apart from
  the transitions that leave a product; the client's complete recipe export
  quoted in the paper ships as `validation/out/recipe_ngc3137_lasso.json`;
  the RM-synthesis test that pins the 25 → 63 rad m⁻² number states its
  conventions (per-plane frequencies, λ² = (c/ν)², sign, grid maximum).
- **Docs build from this repository.** Read the Docs builds from the
  `docs/` tree here, so the `VisIVO-doc` mirror and its sync workflow are gone.

## 1.0.2 (2026-10-21)

- **Public repository: `VisIVOLab/VisIVOVisualAnalytics`.** Documentation,
  issue links, the paper and the build/HPC examples point there; the SLURM
  tunnel scripts take `--repo-dir` (or `VISIVO_REMOTE_REPO`) for a clone with
  another name on the frontend.
- **Full-resolution load: a bounded transient, and no JSON fallback.** Loading
  a cube at full resolution held it three times over while it arrived (the
  four Z-slabs, a stitched copy, the image) before the GPU copy; the slabs are
  now copied straight into the image and released one by one. Worse, a slab
  that failed for any reason — a timeout, a connection the backend dropped
  under load — made the client re-request the whole volume as base64 JSON and
  hold it as the reply, its copy, the parsed document and the decoded bytes,
  while the backend kept serving the aborted slabs (the "5 running" of a
  45 GB client on a laptop). That fallback now exists only for a backend
  without the binary route (404); a failed slab fails the load and says so.
  Before fetching, the client compares three times the region with the
  machine's physical memory and refuses, with the numbers, when it does not
  fit.
- **Windows build fixed.** Three lambdas in the kinematic-model dialog used
  the C++20 capture `[=, this]`, which MSVC rejects in C++17 (clang only
  warns); the release workflow's Windows job stopped there. The sources were
  checked with clang's C++20-extension warnings turned into errors.
- **Multi-extension FITS cubes open.** An ESO phase-3 or APEX product keeps
  the primary HDU empty (`NAXIS = 0`) and the cube in an image extension
  (`DATA_EXT`, with the variance in `STAT_EXT`). The classifier called it
  "unknown" and the opener read an image of shape `()`. Every reader now takes
  the first image HDU with a real array (`image_hdu_index`): the opener, the
  classifier, the cube reader, server-side rendering, moment and PV headers,
  region WCS, the velocity-field and dynamic-spectrum loaders, and the header
  viewer, which lists the extension's header followed by the descriptive cards
  only the primary carries; header edits go to the HDU that owns the card.
- **Validation harness: the methods on discs of known truth.**
  `validation/lasso_synthetic.py` runs the lasso on discs built with the
  application's tilted-ring model (S/N, extent, a neighbour along the minor
  axis); `validation/kinematic_fit_synthetic.py` recovers a flat and a warped
  disc with the comparator's fit; `validation/lasso_sensitivity.py --grid`
  maps Dice over the (λv, reach) plane. Figure 4 of the paper gains the two
  residual maps; Figure 1's panels are drawn at the size they print at.
- **Exported recipe is a record, not a list.** *Export recipe as JSON…* now
  writes the product (id, kind, label, the service routes that replay it, in
  order: the grow from the parameters, then the apply — and a `replay_caveat`
  when the parameters alone do not suffice: a hand-edited mask, a fit that
  needs its selection), the
  dataset (name, path, backend ids), the parameters, the geometry it was taken
  from, the application version and the export time, under
  `"schema": "visivo-recipe/1"`. Before, it was the label→value map of the
  Provenance tab alone.

- **Large IPAC catalogues open in seconds.** Opening the 2.3-million-row
  `NKATZ_2.3M.tbl` used to take minutes and more than 18 GB, and the whole
  backend stopped answering meanwhile (the parse ran on its event loop, so
  `/v1/health` timed out). All-numeric IPAC tables are now read by pandas' C
  parser (0.6 s, 165 MB), giving the same frame as astropy, whose reader is
  still used for tables with string columns or declared null markers; the
  catalogue open runs in a worker thread.
- **Multi-file catalogue offer, narrowed.** Picking a `.tbl` used to offer every
  same-extension file in the folder as one catalogue, so a folder of unrelated
  tables ended in "Column mismatch". Only pieces whose names differ by a
  trailing partition index (`…_1_1_1.tbl`) are offered now, and the question
  lists them.
- **Region spectrum across a blank channel.** A channel that is entirely NaN
  in the cube (channel 91 of the WALLABY Hydra cube) showed as a deep negative
  spike in the box/circle/polygon mean spectrum, because the sanitised cube
  stores blanks as a value below the data minimum. Blanks are now skipped and
  the channel plots as a gap.
- **Windows build instructions rewritten** from the release workflow: Qt 6.10.1
  for MSVC 2022 with its add-ons, zlib → cfitsio → VTK built from source (vcpkg's
  VTK has no Qt support), `-DVISIVO_ENABLE_WEBRTC=OFF` as in the release, the
  DLLs the executable needs, and the backend environment. The docs no longer
  imply that only macOS and Linux build. When run from the build folder on
  Windows, the backend's `requirements.txt` is now copied too, so the first-run
  environment bootstrap works there.

- **PV diagram: fixed a mirrored spectral axis.** On a cube whose spectral axis
  decreases (`CDELT3 < 0`, most HI cubes) the diagram was drawn mirrored against
  its own axis, so emission appeared at the wrong velocity. Channels are now
  placed by their spectral value, taken from the backend; non-linear axes
  (e.g. `VOPT-F2W`) are placed correctly too. PV diagrams of such cubes made with
  earlier versions should be redone. Reported by P. Serra.
- **PV path, editable and live** (requested by P. Serra, in the manner of
  kpvslice): the finished path stays on the image and can be edited (drag a
  vertex, move it, Shift-drag to rotate, double-click to add a vertex,
  right-click to remove one); the diagram is recomputed as you edit. Width,
  *Smooth curve* and *New path* are controls of the diagram; the width dialog is
  gone. A colour bar shows `BUNIT`.
- **PV as FITS:** *Save as FITS…* (`POST /v1/products/pv_fits`): offset axis in
  arcsec and the cube's own spectral WCS, beam, `BUNIT`, path in `HISTORY`.
- **PV sampling:** sub-pixel vertices; a uniform step along the path measured on
  the sky (non-square and skewed pixels); NaN-aware bilinear interpolation;
  only the pixels around the path are read. Cubes whose spectral axis is not the
  last one are refused instead of being cut along a spatial axis.
- **Draw on a moment map:** arming PV, a region or the probe with a moment pane
  active draws on the map (it keeps its title and colours); the pane that showed
  the 2-D Slice keeps showing the channels, with the channel bar and the PV path.
  The PV path is drawn on every map pane of the field. *2D Slice* in a pane's
  menu restores the layout.
- **Zoom while drawing:** wheel zoom and middle-button pan stay available while a
  PV path or a region is being drawn.
- **Product panes showed native RA/Dec under a Galactic title:** their axis
  ticks now use the same frame conversion as the 2-D Slice.
- **Channel bar on the 2-D Slice:** the channel scrubber was only on the 3-D view,
  so a layout without it (slice + moment + PV) had no way to change channel; the
  2-D Slice now has its own, kept in step with the other.
- **One colour range for every channel:** *Same range on every channel* and
  *Cube range* for the 2-D Slice; a range chosen by hand is no longer undone by
  the next channel.
- **Fixed a crash on quit** when a PV diagram or a probe/profile plot was open.
- **PV diagram placement:** a first diagram with every pane taken grows the layout
  instead of being parked out of sight; live updates refresh it in place without
  moving the focus, the selection or the Inspector away from the path.
- **PV on full-Stokes cubes** (RA/DEC/FREQ/STOKES) works again (plane 0, as
  before); the FITS `PVSTEP` card is in arcsec; HISTORY carries one vertex per card.
- **Narrow panes (4-pane layout):** margins shrink with the pane, so a map keeps
  room; crowded axis labels are thinned and the axis title gives way; the channel
  bar keeps its slider and shows a long frequency as GHz/MHz. Overlay labels no
  longer reappear on every redraw.
- **Buttons inside a pane work on the first click** (they used to only activate
  the pane).
- **Readout and DISPLAY on a drawn-on map:** the cursor readout names the map
  instead of a channel; with the PV diagram active, the DISPLAY section says where
  its controls are instead of showing colour controls that do not apply.
- **Status bar:** "queued" counts jobs that are actually waiting (it counted every
  finished job still in the backend's task registry).
- **Kinematic Lasso, threshold and smoothing in the panel:** *Threshold* (1.0–5.0σ)
  and *Smoothing* (Off / Light / Medium / Strong, smooth-before-threshold) sit next
  to Reach and Velocity coupling; the field computation now honours the smoothing.
- **Lasso results are products:** *Isolate* / *Remove* add a LASSO entry to Session
  Data with how it was made (seed, reach, velocity coupling, threshold, smoothing,
  selected voxels, file); the new cube's FITS `HISTORY` carries the same recipe.
- **Lasso pick:** a double-click selects the emission under the cursor even with
  the cutting plane, a kinematic-model overlay or a catalogue in front of it (they
  used to stop the pick at their own position); isolines mode picks the surface.
- **Kinematic Model controls in the Inspector:** level, opacity, representation,
  colour and visibility of the model overlay are in Inspector › Parameters, like
  every other live tool, instead of a dock that overflowed the window. Tools on
  together stack: switching one off brings back the one still on.
- **Inspector › Parameters scrolls:** a tool's controls and a long recipe no longer
  squeeze each other; long values (file names) wrap, and copying them gives the
  plain text.
- **Axes above the channel bar:** the 2-D Slice and the Channels pane keep room
  for the channel bar below the x axis, whose labels and title it used to cover.
- **Polarimetry colour maps:** the polarisation-angle and Faraday-depth maps are
  drawn with the diverging CoolWarm map they ask for (a misspelt name left them
  sequential, with a header swatch that did not match).
- **RM synthesis samples φ max:** the φ grid includes φ max when the step reaches
  it (−80…80 at 1 is 161 samples; it stopped at +79). An axis tick at the origin reads `0.000`, not
  `-0.000`.
- **Pick Spectrum on Plane Click works:** a click on the cutting plane, the volume
  or the isosurface extracts the spectrum there. It never fired in the 3-D view
  (the camera style holds the mouse between press and release, and the pick was
  not listening that way). A press that moves is a rotation, not a pick.
- **Spectrum CSV provenance:** the file names the dataset, the pixel and its WCS
  position (to 10⁻⁵ degree in decimal format) of the spectrum actually shown;
  it said `pixel: (0, 0)` with no dataset or position. A probed spectrum's
  intensity column carries `BUNIT`, and the default file name the real pixel.
- **Spectrum statistics** include the median and σ(MAD), next to mean and RMS.
- **Channel maps keep square pixels:** a 196 × 280 cube was stretched into
  landscape panels (and in the enlarged view).
- **Export Movie at full size:** a channel scan started with only the 3-D view on
  screen came out 200 × 60 pixels; the needed view is now shown for the export
  (or the user is asked to show it), and movies default to the Movies folder
  rather than the program's working directory.
- **Channels are numbered from 1 everywhere:** Channel Maps, Estimate Noise and
  the Z range of Export Sub-Cube took 0-based channels while the channel bar,
  Compute Moment, Line-width and Export Movie counted from 1, and Channel Maps'
  own provenance printed the other numbering (30–80 became "31..81"). File names,
  status messages and polarimetry labels follow.
- **σ from Estimate Noise is used by the other tools:** the moment mask offers
  3σ of it (chosen by default), the line-width mask is set to 3σ of it, and the
  Kinematic Lasso counts its threshold in units of it; each records σ and the
  region it came from. Without an estimate nothing changes. The median reported
  for an even number of channels is now the true median.
- **Line-width map provenance** lists method, channels, mask and rest frequency
  (it had only the map type); the rest frequency is prefilled from `RESTFRQ`.
- The noise dialog's pixel count no longer uses the system's thousands
  separator ("54.880" read as a decimal).
- **Kinematic fit in the app:** *Fit from the lasso selection* in the Kinematic
  Model dialog (`POST /v1/cube/kinematic_fit_bin`) measures the selection on the
  raw cube (flux, w20/w50, V_sys, an S/N-cut velocity field), reads the geometry
  from moment 0, fits a flat and a per-ring disc to the velocity field, and fills
  in the parameters and the ring table. Velocity field, model and residual maps,
  the integrated spectrum and the source's measures become products with their
  provenance; *Save rings as JSON…* exports the rings. The validation script of
  the paper's use case now calls these same functions.
- **One velocity convention for model and fit:** a frequency axis is converted to
  optical velocity (cz), as HI catalogues quote it; the model used the radio
  convention (≈ 4 km/s apart at 1100 km/s).
- Residual and Faraday-depth maps are shown on a range symmetric about zero, so
  the diverging colour map's neutral colour is zero.
- **Residual of the model on screen:** after *Overlay*, with a lasso selection
  present, the residual v − v_model of the model actually in the fields (fitted or
  edited rings) is computed (`POST /v1/cube/kinematic_residual_bin`), reported in
  the dialog and added as a product — dropping or changing a ring is judged on the
  next overlay.
- **Scrolling no longer edits values:** a wheel over a spin box, combo box or
  slider inside a scrolling page (the Inspector, a tool window) scrolls the page;
  a control takes the wheel only once clicked. A fitted V_sys was changed from
  1120 to 1081 that way.
- **Velocity fields open from *Open…*:** a FITS with a length-3 component axis
  is recognised and opened in the velocity-field viewer; it opened as a blank 2-D
  image.
- **RM synthesis: Faraday depth above 6σ.** The service reports the noise of the
  peak |F| map, and the viewer adds *Faraday depth (peak |F| > 6σ)*, the map to
  read rotation measures from.
- **Lasso panel: per-channel profile and extent** of the selection, and the
  voxel count is recounted after a 2-D hand refinement (provenance and the FITS
  recipe recorded the count from before the edit).

## 1.0.1 (2026-10-16)

- **Polarimetry: blank sub-bands.** A release can flag a sub-band out entirely
  (two of the fourteen of the MeerKAT Bulge field G000.0+2.5 are NaN end to
  end). RM synthesis now leaves such planes out instead of returning an empty
  map, reports them (`dropped_planes`, `dropped_freq_hz`; the product records
  *Sub-bands dropped* by frequency) and refuses fewer than three usable
  sub-bands. PI/PA keeps NaN where there is no data instead of a measured zero,
  refuses a blank plane or an out-of-range channel, and drops blank line-free
  channels from the noise estimate. The Faraday transform is a BLAS matrix
  product (about 20× faster on a 900² cutout).
- **Kinematic lasso: optional smooth-before-threshold** (`smooth_v`, `smooth_xy`
  on the select request; off by default).
- **Remote backends:** a remote URL is never auto-started locally, and the local
  token is never sent to it.
- **Containers:** SoFiA-2 installed robustly in the Apptainer images
  (`ENABLE_SOFIA=1`); local artifacts excluded from the image staging.
- **Docs and CI:** documentation refreshed; release workflow triggers on plain
  numeric tags; docs sync on the right branches.

**next-server branch — spectral analysis improvements (2026-04)**

- **Moment orders 3, 4, 5 fully supported** — M3 (skewness = μ₃/σ³), M4 (excess kurtosis = μ₄/σ⁴ − 3), and M5 (standardised 5th moment = μ₅/σ⁵) are now correctly computed in both the numpy and Dask paths. All three are dimensionless and normalised consistently with one another. The C++ `isSupportedMomentOrder()` guard was extended to include these orders (previously returned "Unsupported moment order" at runtime).
- **Unified moment dialog** — the Moment submenu (six individual order actions) is replaced by a single **Tools → Compute Moment…** action that always opens a configuration dialog. The dialog lets the user select any supported order, channel range, and optional threshold mask in one step.
- **Surface real backend error text** — `MomentMapController` stores the backend error message with the `"MomentMap M<order>: …"` prefix and exposes it via `lastError()`. The status-bar deferred-error path in `vtkWindowCube` now shows the actual backend message instead of a generic string.
- **Line-width map guard** — `LinewidthDialog` validates `width > 0 && height > 0` before constructing the `ScienceMapWindow`, preventing a crash on all-NaN output (when all pixels fail to fit).
- **Session ID plumbing** — `LinewidthDialog`, `BaselineDialog`, and `StackDialog` all accept a `sessionId` parameter and call `client->setSessionId()` before making any request, fixing the double-slash URL and 401 errors that occurred when session ID was not forwarded.
- **StackDialog redesign** — replaced the plain list with a checkable `QListWidget`. A live counter label shows "N selected" in red when fewer than 2 cubes are chosen; the Compute button is disabled until at least 2 are selected.
- **Backend spectral endpoints** — `/v1/spectral/linewidth`, `/v1/spectral/linewidth/binary`, `/v1/spectral/baseline/{session_id}/{dataset_id}`, `/v1/spectral/stack`, `/v1/spectral/stack/binary` added. These support per-pixel Gaussian FWHM and equivalent-width fitting, polynomial/median baseline subtraction, and mean/median/weighted-mean cube stacking. Source-finder integration via `/v1/spectral/sourcefind` (SoFiA-2 backend).
- **next-server branch**

- **Guided startup flow** — a `StartupDialog` shown before `MainWindow` drives backend health-check, optional auto-start, and token setup. `BackendLauncher` manages the backend process lifetime and captures all stdout/stderr for the log panel.
- **Smart Python resolution** — `BackendLauncher` walks a six-level priority chain (`VISIVO_BACKEND_PYTHON` → active venv → project `.venv` → bundled Python → Settings Python → PATH fallback) to find the right interpreter without manual configuration.
- **Remote file browsing for image layers** — "File → Add New FITS File" in the image viewer now opens the backend-side `RemoteFileBrowserDialog` instead of a local file picker. The selected path is loaded through the same WCS-aware pipeline used by all other layer sources.
- **Unified VLKB layer alignment** — VLKB survey layers added from the inventory tree route through `addLayerImage()` → `loadImageLayer()` → `AstroUtils` / libwcs, the same pipeline as the standard "Add New Layer" path. All layer sources are now aligned consistently regardless of how they were added.
- **Loading placeholder in all viewers** — `vtkWindowImage`, `vtkWindowVbt`, and `vtkWindowVbtVolume` now display a centred "Loading…" message (font 16 pt, colour `#B8D6E8`) while data is being fetched, matching the existing pattern in `vtkWindowCube`.
- **Dockable workspace** — the 3D cube view and the 2D slice/detail view are now independent `QDockWidget` panels. Each panel can be floated, resized, or closed independently. A "Reset Layout" action in the View menu restores the default side-by-side arrangement.
- **3D View Settings tab** — the former "Threshold" sidebar tab is redesigned. Rendering mode (Isosurface / Volume), volume blend mode, threshold slider, and color map selection are organised into collapsible cards. Color Map and Surface Color cards are shown only for the active rendering mode.
- **Volume rendering blend modes** — Composite ray-casting, MIP, and MinIP are selectable both from the sidebar and from the View → Volume Rendering submenu. The sidebar and menu stay in sync bidirectionally.
- **Color map scope** — the LUT combo in the 3D View Settings tab now updates only the volume color transfer function. Slice and moment LUTs are managed independently and are not affected.
- **Non-blocking async controllers** — `NoiseController`, `MomentMapController`, and `PvController` dispatch computation via `QtConcurrent::run` with per-request heap-allocated `QFutureWatcher`. The main thread never blocks waiting for results.
- **WCS axes overlay** — toggled from View → Show WCS Axes.
- **Backend LRU cache** — the overlay CSV catalogue cache is bounded (`functools.lru_cache(maxsize=32)`) instead of growing without limit.
- **Plot background theme** — Settings → UI → Plot background lets the user choose between a dark (default) and light plot background. The preference is applied to the PV Diagram window and all spectrum/profile plot windows when they are opened. The setting is persisted in `Settings.ini` under `Plots/theme`.
- **PNG export for plots** — the PV Diagram window and the spectrum/profile plot windows each have a "Save as PNG…" button in the footer bar. Clicking it opens a file dialog and saves the current plot via `QCustomPlot::savePng()`, suitable for inclusion in papers and presentations.
- **Non-modal analysis results** — the Noise Estimation and Region Analysis result dialogs (`ToolResultDialog`) are now non-modal. The result window stays open while the user continues to interact with the cube viewer, and closes itself when dismissed.
