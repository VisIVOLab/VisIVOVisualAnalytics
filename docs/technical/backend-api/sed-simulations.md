# SED fitting and simulations

## SED

Greybody fits of a compact source's photometry, and fits against the VLKB grid
of pre-computed theoretical models. Wavelengths are µm and fluxes Jy throughout
(the units of the Hi-GAL band-merged catalogue the SEDs are built from).

The fit lives here rather than in the desktop client on purpose: the legacy
ViaLactea client shelled out to `python sedfit_main.py` with `eval()`-ed argv
strings, so the result depended on the user's own Python. See
[SED fitting](../../user/reference/sed-fitting.md) for the science and the workflow.

### `GET /v1/sed/defaults`
The fit ranges and constants the server suggests, so the client does not carry a
second copy of them.
Returns `mass_range`, `temp_range`, `beta_range`, `lambda0_range`,
`scale_range` (each `[min, max, steps]`), `kappa_ref`, `lambda_ref_um`,
`models_service_url`. There is no distance: the fit needs the source's own, and
the desktop client has no default for it.

### `POST /v1/sed/fit`
Fit a modified blackbody. `model` is `thin`, `thick`, or `both`.
```json
{
  "model": "both",
  "wavelengths_um": [70, 160, 250, 350, 500, 870],
  "fluxes_jy":      [12.5, 40.1, 38.0, 22.4, 11.9, 2.1],
  "errors_jy":      [1.2, 4.0, 3.8, 2.2, 1.2, 0.3],
  "upper_limits":   [false, false, false, false, false, true],
  "distance_pc": 1500,
  "kappa_ref": 0.1,
  "lambda_ref_um": 300,
  "colour_correction": true,
  "size_arcsec": 30.0,
  "mass_range":    [1, 5000, 30],
  "temp_range":    [5, 50, 30],
  "beta_range":    [2, 2, 1],
  "lambda0_range": [10, 300, 30],
  "scale_range":   [1, 1, 1],
  "source_label": "HIGALBM000.0000+00.0000"
}
```

Every range is `[min, max, steps]`; **one step holds that parameter fixed at its
minimum**. Ranges left out fall back to the values `/v1/sed/defaults` reports.
**The fit never leaves a range it was given**: a best value on an end of a range
is reported (`at_range_edge`), not pushed past it.

`distance_pc` is optional only for compatibility. Without it 1000 pc is assumed
and the fit says so in `warnings`; the mass scales as D², so send the real one.
An all-zero `errors_jy` should be omitted rather than sent — it means "no
errors", not "zero uncertainty".

Response: `{valid, error, fits[], best}`. `best` names the model with the lower
reduced χ² (`both` runs two fits; a thick fit that cannot run — no source size —
is skipped rather than failing the request). Each entry of `fits` carries:

| Field | Meaning |
|-------|---------|
| `model` | `thin` or `thick` |
| `parameters` | `mass_msun`, `temperature_k`, `beta`, and for thick `lambda0_um`, `size_arcsec`, `scale`; plus `luminosity_lsun` and `l_over_m` |
| `uncertainties` | Half-width of the Δχ² = 1 profile interval, per parameter |
| `parameter_bounds` | The interval itself, `[lo, hi]` |
| `unbounded` | Parameters whose interval ran off the end of the searched range — their uncertainty is a **lower bound** |
| `at_boundary` | Parameters whose Δχ² = 1 interval has the best value as an end. Kept for compatibility; `at_range_edge` is the one to read |
| `at_range_edge` | Parameters whose best value sits on an end of the range that was sent |
| `range_edge_note` | One sentence for those walls (`""` when none), also in `warnings`. It suggests dropping bands shorter than 100 µm only when warm emission is the likely cause (a temperature at its ceiling, λ₀ at its floor) |
| `chi2_is_statistical` | `true` only when every fitted band has a flux error; otherwise χ² is (obs − model)²/model, which scales with the flux |
| `chi2_p_value` | P(χ² this large) for `dof`, or `null` when χ² is not a statistic or `dof ≤ 0` |
| `poor_fit_note` | A sentence, also in `warnings`, when `chi2_p_value < 1e-3`; `""` otherwise |
| `distance_pc` | The distance used |
| `chi2`, `dof` | dof is `N_detections − N_free_parameters` and **can be ≤ 0** |
| `chi2_reduced` | `null` when `dof ≤ 0`: an under-determined fit has no reduced χ². Do not read a missing value as 0 |
| `model_wavelength_um`, `model_flux_jy` | The fitted SED, sampled 5–2000 µm |
| `band_wavelength_um`, `fitted_flux_jy` | The model at the input bands, **in the order they were sent** |
| `luminosity_lsun` | Integrated over the sampled range only, so a lower bound on L_bol |
| `bands_used`, `bands_upper_limit` | How many bands entered the χ², how many vetoed models |
| `warnings` | Free text the caller should surface: a range edge, a poor fit, an assumed distance, unbounded intervals (for parameters not already at a range edge), missing errors, dof ≤ 0, refinement that did not settle (not given for a fit pinned to a range edge) |

