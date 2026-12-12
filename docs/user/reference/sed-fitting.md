# SED fitting

Fits the spectral energy distribution of a catalogue source (its fluxes
against wavelength) with a dust model, giving mass, dust temperature, the
opacity index β and the bolometric luminosity. Three models are available: an
optically thin modified blackbody, an optically thick one, and a grid of
theoretical models served by the VLKB. The fit runs on the backend.

## Opening a SED

1. Load a catalogue overlay on an image: *Tools ▸ Catalogue ▸ Load Catalogue
   Overlay…* (a file) or *Tools ▸ Catalogue ▸ Overlay VLKB Compact Sources*
   (the Hi-GAL band-merged catalogue over the image footprint).
2. In the catalogue table under the image, right-click a source and choose
   *Fit SED of this source…*.

The SED is built from:

- a band-merged catalogue (VLKB): all the rows of the source, one per band
  (the children under the parent row in the table). The 22 µm row also brings
  its WISE 3.4, 4.6 and 12 µm and 2MASS J, H, Ks fluxes, and the 21 µm row the
  MSX A, C, D and E fluxes (8.28, 12.13, 14.65 and 21.34 µm; the MSX errors
  are percentages and are converted to Jy);
- a flat catalogue: the flux columns of the row (`flux_250`, `F350`,
  `S_870um`, …), one point per recognised column.

Bands with no usable flux (zero, negative, missing, not a number) are left out,
and the log says which and why. Fluxes are in Jy, wavelengths in µm.

### Branches

A band-merged source can have more than one counterpart in one band. The
brightest starts in the fit; the others are shown as alternatives (hollow
markers, greyed rows). Tick an alternative, or click it on the plot, to use it
instead. *Collapse branches* sums the branches of each band into one point
(fluxes added, errors in quadrature, the largest size). A band that mixes a
detection with an upper limit is not collapsed, and the log says so.

### Bands in the fit

The window opens with only the bands at λ ≥ 160 µm ticked. At 70 µm and
shorter the emission comes from warm, internally heated dust that a single
cold greybody does not describe, and the Hi-GAL clump catalogue fits
λ ≥ 160 µm for that reason (Elia et al. 2017, 2021). *Fit λ ≥* in the *Photometry* tab applies another limit when you press Enter or
leave the field with a changed value (0 ticks every band); bands you untick by
hand stay unticked until the limit itself changes. With
fewer than two bands above the limit every band is ticked, and the log says so.

A fit needs detections at two different wavelengths at least; upper limits
alone, or two branches of one band, are refused with the reason.

## The window

The plot is on the left, four tabs on the right.

- *Photometry*: one row per measurement (wavelength, flux, error, size,
  designation). *Use* includes it in the fit; *UL* marks the flux as an upper
  limit. Double-click a flux or error to edit it (not while branches are
  collapsed); a changed value is in italics and its tooltip gives the
  catalogue's. *Scale 350/500 µm to the 250 µm source size* multiplies those
  two bands by θ₂₅₀/θ_λ, the ratio of the deconvolved sizes (beams 17.8, 25.0
  and 35.7″, Giannini et al. 2012), as the Hi-GAL clump catalogue does; the
  VLKB rows carry the unscaled fluxes. The box is greyed, with the reason in its
  tooltip, when the source has no 250 µm band with a size or no 350/500 µm band
  with one (a source without SPIRE bands); the tooltip also says why the scaling
  exists: the SPIRE beam grows with wavelength (Elia et al. 2017, 2021). With it, two of the three m030039
  clumps of use case 12 come out within 0.1 K and 2 % of the catalogue T and
  M; the smallest, barely larger than the beam, within 0.2 K and 4 %.
- *Fit*: the model (*Optically thin*, *Optically thick*, *Both (compare)*), the
  *Source and dust* constants (*Distance*, *κ(λ_ref)*, *λ_ref*, *Source size*),
  *Apply PACS colour corrections*, and a *min / max / steps* row per fitted
  parameter.
- *Results*: above the table, which bands entered the fit (the ticked
  detections with a flux, and the ticked upper limits apart: a limit is not in
  the χ² but a hard cut, any model above one is rejected; a ticked point with
  zero flux is not listed because it is not fitted) and
  the Fit-tab settings it took (model, distance, κ, source size, colour
  correction), read from what was sent, so a *Fit greybody* pressed from the
  *Photometry* tab shows its parameters even when the *Fit* tab was never
  opened. Then the fitted parameters with uncertainties, χ², reduced χ² and
  degrees of freedom, and the log.
- *Models*: theoretical models from the VLKB ranked by χ²; selecting a row
  plots it.

Under the plot:

- *Log axes*: logarithmic axes (on for a SED spanning decades).
- *Select on plot*: dragging draws a box that selects the points inside it;
  unticked, dragging pans.
- *Collapse branches*: see above.
- *Fit greybody*: runs the thin, thick or both fits.
- *Fit theoretical models*: scores the photometry against the VLKB model grid.
- *Clear fits*: removes the fitted curves.
- *Export…*: CSV with the photometry (as edited or scaled, with the
  catalogue flux and the scale factor beside it), the model flux at each band
  and the fit parameters.

On the plot, each survey has its own colour (2MASS, WISE, MSX, Spitzer IRAC
and MIPS, Herschel PACS and SPIRE, other), named in the legend. Filled points
are in the fit; hollow, fainter ones are not. Every point has its error bar. On
log axes an error bar that would reach zero or below runs to the bottom of the
plot, with no arrowhead: arrows mark only upper limits.

