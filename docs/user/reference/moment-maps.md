# Moment maps

A moment map collapses the spectral axis of a cube into a 2-D image: each
pixel holds one property of the spectrum on that line of sight (integrated
intensity, mean velocity, dispersion and so on). Moments are computed on the
backend from the [cube viewer](cube-viewer.md) with *Tools ▸ Maps ▸ Compute
Moment* (or *Compute Moment* in *Inspector ▸ Analysis*). The tool is switched
on there, and its parameters appear in *Inspector ▸ Parameters*, under the
caption *MOMENT MAPS*; switching it off again removes them.

For a walk-through, see [Moment maps and PV diagrams](../use-cases/03-moments-and-pv.md).

## Moment parameters

The block does not block the window: it stays in the Inspector while the tool
is on, ready for the next run with other parameters.

- *Order*: one of the orders in the table below.
- *Channel range ▸ Start → End*: the channels to integrate over (default: the
  whole cube). Restrict it to the channels with the line; line-free channels
  add noise to M0 and bias M1 and M2.
- *Enable threshold mask*: on by default. Only voxels above the threshold
  contribute. Untick it for an unmasked moment.
- *3σ of the noise estimate*: offered, and chosen by default, after *Tools ▸
  Statistics ▸ Estimate Noise...* in this session. The provenance records it.
- *Auto threshold (≈ 3σ)*: the default without a noise estimate;
  median + 3σ, with σ from the MAD of the cube.
- *Mask threshold*: a value typed by hand when both options above are
  unticked.
- *Compute*: starts the computation. A progress strip in the block shows whether the
  task is queued or running; *Cancel* stops it on the backend, as does
  closing the cube window. *Compute* is greyed while a moment is running, and
  says so when the cube is still loading.

The channel range and mask are remembered per cube.

When done, the map is added to Session Data and shown at once: in an empty
pane or in the pane of another map if there is one, else in place of the
channels in the *2D Slice* pane (the layout grows if there is neither).
Running it again updates the map where it is shown. *2D Slice* in the pane's ▾
menu brings the channels back, and switching between them does not recompute. An identical request returns the
cached result; a file changed on disk is computed again.

Whatever the mask, M1 pixels outside the cube's spectral range and M2 pixels
outside 0 to span² are blanked: those values come only from noise.

## Orders

Sums run over the channel range; Δv is the channel width. Blank (NaN) voxels
are left out. Where M₀ or σ is zero the pixel is NaN.

| Order | Name in the Order box | Definition | Unit |
|---|---|---|---|
| 0 | *M0: Integrated intensity* | M₀ = Σ Iᵢ Δvᵢ | `BUNIT` × spectral unit (see below) |
| 1 | *M1: Intensity-weighted mean* | Σ Iᵢ vᵢ Δvᵢ / M₀, the line centroid | spectral unit |
| 2 | *M2: Spectral dispersion σ* | √(Σ Iᵢ (vᵢ − M₁)² Δvᵢ / M₀), a standard deviation, not a FWHM | spectral unit |
| 3 | *M3: Skewness* | μ₃ / σ³; positive means a tail on the high-velocity side | none |
| 4 | *M4: Excess kurtosis* | μ₄ / σ⁴ − 3; positive is peakier than a Gaussian, negative flatter or double-peaked | none |
| 5 | *M5: 5th-order diagnostic* | μ₅ / (M₀ σ⁵) | none |
| 6 | *M6: RMS* | √(Σ Iᵢ² Δvᵢ / Σ Δvᵢ) | `BUNIT` |
| 8 | *M8: Maximum* | max(I), the peak map | `BUNIT` |
| 10 | *M10: Minimum* | min(I), for absorption | `BUNIT` |

