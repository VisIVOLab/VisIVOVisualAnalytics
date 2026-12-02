# Regions, PV diagrams, noise: methods and implementation

User reference: [Regions, PV diagrams, noise](../../user/reference/region-pv-noise.md).

## Region spectrum on a preview

The region spectrum is read from the cube the 3-D view holds. At full
resolution every pixel of the region counts. On a preview (every *n*-th pixel,
or block means of the brick pyramid) the preview's samples whose positions fall
inside the region count, and the provenance's *Spectrum from* line says which.
A region smaller than the preview's spacing takes the sample nearest its
centre.

## Region statistics and flux

`POST /v1/regions/stats/{dataset_id}` returns the statistics and a flux. On a
cube with a per-channel `BEAMS` table it uses the beam of the requested channel,
and the header beam otherwise. Integrated flux is the pixel sum divided by the
beam area in pixels. See [Regions API](../backend-api/regions.md).

## Region coordinates

Regions are kept in the cube's full-resolution pixels at double precision.
Positions typed in *Region Properties* and positions read from a region file
are converted by the backend with the dataset's full WCS (projection,
rotation, skew, unequal pixel scales, distortion), never with the viewer's
axis labels, at sub-pixel precision. ds9 `physical` coordinates go through the
image's `LTM`/`LTV` keywords; each size keeps its own unit (`1'`, `30"`,
`0.01d`). An annulus written with several radii (`annulus(x,y,r1,r2,r3)`)
becomes one ring per pair of radii, named *Annulus, line 4, ring 1/2*, moved
together.

## PV sampling

- One sample every pixel along the path, using the finer pixel size when
  pixels are not square (measured on the sky), so the offset axis is exactly
  linear for diagonal and curved paths.
- Values are bilinear at sub-pixel positions; a blank (NaN) neighbour is left
  out instead of blanking the sample.
- Across the path, *Width* samples one pixel apart are averaged. The band is
  that many sample steps wide on the sky, so its width in arcsec is *Width* times
  the step; the display draws the same band (`pvpath::bandEdges`).
- A spectral range (channels, or values of the chosen axis) is turned into
  channels before anything is read: only those are sampled, and every spectral
  axis written describes just them.
- *Smooth curve* uses a centripetal Catmull-Rom spline through the vertices.
- The spectral coordinate is placed by value, so `CDELT3 < 0` (usual for HI
  cubes) and non-linear axes (`VOPT-F2W`) are drawn where they belong. Up to
  version 1.0.1 a decreasing axis was drawn mirrored.
- The computation runs on the backend at full resolution and reads only the
  pixels around the path. A transposed cube (spectral axis not last) is
  refused.
- While a path is dragged the diagram is recomputed shortly after the pointer
  pauses; if a computation is running, only the latest shape is computed next.

The FITS written by *Save as FITS…* is computed from the path of the displayed
diagram:

| Card | Content |
|---|---|
| `CTYPE1 = 'OFFSET'`, `CUNIT1 = 'arcsec'` | offset along the path, `CRVAL1 = 0` at the first vertex, `CDELT1` = sample step |
| `CTYPE2`, `CUNIT2`, `CRVAL2`, `CDELT2`, `CRPIX2` | the cube's own spectral axis, algorithm and parameters included |
| `BUNIT`, `BMAJ`, `BMIN`, `BPA` | from the cube |
| `RESTFRQ`, `SPECSYS`, … | copied when present |
| `PVWIDTH`, `PVWIDARC`, `PVSTEP` | width (cube pixels and arcsec) and sample step (arcsec) |
| `PVCHAN1`, `PVCHAN2` | first and last cube channel kept (0-based) |
| `HISTORY` | every vertex, numbered from 1 as on the display, in pixels and in sky coordinates |

See [`POST /v1/products/pv_fits`](../backend-api/products.md).

## Gaussian components of a region

