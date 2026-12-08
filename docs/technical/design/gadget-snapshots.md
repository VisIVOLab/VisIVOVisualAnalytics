# Gadget snapshots

Issue [#31](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/31).
The reader is `backend/app/gadget_snapshot.py`; the user's view is
[Gadget snapshots](../../user/reference/gadget-snapshots.md).

## The seam: a particle type is a table of points

Every part of the application that draws or analyses a simulation's particles
reads them as a VBT point table: the point render session
(`render_session/points.py`), the ray-traced particle render
(`routers/particle_render.py`), the VR page's samples and series
(`routers/vr_layers.py`), the catalogue routes (`/v1/catalogue/query`) and the
copilot (`catalogue_summary`, `list_datasets`). All of them reach the data
through two places:

- `point_table.open_point_table(path)`: the columns, row count and default
  axes of the table that a render process or route reopens by path;
- `dependencies._catalogue_load_dataframe(path, format)`: the table that
  `/v1/catalogue/open` keeps in the dataset entry.

A Gadget particle type is named by a reference string,
`<first file>::gadget-type=<N>`. The string has the same form as a VBT field
(`::vbt-field=`) or a PLUTO variable (`::pluto-var=`), so it can be pickled
and sent to render processes and worker pools. Both places above resolve the
reference, and the functions in `point_table.py` under *Particle tables*
answer every other question about it: whether a format is a particle table
(`PARTICLE_FORMATS = ("vbt", "gadget")`), the file the data roots check
(`split_component`), the reference a file or a folder opens by
(`particle_dataset_path`), the other components (`particle_components`), and
the snapshot's metadata (`particle_metadata`). The routes that used to check
for `format == "vbt"` (`render.point_table_spec`, `/v1/points/info`,
`/v1/points/series`, SAMP, the copilot) now ask these functions, so a new
particle format needs a resolver here and no change in the routes.

On the desktop, the catalogue window treats a dataset as particles when the
open response says `particles: true`. Its name and export stem come from
`DatasetName.h`, which handles both kinds of reference. The *Open* dialog
offers the snapshot's `components` as returned by the classifier. Nothing in
the client is specific to Gadget except the name filter in the file browser.

## Reading

**Byte order and format.** The first 4-byte record marker of the file is 256
(format 1: the header record) or 8 followed by `HEAD` (format 2), read
little-endian or big-endian; the order that gives one of these values is the
file's order. For format 1, the header's closing marker must also be 256. An
HDF5 file is a snapshot when it has a `Header` group with
`NumPart_ThisFile`. Classification uses this test, not the file name.

**Records.** Every Fortran record is read through its markers, and the
closing marker must equal the opening one. A format-2 name record must be 8
bytes, and the size it announces must be the following block's size plus 8.
Any mismatch is an error that names the file and the byte offset.

**Blocks.** Format 2: each block is listed under its name, known or not.
Format 1 has no names, so each record is matched to the next block in
Gadget-2's order (POS, VEL, ID, MASS, U, RHO, NE and NH when
`flag_cooling` is set, HSML, SFR when `flag_sfr` is set, AGE, Z, POT, ACCE,
ENDT, TSTP) whose expected size it has. A record that matches none is listed
as `BLK<n>`. A block for which a file has no particles is not written in that
file, as Gadget does.

