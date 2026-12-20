# Spectral

Implemented in `backend/app/routers/spectral.py`. All endpoints require
`X-Visivo-Token` and, except `/v1/spectral/linefit`, `X-Visivo-Session`. Line-width maps, baseline subtraction, spectral stacking, spectrum extraction,
line fitting and source finding.

## Line width, baseline and stacking

### `POST /v1/spectral/linewidth`
Per-pixel line-width map. Returns both FWHM (Gaussian fit) and equivalent-width maps as base64 float32.

```json
{
  "dataset_id": "...",
  "channel_start": 10,
  "channel_end": 50,
  "mask_enabled": false,
  "threshold_value": 0.0,
  "method": null,
  "rest_freq_hz": null,
  "fast": false
}
```
`dataset_id` is required; the other fields default to 0, `false`, `null`.
`method`: ignored by the JSON route, which always returns both maps; on the binary route `"fwhm"` or `"ew"` selects one.
`rest_freq_hz`: rest frequency in Hz for a frequency axis (header `RESTFRQ`/`RESTFREQ` when omitted).
Widths are in km/s whenever the axis allows it: a velocity axis is rescaled from its unit, a frequency axis with a rest frequency uses the optical velocity axis of `/v1/spectral/axis` (`vopt`), not c·Δν/ν₀. Otherwise they stay in the axis unit and `warnings` says so.
`fast`: a vectorised moment-dispersion FWHM instead of the per-pixel Gaussian fit, much faster on dense bright cubes.

A non-cube dataset is 422; a failed computation is `valid: false` with the reason.

Which pixels have a width: the peak of the 3-channel box-smoothed spectrum over the MAD-σ of the same smoothed, unmasked, full-depth spectrum must be at least 5 (`VISIVO_LINEWIDTH_SNR`; 0 disables the gate), and the width must be above one channel and at most the selected channel range. The other pixels are NaN, for the Gaussian fit, the fast path and the equivalent width. The threshold mask only decides which samples the fit and the sums see.

Response: `valid`, `error`, `width`, `height`, `scalar_type`, `fwhm_unit`, `ew_unit`, `bunit`, `fwhm_range_min/max`, `ew_range_min/max`, `fwhm_base64`, `ew_base64`, `blanked` (per map, `fwhm` and `ew`: counts of `below_snr`, `fit_failed`, `width_out_of_range`) and `warnings` (the same counts as sentences, plus the caveat that the fast path without a mask is biased).

### `POST /v1/spectral/linewidth/binary`
Same request. Returns a binary payload: with `method` `"fwhm"` or `"ew"` one frame, otherwise two concatenated frames (FWHM then EW). Each frame is a 12-byte big-endian header of three `uint32` values (rows, columns, flags = 0) followed by little-endian `float32` pixels in row-major order, NaN for masked pixels. Use `BackendClient::parseBinaryFrame()` to decode. The units ride in the headers `X-Fwhm-Unit` and `X-Ew-Unit`, plus `X-Map-Unit` for a single-frame answer, and `X-Linewidth-Notes` (the `warnings`, joined by ` | `). A failed computation is 500.

### `GET /v1/spectral/linewidth/{dataset_id}`
One line-width map as a single binary frame, with the same unit headers. Query: `method` (`"fwhm"`, the default, or `"ew"`), `rest_freq_hz`, `fast`, `channel_start`, `channel_end` (0, 0); no threshold mask. It shares the cache with the POST routes, so a map computed there is not computed again.

---

### `POST /v1/spectral/baseline/{session_id}/{dataset_id}`
Fit and subtract a per-pixel polynomial or median baseline from a spectral cube.

```json
{
  "session_id": "...",
  "dataset_id": "...",
  "channel_start": 0,
  "channel_end": 0,
  "poly_order": 1,
  "method": "polynomial",
  "line_free_channels": [[5, 15], [80, 120]]
}
```
`method`: `"polynomial"` or `"median"`.
`line_free_channels`: flat list `[5, 6, 7]` or list of ranges `[[5, 15], [80, 120]]`.
`session_id` and `dataset_id` are required in the body; the cube is the body's `dataset_id`, looked up in the session of the `X-Visivo-Session` header (the path segments are not used). A non-cube dataset is 422; a failed fit is `valid: false`.

