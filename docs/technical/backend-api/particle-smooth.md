# SPH-smoothed slices and cubes

(The particles' velocity on a grid, for the velocity viewer, is
[at the end of this page](#particle-velocity-field).)

Issue #599. A per-particle value has no physical meaning on its own. These
routes interpolate any quantity of a gas table with the SPH kernel, on a plane
or on a uniform grid, and write a FITS image or cube that opens in the image or
the cube window.

## The interpolation

With A the quantity, V = m/ρ a particle's volume, H its kernel support and W
the 3-D kernel (support 1, integral 1), after Price (2007, PASA 24, 159):

| `weighting` | `normalise` | field |
| --- | --- | --- |
| `volume` | `false` | f = Σ V A W(\|r−r_j\|, H) (eq. 4; a density is Σ m W) |
| `volume` | `true` (default) | f = Σ V A W / Σ V W (Shepard normalisation) |
| `mass` | always | f = Σ m A W / Σ m W, the mass-weighted mean |

The kernels are those of the projected maps (`m4`, `wendland_c4`, `wendland_c6`; the maps
integrate W along the line of sight, these sample it in space) with the same
support: the table's smoothing-length column (`hsml`, `SmoothingLength`...)
times `kernel_scale`, or, for a loaded table without one, twice the half
distance to the `neighbours`-th particle, as the maps estimate it. Normalised
voxels no kernel reaches are NaN, plain sums are 0 there.

A particle's volume is `mass / density` (columns named `mass_field`,
`density_field`; by default `mass` and `rho`). A table with either missing
uses (4π/3) H³ / `neighbours`; the header's `SPHVOL` says which. `weighting`
`mass` needs the mass column.

Particles whose centre lies outside the grid but whose kernel reaches it are
included. When the box size is known (a periodic Gadget snapshot, or `period`)
each periodic image that reaches the grid is included too. Filters select the
particles as everywhere in the catalogue routes (the selection is what is
smoothed: a sphere filter also removes the particles outside it that would
reach in; select with a margin).

## Routes

Both are tasks: `POST` returns a task id, `GET /v1/tasks/{id}` the progress and,
when done, the result; `DELETE` stops it: the particles are stamped in batches bounded by the
voxels they visit, and the stop is read before each, so it is heard within
about a second whatever the chunk or kernel size. A plane or box that no
particle's kernel reaches is refused (`valid: false`, saying what to move; no
blank file is written). The common fields of the request:

| field | meaning |
| --- | --- |
| `dataset_id`, `field` | an open catalogue and the quantity: a column, or a derived one (`temperature`, `entropy`) |
| `filters` | as the profile routes |
| `position_fields` | default `x`, `y`, `z` |
| `hsml_field`, `mass_field`, `density_field` | default: the table's own; `""` for no mass or density |
| `kernel`, `kernel_scale`, `neighbours` | `m4` (default), `wendland_c4` or `wendland_c6`; support = smoothing length × scale |
| `weighting`, `normalise` | see above |
| `period` | `null`: the dataset's own box; `0`: none; a length |
| `max_voxels` | refuse grids above this (default 2^26, at most 2^30) |

### `POST /v1/tasks/particle_smooth_slice`

Adds `plane`, `width`, `height` (default `width`), `pixels` (along x, at most
16384, and at most 2^24 pixels in all). All lengths are in the table's units,
as a camera's.