**Which types a block holds.** A block stores its types one after the
other, type 0 first. A known block (`BLOCKS`, the Gadget-2 and Gadget-3
names: POS/VEL/ID/POT/ACCE/TSTP for all types, MASS for the types with mass 0
in the mass table, the gas blocks for type 0, AGE/iM/HSMS for 4, Z and Zs for
0 and 4 with as many values per particle as the size says, BHMA/BHMD/BHPC/ACRB
for 5, and the SubFind blocks GPOS/MVIR/RVIR for groups and SPOS for
subhalos) is read with its own types when its size fits them in every file.
Any other block, or a known one whose size does not fit, is tried for every
set of the types present. A set must explain the block's length in every file
of the snapshot, files without the block included (Gadget writes no empty
block, so such a file must have none of the set's particles), with one
element size and at most `MAX_DIMS` (32) values per particle. If exactly one
reading fits, it is taken and flagged (`blocks[name].inferred`). If none
fits, or several do, the block is left out: `skipped_blocks` lists it and
`skipped_reasons` says why (`ambiguous: gas (2 values), gas+dark matter (1
value)`). The classifier's message names it too. Equal gas and dark-matter
counts in one file, or two black holes whose count divides almost any size,
make several readings fit; files with different mixtures of types usually
leave one. A missing column is preferred to a wrong one. The element type
comes from the positions (float or double) and from the block: IDs and the
other integer blocks (`INT_BLOCKS`) are unsigned 4- or 8-byte integers. A
block with several values per particle becomes several columns.

**INFO.** A format-2 `INFO` block declares, per block, its value type, its
values per particle and its types; it is used instead of the inference above.
`FLOAT`/`FLOATN` name the run's `MyFloat`, which may be single while the
positions are `DOUBLEN` (P-Gadget3, OpenGadget3 zoom-ins), so its 4 or 8
bytes come from the block's length, the same in every file. A declared type
the length contradicts, a value type the reader does not know, a width beyond
`MAX_DIMS` or no particle types leave that block out with the reason in
`skipped_reasons`; the rest of the snapshot opens.

**Large blocks.** Record markers are read as unsigned 32-bit integers, so a
block of 2 to 4 GiB reads as written. Past 4 GiB the marker wraps. The true
length is then the marker plus a whole number of 4 GiB whose closing marker
agrees and after which a record, or the end of the file, follows. Only one
such length may fit, else the file is refused. The size in a format-2 name
record wraps the same way. Initial conditions with `num_files` 0 are read
as one file, and NULs that pad a block name are stripped.

**Several files.** `snap_NNN.0 … .{num_files-1}` beside one another are read
as one snapshot. The per-type sum of each file's `npart` must equal the
header's `npartTotal` (with the high word), and a missing file is named. For
each block and type, the snapshot keeps the list of pieces (file, offset,
dtype, rows). A column is the concatenation of its pieces, in file order.

**In place.** Each piece is an `np.memmap` at its offset, so nothing is read
until it is used. A component keeps each block's arrays once built, so a
compressed HDF5 `Coordinates` is read once for x, y and z. For a single-file snapshot, a column is a view of the map,
with no copy, in the point table and in the catalogue's DataFrame. For a
multi-file snapshot, a column is joined into memory the first time it is read
(`LazyColumns`), so a renderer pays only for the three or four columns it
draws. `/v1/catalogue/open` builds the DataFrame of every column of the
particle type, and that does copy. The VR page's samples reuse this DataFrame
instead of joining the columns again. An HDF5 dataset that is contiguous and
unfiltered is memory-mapped at its file offset (`dataset.id.get_offset()`);
a chunked or compressed one is read.

**Selected rows of a compressed dataset.** Filters, sorted pages, samples and
the copilot read rows through `Component.take`, a slice of rows at a time.
A chunked or compressed HDF5 piece (TNG, EAGLE, Gadget-4) up to
`VISIVO_GADGET_CACHE_MB` (default 512) is decompressed once into a cache
shared by every component, least recently used out first, keyed by the file's
size and modification time. Readers missing the same piece at once wait for
the first one's decompression instead of repeating it, and closing a
snapshot's last dataset drops its pieces. A larger piece is read in windows of
whole HDF5 chunks (at most 64 MB each), each from its first to its last row
asked for, so a contiguous slice reads only its own chunks. Placing 4 M of 8 M rows from
four gzip shards went from 48 shard decompressions (4.2 s) to 4 (0.9 s).

**Out-of-core queries.** Without a DataFrame, `/v1/catalogue/query` filters
the component a million rows at a time with the same operators as a loaded
catalogue (`=`, `!=`, `<`, `<=`, `>`, `>=`, `in`, `contains`, boxes and
spheres). A sorted page keeps the first `offset + limit` rows (at most
1,000,000) ordered by value, NaN last, ties by row number ascending in both
directions, so consecutive pages are slices of one sequence.

Measured on this Mac with synthetic data: 16 M dark-matter and 4 M gas
particles (626 MiB). Scanning headers and markers takes 0.5 ms for one file
and 0.8 ms for four. Opening the point table takes under 1 ms. A 200 k
sample takes 60 ms from one file and 99 ms from four. The catalogue
DataFrame takes 1 ms from one file (views) and 157 ms from four (7 columns of
16 M joined, about 450 MB in memory). The gas temperature takes 7 to 21 ms.

## Units

Columns stay in code units. `UnitSystem` states them, in this order of
precedence:

1. Gadget's defaults: lengths 1 kpc, masses 10¹⁰ M☉, velocities 1 km/s,
   in units of 1/h;
2. the run's `parameters-usedvalues` (or `param.txt-usedvalues` …) beside the
   snapshot or one folder up: `UnitLength_in_cm`, `UnitMass_in_g`,
   `UnitVelocity_in_cm_per_s`, `ComovingIntegrationOn`;
3. an HDF5 file's own `Units` / `Parameters` / `Header` attributes of the
   same names;
4. `VISIVO_GADGET_UNITS` ([Configuration](../configuration.md)).

The metadata names the source that was used. Whether the run is comoving
comes from `ComovingIntegrationOn` when one of these sources gives it. When
none does, the header decides: a cosmological run has Omega0 > 0, a time
0 < a ≤ 1 and a redshift equal to 1/a − 1. An isolated galaxy's header has a
time (0 for its initial conditions, 2.5 Gyr/h later) and none of the rest, so
it is not comoving, and its lengths, densities and velocities are not scaled
by a. The scale factor a is the header's `time` for a comoving run (1 if it
is not positive), else 1. h is the header's, or 1 if it has none. The
snapshot cache and the product cache are keyed on the parameter file and on
`VISIVO_GADGET_UNITS` too, so a change to either takes effect.

