# Spectral analysis tools

Tools that work along the spectral axis of a cube in the
[cube viewer](cube-viewer.md). Two act on a spectrum already in the spectrum row or a pane (line
identification and the Gaussian fit, from the controls of the plot itself, and the fit of several
lines, from *Fit Lines…* in the row header or *Tools ▸ Spectral*). Four
compute over the cube, from *Tools ▸ Spectral*: line-width map, baseline
subtraction, stacking and the LTE analysis of CO isotopologues. Each is
switched on with its check mark in the Tools menu (or from *Inspector ▸
Analysis*), and its settings appear as a block in *Inspector ▸ Parameters*,
with the button that runs it at the bottom. The window stays usable while it
runs. Switching the tool off removes the block; the settings you typed are
still there when you switch it on again, until the window is closed. A problem
with the settings (an empty range, a missing rest frequency) is written in red
under the button.

How to get a spectrum (probe, 3-D pick, region) is on the
[Cube viewer](cube-viewer.md) page; a walk-through is in
[First steps](../use-cases/01-first-steps.md).

## Line identification

*Load Lines…* on the plot draws a line list on the plot as dashed
amber markers with labels. *Clear Lines* removes them; they are also removed
when the pane shows a product on a different spectral axis.

The *Spectral Lines* dialog:

- *Lines from:* *Common radio / mm lines (bundled)* (HI, OH, CH₃OH and H₂O
  masers, NH₃, HCN, HCO⁺, HNC, N₂H⁺, CS, the CO isotopologue ladders to 3-2,
  H₂CO, C I; works offline) or *File…*: a `value,label` list, or a catalogue
  export (for example Splatalogue CSV, whose frequency, species and
  quantum-number columns are recognised).
- *Values are in:* GHz, MHz, kHz, Hz, km/s or m/s. Preselected when the file
  declares a unit.
- *Rest frame → observed:* *Systemic velocity (km/s, optical)*, *Redshift z*
  or *Already in the observed frame*, with the *Value:*. Observed frequency is
  f_rest / (1 + z), with z = v/c.

The dialog shows the axis and the cube's rest frequency. On a velocity axis
the lines are placed with the header's `RESTFRQ` and the axis's convention
from `CTYPE3` (`VOPT`/`FELO` optical, `VRAD` radio, `VELO` relativistic).
Optical and radio velocities differ by about v²/c, 3.3 km/s at 1000 km/s.
Without `RESTFRQ` a frequency list cannot be placed on a velocity axis, and
when no line falls inside the plotted band the dialog says so.

There is no online catalogue query. The bundled list is rounded to the kHz;
for a published identification load a CDMS, JPL or Splatalogue export.

## Gaussian line fit

*Fit Gaussian* on the plot fits one Gaussian plus a linear baseline
to the displayed spectrum on the backend and draws the model as a dashed
curve in the plot's ink, named *Fit: line 1 (Gaussian)* in the legend. The stats bar shows peak, centre and FWHM with 1σ errors, the
integral and the residual rms. *Clear Fit* removes it.

- The *Fit* menu beside the button chooses the channels: *Fit visible
  range* (the default) fits only the part of the spectrum on screen, so zoom
  on the line first; *Fit typed range…* asks for two axis values; *Fit whole
  spectrum* uses every channel. The summary ends with the range fitted, and
  the model is drawn over that range only.
- At least 6 finite channels are needed in the range.
- The fit tries several starting positions and widths and keeps the best
  resolved solution. A strong edge spike or a brighter noise peak inside the
  range can still capture it. The summary then starts with *⚠ CHECK THE FIT*,
  the label on the plot turns red, and the tooltip gives the reason: the
  backend's warning, or a negative peak on an emission spectrum (a dip in the
  baseline, not the line). Narrow the range and fit again.
- When channels are correlated (instrumental or display smoothing) the
  summary says by how much the errors were scaled (*errors ×1.4 for
  correlated channels*) or that they are uncorrected.
- The residual is not shown. A double-horned, self-absorbed or blended
  profile is not a single Gaussian: fit several lines with *Fit Lines*
  (below), or use the line-width map's equivalent width.

## Fitting several lines

