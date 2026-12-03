# Ray-traced particle rendering

Stills, movie frames and the desktop's GPU view of a table of points rendered
as a continuous medium (issue #101; user guide:
[Ray-traced particles](../../user/reference/raytraced-particles.md)). The renderer is
`app/particle_raytrace.py` (numba, no GPU needed); the routes are
`app/routers/particle_render.py`. Every route takes the session token.

## The request

A **render request** is shared by all the routes:

| Field | Meaning |
|---|---|
| `dataset_id` | A VBT point table or a catalogue opened in this session (else 422). |
| `x`, `y`, `z` | Position columns; empty: the table's own (a sky catalogue's computed `@x`/`@y`/`@z`). |
| `sky` | `{frame, distance_mode, cosmology}`: a sky catalogue's positions, as for the point session. |
| `filters` | `[{field, op, value}]`, numeric operators, or `{box}` / `{sphere}` selections, as the point session takes them. |
| `colour` | `{field, points, lut, min, max, log}`: the view's colours (its colour function `[[x, r, g, b], …]`, or a named map). |
| `radius_field`, `size_from`, `radius_scale`, `neighbours` | Each particle's smoothing length: a column, or half the distance to its `neighbours`-th nearest particle; times `radius_scale`. `size_from` `auto` (default): with no `radius_field`, a snapshot component that stores its smoothing lengths (Gadget `hsml`) is sized by them; `neighbours`: always the neighbour search. See [Smoothing lengths](#smoothing-lengths). |
| `period` | The period of the three position axes for that neighbour search: `null` the table's own (a periodic Gadget snapshot's `BoxSize`), `0` none, `L` a box of side `L` in the table's units. A box or sphere filter's own `period` applies to the selection only. |
| `intensity_field`, `intensity_log10`, `intensity_power` | The light: a column (holding its log10), raised to `intensity_power`; none: 1 for every particle. See [Light](#light). |
| `quantity` | `per_particle` (the light is an amount, weighted 1/h²) or `density` (weighted h, a column). |
| `absorption` | Grey absorption, as the optical depth where the emitted light is brightest (0: emission only). |
| `mode` | `light` (a 3-D render) or `projected` (a map: no perspective, log density). |
| `slab`, `colour_by`, `velocity` | A map's thickness around the focal plane; its hue (`density`, `colour` for the view's column, `velocity_dispersion` from `velocity` or the columns named VX/VY/VZ). |
| `kernel` | A map's kernel: `auto` (default), `m4`, `wendland_c4`, `wendland_c6` or `gauss`. See [Projected kernels](#projected-kernels). |
| `width`, `height` | Pixels, 16 to 8192. |
| `cameras` | `[{position, focal_point, view_up, view_angle, parallel, parallel_scale}]`, VTK's camera; 1 to 7200 (one: a still). |
| `tone` | `{exposure, ev, curve, stretch, gamma, saturation, decades}`: `exposure` null is automatic (the 99.5th percentile of the lit pixels' luminance); `ev` stops over it; `curve` `asinh`, `log`, `exponential` or `linear`; `decades` a map's brightness range. |

### Smoothing lengths

A request that names no `radius_field` and does not ask `size_from: "neighbours"`
is sized by the smoothing lengths its snapshot component declares
(`smoothing_column`, issue #728): the gas `hsml` of a Gadget snapshot (binary
or HDF5), whose convention is known, the support radius of the kernel. The
neighbour search over the whole table is then not run; on a snapshot of hundreds
of millions of particles it takes minutes and was most of a first frame.
The component's description (`/v1/datasets` `component.smoothing_column`) says
which column it is, and the desktop's Size starts on it. Everything else keeps
the neighbours: a component that declares its own cell size (RAMSES and AMR
cells) keeps it; a table that is not a Gadget gas (a catalogue, a VBT, the
stars' `hsml_stars`, the `smoothing_length` of a generic HDF5 or yt table,
Tipsy's `hsmooth`) is sized by the neighbours even with such a column, because
its convention (support radius or h, a factor of the kernel's support) is not
verified. Name the column with `radius_field` to use it, as the `/lengths`
route's `smoothing_length` mode does. The particles are prepared and cached by
the request that results, so the default and `radius_field: "hsml"` share them.

With `size_from: "neighbours"` (or a table without smoothing lengths), h is half
the distance to the `neighbours`-th nearest
particle (`particle_raytrace.smoothing_lengths`, issue #414). The filters on a
position column (a box or sphere on the position axes, or a comparison of one)
cut the drawn particles. The other filters choose the population the
neighbours come from. A cut's particles find their neighbours in that
population, past the cut's faces. The search reads the population within a
margin of the cut's bounding box (three times the radius that holds
`neighbours` particles at the cut's mean density). Any particle whose
neighbours reach past that margin is searched again within its own distance,
so every h equals the one the whole population gives. On a periodic table
(`period`) the search uses the minimum image (`cKDTree(boxsize)`, positions
wrapped into [0, L)), and a cut across a face is one interval round the box.
The intensity does not change h: rows left out for their light still count
as neighbours. A projected map's `velocity_dispersion` takes its neighbours
the same way (past the cut's faces, round a periodic box). A box over position and other columns is split into the two
kinds of filter. An `outside` box, or a sphere on another column, chooses the
population.

#### Cached neighbour sizes

The sizes of a neighbour search are kept per table (the files' path, size and
times), rows (filters), axes, sky frame, `period` and `neighbours`, not per
mode, kernel, light or colour: two entries in memory, so a switch from the light
to the map, or a camera move, does not search again (issue #642). Requests for
the same key at the same time share one search (the others wait for it and read
its sizes). The interactive splats' widths and the point session, which hold a
table and no dataset entry, are keyed by the files that table reads, so they
share the entries of the views. A search that took 2 s or more is also written to
the backend workspace, hidden under `.neighbour_sizes/` (`VISIVO_EXPORTS_DIR`;
never beside the data, whose root is read-only on a cluster), as float32, one
file per key, so a backend that restarted or another worker process reads them
instead. The folder is bounded by `VISIVO_NEIGHBOUR_CACHE_GB` (default 2: with
no workspace set it is a folder of the home directory, which may be under a
quota; 0 turns the disk cache off, and a site with room raises it: 4 bytes a
particle). The least recently used files go first; a file being written counts
in the total, and one left by a writer that died (older than an hour) is swept.
A rewritten snapshot has another key and misses.

### Light

`intensity_field` is normalised by `particle_raytrace.normalised_light`. The
light is 1 at the 99.5th percentile of the values (their log10), raised to
`intensity_power`. The largest value is not used as the reference, because a
few extreme rows would push every other row below float range. When the
values span more than 20 decades and an empty stretch of more than 10 decades
splits them into two populations (gas and stars in one table), the larger
population sets the reference. The other population is then capped at the
larger one's brightest row, and at least 2 decades above the reference.
Otherwise the light is only capped to keep the sum of every particle's light
within float32. The tone curve sets the contrast. Rows without a usable value
(not finite, zero or negative in linear, or 0 once in float32) are left out.

They are counted. The task result carries `dropped_rows`, `clipped_rows` and
`light_span_decades` (the span of the finite values, in decades). The preview
and particle routes carry `X-Visivo-Particle-Dropped` and
`X-Visivo-Particle-Clipped`. A client shows them when they are not 0. A large
`clipped_rows` with a span above 20 decades means the column mixes two
populations, and the user should filter by type.

## Routes

### `POST /v1/tasks/particle_render`

Renders one frame per camera as a task (`GET /v1/tasks/{task_id}` for its
progress, `DELETE` to cancel between frames). A movie's exposure is fixed on its
first frame. The result: `frames`, `width`, `height`, `particles`, `exposure`
(before `ev`), `seconds`, `hdr` (a still keeps its light), and `dropped_rows`,
`clipped_rows`, `light_span_decades` (see [Light](#light)). Files live in the
workspace's hidden `.renders/{task_id}`.

### `GET /v1/particle_render/{task_id}/frames/{index}`

A frame, PNG. 404 for another token's task, 409 while it runs.

### `POST /v1/particle_render/{task_id}/tone`

Body: a `tone`. The still graded again (PNG), nothing rendered again.

### `GET /v1/particle_render/{task_id}/light.fits`

The still before the tone curve, float32: three planes (red, green, blue). A
projected map is written as two HDUs instead, each with its unit (see
[Projected maps in physical units](#projected-maps-in-physical-units)): the
surface density in the primary HDU and the weighted mean in `MEAN`. Only a
still (one camera) keeps its light: a movie's task answers 404.

### Projected maps in physical units

Issue #393. A projected map holds the weight each pixel receives from the
particles' kernels. That is each particle's weight times its kernel's share
of the pixel, so the map's sum is the total weight in view. The map also
holds the mean of the colour column, weighted by that weight. A NaN value is
left out of the mean.

For a Gadget particle type, `projected_units.map_units` takes the units from
the snapshot (`Component.physical()`):

- The weight is the mass unless `intensity_field` is set. The surface density
  is then in `Msun/kpc^2`, as long as `intensity_power` is 1 and no row was
  capped; otherwise it is `relative`.
- With no weight, the map counts particles, in `kpc^-2`.
- The mean is in its column's unit: `K` for `temperature`, `keV cm^2` for
  `entropy`, `km/s` for a velocity column or the velocity dispersion.
- Lengths in kpc/h comoving are made physical as the reader does (× a / h).
  Masses in 1e10 Msun/h are divided by h. A surface density in code units is
  therefore multiplied by h / a².

Any other table states no units: its planes are `relative`, and the density
is per square unit of the table's coordinates.

The task result carries `map_units`: `density_unit`, `value_unit`,
`weighting`, `kpc_per_unit`, `comoving`, `redshift`, `hubble` and
`scale_factor`. The preview and particle routes carry `X-Visivo-Projected-Unit` and
`X-Visivo-Projected-Value-Unit`, and `X-Visivo-Projected-Kernel`.

The FITS header has a linear grid centred on the focal point:

- `CDELT1`/`CDELT2` in physical kpc (`CUNIT kpc`), plus `CDELTCOM` in comoving
  kpc for a comoving run.
- `COMOVING`, `REDSHIFT`, `HUBBLE` (h), `HUNITS` (whether lengths and
  masses were stored per h, now divided out) and `SCALEFAC` (a).
- `PROJAXIS`, `XAXIS` and `YAXIS`: the line of sight and the image's +x and
  +y, as unit vectors along the table's axes.
- `FOCALX`/`FOCALY`/`FOCALZ`: the focal point, in the table's units.
- `DEPTH`: the slab in physical kpc, or `all`.
- `WEIGHT`, `POWER` and `CLIPPED`: what each particle carries, the power it
  is raised to, and the rows whose weight was capped.
- `KERNEL` (`M4`, `WENDLAND_C4`, `WENDLAND_C6` or `GAUSS`, see
  [Projected kernels](#projected-kernels)), `KSCALE` (the `radius_scale` used), `HSMLDEF`
  (`support`: a smoothing-length column is read as the support radius H, as
  Gadget defines it) and `HSMLSRC` (the column, or the neighbour count). The
  same keys are in `map_units` (`kernel`, `kernel_scale`, `hsml_definition`,
  `smoothing`).

A unit that is not a physical one (`relative`, or `none` for a map coloured
by its density) leaves `BUNIT` empty and names it in the comment. A
perspective camera's map is drawn without perspective, as seen at the focal
plane. The GPU view (`/particles`) still counts a NaN value as 0 in its mean;
the stills and FITS leave it out.

### Projected kernels

Issue #477. `kernel` picks how a projected map draws each particle:

- `m4`: the cubic spline, W = 8/(πH³)·{1−6q²+6q³ for q < ½; 2(1−q)³ for
  q < 1}, q = r/H. This is Gadget-2's kernel, with support radius H.
- `wendland_c4`: W = 495/(32πH³)(1−q)⁶(1+6q+35q²/3). Gadget headers do not
  say which kernel a run used, so choose this one when the run used it.
- `wendland_c6` (issue #709): W = 1365/(64πH³)(1−q)⁸(1+8q+25q²+32q³), the
  Wendland C6 of Dehnen & Aly (2012) with support H, as SPH-to-grid codes that
  draw Gadget maps use it. Choose it to compare maps of the same region one to one.
- `gauss`: the 3-D render's Gaussian of width h (σ = h/√2), as before.
- `auto` (the default): when `radius_field` is an SPH smoothing length
  (`hsml`, `hsml_stars`, `SmoothingLength`, `smoothing_length`, in any case),
  the kernel the run states, else `m4`, assumed; otherwise `gauss`. Tables
  without one look as they did.

A snapshot's header carries no kernel, so **set `kernel` to the run's**: a run
that used Wendland C6 and is drawn as the cubic spline has its Gaussians about
1.3 times too wide. `auto` uses the kernel the run itself names, when it does:
a Wendland compile option or parameter in an HDF5 file's `Config` or
`Parameters` attributes (a flag named `WENDLAND_C6` or `WENDLAND_C4` that is
not 0, or a kernel option whose value names one; never a path), or in the run's parameter file
beside the snapshot (the same file the units are read from). Nothing else is
guessed; two different kernels stated at once state none. The kernel used and
where it comes from are reported for a projected map: `map_units.kernel` and
`kernel_source` (`stated by the run (<option>)`, `chosen` or `assumed cubic
spline (the run does not state it)`), and the FITS cards `KERNEL` and `KERNSRC`.
The component's description carries the stated kernel in
`units.sph_kernel` / `units.sph_kernel_source`.

In a 3-D render (`mode: "light"`) a particle sized by a smoothing-length column
is drawn as the Gaussian exp(-d²/h²) whose projected second moment is the
kernel's: h = `gaussian_width(kernel)` × H, 0.387 H for M4, 0.320 H for C4 and
0.289 H for C6, with the `kernel` of the request (`auto`: the run's, else M4),
not h = H, the kernel's support (issue #728). The interactive splats' widths
(`/v1/particle_render/lengths`, whose request takes `kernel` too, and the point
session's `set_point_style` `kernel`) and the GPU preview's rows are these, so
the views draw the same widths. A projected map integrates the kernel itself, and a
width estimated from the neighbours or a cell side is already a Gaussian's.

The SPH kernels are integrated along the line of sight, as SPLASH and Smac
do: F(R) = ∫W dz is tabulated once (F(0) = 1.910/H² and σ = 0.274 H for M4;
2.918/H² and 0.226 H for C4; 3.621/H² and 0.204 H for C6). A smoothing-length column is H itself, times
`radius_scale`. With no column, H is twice the estimated h, the distance to
the `neighbours`-th particle. Each particle's weights on the pixel grid
are divided by their sum over the unbounded grid, so the map holds its mass
exactly. The part of a particle that falls outside the image is the only
part missing. When H is below two pixels, F is averaged over up to 6×6
sub-pixels per pixel. A particle smaller than every sub-pixel spacing goes
whole to the pixel it lies in. The kernel only applies to `mode`
`projected`; a 3-D render always uses the Gaussian.

`map_units.kernel` and `KERNEL` (`M4`, `WENDLAND_C4`, `WENDLAND_C6`, `GAUSS`) state the
kernel used. The preview and particle routes send it in
`X-Visivo-Projected-Kernel`, which also says what the GPU rows' `r` is:
H for an SPH kernel, h for the Gaussian. The desktop's GPU view still
draws a Gaussian.

With the Gaussian and Gadget's `HSML`, maps come out about 2.6 times
smoother than the SPH code's own. The total mass is the same either way.

### `DELETE /v1/particle_render/{task_id}`

Removes the task's files, stopping a render still running first:
`{"deleted": true}`. 404 for an unknown task or another token's.

### `POST /v1/particle_render/preview`

One frame for an interactive preview, JPEG, at most 2048 px a side. The
prepared particles of the last two requests per token are cached, so a frame
that only moves the camera is only projected and composited. `max_particles`
draws an even sample, each particle carrying the light of those it stands for.
Headers: `X-Visivo-Exposure` (the exposure before `ev`, the automatic one when
none was given), `X-Visivo-Render-Ms`.

### `POST /v1/particle_render/lengths`

The Gaussian width of every row of a table, as the ray-traced view sizes its
particles (issue #603), for the 3-D catalogue window's interactive splats.
The body is a render request (`dataset_id`, `x`, `y`, `z`, `sky`, `filters`,
`neighbours`, `period`, `kernel`) with `size_mode`: `"smoothing_length"` (the table's
HSML column, `HSML`, `hsml_stars`, `SmoothingLength` or `smoothing_length`, in
any case; 422 without one) or `"neighbours"` (half the distance to the
`neighbours`-th nearest particle, wrapped round a periodic box). The reply is
little-endian float32, one per table row, in the table's units: NaN for a row
the view does not draw (outside its filters, no position). The neighbours are
those of the whole population the filters select, so a client holding a
sample of the rows gets the width each would have in the ray-traced view
(`X-Visivo-Particle-Count`: the rows that have one). It is the same code as
the render's sizes (`particle_render._prepare` with `sizes_only`), so the
widths agree to the float32 rounding. A table of 100 million rows or more is
refused.

### `POST /v1/particle_render/particles`

The particles as the renderer draws them, for the desktop's GPU view: rows of
little-endian float32, their fields in `X-Visivo-Particle-Fields`
(`x,y,z,r,e,red,green,blue` for a 3-D render: the emission at the kernel's
peak, weighted as `quantity` says; `x,y,z,r,w,v` for a map: the mass at the
peak and the quantity its hue averages), their number in
`X-Visivo-Particle-Count`. Above `max_particles` (default 8 000 000) an even
sample, the step in `X-Visivo-Particle-Step`.

`local_frame` (default `false`) chooses the frame of `x,y,z` and `r`. With
`true`, they are float32 coordinates local to the particles, and the table's
coordinates are `origin + scale × row`, with `origin` from
`X-Visivo-Particle-Origin` (`x,y,z`, float64) and `scale` from
`X-Visivo-Particle-Scale`. These offsets keep particles far from 0 apart, where
1e9, 1e9 + 1 and 1e9 + 2 are a single float32 value. The client moves its
camera into that frame in double precision before drawing: position and focal
point `(v − origin) / scale`, `parallel_scale / scale`, and a map's slab
`/ scale`. With `false` (a client that predates the field), the rows are a
float32 cast of the table's coordinates, as before, and the headers are
`0.0,0.0,0.0` and `1.0`. The scale is 1 unless an axis's offsets cannot keep
their precision (a span beyond float32's range or below 1e-30). It is then
the same on every axis, so the kernels stay round.

### Following and stopping a preparation

Preparing the particles of a large table takes minutes (reading the positions, then the
neighbour search that sizes them: 100 M particles of a Gadget snapshot took about four
minutes). A request to `POST /v1/particle_render/particles` may carry
`X-Visivo-Task-Id: task_<16 lower-case hex digits>`, chosen by the client. The backend then
keeps a task record under that id for the length of the request: `GET /v1/tasks/{id}` answers
its `progress` (0-1, only where the work knows it) and `message` (the stage, and rows read or
particles sized: `Finding neighbours: 12,000,000 of 100,000,000 particles`), and
`DELETE /v1/tasks/{id}` stops the work at its next step (every million rows read, every
2 million particles searched): the request then answers `409`. An id that is malformed or
already in use runs the request untracked. A `DELETE` that reaches the backend before the
request that makes the task (they travel apart) is kept for a minute: the task starts
cancelled. When the request itself is cancelled the lock it holds stays until the worker
thread has stopped. The code is `app/work_scope.py`; the readers report into the scope
current in their context, so any route can opt in with `work_scope.tracked`.

Only the routes that wrap their work in `work_scope.tracked` follow this: today
`POST /v1/particle_render/particles` (stages, rows read, particles sized, and a stop at the
next step) and `POST /v1/volume_render/grid` (the wait for another preparation, then the
cube's preparation: a cancel stops a queued request and drops a running one's result, but
the preparation has no step to stop at). The other preparation routes (`/preview`,
`/lengths`, `/v1/particle_layers/preview`) ignore the header.

### Positions far from 0

Every route reads positions as the remote point session does
(`point_sample.place_rows`, issue #208): float32 offsets from a float64 origin
per axis, at 12 bytes a particle as before. Smoothing lengths, the slab and
the camera are applied in that frame, and the camera is shifted in float64.
Particles at 1e9 + [0, 1, 2] are therefore three in a still, a movie frame and
the preview, at the places where the point session draws them. Cameras, `slab`,
`radius_field` and the box stay in the table's own coordinates. A row whose
position is not finite or lies beyond float32's range (3.4e38) is left out, as
before.

### Camera of a point session

`GET /v1/render/{session_id}/camera` (see [Render](render.md)) returns the camera
of a point session's view, for a still of the view on screen.