The derived `temperature`, `entropy`, `sound_speed`, `n_h` and `overdensity` columns are computed in float64 when
first read and kept in float32. For each column, the conversion to
physical units is a factor and a unit (`component.physical` in the open
response):

| Column | Code unit | Physical |
|---|---|---|
| `x`, `y`, `z`, `hsml` | L/h, comoving | × L/kpc · a/h → kpc |
| `vx`, `vy`, `vz` | V, with Gadget's internal √a | × V/(km/s) · √a → km/s, peculiar |
| subhalo `vx`, `vy`, `vz` (`SVEL`, `SubhaloVel`) | V, peculiar | × V/(km/s) → km/s (`svel=snapshot`: × √a; `svel=canonical`, alias `comoving`: × 1/a) |
| group `vx`, `vy`, `vz` (HDF5 `GroupVel`) | V, internal a²ẋ | × V/(km/s) / a → km/s, peculiar |
| `vmax` | V, physical | × V/(km/s) → km/s |
| subhalo `half_mass_radius`, `rmax`, `subhalohalfmassradtype_k` | L/h, comoving (Gadget-4 HDF5 stores them physical; they are read × 1/a so they size markers like the comoving positions) | × L/kpc · a/h → kpc; `srad=` states the stored frame |
| HDF5 `spin_*`, `subhaloveldisp` | (L/h)·V and V, physical | × L/kpc / h · V/(km/s); × V/(km/s) |
| `mass`, `bh_mass` | M/h | × M/M☉ / h → M☉ |
| `rho` | (M/h)/(L/h)³, comoving | × M/L³ · h²/a³ → g/cm³ |
| `u` | V² | × V² → erg/g |

## Derived gas columns

With γ = 5/3, X = 0.76 and the specific energy u in erg/g:

