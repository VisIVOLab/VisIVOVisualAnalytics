# Spectral tools: methods and implementation

User reference: [Spectral analysis tools](../../user/reference/spectral-tools.md).

## Placing a line list on the spectral axis

A line list carries rest frequencies. Two conversions place it on the plot,
and the dialog asks for both:

1. The unit. The dialog preselects it when the file declares one (a
   `# unit = GHz` comment, or a column named like Splatalogue's
   `Freq-GHz(rest frame)`), and otherwise asks.
2. The frame: `f_obs = f_rest / (1 + z)`, from a systemic velocity in km/s
   (read as an optical velocity, so `z = v/c`), from z directly, or no shift
   for a list already in the observed frame.

On a velocity axis the cube's own rest frequency (`RESTFRQ`/`RESTFREQ`) and the
axis's velocity convention, from its `CTYPE`, are both needed:

| CTYPE | Convention | Axis coordinate of an observed frequency *f* |
|---|---|---|
| `VOPT`, `FELO` | Optical | `v = c (f_rest/f − 1)` |
| `VRAD` | Radio | `v = c (1 − f/f_rest)` |
| `VELO` | Relativistic (FITS standard) | `v = c (f_rest² − f²)/(f_rest² + f²)` |
| `FREQ` | none | the observed frequency, in the axis unit |

Optical and radio velocities of the same line differ by about `v²/c`: 3.3 km/s
at 1000 km/s, several channels of a typical HI cube.

Markers are stored as coordinates on the axis they were computed for and are
dropped when the pane shows a product on another spectral axis. A list that
converts but lands outside the plotted band is reported (*3 lines placed, but
none falls inside the plotted range … check the unit and the systemic velocity
/ redshift*); a frequency list on a velocity axis without `RESTFRQ`, and a
velocity list on a frequency axis, are refused with a message.

### File formats

- A two-column `value,label` list, `#` for comments.
- A catalogue export: the loader reads the header row and finds the frequency
  column (skipping error columns), the species or chemical-name column and the
  quantum-number column, which it appends to the label (*CO 2-1*). Comma, tab,
  semicolon and colon separators are handled, and quoted fields are unquoted.

The bundled list (`resources/spectral_lines/common_lines.csv`) is rounded to
the kHz from the public CDMS / JPL values as distributed through Splatalogue.
There is no online catalogue query, because backends are often deployed on
compute nodes with no outbound network access.

### Check on WALLABY

The demo cube has `CTYPE3 = VOPT`, `CUNIT3 = m/s`, `RESTFRQ = 1420405751.79`,
covering about 900 to 1310 km/s. With the bundled list and a systemic velocity
of 1100 km/s the HI 21 cm marker lands at exactly 1.1 × 10⁶ m/s: for the
cube's own transition the axis coordinate is the systemic velocity.

## Gaussian fit

One Gaussian plus a linear baseline (five parameters: peak, centre, width and
two baseline terms) is fitted on the backend to the finite channels only; at
least 6 are needed so that the uncertainties can be estimated. Errors are 1σ;
where one cannot be determined no `±` is printed. When the channels are
correlated (instrumental or display smoothing) the backend scales the errors
when it can quantify the correlation (`errors ×1.4 for correlated channels`)
and otherwise says they are uncorrected. *Clear Fit* also invalidates a fit
still in flight.

## Line fit with several components

*Fit Lines* uses the same route with 1 to 8 components (Gaussian or
Lorentzian) and a baseline of none, constant or linear
(`backend/app/compute/line_components.py`; request in
[the spectral API](../backend-api/spectral.md)). The model is the sum of the
profiles and the baseline, each profile with peak, centre and FWHM as its free
parameters, so the integrated flux is `k · peak · FWHM` (`k = 1.0645` Gaussian,
`π/2` Lorentzian). It is fitted by bounded least squares (scipy
`curve_fit`, trust-region) in coordinates scaled to the window. Errors are
the square roots of the covariance diagonal, scaled by the residual variance
and inflated for correlated channels exactly as in the single fit; a fixed
parameter has error 0, and the flux error uses the peak–width covariance.

The starts come from the user's ranges or typed values, then from the residual
one line at a time, each refitted jointly, with a second set of starts from the
peaks of the whole residual when two or more lines are automatic. χ² is
computed with the noise estimated from adjacent-channel differences (a line
does not inflate it), or the `noise` the caller gives; χ²/dof is therefore a
check of the model against that noise, not a number to tune. A value above 3
raises a warning. Components closer than a quarter of the narrowest FWHM are
reported as degenerate: the fit cannot tell two lines that blend that far
apart, and their individual parameters should not be quoted.

A fit is a product (*Line fit: …*) whose replay is the extraction of the
spectrum (`/v1/spectral/region` or `/v1/spectral/probe`) followed by the fit
request, with the window and ranges in the axis the profile was showing. When
that axis was converted (Spectral Axis menu), or the spectrum was a 3-D preview
or a derived product, the record says so in its caveat.

## Line-width map

FWHM is 2.3548 σ of a per-pixel Gaussian fit; EW is M0 / peak = ∫ I dv /
max(I). The cube is split into row chunks fitted in parallel over the backend
worker pool. Results are cached by parameters and file identity
(size, modification time). The fit is per pixel with no spatial
regularisation.