When the cube has no `BUNIT`, the intensity unit is taken from a `TEMPSCAL`
that names a temperature scale (K; JCMT cubes such as CHIMPS write
`TEMPSCAL = 'TA*'`, the corrected antenna temperature T_A*, not the
main-beam temperature T_mb: values are not converted, which needs the
main-beam efficiency), or from a `BTYPE` or `LABEL` that names a temperature
(*Brightness Temperature*, *Tb*, *Tmb*, …; K). With none of these the moment-0 unit reads *(unknown) × km/s*, and a
saved FITS map has no `BUNIT` but a `COMMENT` saying the unit is unknown; it
is never labelled km/s. Where the unit was inferred, the saved map carries a
`COMMENT` naming the keyword it came from, and `TEMPSCAL` (and `ETAL`) are
copied from the cube; PV diagrams saved as FITS do the same.

For a FWHM or equivalent width per pixel use the line-width map
([Spectral analysis tools](spectral-tools.md)).

## Choosing order and channels

| Goal | Setting |
|---|---|
| Where is the line? | M0 over the line's channels |
| Is it rotating? | M1 over a tight range around the line, mask on |
| Where is the line wide? | M2, same range and mask as M1 |
| Is the line asymmetric? | M3 over a wider range that keeps the tails |
| Where is the peak? | M8; less noisy than M0 for a narrow line |

Find the channel range with *Extract Spectrum* or a region spectrum
([Cube viewer](cube-viewer.md)), and the noise with *Estimate Noise...*
([Regions, PV diagrams, noise](region-pv-noise.md)).

## Reading the result

The status bar sums the result up (*Moment map: … | Unit: … | Ch: … | Mask:
… | Scope: …*). Its tooltip and the product's provenance (*Inspector ▸
Parameters*) give the unit, the cube's `BUNIT`, the spectral axis, the channel
range, the mask and threshold, and any WCS warning.

The colour map depends on the order: *Inferno* for M0 and orders above 2,
*CoolWarm* for M1, *Viridis* for M2. Change it with *Color map* in *DISPLAY*
while the moment's pane is active; *Edit* opens the LUT editor.

The colour range starts from the map's own values. M1 is centred on the
median velocity and is four robust sigmas wide, but no wider than the farthest
pixel from the median, so a map of 6 to 24 km/s is not drawn on a bar that
runs to negative velocities. Recomputing a moment (another channel range or
mask) gives its pane the new map's starting range, unless you have set the
clip yourself (the *Min* / *Max* fields, a percentile button or a drag): a
clip you set is kept.

A moment pane can be drawn on: regions, *Extract PV Diagram…* and the probe
work on the map (see [Regions, PV diagrams, noise](region-pv-noise.md)).

## Using a moment map elsewhere

- *Tools ▸ Export ▸ Export Selected View…*, with the moment's pane focused
  (it reads *Export … as FITS…* with the moment's name): writes the moment as
  2-D FITS in Workspace Exports, recomputed at full precision, with the
  celestial WCS and `BUNIT`. Open it with *File ▸ Open…* in the
  [Image viewer](image-viewer.md).
- *Tools ▸ Contours ▸ Show Contours*: with the moment's pane focused, draws the
  moment as contours on its own pane (and on the 2-D slice when the slice is on
  the same pixel grid). The levels, colours and the *Contours of* box are in
  *Inspector ▸ Parameters*; see [Cube viewer](cube-viewer.md#contours).
- *Tools ▸ Views ▸ Overlay Slice on an Open Image*: draws the map as contours
  on an open image viewer.
- *Tools ▸ Maps ▸ Angular Power Spectrum of Moment Map* and *Skeleton / Voids
  of Moment Map*: analyse the moment on screen. See [Cosmology tools](cosmology.md).

## Large cubes

A moment over a large cube runs as a backend task with no time limit (an M2 of
a 450 GB cube took about 15 minutes on a cluster file system). Channel ranges
too large for memory are streamed from disk, so the cube is never loaded
whole. The memory and Dask settings are in the
[Configuration reference](../../technical/configuration.md#moments-and-dask).

Details: [Products API, moments](../../technical/backend-api/products.md).