- mean molecular weight μ = 4 / (1 + 3X + 4X·NE) with `NE` (n_e / n_H, as
  Gadget's cooling writes it); without `NE`, a fully ionised gas,
  μ = 4 / (3 + 5X). The column's description states which one was used;
- temperature T = (γ − 1) μ m_p u / k_B;
- electron density n_e = NE · X ρ / m_p, or (1 + X)/2 · ρ / m_p when fully
  ionised, with ρ physical;
- entropy K = k_B T / n_e^(2/3), in keV cm²;
- sound speed c_s = sqrt(γ (γ − 1) u) in km/s, γ = 5/3 (`sound_speed`). u is
  a physical specific energy (the run's velocity unit squared), so c_s is
  physical for a comoving run too, with no a or h; it does not depend on μ
  (c_s² = γ k_B T / (μ m_p)). The column's description and the provenance of
  a profile or phase diagram that uses it state γ and the formula.

- hydrogen number density n_H = X_H ρ_phys / m_p in cm⁻³ (`n_h`), with
  ρ_phys = ρ UnitMass / UnitLength³ h² / a³ and X_H = 0.76;
- overdensity (`overdensity`) = ρ_phys / ⟨ρ_b⟩, ⟨ρ_b⟩ = Ω_b ρ_crit(z=0) (1+z)³
  with 1+z = 1/a (so a cancels in the ratio) and ρ_crit from the header's h,
  also when the units are not in 1/h. Ω_b is not in the Gadget header: it is
  `OmegaBaryon` of the parameter file or of the HDF5 `Parameters`/`Header`
  group, or `omega_baryon=` of `VISIVO_GADGET_UNITS` (`UnitSystem.omega_baryon`).
  Without a positive Ω_b, or for a run that is not comoving, the column is not
  offered rather than guessed. The descriptions of both state h, a, X_H and Ω_b.
- ionisation (`ionisation=table|full` of `VISIVO_GADGET_UNITS`, or the
  `VisIVO_Ionisation` attribute a cropped copy writes; `UnitSystem`): `table`
  (default) takes μ and n_e from the `NE` block, μ = 4 / (1 + 3X + 4X·NE);
  `full` takes a fully ionised gas, μ = 4 / (3 + 5X), whatever `NE` holds. A
  run that does not evolve `NE` stores 1.0 everywhere;
  `electron_abundance_hint()` samples the block and the maps carry the
  warning (`NEHINT`, task `notes`).

The radial Mach number `mach_radial` = v_r / c_s is not a stored column: a
profile or phase diagram computes it per particle from `radial_velocity`
(multiplied by the declared velocity factor, √a for a comoving run, to get
peculiar km/s) and `sound_speed`. A table whose reader does not declare both
in km/s is refused.

When `flag_entropy_instead_u` is set, the `U` block holds the entropic
function A, and u = A ρ_phys^(γ−1) / (γ − 1) with ρ_phys = ρ/a³ in code units.

## Files read beyond the one named

The other files of a multi-file snapshot, the file a `snapdir` folder holds
and the run's parameter file are read too. `/v1/catalogue/open` and
`/v1/files/classify` check each of them against the backend's data roots,
resolving symbolic links, as they check the named file. A snapshot with one
of its own files outside the roots is refused, and the classifier answers
"File not found." without naming it. A parameter file outside the roots (one
folder above a root, or a link out of it) is treated as absent: the snapshot
opens with the default units, and `units.source` says the file was not used.

The copilot's `catalogue_summary` of a component with more than 2 million
rows reads an evenly spaced sample of 2 million rows per column, and says so
in `sample` (`rows`, `of`, `every`).

## Desktop splats and linked quantities

The local Gaussian renderer sizes a uniform splat from the mean 3-D spacing
`cuberoot(volume / rendered rows)`. Its initial normalized size is 0.75, so the
radius passed to VTK is `spacing × 0.75 / 8`; the UI can still move below or
above it. The opacity is `1.5 / depth` in whole 8-bit steps,
`clamp(floor(255 × 1.5 / depth + 0.5), 8, 64) / 255`, where `depth` is the
estimated number of mean spacings along the longest axis. Thus a typical line
of sight starts near a total optical contribution of 1.5 instead of the former
value 7. The steps follow from VTK's 8-bit pipeline: the opacity is stored as
the splat colour's 8-bit alpha (truncated) and the splats add up in an 8-bit
framebuffer. The former floor of 0.005 was stored as 1/255 (22 % low), a step
more or less changed the brightness by 25 %, and the dark end of a colour map
or a kernel's wings rounded to nothing. With at least 8 steps a cloud deeper
than about 48 spacings is brighter than the nominal 1.5 (2.1× at a million
particles in a cube, 3.2× at 3.66 million, 4.5× at 10 million) but keeps its
faint colours. The value handed to VTK
is a quarter step above the step (`ParticleSplatDefaults::vtkOpacityValue`,
`point_splat.VTK_ALPHA_NUDGE`), so truncation cannot drop it a step. The VR
page's 8-bit targets (`points.js splatOpacity`) use the same rule, in the same
floating-point operations, so they agree at a step's boundary.

Issue #457 removes the floor where a float target is available. The backend's
point session adds its splats into a float32 target (`vtkToneMappingPass`,
clamped onto the window) with VTK's opacity function at 1 and the peak opacity
`min(1.5 × intensity / (35 × depth), 0.25)` written into the splat's fragment
code (`point_splat.vtk_splat_shader`, `point_splat.splat_opacity(depth,
intensity, steps=False)`), so the light of N splats is the same for any N. The
exposure is the intensity alone, never derived from the frame, so two panes at
one intensity compare and a real density difference stays visible. The VR
page's float targets (`v2-f16`, `v2-f32`) keep the same unquantised value,
divided by size², with no floor (the former 0.005 brightened a table from
about 2.7e7 rows), and take `depth` from the rows they draw (the sample's
spacing), so a sample of S rows grown to cover the table carries its light
for any S. `validation/splat_brightness.py` checks it on a Plummer sphere
from 1e5 to 3e7 particles (`validation/out/splat_brightness_{before,after}.md`):
the point session and the float rules stay within 1 % of the smallest table and
the projected profile at 1 % of the central density within 1 % of the analytic
one. The desktop's local scene still uses the 8-bit steps above; it moves to
the same pass and fragment code next. The same normalized size is sent to server-side
rendering. The automatic Gaussian slider value (25) is the splats' own:
switching to *Point* restores 100 while the user has not moved the slider
(`ParticleSplatDefaults::automaticSliderValue`).

Quantity-comparison windows share one backend dataset. Each window has its own
link flag. A change of camera, selected source or representation is broadcast
only when both sender and receiver are linked. Representation has a second,
independent rendering facet (the `render` chip of the shared `PaneToolbar`) that must also be enabled at both ends. It
comprises shape, the shared size slider, render budget and ray-traced-light
mode; the physical quantity, colormap, colour range and stretch are
deliberately excluded. On relink, the joining view first adopts the enabled
linked properties from a peer, so the group is coherent immediately and no
echo loop is produced. Both flags and each autonomous camera survive snapshot
replacement on the timeline: a replacement window takes its own flags before
its controls are restored, under the applying guard, because it is created with
its source's flags (`SnapshotTimelineSteps::restoreWithOwnFlags`).

A particle window opens with positions and one quantity and loads the other
columns of the same rows in the background. A comparison view made before those
columns arrive waits for them (`m_awaitingHydration`) and takes the rows from
its source when they do; if the source closes first, the view asks for them
itself. After the first framing, a rebuild states why
(`SnapshotTimelineSteps::Rebuild`): the same rows keep the camera, other rows
(filter, Load more) keep it while the view is linked to open peers, and rows
placed anew (frame, cosmology, distance mode) are framed again in that view
only; a window's own framing is never broadcast. A closed window leaves the
group in `closeEvent`. The camera received from a peer is also handed to the
ray-traced view or, for a view drawn on the backend, kept as the render
session's `set_camera` state (sent when the stream is live, at most every
50 ms). The backend's own moves are not observed by the client, so a remote
view follows but does not lead. The copilot's actions are routed by a
per-window key, since comparison windows share their dataset id; the
backend's dataset target is mapped to the asking panel's key.

## Selected-population diagnostics (issue #426)

The first diagnostics slice is an exact one-dimensional histogram plus moments
for the active catalogue filters. The desktop sends the dataset id, field,
optional weight, bin count, numerical range and the same scalar/spatial filter
objects used by the point viewer to `POST /v1/catalogue/diagnostics`. It does
not send the displayed points, so changing the render budget cannot change the
scientific result.

For a Gadget component the route evaluates the matcher directly against the
memory-mapped particle table in bounded chunks. A first pass determines exact
finite-population counts, extrema and moments; a second pass fills the bins.
The route therefore does not retain the selected population in memory and its
memory use is independent of the snapshot size. Ordinary catalogue dataframes
use the same accumulator after applying their complete query filters. Non-finite
field values are rejected; a non-finite or negative weight counts as zero in
the weighted results, so the unweighted ones never change with the weight.

Both passes read one chunk at a time, through the matcher for a component or
a million rows of the loaded table at a time (only the columns needed), and
check between chunks whether their task was cancelled
(`/v1/tasks/catalogue_diagnostics`, issue #448). The variance combines each
chunk's count, mean and squared deviations (Chan's pairwise update) instead of
`E[x^2] - E[x]^2`, which loses every digit for positions far from the origin.

**Periodic selections (issue #448).** A cosmological box is periodic, so a
sphere around a halo near a face must reach the particles across it.
`Component.periods()` gives the snapshot's `BoxSize` (when positive) for its
position columns when the run is periodic. What the run states decides: a
Gadget-4 HDF5 file's `Config` group (`PERIODIC` among its attributes or not),
or `periodic=0`/`1` in `VISIVO_GADGET_UNITS`. When nothing states it, a
comoving run is taken as periodic and any other as not. That guess is wrong
for a non-periodic cosmological zoom, or an isolated galaxy integrated in
comoving coordinates: set `periodic=0` for such a run, or send `"period": 0`
with the selection. The
out-of-core matcher, the point sessions' masks (`LazyColumns.periods`) and the
DataFrame path use the nearest image for spheres and wrap boxes round the
faces (`app/periodic.py`). A selection may state its own `period` (0: none).
The snapshot's description says the outcome: `units.periodic` (a boolean, by
the rule above) with `box_size`, so a client's "Periodic box" setting starts
as the backend decides. The ray-traced render's neighbour searches (smoothing
lengths, velocity dispersion) wrap round the same box (request `period`).