Thin lines join each counterpart to the one it was matched with in the next
band, so where a band has several counterparts the SED forks (the band-merged
tree; each row of the VLKB SED view is one branch). Upper limits are nodes of
the tree like the detections. A link between two bands in the fit is drawn
darker. With *Collapse branches* on there is one point per
band and a single line through them.

A click fits that point alone at its wavelength, ⌘/Ctrl-click adds a point. The
plot and the *Photometry* table always agree.

The axes cover the photometry: the flux axis runs from a decade below the
faintest band to half a decade above the brightest, and the fitted curves are
cut at the frame rather than stretching it.

Upper limits (*UL*) are drawn as a short bar with an arrow pointing down
(*Upper limit* in the legend). They are
not in the χ², but any model brighter than a limit is rejected.

## Optically thin model

F_ν(λ) = M κ_ref / d² · (λ_ref/λ)^β · B_ν(λ, T)

Fitted: mass, dust temperature, β. Constants:

| Setting | Meaning |
|---|---|
| *Distance* | in parsecs, required: the field is empty until you type one, and *Fit greybody* and *Fit theoretical models* ask for it. Mass and luminosity scale as d²; the distance error is not in the quoted uncertainties and is usually the largest. When the catalogue row has a distance, *Use catalogue (X kpc)* next to the field copies it in; it is never used on its own, because the VLKB distances are an older set than the catalogue's (Mège et al. 2021). |
| *κ(λ_ref)* | opacity per unit mass at λ_ref, cm² g⁻¹, default 0.1 at 300 µm (Hi-GAL). It includes the gas-to-dust ratio, so the mass is gas plus dust. |
| *λ_ref* | wavelength of that opacity, in µm. |
| *β* | fixed at 2 by default (one step). Free it only when sub-mm bands constrain it; otherwise it trades off against temperature. |

## Optically thick model

F_ν(λ) = Ω B_ν(λ, T) (1 − e^(−τ)), τ = (λ₀/λ)^β

Fitted: temperature, β, λ₀ and a *Size scale* on the measured angular size.
The mass is derived from the solid angle, λ₀ and β. *Source size* is the
median of the catalogue's per-band FWHM, in arcseconds, and can be changed in
the *Fit* tab. Without a size there is no thick fit; *Both (compare)* then
runs the thin fit only and says so. The size must be angular: it is never
taken from the drawn ellipse, whose radii are in pixels.

## Theoretical models from the VLKB

*Fit theoretical models* ranks the VLKB's grid of pre-computed models by χ².
Each model gives clump mass, dust temperature, bolometric luminosity,
compact-mass fraction, upper age and ZAMS star content, and its SED is plotted
when you select it. *Band weights* (Mid-IR, Far-IR, Sub-mm), *Pre-filter* and
Δχ² control the ranking. The backend must be configured with the model
service; otherwise the button says that no service is configured.

## Reading the results

*L, greybody only* is the fitted greybody integrated over 5–2000 µm. When the
SED has a 70 µm detection, *L_bol, observed + greybody* follows Elia et al.
(2017) for protostellar clumps: the observed fluxes from 20 to 160 µm joined
by a trapezoid in F_ν, plus the greybody beyond 160 µm. For such clumps it is
the number to compare with the catalogue's L_bol.

The fit never leaves the ranges you set: when the best value sits on an end of a
range, the *Results* table adds one *Range edge* row. It suggests removing the
bands shorter than 100 µm only when warm emission is the likely cause (a
temperature at its ceiling, λ₀ at its floor); otherwise it says to widen the
range. When the flux errors are given and the χ² probability for the degrees of
freedom is below 10⁻³, a *Poor fit* row says so with the p-value: the model does
not describe the bands. Without errors there is no such verdict, because the χ²
is then not a statistic.

A greybody describes cold dust. When bands shorter than 100 µm are ticked (70 µm
included, as the default fit starts at 160 µm), *Fit greybody* asks first:
*Exclude them* unticks those bands and sets *Fit λ ≥* to 100 µm, *Fit anyway*
keeps them (and asks again only if the set of ticked short bands changes),
*Cancel* stops.

Uncertainties are 1σ intervals for one parameter (Δχ² = 1, the other
parameters re-minimised). PACS 70, 100 and 160 µm colour corrections are on by
default; without them the temperature of cold sources is biased.

| Log message | What to do |
|---|---|
| *the Δχ² ≤ 1 region reaches the edge of the searched range for X; the quoted uncertainty is a lower bound* | widen the range, or report the value as a limit |
| *no flux errors were supplied, so χ² is not a statistical quantity* | the best fit stands, but the ± values have no confidence meaning |
| *N detections for M free parameters: the fit is not over-determined* | no reduced χ²; fix a parameter (usually β) or add a band |
| *grid refinement stopped after 10 iterations without the χ² settling* | ranges far too wide, or a SED no greybody fits |
| *X at the upper/lower edge of a to b: … widen the range[, or remove the bands < 100 µm]* | the best fit is on an end of the range you set, and the fit never leaves that range. Widen it; the second part appears when warm bands are the likely cause |
| *mass is derived from the fitted size, λ₀ and β* (thick) | the mass range spans the corners of three profiled intervals, not a Δχ² = 1 interval on the mass |

*Results are out of date* means the photometry or settings changed after the
fit; a fit that was running when you edited is flagged the same way, and an
export then notes that the `fit_*` columns describe the recorded selection.

Every fit is a product in *Session Data*, with the model, parameters,
uncertainties, χ² and the settings used when it was sent.

Details: [SED fitting: methods and implementation](../../technical/methods/sed-fitting.md),
[SED API](../../technical/backend-api/sed-simulations.md).
