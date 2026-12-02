# Cosmology and analysis

Distances and power spectra, full-resolution cube statistics, HI products
and skeletons.

## Cosmology

Every route on this page has a desktop entry; the table in
[Cosmology tools](../methods/cosmology.md#routes-and-desktop-entries) says which.

### `POST /v1/cosmology/distance`
Single redshift under a named preset.
```json
{ "z": 0.5, "model": "Planck18" }
```
Returns `{valid, error, z, model, comoving_Mpc, luminosity_Mpc,
scale_kpc_per_arcsec, proper_motion_kpc_per_arcsec}`. `scale_kpc_per_arcsec`
is the proper transverse scale, kpc of proper length per arcsecond (D_A per
arcsecond; 0 at z = 0). `proper_motion_kpc_per_arcsec` carries the same number
under its old name, which wrongly suggested a proper motion: it is
**deprecated** (marked so in the OpenAPI schema), kept for one release so
existing clients keep working, and will then be removed; read
`scale_kpc_per_arcsec`. `model` defaults to `Planck18`; an unknown model, or a
negative, non-finite or larger than 10 000 `z` (where the integrals return 0 Mpc), is answered with `valid: false`. It has no angular-diameter distance, lookback time or age: for
a preset other than Planck18 the desktop calculator leaves those columns empty.

### `POST /v1/cosmology/distance/batch`
```json
{ "redshifts": [0.1, 0.5, 1.0], "model": "Planck15" }
```
Returns comoving distances, `distances_Mpc[]`, in the same order. Supported models: `Planck18`,
`Planck15`, `Planck13`, `WMAP9`. Up to 100 000 redshifts; a negative,
non-finite or larger than 10 000 entry comes back as `null` at its position rather than as 0 Mpc,
which would be indistinguishable from a genuine z = 0.

### `GET /v1/cosmology/distances`
Comoving, luminosity and angular-diameter distances (`comoving_Mpc`,
`luminosity_Mpc`, `angular_diameter_Mpc`), lookback time and the age of the
universe at z (`lookback_time_Gyr`, `age_Gyr`), for one redshift in `[0, 20]`.
With no parameters it computes astropy's `Planck18`; with `H0`, `Om0`, `Ode0`
as query parameters an arbitrary flat-or-open `LambdaCDM` (`H0` in `[40, 120]`
km/s/Mpc, `Om0` and `Ode0` in `[0, 1.5]`, `Om0 + Ode0 ≤ 1`; omitted ones
default to Planck18's). That model has `Tcmb0 = 0`, so no radiation term.
Unphysical input is refused with 422.

A quantity with no finite value for the model is answered as `null`, and the
rest of the answer is kept. The case that occurs is de Sitter (`Om0=0`,
`Ode0=1`): it has no Big Bang, so `age_Gyr` is `null` while the distances
(`D_C = c z / H0`) and the lookback time (`ln(1 + z) / H0`) are numbers. The
same rule holds on every cosmology route: no answer carries `NaN` or
`Infinity`, which JSON cannot encode. A request body carrying the JSON literal
`NaN` or `Infinity` in a field that refuses it gets the usual 422, with the
echoed value as `null`.

Client binding: `BackendClient::requestCosmologyDistances(z, custom)`. The
desktop calculator uses it for Planck18's D_A, lookback time and age and for
every custom model; the 3-D catalogue viewer uses it for its Custom model.

### `POST /v1/cosmology/angular_power/{dataset_id}` · `GET /v1/cosmology/powerspectrum/{dataset_id}`
Azimuthally averaged 2-D power spectrum of an image plane (the GET is the
spec-conformant alias of the POST; same worker).

It is a **relative texture spectrum, not a calibrated Cℓ**: a Hann-windowed
`|FFT|²` with the window's power loss corrected, no mask or beam deconvolution.
`calibrated` is `false` in every response for that reason.

Request: `channel` (default 0) and `n_bins` (default 64), in the body of the
POST or as query parameters of the GET. Returns `k_bins` (pixel⁻¹, `k_unit`),
`ell`, `cl` / `power` (`power_unit`), `cl_err`, `n_modes`, `mode_coupling`,
`calibrated`, `note`, `channel`, `n_bins`, `width`, `height`, plus:

| field | meaning |
| --- | --- |
| `ell_is_angular` | whether `ell` is an angular multipole at all. `false` when the header carries no celestial WCS — or when its celestial axes are not the plane that was sliced out — and `ell` then repeats `k_bins`. |
| `pixel_scale_arcsec` | the scale the conversion used, `null` when there was none. |

The distinction matters: `spatial_pixel_scale_arcsec()` answers 3600″ for a
header with no WCS (astropy's one-degree-per-pixel default), so asking it
unconditionally produced a multipole axis computed from a pixel size nobody had
stated. `cl_err` is the uncertainty of THIS estimator and is `null` for a bin
with fewer than 3 modes; judge a bin by its EFFECTIVE mode count,
`n_modes / mode_coupling²`.

---

## Analysis

Implemented in `backend/app/routers/analysis.py`. Errors are HTTP: 422 for an
unusable input, 503 for a missing optional package, 500 for an unexpected
failure.

### `GET /v1/analysis/cube-stats/{dataset_id}`
Whole-dataset pixel statistics on the full-resolution data (the client's own
statistics are computed on the decimated preview), in bounded memory whatever
the cube's size (`backend/app/cube_stats.py`). Cached per file version (path,
device, inode, size, modification and change times, so a file replaced or
rewritten in place is computed again; up to 64 entries) and per `exact`. A
`sampled` answer is not cached: it reads only its sample, and once the
cube's pyramid is ready the next request takes the pyramid's numbers.

How the numbers are made depends on the dataset's size against the
full-resolution threshold, the rule of `recommended_load_mode` in
[`/v1/datasets/open`](datasets.md):

- **Below the threshold, or with `?exact=true`** (`source: "exact"`): one pass
  over every voxel, read slab by slab (32 MB of values) with positional reads,
  so the backend holds one slab at a time and nothing of the file stays
  mapped. A FITS file compressed as a whole (gzip, bzip2, xz) is read the same
  way through its decompressing stream, a tile-compressed image tile by tile.
  Such a stream is always given the exact pass, whatever its size: reaching a
  sample would decompress nearly all of it anyway.
  The median is of every finite voxel of a cube under 8 M voxels, else of a
  strided sample of about 4 M of them (`median_exact: false`). A 32 GB cube
  takes about 16 s on a laptop SSD, and the request cannot be cancelled.
- **At or above it** (`preview_only`; for a compressed file, the size of its
  cube counts too), never a pass over the whole file:
  - with a ready brick pyramid (`source: "pyramid"`): `min` and `max` are
    those of the level-0 bricks (the pyramid holds float32: exact for float32
    data and integers of up to 16 bits, rounded otherwise), `mean` is the
    voxel-weighted mean of the finest level of at most 2^24 voxels
    (`pyramid_level`). That is the cube's mean, to float32 rounding, when the
    cube has no blank voxels and its axes are multiples of the level's block;
    otherwise partial blocks weigh slightly off (2e-4 of the mean on a
    67 x 97 x 131 gradient). The rest comes from a sample as below;
  - without one (`source: "sampled"`): everything from a sample of about 4 M
    voxels, bands of whole rows spread evenly over the planes. `min` and `max`
    are then the sample's, so inside the true range.

  Counts are the sample's share of finite voxels times `total_count`, and
  `sum` is `mean × valid_count`.

A file that can only be read whole (a FITS file in a zip archive) above the
threshold is 422 unless `exact=true`.

Response: `valid`, `error`, `cached`, `total_count`, `valid_count`,
`blanked_count`, `min`, `max`, `mean`, `median`, `std`, `rms`, `mad_sigma`
(1.4826 × MAD), `sum`, `bunit`, `median_exact` (`false` when the median was
estimated from a sample), `source` (`exact`, `pyramid` or `sampled`),
`exact_fields` (the fields that are exact: all but a sampled median for
`exact`; `total_count`, plus `min` and `max` when the pyramid holds them
without rounding, for `pyramid`; `total_count` for `sampled`),
`sample_count` (voxels in the median sample for `exact`, voxels read for the
others) and, for `pyramid`, `pyramid_level`.

`histogram_counts` (256 integers, absent when `min` equals `max`) are the
counts of that same sample in equal bins over `min`..`max`: for `exact` the
sample is every finite voxel of a cube under 8 M voxels, else a strided sample
of about 4 M of them. The colour map editor of a 3-D view drawn only on the
backend plots them, since the desktop holds no voxels of such a view. The
assistant's `cube_statistics` tool leaves them out.

### `POST /v1/analysis/hi-products/{dataset_id}`
Optically thin HI column density and integrated HI mass from the moment-0 map.

```json
{ "channel_start": null, "channel_end": null, "distance_mpc": 12.3,
  "mask_enabled": true, "threshold_value": 0.0, "threshold_auto": true,
  "rest_freq_hz": null }
```

`channel_start` and `channel_end` are inclusive channel indices. Each defaults
to `null`, meaning that end of the spectral axis, so omitting both integrates
the whole cube; `channel_start == channel_end` integrates that one channel.
Indices beyond the cube are clamped; `channel_end < channel_start` is 422.
(Before this change `channel_end <= channel_start`, including an explicit
`0, 0`, meant the whole cube.)

The cube must be in a per-beam unit with a known beam (`BMAJ`/`BMIN`), with a
velocity spectral axis or, for a frequency axis, a `rest_freq_hz`; otherwise
422. A non-cube dataset is 422. Masking works as for
[`/v1/products/moment`](products.md#post-v1productsmoment). Without a mask the
integral covers every finite pixel of the channel range (noise and other
sources included), and the response carries a warning saying so.

Response: `valid`, `error`, `channel_start`, `channel_end` (the clamped range
used), `n_channels_in_cube`, `beam_arcsec`, `beam_area_pix`, `mask_enabled`,
`threshold_auto`, `threshold_used`, `n_pixels_summed`, `warnings`,
`nhi_unit` (`cm^-2`), `nhi_min`, `nhi_max`, `nhi_median`,
`integrated_flux_jy_kms`, `distance_mpc`, `hi_mass_msun`,
`hi_mass_log10_msun` (`null` without a distance), `optically_thin` (`true`),
`redshift`, `region`.

A velocity axis in any astropy spelling is accepted: a `VELO-HEL` axis without
`CUNIT3` reads as `m.s**-1`, which used to be refused.

**One region** (issue #401). Optional fields:

```json
{ "channel_start": 20, "channel_end": 100, "distance_mpc": 25.0,
  "region": { "frame": "image", "shape": "circle", "center": [434.6, 278.8], "radius": 14.9 },
  "background_region": { "frame": "image", "shape": "annulus",
                         "center": [473.0, 305.5], "radii": [29.9, 39.9] },
  "redshift": null }
```

`region` and `background_region` are canonical image-frame regions (0-based
full-resolution pixels of the sky plane, the form
[`/v1/regions/stats`](regions.md) takes); another frame is 422, as is a region
with a missing size or a background without a region. With `region`, the
response's `region` object holds the region's flux:

S = (Σ − N · mean_bg) / Ω,  σ_S² = σ² N / Ω + σ² N² / (N_bg Ω)

over the region's N finite pixels of the moment-0 map in Jy/beam·km/s, Ω the
beam area in pixels. With `background_region`, mean_bg and σ are the mean and
standard deviation of its N_bg pixels (all of them, as a region's statistics
count them, even where it overlaps the source); the second term is the error
of that mean, subtracted N times. Without it nothing is subtracted, σ is the
MAD σ of the whole map and the second term goes. A background with no valid
pixel is 422. Fields: `n_pixels`, `sum_jy_beam_kms`, `beam_area_pix`,
`flux_jy_kms`, `flux_error_jy_kms` (`null` when σ cannot be measured: zero,
or a one-pixel background), `error_from` (`background` or `map_noise`),
`background_n_pixels`, `background_mean_jy_beam_kms`,
`background_sigma_jy_beam_kms` (with a background) or
`map_sigma_jy_beam_kms` (without), `warnings`, `hi_mass_msun` and
`hi_mass_error_msun` (`null` without a distance). `warnings` says when the
map was computed with `mask_enabled`, or when more than a fifth of the noise
pixels are exactly 0 or blank (a masked or thresholded map): the flux is then
biased (faint emission below the threshold is lost) and the error too small.

The mass is M_HI = 2.356×10⁵ D² S with `distance_mpc`. `redshift` without
`distance_mpc` sets the distance to the Planck18 luminosity distance D_L, and
the mass, of the region and of the whole field, to
M_HI = 2.356×10⁵ D_L² S / (1 + z) (Meyer et al. 2017, PASA 34, 52). Below
cz ≈ 1000 km/s peculiar velocities dominate such a distance. The whole-field
fields are returned beside the region.

On HCG 44 (`hgc44.fits`, channels 20–100, the four galaxies and the background
annulus of the HCG 44 use case) this gives
NGC 3190 3.32 ± 0.27, NGC 3187 5.80 ± 0.35 and NGC 3185 1.36 ± 0.35 Jy km/s,
with the annulus (2186 pixels) at σ = 48.17 Jy/beam·m/s and Ω = 30.66 pixels.

### `POST /v1/analysis/skeleton/{dataset_id}` · `POST /v1/analysis/skeleton/{dataset_id}/binary` · `POST /v1/cosmology/skeleton/{dataset_id}`
Morphological skeleton (filaments) or void mask of one plane (only that plane
is read from the file, so memory does not grow with the cube depth). The three routes
run the same computation; `/v1/cosmology/skeleton` is an alias kept for the
cosmology grouping. Requires scikit-image (503 without it).

```json
{ "channel": 0, "threshold": null, "mode": "skeleton",
  "smooth_sigma_pix": 0.0, "persistence_threshold": null }
```

Numbers must be finite: `NaN` or `Infinity` in `threshold`,
`smooth_sigma_pix` or `persistence_threshold` is refused with 422.

| Field | Meaning |
|---|---|
| `channel` | Plane of a cube to use |
| `threshold` | Binarisation threshold; `null` = mean of the finite pixels |
| `mode` | `skeleton` (medial-axis thinning of the bright regions) or `void` (skeleton of the regions below the threshold) |
| `smooth_sigma_pix` | Gaussian pre-smoothing σ in pixels, normalised over the finite pixels; blank (NaN) pixels stay blank, so no skeleton or void is drawn in an unobserved area. 0 disables it |
| `persistence_threshold` | An **intensity cut**, not a topological persistence: after thinning, skeleton pixels whose intensity (on the smoothed map when smoothing is on) is below it are dropped, which can split a filament and add end points. Any finite value is honoured, 0 and negative ones included (a map with negative values needs a negative cut); `null` disables it. Before #129 a value ≤ 0 was silently ignored. The name is kept because the desktop's replay records carry exactly these fields |

The desktop calls the JSON route (`BackendClient::requestSkeleton`), because
it is the one that reports the threshold applied when `null` was sent, which
the product's replay record needs.

JSON response: `valid`, `error`, `channel`, `width`, `height`, `threshold`
(the value used), `mode`, `smooth_sigma_pix`, `persistence_threshold` (the
intensity cut applied, `null` for none), `n_skeleton_pixels`,
`range_min`, `range_max`, `data_base64` (float32 mask, 0 or 255) and
`endpoints` (`[row, col]` pairs). `/binary` returns the mask as one Visivo
binary frame (`application/octet-stream`: a 12-byte big-endian header of
rows, columns and flags, then little-endian float32).