Upper limits are excluded from the χ² and **veto** any model brighter than the
limit. 422 on an unusable SED: fewer than two detections, a non-positive
distance / opacity / reference wavelength, a non-physical range, or a grid too
large to evaluate.

### `POST /v1/sed/models`
Fit against the VLKB grid of theoretical models. Proxies the VLKB `searchd`
service, whose query is a single underscore-joined positional string.
```json
{
  "wavelengths_um": [70, 160, 250, 350, 500],
  "fluxes_jy": [12.5, 40.1, 38.0, 22.4, 11.9],
  "errors_jy": [1.2, 4.0, 3.8, 2.2, 1.2],
  "flags": [1, 1, 1, 1, 0],
  "distance_pc": 1500,
  "prefilter": 0.0,
  "weight_mid_ir": 1.0, "weight_far_ir": 1.0, "weight_submm": 1.0,
  "delta_chi2": 1.0,
  "service_url": "",
  "max_models": 200
}
```
`service_url` defaults to `VISIVO_VLKB_SEDFIT_URL`. Response:
`{valid, error, columns[], models[], best, total_models, skipped_models,
truncated}` — models sorted by χ², each carrying the service's own physical
columns plus `model_wavelength_um` / `model_flux_jy`. Rows with no usable χ²
are dropped and counted in `skipped_models`; non-finite numbers anywhere in a
row become `null` rather than breaking serialisation.

The URL is validated against SSRF **on every hop**, not only the first: a public
service is otherwise free to answer `302` with a loopback or link-local address.
503 when no service is configured, 400 on a refused URL, 502 when the service
fails or answers something that is not a model table.

| Variable | Default | Effect |
|----------|---------|--------|
| `VISIVO_VLKB_SEDFIT_URL` | *(unset)* | Base URL of the VLKB SED-fit service |
| `VISIVO_VLKB_ALLOWED_HOSTS` | *(unset)* | Comma-separated host allowlist: when set, only these hosts are accepted (and they skip the private-address check) |
| `VISIVO_SED_MODELS_TIMEOUT` | 300 s | Wall-clock deadline for the whole model-fit request |
| `VISIVO_SED_MODELS_MAX_BYTES` | 64 MiB | Cap on the service's response |
| `VISIVO_SED_MAX_MODELS` | 2000 | Server-side cap on `max_models` |

---

## Simulations

AREPO snapshots: browse one, cost an extraction, run it. See
[Simulation snapshots](../../user/reference/simulations.md).

### `POST /v1/simulations/arepo/inspect`
`{path}` → `{valid, error, path, tree, box_size_kpc, unit_length_cm,
particle_types, tree_truncated, yt_available}`. `tree` is nested
`{name, kind, shape, dtype, attributes, children}`. Needs only h5py, so it works
on a backend that cannot run an extraction — `yt_available` says which that is.
External links are named, never followed; the walk is bounded in depth and node
count and reports `tree_truncated`.

### `POST /v1/simulations/arepo/plan`
`{path, level, window_kpc, offset_kpc}` → the grid the extraction *would*
produce: `{shape, cell_size_pc, window_kpc, extent_kpc, offset_kpc,
domain_width_kpc, level, base_dimensions, cells, bytes_estimate}`.

A covering-grid cell is `domain / (base · 2^level)` — the level fixes the
resolution and the window only says how many cells to take — so `extent_kpc`
(what will be extracted) differs from `window_kpc` (what was asked for) by the
rounding to whole cells. 422 on a non-physical window, a window larger than the
box, or a grid past the cell limit.

### `POST /v1/simulations/arepo/extract`
`{path, level, particle, fields, window_kpc, offset_kpc}` →
`{valid, error, plan, outputs: [{field, particle, path, bunit, shape}],
domain_width_kpc}`. One FITS per field in a directory of its own, so re-running
with a different window cannot overwrite an earlier result.