Response: `valid`, `error`, `new_dataset_id` (registered in session — use it directly for moment computation), `width`, `height`, `depth`, `range_min/max`, `poly_order`, `method`, `fit_channels`, `rms_before`, `rms_after`, `output_path`, `warning`.

The cube is written to Workspace Exports (`VISIVO_EXPORTS_DIR`, default `~/.visivo/exports`) as `<source>_baseline_<fit>_<n>.fits`, with `<fit>` `poly<order>` or `median` and `<n>` the first free number from 1 among the baseline cubes of that source (one series, whatever the fit); it is not a temporary file. The header carries `VSBLKEY`, the identity of the run (cube file, channel range, fit, order and line-free channels, and a version of the method): an identical run keeps the file that holds its key (the result is the same, so nothing is replaced, which also spares a file another process holds open) instead of taking a new number. A new result is written under `.partial/` of the exports folder and renamed onto its claimed name only when the run succeeded, so a failed run keeps the earlier file; if the rename is refused (a Windows file in use) the result takes the next number. A half-written file left by an abandoned run goes when its worker ends, and at start-up when it is over an hour old.

---

### `POST /v1/spectral/stack`
Stack N open cubes into one spectrum: each cube is averaged over its pixels, and the N mean spectra are combined channel by channel. The cubes must share their spatial shape and channel count.

```json
{
  "dataset_ids": ["...", "..."],
  "method": "mean",
  "weight_by": "uniform",
  "weights": []
}
```
`method`: `"mean"` (default), `"median"`, `"weighted_mean"`.
`weight_by`: `"uniform"`, `"rms"`, `"peak"` (used when `method="weighted_mean"` and `weights` is empty).
`weights`: explicit per-cube weights (used only for `"weighted_mean"`); when given there must be one per cube, finite, non-negative and not all zero, otherwise the response is `valid: false`.

Blank (NaN) channels are left out channel by channel: `"mean"` and `"median"` use the cubes that have a value there, and `"weighted_mean"` divides by the weights of those cubes only, so a channel one cube does not cover is not pulled towards zero. A channel no cube covers (or whose only values weigh zero) is NaN.

Response: `valid`, `error`, `rows` (1), `cols` (channels), `scalar_type`, `method`, `n_cubes`, `range_min/max`, `data_base64`, and the axis of the first cube: `spectral_axis` (one value per channel, in `spectral_unit`, the unit its header writes, for example `km/s`; `null` entries where there is none), `spectral_unit`, `spectral_type` (`VRAD`, `FREQ`, … or `CHANNEL`) and `bunit`, and `note` (cubes of another beam, or spectral axes that differ, in which case the axis is the channel number and `spectral_type` is `CHANNEL`; empty otherwise). Cubes in different `BUNIT` are 422 with the reason. A dataset that is not a cube is 422; any other failure is `valid: false`.

