# Image, astrometry and photometry

Two-dimensional images: previews, tiles and filtering, cross-matching and
reprojection, and photometry.

## Image

### `POST /v1/image/preview`
```json
{ "dataset_id": "...", "max_longest_side": 1024 }
```
Returns a downsampled float32 image (`data_base64`, with `compression` naming its encoding when compressed) + `width`, `height`, `full_width`, `full_height`, `scalar_type`, `range_min`, `range_max`, `is_preview`, `preview_scale_factor`. `max_longest_side` defaults to 1536. **Out-of-core**: reads only the decimated pixels from the memmap (via `np.ix_`), so a multi-GB mosaic is never fully loaded just to preview it.

### `POST /v1/image/full`
Same response, no size cap; the request is `{dataset_id}` only. A non-image
dataset is answered `valid: false` here and 422 on `/preview` and `/tile`. **Loads the whole plane into RAM** — use `/v1/image/tile` (or `/v1/image/preview`) for large mosaics.

### `POST /v1/image/filter`
Gaussian-smooth and/or shrink a FITS **file** into a new one in the Workspace.
Either step may be skipped, but not both. A cube is filtered plane by plane —
this is a spatial operation, and smoothing along the spectral axis would be a
different instrument.

```json
{ "path": "/data/map.fits", "smooth_fwhm_pixels": 3.0,
  "regrid_factor": 2, "combine": "auto", "output_basename": "" }
```
Returns `output_path`, `workspace_filename`, `width`, `height`, `depth`,
`range_min`, `range_max`, `bunit`, `combine`, `smooth_fwhm_pixels`,
`smooth_fwhm_arcsec`, `regrid_factor`, `flux_scale` and `beam_missing`
(a per-beam map was smoothed but its header has no beam, so the values could
not be rescaled). A truncated FITS file
is refused with `valid: false` and the message of the
[open routes](datasets.md#post-v1datasetsopen).

This is the legacy's *Filter FITS*, with three corrections that only show up
later, in the photometry:

| | |
|---|---|
| **Blanks stay blank** | The convolution is normalised by the smoothed coverage, so a NaN neither spreads over the kernel footprint nor drags its neighbours towards zero. libwcs' `FiltFITS` ate a 4σ-wide hole around every blank pixel. |
| **The beam grows — and the flux follows it** | `BMAJ`/`BMIN` are summed in quadrature with the kernel, *and* the pixels are scaled by the ratio of beam areas when the unit is per beam (`flux_scale` in the reply, and a `HISTORY` card). Convolution preserves the **sum** of the pixels; in Jy/beam the integrated flux is that sum divided by the beam area, so a wider beam with unchanged numbers means less flux — a source smoothed with a kernel equal to its own beam would appear to lose half of it. Per-pixel and per-solid-angle units are not scaled: their sum, respectively their surface brightness, is already what the convolution preserves. |
| **The unit decides how to combine** | `combine: "auto"` reads `BUNIT`: a per-pixel unit (Jy/pixel) is **summed**, surface brightness (Jy/beam, MJy/sr) **averaged**. Averaging a Jy/pixel map loses flux by the square of the factor. `"mean"`/`"sum"` force it. |

The WCS is moved onto the new grid: `CRPIX' = (CRPIX − 0.5)/f + 0.5` (the
half-pixel terms are the difference between FITS' 1-based pixel centres and the
block edges — dropping them puts the map half a block off), `CDELT` and any
`CD`/`PC` matrix scaled by `f`, and the WCS keywords of axes squeezed out of the
data are dropped and the rest renumbered. SIP distortion coefficients, which are
polynomials in pixel offsets, are rescaled with the grid: `A_p_q`, `B_p_q`,
`AP_p_q` and `BP_p_q` by `f^(p+q−1)`, `A_DMAX`/`B_DMAX` by `1/f`, so each
output pixel keeps the sky position of the centre of its block (to 10⁻³ pixel in
the tests; left unscaled, a cubic SIP put block centres 0.44 pixel off at ×2).
Lookup-table distortions (`CPDIS`, `D2IM`) are not rescaled.

### `POST /v1/image/tile`
Out-of-core pyramid tile of a 2-D image mosaic, so multi-GB mosaics can be
panned / zoomed without materialising the full plane (unlike `full` /
`preview`).

- An image up to `VISIVO_IMAGE_PYRAMID_BYTES` (as float32, default 256 MiB) is
  read from the file: level `L` takes every `2**L`-th pixel (nearest
  neighbour), so pixel `i` of the tile is source pixel `i * 2**L` of its tile.
- A larger image is read from its **averaged pyramid**
  ([Brick pyramid](../design/brick-pyramid.md#images)): pixel `i` of level `L` stands
  for source pixels `i * 2**L .. (i + 1) * 2**L - 1` and is placed at their
  centre, `(2**L - 1) / 2` further on. Its value is the mean of the 2x2 means of
  the level below over the finite ones: the mean of those source pixels where
  they are all finite. A build that fails is not tried again for that version
  of the file (until the backend restarts). The first tile asked for starts its
  build in the background (as for a cube's remote view, shared by every
  request and backend through its lock); until it is ready, tiles come from
  the file, sampled.
```json
{ "dataset_id": "...", "level": 0, "tile_x": 0, "tile_y": 0, "tile_size": 256 }
```
- `level` — pyramid level: `0` = full resolution, `L` reduces by `2**L` (sampled or averaged, above). Must be `0..num_levels-1`.
- `tile_x` / `tile_y` — tile indices at that level; each tile covers `tile_size` downsampled pixels per axis.
- `tile_size` — output tile edge in pixels (1–4096, default 256).

Response: `width` / `height` (actual tile dims, smaller at edges), `full_width` / `full_height`, `level`, `num_levels`, `tile_x`, `tile_y`, `tile_size`, `range_min` / `range_max`, `averaged` (the tile comes from the averaged pyramid; `false` at level 0, where both are the same pixels), `pyramid` (`"none"` for an image below the size, `"building"`, `"ready"` or `"failed"`), `pyramid_progress` (0 to 1), `scalar_type`, `compression`, base64 `data_base64`. Out-of-range tile or `level ≥ num_levels` → 422; non-image dataset → 422.

The tiling is the same either way (level `L` is `ceil(n / 2**L)` pixels per axis), so a client can mix levels but should not mix the two kinds of tile in one picture: the desktop assembles a view again when it finds both, and places averaged tiles at the centre of their cells.

---

## Astrometry

### `GET /v1/astrometry/crossmatch/{dataset_id}`
Cross-match the image footprint against an external catalogue via `astroquery`.

Query params: `catalogue` (`simbad` | `2MASS` | `NVSS` | `FIRST`, default `simbad`), `radius_arcsec` (default 60), `max_sources` (1–5000, default 500).

Response: `{ valid, error, n_sources, sources, truncated, centre_ra_deg, centre_dec_deg, search_radius_deg, catalogue_host }`, where `catalogue_host` is the host that answered (a mirror when CDS was down), and each source is `{ ra_deg, dec_deg, name, catalogue_id, separation_arcsec }`. All positions, the centre included, are ICRS whatever the image's frame: the image centre is converted from the image's celestial frame (Galactic, FK5, FK4, ICRS, as astropy reads it from the header) to ICRS for the query, and each source is converted back to that frame before it is projected for the crop. A WCS astropy cannot name a frame for is taken to be ICRS. The `X-Truncated` header mirrors `truncated`. Sources are cropped to the **valid (finite) image pixels** — those projecting onto the blank/NaN border of a non-rectangular footprint are dropped. When the field exceeds `max_sources`, the retained set is a **uniform spatial sub-sample** across the footprint (queried against a generous upstream row cap) rather than only the sources nearest the image centre, so coverage stays representative. Catalogue column names are resolved case-insensitively (robust across `astroquery` versions), and unparseable rows are skipped rather than failing the whole query. Errors map to HTTP: missing `astroquery` → 503, unknown catalogue → 422, every host of the catalogue service unavailable → 503 with a `detail` naming each host tried and what it answered (see [Catalogue services and their mirrors](../configuration.md#catalogue-services-and-their-mirrors)).

### `POST /v1/astrometry/reproject/{dataset_id}`
```json
{ "target_wcs": { "...": "FITS WCS header cards" }, "target_shape": [ny, nx], "order": 1 }
```
or, to land on the sky grid of a dataset already open in the session (a cube):
```json
{ "reference_dataset_id": "ds_...", "order": 3 }
```
Reprojects one image plane (the first channel of a cube, first Stokes plane of a 4-D cube) onto a target WCS/grid, writes a new FITS to the session workspace, and registers it. With `reference_dataset_id` the target is that dataset's celestial WCS, read from its file as a clean 2-D header (a cube's spectral and Stokes axes are dropped), and its sky-plane shape: the result has the cube's width and height and its pixel (x, y) is the sky of the cube's pixel (x, y), whatever the two files' projections (a TAN image on a Galactic CAR cube is handled by astropy, not by the client). `order` is 1 (bilinear) or 3 (flux-conserving, `reproject_exact`: the one to use when the source has finer pixels than the target). The output header is the target WCS plus the source's `BUNIT`, `BTYPE`, beam (`BMAJ`/`BMIN`/`BPA`, taken from the `BEAMS` table entry of the reprojected channel when there is one) and provenance keys (`OBJECT`, `TELESCOP`, `INSTRUME`, `OBSERVER`, `ORIGIN`); a key the target already defines is never overwritten, and a target naming any beam key keeps its own beam whole. Response: `{ valid, new_dataset_id, width, height, range_min, range_max, finite_fraction, bunit, output_path, order }`, where `finite_fraction` is the share of the target grid the source covers (0: the two share no sky). Neither a target nor a reference → 422; a reference without a celestial WCS → 422; missing `reproject` package → 503. Both the reference grid and the source WCS are built from the dataset's repaired header (the one the viewers use), so a file whose angular `CUNIT` is spelled `DEGREE`, `DEGREES` or `Deg` is read as degrees rather than refused. The desktop client's *Add 2-D Map to Session* (cube window) uses the `reference_dataset_id` form.

---

## Photometry

Implemented in `backend/app/routers/photometry.py`. Positions are ICRS
RA/Dec in degrees, so the dataset needs a celestial WCS. They are converted to
the image's own celestial frame (FK5 or FK4 with the header's equinox,
Galactic, …) before they become a pixel. The frame is the one astropy reads
from the header: an equatorial image with neither `RADESYS` nor `EQUINOX` is
ICRS, one with only `EQUINOX` is FK4 (before 1984) or FK5; one whose frame
astropy cannot name is taken to be ICRS.

`channel` selects the plane of a cube along its spectral axis (`null` = the
first; a channel beyond the cube is clamped to the last plane). The spectral and
Stokes axes are found from the header, so a 4-D cube stored either as
(Stokes, spectral, y, x) or (spectral, Stokes, y, x) gives the same plane. On a
Stokes axis Stokes I is measured; a multi-plane Stokes axis without I is
refused (422), and a single labelled plane (a Q map of a one-file-per-plane
release) is measured as that plane. A cube with a second non-degenerate axis
besides the spectral one and Stokes, or whose sky axes are not `NAXIS1`/`NAXIS2`,
is refused (422). Both responses carry `resolved_channel` (the spectral plane
actually measured, `null` for an image) and `stokes` (`"I"`, the label of a
single-plane file, or `null` without a Stokes axis).

### `POST /v1/photometry/aperture/{dataset_id}`
Circular-aperture flux with an optional background annulus.

```json
{ "ra_deg": 83.822, "dec_deg": -5.391, "aperture_arcsec": 10.0,
  "annulus_inner_arcsec": 15.0, "annulus_outer_arcsec": 25.0, "channel": null }
```

An annulus of 0/0 (the default) means no background subtraction. Response:
`valid`, `error`, `flux_jy`, `flux_err_jy`, `flux`, `flux_err`, `flux_unit`,
`beam_area_pix`, `background_per_pix`, `background_rms_per_pix`, `bunit`,
`n_pix_aperture`, `aperture_area_pix`, `channel`, `resolved_channel`, `stokes`,
`pix_x`, `pix_y`, `pixel_scale_arcsec`.
`flux` is always the summed brightness in `flux_unit`; `flux_jy` is the
beam-corrected flux in Jy and is `null` unless the data are per beam with a
known beam. Errors: 503 without photutils, 422 without a celestial WCS or for
an unusable aperture, 500 otherwise.

### `POST /v1/photometry/gaussfit/{dataset_id}`
Fit a 2-D elliptical Gaussian plus a constant background in a box around a
position.

```json
{ "ra_deg": 83.822, "dec_deg": -5.391, "box_arcsec": 60.0, "channel": null }
```

Response: `valid`, `error`, `peak_jy_beam`, `peak_err`,
`integrated_flux_jy` and `integrated_flux_err_jy` (`null` unless per-beam
data with a known beam), `integrated_flux`, `integrated_flux_err`,
`integrated_flux_unit`, `beam_area_pix`, `bunit`, `major_arcsec`,
`minor_arcsec` (FWHM) with `_err_arcsec` companions, `pa_deg`, `pa_err_deg`,
`deconvolved_major_arcsec`, `deconvolved_minor_arcsec`,
`deconvolved_pa_deg`, `fit_rms`, `error_method`, `error_trials`,
`diagnostic_covariance_err`, `diagnostic_covariance_integrated_err`,
`resolved_channel`, `stokes`, `center_pix_x`, `center_pix_y`, `background`.
The beam position angle is read in the image's own frame (Galactic North on a
GLON/GLAT image).

`error_method` says how the error bars were obtained: `empirical` (the model
injected into source-free parts of the image and refitted, which accounts for
beam-correlated noise) or `covariance` (the fit covariance, which assumes
independent pixels and underestimates errors on interferometric images; used
when the field is too crowded). The `diagnostic_covariance_*` fields are set
only in the second case. No WCS, a box that is too small or a position off the
image is 422; a fit that fails is 500.

### `POST /v1/photometry/image_fit/{dataset_id}`
Fit several elliptical Gaussian components, with an optional constant or planar
background, to a region of an image or of one plane of a cube (issue #493).
`gaussfit` fits one source in a box round a sky position; this is the general
form and shares its beam handling, deconvolution and error measurement.

```json
{ "channel": null,
  "region": { "shape": "box", "frame": "image", "unit": "pix",
              "center": [210, 190], "size": [101, 76], "angle_deg": 0 },
  "components": [ { "x": 210.5, "y": 205.0, "peak": 1.2,
                    "major_fwhm_arcsec": 9.0, "minor_fwhm_arcsec": 6.0, "pa_deg": 100,
                    "fix_pa": true } ],
  "auto_components": 0,
  "background": "constant",
  "error_method": "empirical",
  "pixel_origin": [0, 0] }
```

- `region` is a canonical image-frame region (0-based pixels of the viewer's
  grid). Only its bounding box is read from the file; the pixels whose centre is
  inside it are fitted. Without it, an image of at most 10⁶ pixels is fitted
  whole and a larger one is refused (422). A region of more than 4·10⁶ pixels
  is refused.
- `components` are starting guesses: `x`, `y` are required; `peak`,
  `major_fwhm_arcsec`, `minor_fwhm_arcsec`, `pa_deg` (East of North) default to
  the pixel under x, y and to the beam (3 pixels without one). `fix_x`,
  `fix_y`, `fix_peak`, `fix_major`, `fix_minor`, `fix_pa` hold a value fixed.
  With no components, `auto_components` (1 to 8) starts from the brightest
  peaks of the smoothed region, at least a beam apart.
- `background` is `none`, `constant` or `plane`, or an object
  `{ "kind", "c0", "cx", "cy", "fixed" }` to start from: a refit passes the
  previous one back. `c0` is the value at the middle of the fitted window,
  `cx`, `cy` are per pixel.
- `error_method`: `empirical` (default) refits the fitted model injected into
  source-free parts of the image (`empirical_fit_errors`, as `gaussfit`);
  `covariance` takes the fit's covariance, which assumes independent pixels.
  When no source-free part is found the answer says so in `notes` and falls
  back to the covariance; `error_method` then reads `covariance`.
- `pixel_origin` `[x, y]` is added to the file's pixel indices before they are
  compared with `region` and the components: a map cropped out of a cube is
  fitted in the cube's pixels.

Response: `valid`, `error`, `components`, `background` (`kind`, `c0`,
`c0_err`, …), `n_components`, `n_pixels`, `n_free`, `residual_rms`,
`converged`, `n_evaluations`, `error_method`, `error_trials`, `notes`, `bunit`,
`flux_unit`, `beam` (`major_arcsec`, `minor_arcsec`, `pa_deg`, `area_pix`, or
`null`), `pixel_scale_arcsec`, `frame`, `resolved_channel`, `stokes`, `window`
(`x0`, `y0`, `width`, `height`: the region's bounding box in the viewer's
pixels), `model_base64` and `residual_base64` (float32, `height` rows of
`width`, the residual `NaN` where the data is).

Each component has `x`, `y` (+ `_err`), `peak`, `integrated_flux` (+ `_err`;
Jy for per-beam data with a beam, else the image's unit times pixel², named in
`integrated_flux_unit`), `major_fwhm_arcsec`, `minor_fwhm_arcsec` and `pa_deg`
(+ `_err`), `position_err_arcsec`, `world` (`lon_deg`, `lat_deg` in the image's
`frame`, `ra_deg`, `dec_deg` ICRS), `ellipse` (`center`, `semi_axes` in pixels,
`angle_deg` counter-clockwise from +x: what a region needs), `fixed`, and
`deconvolved`: `null` without a beam, else `major_arcsec`, `minor_arcsec`,
`pa_deg`, `resolved`, `major_err_arcsec`, `minor_err_arcsec`, `pa_err_deg`,
`major_upper_arcsec` (95 % upper limit) and `resolved_fraction`. An unresolved
component has a deconvolved size of 0. Bad region, component or plane is 422;
a fit that fails is 500.