`backend/app/compute/image_components.py` (`worker_image_fit`), behind
[`POST /v1/photometry/image_fit`](../backend-api/image.md). User reference:
[Gaussian components of a region](../../user/reference/region-pv-noise.md#gaussian-components-of-a-region).

- **What is read.** `_select_image_plane` (the plane selection of the photometry
  routes, with a new `window` argument) reads the region's bounding box, plus a
  margin for the noise measurement (the larger of 6 times the box and 256
  pixels, at most 1500), never the whole plane. The pixels whose centre is
  inside the region (`app.region_stats.Region.mask`) are fitted.
- **Model.** `Σ A_k exp(-r_k²/2) + background` over the masked pixels, `r_k`
  measured along an ellipse of sigmas `σ_a`, `σ_b` at angle `θ` (counter-clockwise
  from +x in pixels). Fitted by `scipy.optimize.least_squares` (trust region,
  bounds: `σ ≥ 0.3` pixel, centres within half a window of it) in pixels of
  the window and amplitudes in units of the strongest component; a fixed value
  is left out of the free vector. The covariance is `(JᵀJ)⁻¹ s²` of the free
  parameters.
- **Errors.** By default `empirical_fit_errors` (the single-source fit's
  correlated-noise measurement, R-24): the fitted model is injected into
  source-free parts of the same image, refitted from the solution (at least 60
  refits and three per free parameter), and the covariance of the recovered
  parameters replaces the fit's. On beam-correlated noise the fit's covariance is
  too small by 3 to 8 times; on 12 synthetic realisations with two sources the
  integrated flux was within 1.07 σ rms of the truth (largest 3.1 σ). Without a
  source-free part, the covariance is used and the answer says so.
- **Derived values.** Integrated flux `2π A σ_a σ_b` (Jy after the beam area
  in pixels for Jy/beam data), its error by full-covariance propagation over
  amplitude and widths. FWHM `2√(2 ln 2) σ`, major the larger. The angle is
  taken to the sky with `_sky_axes_in_pixel_frame` (the WCS's own North and East
  at the region, so a rotated or flipped image and a Galactic one are right),
  which is also what puts the beam in the pixel frame.
- **Deconvolution.** `_deconvolve_gaussian_beam` (Wild 1970, angle aware) on the
  fitted ellipse. Its error and upper limit come from 300 draws from the
  covariance, deconvolved one by one: an unresolved draw counts as size 0, so the
  error of a point source is the width of what the data allow, the best fit is
  0, and `major_upper_arcsec` is the 95th percentile.
- **Frames.** `x`, `y` and the region are in the viewer's pixels:
  `pixel_origin` is added to the file's pixel indices. The model and the
  residual cover the region's bounding box; the residual is `NaN` where the data
  is.

Validation (`backend/tests/test_image_fit.py`): two sources of 1.0 and 0.6 Jy,
convolved with a 6 × 4 arcsec beam at 30 degrees (the source and the beam added
as covariances, a rotated and a Gaussian-noise field), recovered within 3.5 σ in
position, flux, observed and deconvolved sizes and position angle; a point
source (intrinsic size 0.01 arcsec) deconvolves to a size within 2 σ of zero in
at least 5 of 6 noise realisations; fixed parameters stay fixed; a refit from
the previous result keeps the flux.

## Noise estimate and blank pixels

σ = 1.4826 × MAD per channel over the box. MAD × 1.4826 equals the standard
deviation for Gaussian noise and is insensitive to up to 50 % contamination by
sources or artefacts.

Many cubes use exactly 0.0 for off-source pixels. Over a box that mostly
covers them, the median and the MAD are both 0 and σ = 0. When more than half
the finite pixels of a channel are exactly 0, the zeros are excluded from that
channel's MAD; when they are a minority they are kept, because baseline-
subtracted or calibrated cubes have noise centred on zero.

The response's `blank_fraction` (0 to 1, the fraction of finite pixels in the
box that are exactly 0) drives the warning: above 20 % a note that the result
was computed over all finite pixels; above 50 % the advice to pick a box inside
the data, with σ and MAD computed on the non-zero pixels only.

The value passed to other tools is the median of the per-channel σ. See
[`POST /v1/cube/noise`](../backend-api/cube.md).