The response includes field and weight units from component metadata, the
selection expression and explicit bin edges. The desktop carries these into
the result summary and CSV export. No physical total is inferred when units are
absent. Profiles, phase diagrams, linked brushing and multi-selection
comparison remain separate extensions of #426.

## Series

`snapshot_series.py` lists the snapshots that share a name and differ only in
a number. A multi-file snapshot lives in a folder named with the same number
(`snapdir_010/snap_010.0`), so when that folder holds no other member of the
series, the series runs over the sibling folders, with the file renumbered
(`snapdir_011/snap_011.0`). `/v1/points/series` keeps the particle type, so
each member's path is a reference to the same type, and returns `available`:
per member, whether its first file's header announces particles of that type
(`gadget_snapshot.has_type`, false as well for a member that cannot be read).
The desktop steps over the members marked false, and keeps marked the members
it failed to open. The check reads headers only (`read_header`) and is cached
by the first file's size and modification time; a window opened by a step is
handed the series instead of asking for it again.

The desktop asks for this route after opening a particle table. More than one
member adds the Snapshot Timeline card. A time step constructs the replacement
dataset first, then builds every linked quantity view from that one shared
backend dataset and closes the old group. This avoids reopening a large
snapshot once per quantity and prevents a partially updated comparison group.
Camera and per-view visual encoding are restored; selection and explicit
numeric colour limits are not, because neither particle identity nor equal
distributions across outputs may be assumed. Playback starts the next step only
after the current replacement has completed, so there are no stale concurrent
opens to apply out of order; a step is also refused while any view of the group
is building its scene or loading rows. A replacement that fails to open is
reported once in the status bar, stops playback, releases its backend dataset
and is marked unavailable in the group's series.