A pixel gets a width only when it has a line: the peak of its 3-channel
box-smoothed spectrum, over the MAD-σ of that same smoothed spectrum, is at
least 5 (default, `VISIVO_LINEWIDTH_SNR`). The noise is always taken from the
UNMASKED cube over all its channels (the peak is taken inside the selected range): the threshold mask clips the spectrum, so a MAD taken after it is
far too small for a bright source and rejected the galaxy itself (2.3 % of an
S/N-25 disc survived). The width must also lie above one channel and at most
the width of the selected range. Pixels that fail are NaN, for the Gaussian fit,
the moment-2 path and the equivalent width alike, and each reason is counted
(`blanked`). Measured on a synthetic disc of FWHM 28.26 km/s (S/N 5): 98 % of the
disc kept, no noise pixel, median 27.5 km/s (the gate was 3 on the raw spectrum
before: 179 of the noise pixels kept and widths up to 10⁵ km/s on a real HI
cube). The mask-then-fit path is biased by the clip, as before.

Widths are in km/s. A velocity axis is rescaled from its unit; a frequency axis
with a rest frequency is converted channel by channel to the optical velocity
the spectral axis of the app shows (`spectral_axis(..., "vopt")`), not to
c·Δν/ν₀, which is the radio width and differs by (1 + z)². The channel width is
that of the converted axis (it varies slightly across a frequency axis).

## Baseline subtraction

- Each pixel is fitted independently over its own unflagged samples in the
  line-free selection; pixels sharing a flagging pattern are fitted together,
  and one pixel's fit never depends on what another pixel is missing.
- The polynomial is evaluated over the whole spectrum, so channels outside the
  line-free ranges are extrapolated, and a high order diverges as the *n*-th
  power of the distance: degree 10 fitted on channels 0 to 99 of a 1000-channel
  cube injects a false signal of about 4 into the far channels of a cube whose
  noise is 0.0026. The tool measures how much more uncertain the baseline is at
  its worst channel than where it was fitted, from the channels that carried
  data, and warns in the summary (also in the provenance), as it does when the
  residual RMS comes out higher than the input's.
- A pixel with fewer than `poly_order + 2` unflagged line-free channels is
  written as NaN.
- The polynomial is fitted in a channel coordinate rescaled so the line-free
  range spans [-1, 1], which keeps high orders well conditioned.
- The output is written as a 3-D FITS in Workspace Exports; a 4-D
  input with a degenerate Stokes axis loses `CTYPE4`, `CRVAL4`, `CDELT4`,
  `CRPIX4`, and `BLANK` is dropped (defined only for integer data).

## Stacking

Two outputs, from the same cubes and the same method and weights.

**Spectrum.** Each cube is averaged over its pixels (in slabs of channels, so a
cube larger than memory is read in pieces), and the N spectra are then combined
per channel. *Median* is the median across cubes of those spatially averaged
spectra, not a per-pixel median. With *Weight by: RMS* each cube is weighted by
1/σ², σ being the RMS of its mean spectrum; with *Peak* by the largest absolute
value of that spectrum. In a weighted mean each channel is divided only by the
weights of cubes with finite data there. Explicit per-cube weights are accepted
only through the API. The response carries the first cube's spectral axis (in
the unit written in its `CUNIT3`, not wcslib's normalised m/s), its unit and
type, and its `BUNIT`, so the client labels and overlays the spectrum like a
probe spectrum; a cube with no spectral axis gives channel numbers.

**Cube.** `POST /v1/tasks/stack_cube` combines every voxel across the cubes,
with the same method and weights (the weights are those of the mean spectra,
so a weighted cube stack is weighted like the spectrum). It reads one slab of
channels from every cube at a time (`VISIVO_STACK_SLAB_MB`, default 192 MB
for all cubes together) and writes the same slab into a memory-mapped float32
file, so memory is bounded by the slab, not the cube. The task polls like the
other tasks and aborts between two slabs. Before it starts, the cubes must
match: the same shape, and WCS on the same grid: `CTYPE` and `CUNIT` of every
axis, `CRPIX` (within 10⁻³ pixel), `CRVAL` (within 10⁻³ of a pixel step), the
CD or CDELT×PC matrix (relative 10⁻⁶) and `RESTFRQ`. Otherwise the create
answers 422 with the first difference, naming the cube. The output keeps the
first cube's header (reference cube: the window's, then the order sent), with
the scaling and blank keywords removed and `VSSTKKEY`/`HISTORY` added.

**Units, beams, axes.** The grids are compared on the dataset's sanitized header (celestial axes in degrees) and, on
every axis, through astropy units read case-insensitively: `deg`, `degree`, `DEGREE`, `m/s`,
`M/S` and `km/s` are the same unit when they are, and the reference value and the increments
are compared after converting to the first cube's unit (a baseline-subtracted cube is on the
grid of its source). The cubes' `BUNIT` must be the same quantity (spelling is
normalised: `Jy/beam` = `Jy / beam`); a cube with none is not compared. Different
units are refused for both outputs (422, `StackRefused`). A beam (`BMAJ`, `BMIN`, `BPA`)
that differs by more than 1 % (1° for the angle) is a note: in the response (`note`) and,
for a cube, in `HISTORY`. For the spectrum, the spectral axis of every cube is compared
(`CTYPE3`, `CUNIT3`, `CRPIX3`, `CRVAL3`, the increment, `RESTFRQ`): when it differs the
spectrum is stacked by channel index, the response axis is the channel number
(`spectral_type: "CHANNEL"`) and `note` says so; this is not refused. `HISTORY` text is
split over several 72-character cards. The weighted mean uses a smaller slab (8 temporary
copies instead of 4).

The cubes are not reprojected. Bring them onto a common grid first: VisIVO
Visual Analytics has no cube reprojection (the mosaic collapses cubes to their
first plane); use `POST /v1/astrometry/reproject/{dataset_id}` per plane, or
CASA `imregrid` or Python `reproject`. In the stack block a cube registered
more than once (a baseline output opened again) is listed once.

See [Spectral API](../backend-api/spectral.md).