*Fit Lines…* in the row header, or *Tools ▸ Spectral ▸ Spectral Line Fit*,
fits 1 to 8 lines together, each a Gaussian or a Lorentzian, with no baseline,
a constant or a linear one. The settings are in *Inspector ▸ Parameters*; the
tool fits the spectrum of the selected pane (or of the spectrum row when that is selected), and the fit range is the one chosen
in the range menu beside *Fit Gaussian* on the plot.

- *Components* sets how many lines. Each *Line* has a shape and three boxes,
  *Centre*, *FWHM* and *Peak* (the height above the baseline), in the units of
  the profile's axis. An empty box is found by the fit; a typed value is the
  starting value, and *fix* holds it instead.
- *Drag range* then a drag across a line on the profile gives that line its
  starting centre, width and height from the data inside the span. Without
  ranges or typed values the lines are found automatically, strongest first;
  all automatic lines take the sign of the strongest feature, so give an
  absorption line next to an emission line a negative *Peak*. Ranges and
  typed centres and widths are values on the axis they were given on, so
  they are cleared when the profile's axis changes.
- On the profile the lines (dotted, each in its own colour) and their sum
  (dashed, in the plot's ink: white on a dark plot, dark on a light one, a
  colour no kept spectrum takes) are drawn over the data, and the residual is
  a strip under it on the same x axis. The legend names them: *Fit: line 1
  (Gaussian)*, *Fit: line 2 …* and *Fit: total*; the numbers stay in the table.
  *Show residual* (on by default, remembered) hides the strip, and the profile
  takes its room back. *Clear fit* removes everything.
- The table in the Parameters panel has a block per line (its name, then
  the centre, FWHM, peak and integrated flux, each as value ± 1σ error), in the units of the profile (the
  flux in intensity unit times axis unit). A held value is marked *(fixed)*;
  an error that could not be determined is left out. Under the table are
  χ²/dof and the residual rms. χ² uses the noise estimated from the spectrum
  itself, so a value near 1 says the model describes it and one above 3 says
  it does not (a missing line, a curved baseline or the wrong profile).
- A warning appears for a line narrower than half a channel, a centre at the
  edge of the fit range, and two lines closer than a quarter of the narrowest
  FWHM; those cannot be told apart and their separate parameters should not
  be quoted.
- *Save table…* writes a CSV: a `#` preamble (dataset, spectrum, region or
  pixel, channel range, rest frequency, axis and unit, baseline, χ²/dof)
  and one row per component with the errors and the fixed flags.
- Every fit is also a product (*Line fit: …*) in Session Data, with its
  recipe: the extraction of the spectrum (region or pixel) and the fit with
  the request typed under the API's field names. A fit on a 3-D preview or
  on a converted spectral axis says in the recipe that a replay can differ.
- The copilot's `fit_line` tool takes the same components and baseline
  ([Copilot](copilot.md)).

## Line-width maps

*Tools ▸ Spectral ▸ Line-width Map* computes a width per pixel:

- *Method*: *FWHM, Gaussian fit (slow)* (2.3548 σ of a per-pixel
  Gaussian fit, exact for Gaussian-like lines), *FWHM, moment-2 (fast)* (the
  moment-2 dispersion), or *Equivalent width (fast)* (M0 / peak, a model-free
  width for any profile, no fit).
- *Start channel*, *End channel*: the channels with the line.
- *Mask* (*Enable threshold mask*) and *Threshold*: only samples above the
  threshold go into the fit and the sums. After *Estimate Noise...* the mask is
  on at 3σ of the estimate. The mask does not decide which pixels have a line
  (see below), so it never removes a bright source.
- *Rest frequency* (GHz): for a frequency axis, prefilled from `RESTFRQ`, so
  the widths come out in km/s.
- *Compute*: the map is added to Session Data and shown in a pane, with its
  unit and provenance. *Compute* is greyed while a map is being computed, and
  the block says so if the cube is still loading.

Widths are in km/s. A velocity axis is rescaled from its unit (m/s on most HI
cubes). A frequency axis with a rest frequency uses the same optical velocity
axis as the spectral axis of the window, not the radio convention (which would
read about 17 % narrower at z = 0.1: the optical width is 21 % wider). Without a rest frequency the width stays
in the axis unit, and the block says so. The colour bar and the product carry
the unit.