Each cube carries a linear WCS in parsec centred on the window, `BUNIT` from
yt's units, and the provenance of the extraction (`AREPOSRC`, `AREPOLVL`,
`AREPOPRT`, `AREPOFLD`, `AREPOW*` extracted extent, `AREPOR*` requested window,
`AREPOO*` offset).

503 when `yt` is not installed; 422 for a cosmological snapshot (comoving
coordinates are not handled), a non-scalar field, or an unusable grid. The route
goes through the heavy-task throttle, so several extractions cannot saturate the
backend.

| Variable | Default | Effect |
|----------|---------|--------|
| `VISIVO_AREPO_MAX_CELLS` | 600,000,000 | Largest grid an extraction may materialise |
| `VISIVO_AREPO_MAX_LEVEL` | 14 | Highest refinement level accepted |

### `POST /v1/simulations/pluto/companions`
`{path, choice?}` → `{valid, error, data, status}`; `path` is a PLUTO data file,
a variable reference or a Cartesian view made from one; `choice` is
`{out?, grid?, definitions?, forget?}` (issue #585). `status` is `{data,
complete, reason, deduced, files: [{role, label, required, path, how, note}]}`:
where the `dbl.out` / `flt.out`, `grid.out` and `definitions.h` / `pluto.ini` of
the data file are and how each was found (`chosen`, `saved` for the run folder,
`found` by the search), whether the output opens as it is, and why not. With
`choice` the files are checked (inside the data roots, parsing, agreeing with
the data file's size) and kept for the data file's folder; `valid: false` names
the file that is wrong and keeps nothing. See *Companion files* in
[datasets](datasets.md).

### `POST /v1/simulations/pluto/cartesian/plan`
`{path, shape?, max_voxels?, mirror?}` → `{valid, error, path, plan,
index_reason}`; `path` is a PLUTO variable reference, a data file or the run's
`.out`. `plan` is `{geometry, mode, axes, lower, upper, shape, cell, mirror,
interpolation, voxels, bytes_estimate}`: the Cartesian view of a polar,
cylindrical, spherical or stretched output. `mode` is `cube` (x, y, z), `plane`
(x, y), `meridional` (x, z; axisymmetric) or `grid` (a stretched Cartesian
run); `shape` is in FITS axis order. Without `shape` the voxel is the finest
cell along the run's length directions, coarsened to `max_voxels` (default
2^26; an explicit `shape` may go to 2^30). `mirror` applies to `meridional`
only. Reads `grid.out` only. 422 for a 1-D run, an unknown geometry or a bad
`shape`.

### `POST /v1/simulations/pluto/cartesian`
`{path, fields?, shape?, max_voxels?, mirror?}` → `{valid, error, plan,
outputs: [{field, path, shape}], source_geometry}`. `fields` omitted: the
variable `path` names; `["*"]`: every cell variable on disk. One FITS per
variable (`<var>.pluto-cartesian.fits`) in a directory of its own under the
exports directory. The resampling is trilinear in the native coordinates (cell
centres half-way between the edges; periodic across a full φ circle; constant
within the half cell at the domain edge), computed in chunks of 2^20 voxels
straight into the file with the source memory-mapped, so memory does not
depend on the output size. Voxels outside the domain are NaN. The header
carries `PLUTOSRC`, `PLUTOGEO`, `PLUTOVEW`, `PLUTOMOD`, `PLUTOINT`, `PLUTOMIR`
and the variable's `PLUTOVAR`, `PLUTOTIM`, `PLUTOSTP`, `PLUTONUM`.

A file named `*.pluto-cartesian.fits` whose `PLUTOSRC` names a PLUTO variable
takes that variable's physical units (`app.physical_units.pluto_ref_of`): the
run's `definitions.h` or what the user typed for it, with coordinates in
length. Heavy-task throttle, as AREPO's. Implementation:
`app/compute/pluto_cartesian.py`.

## AMR outputs (issue #550)

Views of an AMR mesh that need no code's file layout: they read
`app.amr_source.AmrHierarchy`, which `open_hierarchy` returns for a RAMSES
output (folder, a file of it or a `::ramses-family=cells` reference) and, when
yt is installed, for the output of another code (issue #554: Enzo, FLASH,
Athena and Athena++, Chombo including PLUTO-AMR, AMReX/BoxLib/Nyx, GAMER, ART;
`app/yt_output.py`, below). Every file of the output must lie inside the data
roots (403 otherwise). A file that may be one of those codes' when yt is not
installed answers **503** with what to install; any other file without a mesh,
422. Implementation: `app/compute/amr_views.py`.

### Other codes through yt (issue #554)

yt is optional: in no requirements file and no release, as for the AREPO
extraction. `app/yt_output.py` maps yt's hierarchy to leaf blocks: a grid cell
is a leaf when no finer grid covers it (`child_mask`), level 0 is yt's root
level (its cell is the box unit, `dx = 2^-level`), an octree mesh (ART, RAMSES
through yt) gives the cells yt selects. A mesh that is not 3-D, does not refine
by 2 or has cells that are not cubes is refused (422) saying so. The fields
are yt's `("gas", ...)` fields (`density` g/cm^3, `temperature`, `pressure`,
`vx vy vz` km/s, cgs for a box under 0.3 pc, then the code's other aliases), so
`scales()` has the factor 1 for each and a length and the cell `mass` carry the
box unit's size; for a frontend that gives yt no gas fields (a Nyx plot file)
the code's own fluid fields are read in the unit yt has for them. The origin of
the box units is the box's lower corner (`describe()["origin"]`). `code` is
`yt:<frontend>` (the `AMRCODE` card of a cube).

* Detection (`app/classify.py`, `_classify_yt`): only when yt imports, after
  RAMSES, raw descriptors and Gadget and **before the generic HDF5 verdicts**
  (FLASH, Chombo, AMReX and GAMER files are HDF5), by the frontends' own
  `_is_valid` checks, restricted to the codes above, on files that pass a
  few-byte pre-check (HDF5 or VTK magic, an Enzo `.hierarchy`, a BoxLib
  `Header`); one verdict per file version is cached. A refined mesh is
  `particles`/`catalogue` with the component `gas cells`
  (`<mesh>::yt-family=cells`, format `yt`, opened by `/v1/catalogue/open`
  like the RAMSES cells); a mesh whose leaves all lie on one level (unigrid
  Enzo, uniform FLASH or Athena) is a `cube`/`dataset`.
* `POST /v1/datasets/open` on such a uniform output writes the cube of its
  density at its own level with the uniform view, cell for cell (kept in the
  exports directory, reused while the output is unchanged) and opens that, so
  it is a plain cube: any other field through `/amr/uniform`.

### `POST /v1/simulations/amr/plan`
`{path, field?, level?, lo?, hi?, region_unit?, max_voxels?}` → `{valid, error,
path, code, plan}`. `field` is a hydro variable (default `density`), `mass`
(the gas mass in a voxel, Msun) or `level`. `lo`/`hi` are the region's corners
(three numbers each; none: the whole run) in `region_unit` `box` (a fraction of
the box, default) or `physical` (the cube's own axes, kpc counted from the
box's corner); the grid is the region snapped outward to the lattice of the
target level. `level` omitted: the finest level the region holds that fits
`max_voxels` (default 2^26; at most 2^30, the PLUTO Cartesian view's limits).
`plan` is `{field, level, shape [x, y, z], voxels, bytes_estimate, voxel_size,
voxel_size_physical, lower, upper, lower_physical, upper_physical, length_unit,
value_unit, fits, max_voxels, hard_max_voxels, max_level_within_limit, reason?,
passes, slab_planes, peak_memory_bytes_estimate, finest_level_in_region,
levels, fields, extent}`. `finest_level_in_region` counts a coarse cell that
only reaches into the box (one pass over the mesh geometry, under 0.4 s on 16
million leaves; the mesh's finest level, free, with no region): it is the level
"refine this box" asks for. A cube above `max_voxels` is planned with
`fits: false` and a `reason`; above 2^30, 422. 422 also for an unknown field, a
level above the mesh's finest, an empty region.

### `POST /v1/simulations/amr/uniform`
Same request. Resamples the field onto the plan's grid: a leaf at or coarser
than the target level fills the voxels it covers; the leaves finer than a voxel
give their mean, weighted per field: by volume for `density`, `pressure` and
`mass` (the gas mass `density x voxel volume` is conserved at every level), by
mass for the velocities (`vx`, `vy`, `vz`) and the passive scalars
(`metallicity`, `scalar_N`), as yt takes them, so the momentum `density x v x
voxel volume` is conserved too (on `output_00185` at level 7 the cube's momentum
differs from the cells' by 3e-10 of their absolute sum) and a light coarse leaf
does not drag a dense fine one; `level`: the finest level among them. `plan`
also says the `weighting` (`volume`, `density` or `finest`). A region and
no `level` is "refine this box": the finest level it holds, if it fits. Heavy
job (the throttle and wall-clock timeout of AREPO's and PLUTO's). Answer
`{valid, error, plan, outputs: [{field, path, shape}], finest_level}`;
422 with the plan's `reason` when the cube does not fit. One FITS per call,
`<field>-L<level>.amr-uniform.fits` in a folder of its own under `amr-uniform/`
of the exports directory, opening like any volume. The cube is written in the
run's CODE units, as a PLUTO Cartesian view is: axes `X`/`Y`/`Z` in box units
(`CUNIT` `box`; `CRVAL` the first voxel's centre from the box's corner),
`BUNIT` the code unit of the field (`code density`, `code velocity`,
`code pressure`, `code density x box volume` for `mass`, none for `level` and
the metallicity). The `AMRSRC` card (the output) is how the shared units table
(`physical_units.scales(cube)`, the `.amr-uniform.fits` suffix selecting it,
`physical_units.VIEW_PRODUCERS` for further producers) finds the run's own
factors, `AmrHierarchy.scales()`: coordinates box to kpc, `value` to g/cm^3,
km/s, erg/cm^3 or Msun, so Display > Physical and a typed override work on
the cube; an output that can no longer be opened (or whose path is not ASCII,
the card's limit) leaves the cube in code units. Other cards: `AMRCODE`,
`AMRFLD`, `AMRLEV`, `AMRMODE` (`mean` or `max`), `AMRWGT` (`volume`, `density`
or `finest`: the weighting of the mean over finer leaves), `AMRFCT` and
`AMRUNIT` (stored value x `AMRFCT` = value in `AMRUNIT`), `AMRLMAX`, `AMRLO1..3`/`AMRHI1..3` (the grid's box in box
units), `AMRBOXL` (length units per box unit), `AEXP`, `REDSHIFT`, `AMRTIME`.
Voxels no leaf reaches are NaN. Memory is one slab (at most 2^24 voxels, 9
bytes each, 17 for a mass-weighted field) plus a leaf block, whatever the cube's size: the run's passes
over the mesh are `plan.passes`. Measured on `output_00185` (15,974,645
leaves, levels 7 to 13): the density cube at level 9 (512^3, 537 MB) in 4.3 s
with a peak resident set of 1.3 GB, mostly the memory-mapped files.

### `POST /v1/simulations/amr/level-map`
`{path, axis, coordinate, unit?, lo?, hi?, region_unit?, max_rects?}` →
`{valid, error, path, axis, coordinate, unit, plane_axes, levels, counts,
cells, truncated, area, window_area, to_physical, length_unit}`. The leaf cells
that the plane `axis = coordinate` cuts (a plane on the edge between two cells
is the upper one's), as rectangles `[u0, v0, u1, v1]` in the other two axes
(`plane_axes`, x, y, z order) in `unit` (`box`, or `physical`: the cube's own
axes), grouped by level in `levels` (`{"9": [[...], ...]}`). `counts` are all
the cells per level, `area` their total area inside the window (`window_area`
when the mesh tiles it). `max_rects` (default 200,000) keeps the coarsest
levels and sets `truncated`; the rest is dropped as the leaves are read, so
memory is `max_rects` rectangles plus one block even for a deeply refined
slice, and `counts` stay exact. A slice of the whole `output_00185` is 44,000
cells, in 0.35 s. 422 for a plane outside the run or an axis that is not x, y
or z.

### Cells as points
The leaf cells also open as a particle component, `<output
folder>::ramses-family=cells` ("gas cells", after the particle families in
`components`; a mesh with gas and no particles opens as it): columns `x y z dx
level mass density vx vy vz pressure metallicity` (the hydro names the output
gives), `dx` the cell side and `mass = density dx^3` in box units, both derived
(from `level`, `density`), the rest read in one pass when first asked for.
`describe()` names `size_column: "dx"`; the ray-traced particle renderers
(`/v1/particles/render`, layers) then draw each cell as a kernel of the rms
width half its side per axis (a Gaussian of h = dx/sqrt(2); a Gaussian of
that width per axis sums to a flat sheet within 1.4 % over a lattice, where
the cube's own rms, dx/sqrt(12), would ripple by 39 %) instead of estimating a
size from the 32 nearest neighbours; a `radius_field` in the request still wins.
Units through `physical_units.scales()`: lengths in kpc, density in g/cm^3,
mass in Msun (the factor includes the box length cubed). The total gas mass of
`output_00185` is the same from the cells (sum of `mass`) and from the cubes
(density times voxel volume) at levels 7, 8 and 9, within 2e-10 (float32
rounding of the cube).
