# Maps of one object in several quantities

The projected maps of the same particles in several quantities (surface
density, mass-weighted temperature, mass-weighted entropy), on one view, depth
and image size, in physical units (issue #393). The routes are in
`app/routers/particle_maps.py`, the figure in `app/object_maps.py`. Each map is
the one a single [projected render](particle-render.md#projected-maps-in-physical-units)
makes, with the same particles, smoothing lengths, kernel and units
(`_prepare`, `_projected_planes`, `projected_units`), so a map here is the map
the quantity's own view gives. Every route takes the session token.

## `POST /v1/tasks/particle_maps`

A render request, as the ray-traced particle render takes it (dataset, filters,
`radius_field`, `radius_scale`, `kernel`, `intensity_field`, `slab`), with
exactly one camera, and:

| Field | Meaning |
| --- | --- |
| `maps` | One to six maps, each `{kind, field?, cmap?}`. |
| `label` | The object, for the figure's title and the FITS `OBJECT` card. |
| `width`, `height` | The size of every map (up to 4096). |
| `framing` | How the client framed the view (box, centre), for the footer and the `FRAMING` card. |

`kind` is `surface_density`, the particles' weight (their mass for a snapshot)
per area, or `weighted_mean`, the mean of `field` along each line of sight
weighted by the same weight. A temperature or an entropy is therefore a
**mass-weighted mean**; summing it would mean nothing. A particle with no
finite value is left out of the mean. `mode`, `colour_by` and the colour field
of the request are set per map and ignored if sent.

The weight is the snapshot's mass unless `intensity_field` names another
column; the sizes are the table's smoothing lengths (`radius_field`, an SPH
reconstruction) or estimated from the neighbours. With the same camera, `slab`
(the depth, centred on the focal plane) and size for every map the three are of
the same region.

The task reads the **whole table** the dataset is (every row of a snapshot
component, from its files), never a sample; when the request names no
`radius_field` and the table has a smoothing-length column (`hsml`), the maps are
sized by it, an SPH reconstruction. The footer and the FITS headers say how many
particles were used (`NPART`, of `NTABLE` in the component) and the side of the
box in kpc (`BOXKPC`).

The task's result lists the files: `maps` (each `kind`, `field`, `file`,
`unit` as FITS writes it, `min`, `max` over the lit pixels), `figure`, the size,
`particles` (used), `component_rows` and `box_kpc`.

## `POST /v1/particle_maps/centre`

`{dataset_id, around: [x, y, z], radius}` (the table's units). The position of
the particle with the deepest `potential` within `radius` of `around`, for an
object whose catalogue lists only a centre of mass (a legacy FoF group; the
potential minimum of group 0 of a Gadget cluster snapshot is about 850 kpc from
it). Answers `{centre, method, particles, reason}`; `centre` is null, with the
`reason`, when the table has no potential or no particle lies there. One pass
over the component's positions and potential.

## `GET /v1/particle_render/{task_id}/maps/{name}`

A file of a finished task: `figure.png`, or a map's FITS
(`map_<n>_<quantity>.fits`). `DELETE /v1/particle_render/{task_id}` removes the
task and its files, as for a render.

## The files

- **FITS, one per map.** The header of a projected map in physical units (a
  linear kpc grid centred on the focal point, `BUNIT`, the redshift, h, a, the
  line of sight, `DEPTH`, `WEIGHT`, `KERNEL`, `HSMLSRC`; see
  [Projected maps in physical units](particle-render.md#projected-maps-in-physical-units)),
  plus `OBJECT` (the label), `MAPKIND` and `QUANTITY`. A surface-density map is
  one HDU. A weighted mean has the quantity itself in the primary HDU
  (temperature in K, entropy in keV cm2, with its `BUNIT` and the provenance
  cards) and the surface density that weights it in a `SIGMA` extension.
- **Figure, PNG.** The maps in a row, each in its own colour map on a
  logarithmic scale from the 1st to the 99.9th percentile of its lit pixels,
  with a colour bar in the quantity's unit, `z` in the title for a
  cosmological run, a scale bar in physical kpc, and a line giving the kernel,
  the smoothing lengths, the depth, the weighting and the image size.
  Defaults: surface density `inferno`, temperature `magma`, entropy `viridis`.

## What to expect against another code's maps

The map is an SPH kernel estimate: M4, Wendland C4 or Wendland C6 integrated along the line
of sight with the smoothing length read as the support radius H, Gadget's
convention. A reference map made with another kernel, another definition of the
smoothing length or another weight (emission-weighted instead of mass-weighted,
or an entropy computed from the projected temperature and density instead of
averaged) differs by that choice, not by an error. `KERNEL`, `KSCALE`,
`HSMLDEF` and `WEIGHT` in the header state the choice, so a comparison can match
it.