A pixel gets a width only when it has a line: the peak of its 3-channel
box-smoothed spectrum must be at least 5 times the noise (MAD-σ) of that same
smoothed spectrum, measured on the unmasked cube over all its channels (not just the
selected range, so a range tight around the line does not hide it). A width must also be more than
one channel and at most the selected channel range. Any other pixel is blank,
for the Gaussian fit, the moment-2 path and the equivalent width alike. The
block and the product's *Blank pixels* provenance row count each reason apart:
*below S/N 5*, *fit failed*, *width out of range*. On a synthetic disc of known
width this keeps 98 to 100 % of the disc and none of the noise; without the gate
a noise fit can give widths over 10⁵ km/s.

The moment-2 path is biased when no mask is on (noise outside the line inflates
the dispersion), and says so; use the Gaussian fit, or switch the mask on.

Reading the map: FWHM much larger than M2 points to a non-Gaussian line; EW
much smaller than FWHM to a peaked profile, much larger to a flat or
double-peaked one. No baseline is fitted: if the continuum is not flat,
subtract one first (below). Low-signal maps can be patchy; try a smoothed cube.

## Baseline subtraction

*Tools ▸ Spectral ▸ Baseline Subtraction* fits a baseline to each pixel's
spectrum over line-free channels and subtracts it from the whole spectrum.

- *Fit*: *Polynomial*, or *Median* (a constant).
- *Polynomial order*: 0 to 10, default 1.
- *Line-free channels ▸ Ranges*: required; 1-based inclusive ranges such as
  `1-50, 200-300`. They must contain no emission.
- *Subtract Baseline*: runs it. The status line under the button gives the
  *RMS before / after* in the line-free channels and the file it saved, with a
  warning mark when the fit deserves one; the product's *Provenance* keeps the
  whole summary (the number of fit channels, the output path, the warning).

The result is a new cube saved in Workspace Exports (Data Hub), named
`<source>_baseline_<fit>_<n>.fits` (for example `WALLABY_baseline_poly1_1.fits`;
`n` counts the baseline cubes of that source, whatever the fit), and a `BASE` row
in Session Data named *Baseline-subtracted cube 1 (WALLABY.fits)* with the same
number, listed from the moment the run starts. When the run ends, the status bar
says where the file is and shows an *Open* button for a while; the row opens it
too (right-click ▸ *Open*, or Enter), in a new cube window (use *Link Views* to
compare with the original).

The same cube, fit, channel range and line-free channels again give the same
result, so that file is kept (nothing is written twice) and the row is updated
(freeing the cube it made before). If a run fails, the earlier file and row stay.
Another fit, range or other line-free channels is a new file and a new row with
the next number. Removing the row never deletes the file in Workspace Exports. A
run that ends after the window was closed frees the cube it made.

The cubes of Mask 3-D Region, Export Sub-Cube and the Kinematic Lasso's masked
cube get the same row and the same *Open* (and the status bar offers *Open* after the run).

Limits:

- Each pixel is fitted on its own; flagged channels are skipped. A pixel with
  fewer than order + 2 usable channels comes out blank.
- Channels outside the line-free ranges are extrapolated, and a high order
  diverges there. Put line-free ranges at both ends of the band; the summary
  warns when the extrapolation is large.
- A 4-D input with a degenerate Stokes axis is written as a 3-D cube.

## Stack cubes

*Tools ▸ Spectral ▸ Stack Cubes* combines the selected cubes, with *Output*
choosing what comes out: **Spectrum** (default) or **Cube**.

- The list shows the cubes open in the session, read again each time the
  tool is switched on (*Refresh list* reads it again at any time); the current
  one is preselected. A cube a tool made is named as its Session Data row is
  (*Baseline-subtracted cube 1 (WALLABY.fits)*); hover an entry for its file.
  Cubes of a different size are greyed out. Tick at least 2; *Stack* waits until
  you have.
- *Method*: *Mean*, *Median* or *Weighted Mean*. *Weight by* (Weighted Mean
  only): *Uniform*, *RMS* (1/σ² of each cube) or *Peak*. A channel blank in one
  cube is combined from the others.