`plane.centre` is the middle of the image. Either `plane.axis` (`x`, `y`, `z`)
with an optional `plane.coordinate` (replaces that coordinate of the centre) for
an axis-aligned plane, drawn as z → (x, y), x → (y, z), y → (z, x); or
`plane.normal` (towards the viewer: a camera's negated direction of projection)
and optional `plane.up` (the image's +y; default the table's z) for any plane,
e.g. the camera's. The image is `pixels` wide with square pixels.

The file is a 2-D FITS image, float32, row 1 at the bottom as FITS shows it.
The axes are linear (`CTYPE` `LINEAR`) in physical kpc for a snapshot (`CDELT`,
`CUNIT` `kpc`, and the comoving size in `CDELTCOM`), offsets from the plane's
centre; `BUNIT` is the quantity's physical unit (`g cm-3`, `K`, `keV cm2`, `km
s-1`, empty for a table that states none). `PROJAXIS`, `XAXIS`, `YAXIS` and
`FOCALX/Y/Z` give the plane in the table's axes as a projected map does.

### `POST /v1/tasks/particle_smooth_cube`

Adds `lo` and `hi` (the box, table units) and `resolution` (voxels along the
longest side, default 128; the others keep the voxels near-cubic) or `shape`
(three counts). The cube is a FITS file written by the cube writer of the
uniform views (`app/compute/amr_views.stream_cube`), X/Y/Z in physical kpc in
the table's own frame (`CRVAL` the first voxel's centre, `SPHLO1..3` and
`SPHHI1..3` the box in table units), `BUNIT` as above, so it opens in the cube
window like any volume (slices, moments, isosurfaces, volume rendering, VR).

Memory is bounded: the grid is filled in slabs of whole planes (at most 2^24
voxels, 16 bytes each while it fills), the particles read once and the ones that
reach the grid spilled to a temporary file for the other slabs. A grid above
`max_voxels` is refused with the limit and how many voxels it has.

### Result

`result` (`valid`, `error`, `kind` `slice` or `cube`) holds:

- `path`: the file on the node that ran it; `filename`: its name in the
  workspace.
- `shape`, `plan` (voxels, passes, peak memory), `units` (`value_unit`,
  `value_factor`, `kpc_per_unit`).
- `provenance`: the formula, weighting, kernel, smoothing source, periods.
- `statistics`: `particles` read, `covered` (voxels some kernel covers), `dropped` (non-finite position, value or
  weight, or no support), `kept` (kernels reaching the grid, periodic images
  counted), `unresolved` (support below half a voxel: such kernels can fall
  between voxel centres and deposit less than their share, so the grid's mass
  is exact only where kernels span a few voxels), and the finite range of the
  values.

A Remote backend sends only the product: open the file in place
(`POST /v1/datasets/open` with `path`) or download it
(`GET /v1/exports/download?filename=`).

### `POST /v1/particle_smooth/slice/plan` and `…/cube/plan`

The same request, answered at once with what the grid would be (`shape`,
`voxels`, `bytes_estimate`, `passes`, `peak_memory_bytes_estimate`, `fits`,
and a `reason` when it does not), before anything is read.

## Header cards

`SPHFLD`, `SPHWGT` (`volume` or `mass`), `SPHNORM`, `SPHVOL`, `KERNEL`,
`KSCALE`, `HSMLDEF`, `HSMLSRC`, `SPHPART`, `SPHDROP`, `SPHKEPT`, `SPHUNRS`,
`SPHPERIO` (the period wrapped, 0 for none), and for a snapshot `COMOVING`,
`REDSHIFT`, `HUBBLE`, `HUNITS`, `SCALEFAC`.

## Particle velocity field

Issue #34. `POST /v1/tasks/particle_velocity_field` interpolates the three
velocity columns on the grid of a cube and writes them as the four-axis FITS the
velocity viewer reads (`app/velocity_field.py`: numpy shape (3, nz, ny, nx),
component 1 is vx), so its streamlines, arrows and basins are those of any
gridded flow: no second implementation. `POST /v1/particle_velocity_field/plan`
answers the grid at once (the cube's plan with `components: 3` and the file's
size).

The request is the cube's (`lo`, `hi`, `resolution` or `shape`, `kernel`,
`kernel_scale`, `period`, `max_voxels`, the filters, `position_fields`,
`hsml_field`, `mass_field`, `density_field`, `neighbours`) with:

| field | meaning |
| --- | --- |
| `velocity_fields` | the three columns, default `vx`, `vy`, `vz` |
| `weighting` | `mass` (f = Σ m v W / Σ m W) when the table has a mass column, else `volume`; set either explicitly |
| `normalise` | always true: `false` is refused (a plain Σ m v W is a momentum density) |
| `subtract_bulk` | subtract the mean velocity of the particles whose centres are inside the box, across a periodic face by the nearest image (mass-weighted when there is a mass column) |
| `reference_velocity` | or subtract this vector, in the result's unit (km/s); not together with `subtract_bulk` |

Each component is one pass of the same stamping as the cube (so the snapshot is
read three times, once more for `subtract_bulk`), written in order: the FITS is
vx for all planes, then vy, then vz, so memory stays one slab and the data is
written without seeking (the header is rewritten in place once the counts are known). The values are multiplied by the unit factor of the
snapshot's reader (peculiar km/s, with the `sqrt(a)` convention applied) and the
three columns must share one unit and factor. The subtraction is done in the
table's unit, before the factor.

The header is the cube's (linear axes in physical kpc, the SPH* cards) with
`NAXIS4 = 3`, `CTYPE4 = COMPONENT`, `VFRAME` the table's axes, `SPHFLD` the
three columns, and `VELREF` the subtracted vector (`none`). Voxels no kernel
reaches are NaN in all three components.

The result is the cube's plus `viewer_box_mpc`: the velocity viewer places a
grid in a centred box with a cell of box/(n - 1) on every axis, so this is
(n - 1) voxels in Mpc for a grid of equal sides in a table that states its
lengths and 0 (the viewer's "grid units", where near-cubic voxels stay
isotropic) otherwise. The desktop opens the file with that box.

Tests (`backend/tests/test_particle_velocity.py`): a uniform flow is recovered
exactly, solid-body rotation and radial infall within 3% of their peak speed,
the reference velocity shifts every voxel, mass and volume weighting give the
two values worked out by hand for two overlapping populations; and on a Gadget
snapshot read out of core, in pieces, the deposited field matches the analytic
spiral inflow within 4% of its peak and the streamlines traced through the
file with the viewer's loader and `vtkStreamTracer` stay within 3% of the box
of those traced through the same flow given on the grid (measured 1.3%); the
comoving factor, the box-bounded bulk velocity, the refusals and the plan are
checked too. On the real cluster snapshot `snap_148`, group 0, the 24 and
48-voxel fields give streamlines within 3% and 0.6% of the box of those of the
96-voxel field.

## Validation

`backend/tests/test_particle_smooth.py` checks, for both kernels: a uniform
distribution gives a flat field equal to the input value with Shepard
normalisation; the density of a uniform box and the mass of a grid equal the
particles' (the sum of ρ dV, in physical units on a Gadget snapshot); a
Gaussian distribution on a lattice gives the analytic density within the
kernel's smoothing; one particle gives its kernel at every voxel centre,
including from outside the box and across a periodic face; a slice equals the
plane of a cube; and chunking and slab splitting leave the result unchanged.