## Running simulations

A simulation writes its snapshots while it runs, and a multi-file snapshot's
files one after the other or in parallel, so a snapshot of the series may be
a first file with the others missing, a last file cut short, or an HDF5 file
whose end is not on disk yet. `snapshot_state.py` (issue #601) classifies a
snapshot from stat calls and headers only, so a client can poll a parallel
file system (there is no inotify on one):

* `complete`: every file the header announces exists, each frames its records
  (`scan_file`), the counts agree with the header (per file, and in total
  once all files are there), positions and velocities are three floats and
  ids one integer per particle, each type a file holds has POS, VEL and ID (and
MASS when the mass table leaves it out, and U for gas), no file lacks a block that another file has
  for a type it holds particles of (a file cut between two blocks frames
  cleanly but misses one), an HDF5 file opens and each dataset has the rows
  its header announces, and nothing changed for `settle` seconds.
* `being_written`: the structure is not whole and a file changed in the last
  `abandoned` seconds, or it is whole but a file was modified (or the total
  size changed between two calls, which a coarse modification time would
  hide) in the last `settle` seconds.
* `broken`: the structure is not whole and nothing changed for `abandoned`
  seconds.
* `unknown`: not a Gadget snapshot (another kind of file in the series).

`settle` is `VISIVO_SNAPSHOT_SETTLE_S` (default 30 s), `abandoned`
`VISIVO_SNAPSHOT_ABANDONED_S` (default 900 s). The modification time is a
hint and the structure the proof, so a snapshot whose last block is missing
but whose framing is intact is caught by the header and cross-file checks,
and one that is whole is never refused for being recent: `open_snapshot`
raises `SnapshotBeingWritten` (a `ValueError`; the routes answer 409) only
when the structure is not whole and a file changed lately, and the original
message is kept in it. The structural part is cached by the files' sizes and
modification times, so a poll of a quiet series is stats.

A snapshot enters the series (`/v1/points/series`, `state: true`) as soon as
its first file exists; a folder `snapdir_NNN` whose `.0` is not written yet is
not listed.

**Crop.** `snapshot_crop.py` writes the particles of a region or SubFind
object as a Gadget HDF5 file, in two passes (count, then write) over each
chosen type so memory is bounded: see
[Exports](../backend-api/exports.md#post-v1taskssnapshot-crop). It reuses the
diagnostics' matcher for the region, `Component.take_block` for the raw rows,
and the exports workspace and download for bringing the file home. The
original's units are written into the copy (`Units`, `Parameters`, `Config`),
because the parameter file stays behind.

**Recipe record.** The `visivo-recipe/1` record (`ProductRecipe`, in the
client) describes the products of the analysis panel; the profile, phase
diagram and totals routes are not products there, but each result carries a
`provenance` (selection, fields, periods, binning) that is the request to
repeat on another snapshot.

**Client.** `app/SnapshotState.h` reads `states` / `newest_complete` of the
series reply and words the 409 (`BackendClient` turns it into the sentence
for every route, so an open, a classify and a timeline step all say it the
same way; Qt would otherwise report "server replied: Conflict" and drop the
body). The timeline polls with `state: true` (`state_tail` 16) from a 5 s
timer that looks when the interval (60 s) has passed, only for a visible
window of an active application, and one look per group of linked views; a
reply for another output than the window holds open (asked before a step)
is dropped. The diagnostics' "run again" keeps the last `Job` of each kind
and repeats it with only the dataset replaced (`profiles::onDataset`); a
SubFind target is refused. `app/SnapshotCrop.h` and `SnapshotCropDialog`
(window glue in `vtkWindowCatalogue3D_Crop.cpp`) plan with `plan_only`, run
the crop as a task, download with `downloadExport` into a numbered local
name and delete the workspace file. The download is read into memory by
`performGet`, hence the 2 GiB default limit on the client. Replaying a
diagnostics run from a `visivo-recipe/1` record is not built: `ProductRecipe`
has no step kind for the catalogue diagnostics routes.

## SubFind (issue #392)

The block parser is independent of the particle semantics. A SubFind group
file in format 2 (`groups_NNN/sub_NNN.0`) uses the same header, with the
groups counted as type 0 and the subhalos as type 1, and named blocks.
`open_snapshot` identifies this semantic from `GPOS`/`SPOS`. Components are
therefore exposed as **FoF groups** and **subhalos**, rather than the ordinary
particle-type names. The declared schemas cover the group positions, masses,
overdensity radii, gas/star properties and contamination counters, and the
subhalo positions, velocities, masses, radii, spin and parent identifiers.

Gadget-4 and Arepo HDF5 catalogues (`fof_subhalo_tab_NNN[.k].hdf5`) open the same way: the
`Group` and `Subhalo` datasets are types 0 and 1, counted by `Ngroups_*` and `Nsubhalos_*`
(Arepo: `Nsubgroups_*`), and mapped to the binary blocks (`SUBFIND_HDF5_BLOCKS`):
`Group_R_TopHat200` (Δ_c(z) of Bryan & Norman 1998 times the critical density) is `rvir`, `Group_R_Crit500` is `r500`, `SubhaloHalfmassRad` is
`half_mass_radius`; other datasets keep their own names.
The velocity conventions follow the public writers: Gadget-4 `subfind_properties.cc`
(subhalo velocity × 1/a of the internal a²ẋ, i.e. peculiar; Vmax = √(GM/r) with r
physical; half-mass radius physical), `fof.cc` (GroupVel the mass-weighted internal velocity)
and Arepo `subfind_properties.c` (peculiar subhalo velocity, comoving radii).
P-Gadget3's writer is not public: the binary catalogues default to the same
velocity convention and comoving radii, and `svel=` / `srad=` change it.

A folder is opened by `first_in_dir`: the first file of a multi-file set
(`.0`, `.0.hdf5`), else a `snap*` file, else a single-file catalogue
(`fof_…`, `lc_fof_…`, `sub_…`); a later file (`.1`) is skipped only when its
`.0` is there, and the most-bound-only companion of an orphan-tracking run
(`…-prevmostboundonly_NNN`) never opens. Particles come first: a folder
holding a snapshot and its group catalogue opens the snapshot, and the file
browser's description names the catalogue of the same output number
(`catalogue_in_dir`), which opens as its own window of FoF groups or
subhalos (the desktop has no pairing of the two beyond that).

### The legacy `group_tab` catalogue (issue #640)

The FoF catalogue of Gadget-2/3 (`group_tab_NNN.N`, one file per task) is a
third binary layout: no Fortran records and no header record. `detect` gives it
format `LEGACY_GROUP_TAB` (3) when the name is `group_tab_<number>[.<task>]`
and the file size is exactly the groups its 24-byte header counts
(`Ngroups`, `TotNgroups`, `Nids` int32, `TotNids` int64, `NTask` int32), in
either byte order; `_legacy_probe`. The body is one array per quantity over the
file's groups, in the order of Gadget-3 `fof.c`: GroupLen, GroupOffset (int32;
the offset runs through all files), GroupMass, GroupCM (3), GroupVel (3)
(float), GroupLenType (6 int32), GroupMassType (6 float), then optional float
blocks: one is GroupSFR, three are SFR, BH mass and BH accretion rate (a run
with black holes), other counts get generic names. Float size (4 or 8) and the
count of optional blocks are solved from the file size (`_legacy_fit`), so a
file whose size fits none is not a catalogue. Each block is named as the HDF5
column it matches (GPOS for the centre of mass, MTOT, GLEN, `GroupLenType`,
`GroupSFR` ...), so both catalogues have the same columns, units and
physical-unit table; the type tables also get `grouplentype_k` /
`groupmasstype_k` units in both.

Validated on a multi-file zoom-in production run with black holes: 96 bytes per
group = 4+4+4+12+12+24+24 plus three float blocks; TotNgroups the same in every
header and equal to the sum over the files; offsets continuous across files and
GroupLen summing to TotNids; GroupLenType summing to GroupLen for
every group and its black-hole column to the snapshot's black-hole count; GroupMassType
summing to GroupMass within 8e-4 (float32 sums over up to 7e7 particles);
the mean velocity of the dark matter within 300 kpc/h of three isolated
groups' centres agreeing with GroupVel to a few km/s (groups with neighbours
in the sphere differ, as they should). Only this run and synthetic
files are tested: no big-endian or double-precision file exists on disk.