**Output: Spectrum.** Each cube is averaged over all its pixels, then those mean
spectra are combined channel by channel into one 1-D spectrum, *Stacked (method,
N=…)*, in the spectrum row. It is drawn on the spectral axis and brightness unit
of the first cube (the window's own when it is one of them: km/s and Jy/beam, say),
so it overlays a probe spectrum of that cube. Right-click it (or use the plot's
*⋯* menu, or its row in Session Data) for *Save as FITS (1-D)…* and *Save as CSV…*; the
CSV's `dataset:` line names the stack and its cubes. The spectra are
combined as they are: the cubes need the same shape and the same brightness unit.
Cubes in different units (Jy/beam and K) are refused with the reason. If their spectral
axes differ (another reference value, step, axis type or rest frequency) the cubes are
stacked channel by channel and the spectrum is drawn against the channel number, with a
note in the block and in the product's Provenance. A beam that differs is also noted.

**Output: Cube.** Every voxel is combined across the cubes (mean, median or
weighted mean), so the result is a cube, not a spectrum. It is computed on the
backend a slab of channels at a time, so it works for cubes larger than memory,
with a progress sheet and *Cancel*. The cubes must lie on the same grid, or the
run is refused at once with the reason (the cube and both shapes, or which of
the axes, reference pixels, reference values, increments or rest frequency
differ), or the brightness units are not the same. Cubes of another beam stack, with a note in the
file's HISTORY and in the row's Provenance. The cube is written to Workspace Exports as
`<first cube>_stack_<method><N>_<n>.fits` and listed in Session Data as
*Stacked cube n (source)*, where *Open*, *Enter* or the right-click menu opens
it in a new cube window. Running the same cubes with the same method again
updates that row and file instead of adding a twin. A refused or cancelled run leaves no row.

Combine overlapping observations of different grids with *Combine ▸ Mosaic
(noise-weighted)…* in the Data Hub, which gives a 2-D mosaic.

Details: [Spectral tools: methods](../../technical/methods/spectral-tools.md),
[Spectral API](../../technical/backend-api/spectral.md).

## CO isotopologues (LTE)

*Tools ▸ Spectral ▸ CO Isotopologues (LTE)*, in a cube window or a 2-D map
window, takes ¹³CO and C¹⁸O, and optionally ¹²CO, in J = 1–0 or 3–2. It gives
the optical depth from the ¹³CO/C¹⁸O ratio, the excitation temperature, the
opacity-corrected column densities, N(H₂) and the mass, assuming LTE.

The command is greyed, with the reason on its tooltip, until the session holds
at least two inputs: cubes, or maps of a line in K km/s or in K. It follows the
session, so it switches on as soon as the second one is opened, from any window,
and off again when one is closed. The block starts with the three steps below.

**Use case: the ¹³CO and C¹⁸O of one field**

1. Open the ¹³CO and the C¹⁸O of the field, as cubes or as integrated maps in
   K km/s (a continuum image and a velocity map do not count). Open the tool in
   either window.
2. In the Parameters block, pick which dataset is the ¹³CO and which the C¹⁸O.
   The file names and the window's rest frequency prefill the lists.
3. Fill what the block lists as missing, for example η_mb when the header names
   none, and the distance; press *Run*. The maps, the table and the flag map open
   in their own window.

- The block opens with the fields a run needs: the transition, a ¹³CO and a C¹⁸O
  dataset, the velocity window (cubes), η_mb of each line when its header names
  none (known as soon as the dataset is chosen), and the distance, R_GC or X(¹³CO)/X(C¹⁸O). *Run* checks them all and
  lists every one still missing in one message, not one per press.
- *¹³CO*, *C¹⁸O*, *¹²CO (optional)*: any cube, or 2-D map of a line, open in the
  session. A continuum map (a flux density with no spectral part: Jy/beam,
  mJy/pixel, MJy/sr) is not listed; a map in K km/s, in a unit with a velocity
  or a frequency, or in K (the peak of ¹²CO) is.
  They are guessed from the file names and the window's rest frequency.
  A cube is integrated over the *Velocity window*. A 2-D map is read as an
  integrated intensity in K km/s, except a ¹²CO map, which is read as a peak
  temperature in K. A map in another unit of the same kind (K m/s, mK km/s,
  mK) is converted; one that cannot be converted (Jy/beam) is refused, and a
  map with no BUNIT is taken as already in K km/s (K). A typed noise is in
  K km/s. Maps are on the T_A* scale unless η_mb is 1. C¹⁸O and
  ¹²CO are reprojected onto the ¹³CO grid when their grids differ; beams are
  not matched, so smooth the data to a common resolution first.
- *Velocity window* (km/s): taken from the spectrum's fit range when one is
  active, else from the channels of the moment map (padded by half a channel
  at each end). The channels outside the window give each pixel's noise, so
  at least 10 must remain outside it.
- *η_mb*: leave it empty to read it from the header. A header with TEMPSCAL,
  BUNIT or BTYPE naming T_mb gives 1; otherwise BEAMEFF/FORWEFF or ETAMB is
  used. ETAL is never used. A typed value overrides the header (for CHIMPS,
  whose data are T_A*, Rigby et al. 2016 adopt 0.72). When the header has
  none, the run stops and the field is marked as required. After a run, the value used and its source are
  shown under the fields.
- *Distance*, *R_GC*, *X(¹³CO)/X(C¹⁸O)*: X comes from the galactocentric
  gradients at R_GC, and R_GC comes from the distance and the map centre. Type
  either to override it; one of the three is required. The distance is also
  needed for the mass.
  *¹²C/¹³C gradient*: Milam et al. 2005 (the default) or Wilson & Rood 1994.
  *N(H₂) from*: C¹⁸O (the default) or ¹³CO. *X(¹²CO)*: 8.5 × 10⁻⁵ unless
  typed.
- *Fixed T_ex*: leave it empty to measure T_ex. It then comes from the ¹²CO
  peak (assumed optically thick), or, without ¹²CO, from the ¹³CO peak with τ
  at the peak, which needs ¹³CO and C¹⁸O as cubes. A typed value is recorded
  as an assumption.
- *S/N threshold*: default 3σ. Pixels below it in either line are not solved.
- *Regions*: the window's regions, one table row each. They are used only
  when ¹³CO is the window's own dataset, because regions are measured on the
  ¹³CO grid.

In a cube window and in a 2-D map window alike, the settings are the block in
*Inspector ▸ Parameters*, and *Run* opens the answer in a window of its own,
*CO Isotopologues (LTE): results*, which shows the latest run. The answer has
three parts:

- a table per region: W_mb of each line [K km/s], R, τ(¹³CO) and its range at
  R ± σ_R (an open end, such as "≥ 1.1", means no upper bound), τ(C¹⁸O),
  T_ex [K], N(¹³CO), N(C¹⁸O), N(H₂) [cm⁻²] and the mass [M☉]. Values are on
  the T_mb scale, and "–" marks a value that cannot be computed;
- the maps written: ratio, τ(¹³CO), τ(C¹⁸O), T_ex, N(¹³CO), N(C¹⁸O), N(H₂)
  and a flag map (0 ok, 1 optically thin, 2 no LTE solution, 3 below S/N).
  Double-click a map, or select it and click *Open Map*, to open it in a viewer.
  Each map's FITS header records the assumptions. A pixel that is flagged
  is NaN in every map but the flag map. Below S/N the ratio is NaN too: it is
  not reliable there, not even as a limit. A pixel with no LTE solution keeps its
  ratio, which is what says there is none. A region's row keeps its ratio and
  carries its flag. When no pixel at all is solved, for instance because the
  velocity window misses the line, the status line under *Run*, the result's
  warnings and the backend log say so, with the counts and the window, instead
  of leaving the maps silently empty (when some pixels have no LTE solution, the
  sentence says that only the τ, T_ex and N maps are empty). The pickers list
  cubes and maps that can hold a line; moment 1 and 2 maps (km/s alone) and
  flux densities per Hz are left out;
- the assumptions, with where each number came from, the pixel counts per
  flag, and any warnings.

*Save CSV…* writes the table at full precision, with the values and their σ
in separate columns. The header lines (starting with `#`) record the input
files, the request and the assumptions. Each run is also recorded as an `LTE`
row in Session Data.

Details: [Products API](../../technical/backend-api/products.md)
(`POST /v1/products/lte_co`).