To combine the cubes voxel by voxel into a cube, use [`POST /v1/tasks/stack_cube`](tasks-finders.md#post-v1tasksstack_cube).

### `POST /v1/spectral/stack/binary`
Same request. Returns a single binary frame of 1 × channels (same format as `/linewidth/binary`); a failure is 500.

---

### `POST /v1/spectral/axis`

The cube's spectral axis, one value per channel, in a quantity (`native`, `frequency`, `vrad`,
`vopt`) and reference frame (issue #496), and in a unit (`unit`, default `native`: the
quantity's own, issue #582). `unit` is `m/s` or `km/s` for a velocity, `Hz`, `kHz`, `MHz` or
`GHz` for a frequency; one the axis cannot be shown in is a 422. The answer holds `values`,
`unit` (`m/s`, `km/s` for a velocity), `ctype`, `frame`, `native_frame`, `rest_freq_hz`, `note`
and `unit_options`, the units this axis can be shown in (empty when it is neither a velocity
nor a frequency, or in a unit astropy cannot read). The moments and the PV diagram take the
same choice as `spectral_quantity`, `spectral_frame`, `rest_freq_hz` and `spectral_unit`.

## Profiles and line fitting

Spectra are extracted on the node, so the profiler works on multi-GB remote
cubes. The spectral axis is the cube's third axis, converted to world values
through the WCS when it has a spectral axis, otherwise channel numbers with
`spectral_unit: "pix"` and `spectral_type: "CHANNEL"`. Non-finite values come
back as `null`.

### `POST /v1/spectral/probe`
The spectrum at one pixel.

```json
{ "dataset_id": "...", "x": 120.0, "y": 88.0 }
```

`x`, `y` are 0-based pixels, rounded to the nearest integer. Response:
`valid`, `error`, `x`, `y`, `spectral_axis`, `spectral_unit`,
`spectral_type`, `values`. A pixel outside the image, or a dataset that is
not a 3-D cube, is 400; a non-cube dataset entry is 422. The desktop client
reads the live spectrum and what Keep (+) saves of a cube opened as a preview from
this route (one request at a time, at the latest pixel), since the decimated
preview does not hold the full-resolution spectra.

### `POST /v1/spectral/aperture`
The mean spectrum over a circular aperture (NaN-aware mean per channel).

```json
{ "dataset_id": "...", "x": 120.0, "y": 88.0, "radius": 3.0 }
```

`radius` is in pixels (default 3). Response: `valid`, `error`, `x`, `y`,
`radius`, `n_pix`, `spectral_axis`, `spectral_unit`, `spectral_type`,
`values`. An aperture that covers no pixel is 400.

### `POST /v1/spectral/linefit`
Fit one Gaussian, plus an optional linear baseline, to a spectrum the caller
supplies. Stateless: no dataset or session is involved, so the same fit
serves probes, aperture spectra and any external profile.

```json
{ "values": [0.01, 0.02, 0.35, 0.81, 0.33, 0.03],
  "axis":   [1500, 1510, 1520, 1530, 1540, 1550],
  "with_baseline": true,
  "x_min": null, "x_max": null }
```

`x_min` and `x_max` (axis units, optional, either may be omitted, order free)
restrict the fit to a window, such as the range shown in the profiler, so an
edge spike or a second line outside it cannot capture the fit. Omitted, the
whole spectrum is fitted. A window bound that is not finite is 422.

The fit is started from several centres: the strongest channel of the
residual (relative to the median when a baseline is fitted) and of its
boxcar smoothings over 3, 9 and 27 channels, so a broad line is not lost to
one bright spike. Each centre gets up to three starting widths (near-equal
ones are merged): the half-maximum width of the feature (at least one
channel), σ = three channels, and a sixth of the spectrum's span. Of the
converged solutions, the one with the lowest residual sum of squares that is
resolved (σ at least half a channel) and centred inside the fitted range is
kept. When none is, the lowest overall is returned and `fit_warning` says
the result is unreliable (typically a spike or noise); `fit_warning` is
empty otherwise. A single span/6 start used to settle in a broad shallow
minimum on a narrow line over a wide window.

With `with_baseline: true` the model has 5 free parameters and at least 6
finite samples are needed; with `false` only the 3 Gaussian parameters are
fitted (the baseline is fixed at zero) and at least 4 are needed. One sample
more than the parameters keeps a degree of freedom, without which no
uncertainty can be estimated. A fit that lands on a negative width is
reported with `|sigma|` and the covariance is converted to match. Fewer
samples (in the window, when one is given), `values` and `axis` of different
length, or a fit that does not converge from any start, is 422. Response, in the axis units:
`peak`, `center`, `sigma`, `fwhm`, `integrated_flux` (amp·σ·√(2π)), each with
an `_err` companion (`null` when undefined), `continuum` (baseline at the line
centre; 0 without a baseline), `equivalent_width` (`null` without a baseline
or with zero continuum), `baseline` (`[a, b]` of `a + b·x`; `[0, 0]` without a
baseline, which is not fitted), `rms` of the residuals,
`n_points`, `spectral_correlation_factor`, `spectral_correlation_note` and
`fit_warning`.
The errors are inflated by the measured residual autocorrelation factor
(1.0 for independent channels); the note is non-empty when the factor is
2.25 or more, warning that the cause may be a poor model rather than
correlated channels.

#### Several components

With `components` (1 to 8) the same route fits Gaussian and Lorentzian lines
together, with a baseline of `none`, `constant` or `linear` (default); then
`with_baseline` is ignored. Each component:

```json
{ "type": "gaussian",
  "center": 1000.5, "fwhm": 12.0, "amplitude": 4.0,
  "fix_center": false, "fix_fwhm": true, "fix_amplitude": false,
  "range": [990.0, 1010.0] }
```

Every field but `type` (`gaussian`, the default, or `lorentzian`) is optional.
`center`, `fwhm` and `amplitude` (the peak height above the baseline) are
starting values, or the value itself when the matching `fix_*` is set (a fixed
parameter without a value is 422). `range` is the span the user dragged across
the line on the profile: the start comes from the strongest channel in it and
its half-maximum width. What is left out is found: the components with a
`range` or a `center` first, then one at a time from the residual of those
fitted so far, each start refitted jointly with the rest (the same centre and
width starts as the single fit). Automatic components take the sign of the
strongest feature; a line of the other sign needs an `amplitude`. For two or
more automatic components the fit is also started again from the most
prominent peaks of the whole residual, and the lower chi-square is kept, since
blended lines are often swallowed by one broad component in the one-at-a-time
search. `noise` is the per-channel sigma for chi-square; omitted, it is
estimated from the scatter of adjacent-channel differences, which a line does
not inflate.

Every profile is parametrised by peak, centre and FWHM, so the integrated flux
is `k·peak·FWHM` with `k = √(π/(4 ln 2))` for a Gaussian and `π/2` for a
Lorentzian, and its error propagates the peak and width covariance.
Parameters are fitted in coordinates scaled to the window, so a frequency
axis in Hz and a flux in mJy fit as well as channels; widths are bounded
below by 0.2 channel and centres to the window. At least one sample more than
the free parameters is needed (422 otherwise).

Response: `components`, one per line, each with `type`, `center`, `fwhm`,
`peak` and `integrated_flux` and their `_err` (`null` when the covariance is
singular, `0` for a fixed value), `sigma` for a Gaussian and `fixed` (the
three flags); `baseline` (`kind`, `offset` and `slope` at `x_ref`, with
errors); `chi2`, `dof`, `reduced_chi2`, `noise` and `noise_source`, `rms`,
`n_points`, `n_free`, `window`, `spectral_correlation_factor` (the errors are
inflated as in the single fit) and `fit_warning` (a width under half a
channel, a centre at the window edge, components closer than a quarter of the
narrowest FWHM, reduced chi-square above 3). `curve` has `x` (a grid finer
than the channels), `total`, `baseline` and `components` (each line alone,
without the baseline); `residual` has `x` and `values` at the fitted channels.

The copilot's `fit_line` tool takes the same `components`, `baseline`, `x_min`
and `x_max` and runs this worker; the curves are left out of its answer.

## Source finding (synchronous)

### `POST /v1/sourcefind/{dataset_id}`
Run SoFiA-2 on a cube and wait for the result. Body: `{sofia_params}`
(SoFiA parameters as a dictionary; a `dataset_id` field is accepted and
ignored, the path parameter is used).

The parameters pass the same checks as the task route's (allowed sections,
SoFiA-2 2.7 names, no file paths, no line breaks: see
[`/v1/tasks/sourcefind`](tasks-finders.md#post-v1taskssourcefind)); a refused
set is answered `valid: false` with the reason, before SoFiA-2 starts.

Response: `valid`, `error`, `n_sources`, `sources`, `mask_path`,
`catalog_path` (empty when SoFiA did not write them), `exit_code`, and
`summary` (the reliability counts read from SoFiA's output, as in the task
route). A non-cube dataset is 422; no SoFiA-2 executable is 503. SoFiA's exit
8 ("No sources left after filtering") is `valid: true` with `n_sources` 0;
any other SoFiA failure is `valid: false` with SoFiA's `ERROR:` messages and
the end of its output. A run is limited to `VISIVO_SOFIA_TIMEOUT_S` (default 900 s). The
task-based route [`/v1/tasks/sourcefind`](tasks-finders.md#post-v1taskssourcefind)
can be polled and cancelled and also offers the photutils finder.