Nothing in it states the cosmology. `_scan_legacy` takes the header (time,
redshift, box, Omega, h) from the particle snapshot of the same output number
beside it (`_snapshot_beside`: the folder or the one above, or a
`snapdir_NNN`; outside `VISIVO_DATA_ROOTS` it is ignored); the snapshot's
stat joins the cache key of `open_snapshot`. A snapshot folder's `group/`
folder is probed by `catalogue_in_dir`. Without a snapshot the box and a are 0
and the fmt string says so.

The catalogue's positions are in `[0, BoxSize)`. That run's snapshot is kept
centred on the origin (its low-resolution particles span ±BoxSize/2, and the
groups match the particles only after -BoxSize/2). `_catalogue_shift` samples
the snapshot (4096 rows per type): a coordinate below 0 with everything within
half a box means centred, and `Snapshot.position_shift` (-BoxSize/2) is added
to x, y, z by `Component.column` and `take`; `catalogue_frame=box|centred|auto`
in `VISIVO_GADGET_UNITS` overrides. Only memory-mapped types are sampled (a
chunked or compressed HDF5 snapshot would be decompressed whole), so for such a
snapshot the frame must be stated. The snapshot found beside the catalogue is
cached by the two folders' modification times, its header by its stat; an
unreadable snapshot means no cosmology rather than a refusal. Only this shift is recognised, not an
arbitrary recentring on the cluster.

Group velocity is `GVEL`, read with the particles' convention (internal,
× √a); the run in hand is at z = 0, which cannot tell it from peculiar.
GroupOffset indexes the separate `group_ids` list, so `subfind_runs` refuses
this catalogue like any non-Gadget-4 one. `subhalo_tab_NNN.N` is recognised by
name only (`is_legacy_subhalo_tab`), classified `unsupported` with a message:
its layout depends on the SubFind options and no file was available to
validate one.

Gadget-4 writes its lightcone group catalogues as `lc_groups_NNN/lc_fof_…`
in a run compiled with `LIGHTCONE_PARTICLES_GROUPS`; the header does not say
so, so the name and `Config` decide (`_is_lightcone_catalogue`). There the
particle velocities are already peculiar (`fof<lcparticles>` in
`subfind_properties.cc`), so `GroupVel` and `SubhaloVel` are taken × 1
whatever `svel=` says. The subhalo radii are made physical with the group's
`GroupAscale`, which the current Gadget-4 sets to the time the groups were
found (the header's), so they are read × 1/a as elsewhere. The positions are
around the observer, so they never wrap round `BoxSize`; their a/h
conversion uses the header's a, which is only the code's own approximation
on a lightcone. The format and the metadata say `lightcone`.

### Checking the velocity convention on the data

`app/subfind_check.py` measures how a Gadget-4 catalogue stores subhalo
velocities. Gadget-4 sorts the snapshot written with a catalogue by group,
so `SubhaloOffsetType`/`SubhaloLenType` give each subhalo's particles as one
run of rows per type. For the N most massive subhalos it takes the members'
mass-weighted velocity (peculiar, with the snapshot's √a; a type with more
than 4 million members is read every k-th row) and its projection on the
stored `SubhaloVel`: the median ratio is 1 for peculiar velocities, √a for
the snapshot convention and 1/a for a²ẋ, and a convention
is reported when it is within 2%, no other is within 4%, and at least 80% of
the subhalos agree with it (a snapshot that is not the catalogue's scatters
them; `ratio_mad` gives the spread). Member and stored velocities come from
the same particles at the same time, so the ratio is exact to the files'
precision and the conventions part from about z = 0.08. The snapshot is the
one with the same output number beside the catalogue or one folder up (not
a `-prevmostboundonly` companion), every file of it passing the backend's
path rule, at the same time. The member velocities are taken × √a, as
Gadget-4 writes them. The copilot runs it with
`catalogue_summary` and `subfind_velocity_check=N` on a loaded catalogue. A
binary P-Gadget3 catalogue indexes its own ID list (`SOFF`/`SLEN`), not the
snapshot, and an Arepo one keeps its offsets in separate files: the check
refuses them.

The catalogue metadata carries `catalogue_kind: subfind`, the object kind and
the radius definitions. Length, mass and velocity fields use the same stored
and physical-unit conversion as their parent snapshot. In the desktop viewer
these metadata select structure-oriented defaults: spherical markers sized by
Rvir (or the subhalo half-mass radius) and coloured by mass. Double-clicking a
row frames the target using that physical radius instead of an arbitrary zoom.

Framing (issue #448) is computed once, in `SubfindTargetFraming.h`, from the
camera of the view on screen (`viewCamera`: the local VTK camera, the
ray-traced view's, or the backend's `GET /v1/render/{id}/camera` for a Remote
view) and applied to that view: the local camera, `RaytraceViewport::setCamera`,
or a `set_camera` command to the point session. The local camera always
follows, so switching view keeps the target. A double-click on the Remote or
ray-traced view is picked by the window (an event filter) with that view's
camera, since those widgets have no picker. A SAMP highlight only recentres the
local view (`recentreLocalView`). The radius definitions from the metadata are
shown in the Size list, Source Info and the status line.

## What to check against a real snapshot

- The block list: unknown names should be read as their own columns, and
  `skipped_blocks` should be empty. If not, add the block to `BLOCKS` with its
  types, or to `INT_BLOCKS` if it holds integers.
- The type mask of blocks with several elements (`Z` with several metals,
  `iM`, the BH blocks of the run's code version).
- Units: the run's `parameters-usedvalues`, or the values to set in
  `VISIVO_GADGET_UNITS`; check a halo's position and mass against the
  group's own catalogue.
- Temperature and entropy against the group's maps at the same redshift
  (the validation planned for #393).
